#include "kmail.h"

/* ------------------------------ UDP discovery thread --------------------- */

THREAD_RETURN THREAD_CALL discovery_worker(void *unused)
{
    (void)unused;
    time_t last_announcement = 0;

    while (g_running) {
        time_t now = time(NULL);
        if (now - last_announcement >= DISCOVERY_INTERVAL_SEC) {
            char announcement[256];
            int length = snprintf(announcement, sizeof(announcement),
                                  "KMAIL1|%s|%u|%s",
                                  g_local_id, (unsigned)TCP_PORT, g_local_name);
            if (length > 0 && (size_t)length < sizeof(announcement)) {
                struct sockaddr_in broadcast_address;
                memset(&broadcast_address, 0, sizeof(broadcast_address));
                broadcast_address.sin_family = AF_INET;
                broadcast_address.sin_port = htons(UDP_DISCOVERY_PORT);
                broadcast_address.sin_addr.s_addr = htonl(INADDR_BROADCAST);
                int sent = sendto(g_discovery_socket, announcement, length, 0,
                                  (struct sockaddr *)&broadcast_address,
                                  (int)sizeof(broadcast_address));
#ifdef _WIN32
                if (sent == SOCKET_ERROR) {
                    int error_code = WSAGetLastError();
                    mutex_lock(&g_output_mutex);
                    printf("\\r\\033[2K[NETWORK WARNING] UDP broadcast failed (Winsock %d).\\n> ",
                           error_code);
                    fflush(stdout);
                    mutex_unlock(&g_output_mutex);
                }
#else
                if (sent < 0) {
                    int error_code = errno;
                    mutex_lock(&g_output_mutex);
                    printf("\\r\\033[2K[NETWORK WARNING] UDP broadcast failed: %s.\\n> ",
                           strerror(error_code));
                    fflush(stdout);
                    mutex_unlock(&g_output_mutex);
                }
#endif
            }
            last_announcement = now;
        }

        char packet[256];
        struct sockaddr_in sender;
#ifdef _WIN32
        int sender_length = (int)sizeof(sender);
        int received = recvfrom(g_discovery_socket, packet, (int)sizeof(packet) - 1,
                                0, (struct sockaddr *)&sender, &sender_length);
        if (received == SOCKET_ERROR) {
            if (!g_running) break;
            continue;
        }
#else
        socklen_t sender_length = (socklen_t)sizeof(sender);
        ssize_t received = recvfrom(g_discovery_socket, packet, sizeof(packet) - 1,
                                    0, (struct sockaddr *)&sender, &sender_length);
        if (received < 0) {
            if (!g_running) break;
            if (errno == EINTR) continue;
            continue;
        }
#endif
        packet[received] = '\0';

        char peer_id[PEER_ID_LENGTH + 1] = {0};
        char peer_name[MAX_NAME_LENGTH + 1] = {0};
        unsigned peer_port = 0;
        if (sscanf(packet, "KMAIL1|%32[^|]|%u|%63[^\r\n]",
                   peer_id, &peer_port, peer_name) != 3) {
            continue;
        }

        if (peer_port == 0 || peer_port > 65535 ||
            strcmp(peer_id, g_local_id) == 0 || peer_is_known(peer_id)) {
            continue;
        }

        /* Only the lexicographically smaller ID initiates the TCP connection.
           This prevents both peers from opening duplicate connections. */
        if (strcmp(g_local_id, peer_id) < 0) {
            socket_t outgoing = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (outgoing == SOCKET_INVALID) {
                continue;
            }

            sender.sin_port = htons((uint16_t)peer_port);
            if (connect(outgoing, (struct sockaddr *)&sender,
                        (int)sizeof(sender)) == 0) {
                start_connection(outgoing, false, peer_id, peer_name);
            } else {
#ifdef _WIN32
                int error_code = WSAGetLastError();
                mutex_lock(&g_output_mutex);
                printf("\\r\\033[2K[NETWORK] TCP connection to %s:%u failed (Winsock %d); will retry.\\n> ",
                       inet_ntoa(sender.sin_addr), peer_port, error_code);
                fflush(stdout);
                mutex_unlock(&g_output_mutex);
#else
                int error_code = errno;
                mutex_lock(&g_output_mutex);
                printf("\\r\\033[2K[NETWORK] TCP connection to %s:%u failed (%s); will retry.\\n> ",
                       inet_ntoa(sender.sin_addr), peer_port, strerror(error_code));
                fflush(stdout);
                mutex_unlock(&g_output_mutex);
#endif
                socket_close(outgoing);
            }
        }
    }

    return 0;
}
