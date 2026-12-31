#include "kmail.h"

/* ------------------------------ Initialization --------------------------- */

bool network_initialize(void)
{
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        fprintf(stderr, "Winsock initialization failed.\n");
        return false;
    }
#endif

    g_listen_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_listen_socket == SOCKET_INVALID) {
        perror("TCP socket creation failed");
        return false;
    }

    int reuse = 1;
    setsockopt(g_listen_socket, SOL_SOCKET, SO_REUSEADDR,
#ifdef _WIN32
               (const char *)&reuse,
#else
               &reuse,
#endif
               (int)sizeof(reuse));

    struct sockaddr_in local_address;
    memset(&local_address, 0, sizeof(local_address));
    local_address.sin_family = AF_INET;
    local_address.sin_port = htons(TCP_PORT);
    local_address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(g_listen_socket, (struct sockaddr *)&local_address,
#ifdef _WIN32
             (int)sizeof(local_address)
#else
             (socklen_t)sizeof(local_address)
#endif
             ) != 0 || listen(g_listen_socket, SOMAXCONN) != 0) {
        fprintf(stderr, "Cannot listen on TCP port %d. Is another Kmail instance running?\n", TCP_PORT);
        socket_close(g_listen_socket);
        g_listen_socket = SOCKET_INVALID;
        return false;
    }

    g_discovery_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_discovery_socket == SOCKET_INVALID) {
        fprintf(stderr, "UDP discovery socket creation failed.\n");
        return false;
    }

    setsockopt(g_discovery_socket, SOL_SOCKET, SO_REUSEADDR,
#ifdef _WIN32
               (const char *)&reuse,
#else
               &reuse,
#endif
               (int)sizeof(reuse));

    int broadcast_enabled = 1;
    setsockopt(g_discovery_socket, SOL_SOCKET, SO_BROADCAST,
#ifdef _WIN32
               (const char *)&broadcast_enabled,
#else
               &broadcast_enabled,
#endif
               (int)sizeof(broadcast_enabled));

    /* A receive timeout lets the discovery thread periodically announce itself. */
#ifdef _WIN32
    DWORD timeout_ms = 1000;
    setsockopt(g_discovery_socket, SOL_SOCKET, SO_RCVTIMEO,
               (const char *)&timeout_ms, (int)sizeof(timeout_ms));
#else
    struct timeval timeout;
    timeout.tv_sec = 1;
    timeout.tv_usec = 0;
    setsockopt(g_discovery_socket, SOL_SOCKET, SO_RCVTIMEO,
               &timeout, (socklen_t)sizeof(timeout));
#endif

    struct sockaddr_in discovery_address;
    memset(&discovery_address, 0, sizeof(discovery_address));
    discovery_address.sin_family = AF_INET;
    discovery_address.sin_port = htons(UDP_DISCOVERY_PORT);
    discovery_address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(g_discovery_socket, (struct sockaddr *)&discovery_address,
#ifdef _WIN32
             (int)sizeof(discovery_address)
#else
             (socklen_t)sizeof(discovery_address)
#endif
             ) != 0) {
        fprintf(stderr, "Cannot bind UDP discovery port %d.\n", UDP_DISCOVERY_PORT);
        socket_close(g_discovery_socket);
        g_discovery_socket = SOCKET_INVALID;
        return false;
    }

    return true;
}

void network_doctor_report(void)
{
    struct sockaddr_in tcp_address;
#ifdef _WIN32
    int address_length = (int)sizeof(tcp_address);
#else
    socklen_t address_length = (socklen_t)sizeof(tcp_address);
#endif

    puts("\nKmail Network Doctor");
    puts("----------------------------------------");

    if (g_listen_socket != SOCKET_INVALID &&
        getsockname(g_listen_socket, (struct sockaddr *)&tcp_address,
                    &address_length) == 0) {
        printf("[OK] TCP listener ready on port %d (all IPv4 interfaces).\n",
               TCP_PORT);
    } else {
        printf("[ERROR] TCP listener check failed.\n");
    }

    if (g_discovery_socket != SOCKET_INVALID) {
        printf("[OK] UDP discovery socket bound to port %d.\n",
               UDP_DISCOVERY_PORT);
        printf("[INFO] Broadcast announcements repeat every %d seconds.\n",
               DISCOVERY_INTERVAL_SEC);
    } else {
        printf("[ERROR] UDP discovery socket is unavailable.\n");
    }

    puts("[INFO] Firewall rules cannot be verified reliably from this process.");
    puts("[INFO] If peers are not found, allow inbound TCP 45871 and UDP 45872.");
    puts("[INFO] Failed TCP connection attempts are retried on later announcements.");
    puts("----------------------------------------");
}

void network_cleanup(void)
{
    g_running = false;
    if (g_listen_socket != SOCKET_INVALID) {
        socket_shutdown(g_listen_socket);
        socket_close(g_listen_socket);
        g_listen_socket = SOCKET_INVALID;
    }
    if (g_discovery_socket != SOCKET_INVALID) {
        socket_close(g_discovery_socket);
        g_discovery_socket = SOCKET_INVALID;
    }

    mutex_lock(&g_peers_mutex);
    for (size_t i = 0; i < MAX_PEERS; ++i) {
        if (g_peers[i].active) {
            socket_shutdown(g_peers[i].socket_fd);
        }
    }
    mutex_unlock(&g_peers_mutex);

#ifdef _WIN32
    WSACleanup();
#endif
}
