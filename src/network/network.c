#include "kmail.h"
#include "network.h"

/* ------------------------------ Initialization --------------------------- */

bool network_initialize(void)
{
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        network_notify_notice(NETWORK_NOTICE_ERROR, "Winsock initialization failed.");
        return false;
    }
#endif

    g_listen_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_listen_socket == SOCKET_INVALID) {
        network_notify_notice(NETWORK_NOTICE_ERROR, "TCP socket creation failed.");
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
        char notice[160];
        snprintf(notice, sizeof(notice),
                 "Cannot listen on TCP port %d. Is another Kmail instance running?", TCP_PORT);
        network_notify_notice(NETWORK_NOTICE_ERROR, notice);
        socket_close(g_listen_socket);
        g_listen_socket = SOCKET_INVALID;
        return false;
    }

    g_discovery_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_discovery_socket == SOCKET_INVALID) {
        network_notify_notice(NETWORK_NOTICE_ERROR, "UDP discovery socket creation failed.");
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
        char notice[128];
        snprintf(notice, sizeof(notice), "Cannot bind UDP discovery port %d.",
                 UDP_DISCOVERY_PORT);
        network_notify_notice(NETWORK_NOTICE_ERROR, notice);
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

    network_notify_notice(NETWORK_NOTICE_INFO, "Kmail Network Doctor");
    if (g_listen_socket != SOCKET_INVALID &&
        getsockname(g_listen_socket, (struct sockaddr *)&tcp_address,
                    &address_length) == 0) {
        char message[128];
        snprintf(message, sizeof(message),
                 "TCP listener ready on port %d (all IPv4 interfaces).", TCP_PORT);
        network_notify_notice(NETWORK_NOTICE_INFO, message);
    } else {
        network_notify_notice(NETWORK_NOTICE_ERROR, "TCP listener check failed.");
    }

    if (g_discovery_socket != SOCKET_INVALID) {
        char message[128];
        snprintf(message, sizeof(message), "UDP discovery socket bound to port %d.",
                 UDP_DISCOVERY_PORT);
        network_notify_notice(NETWORK_NOTICE_INFO, message);
        snprintf(message, sizeof(message), "Broadcast announcements repeat every %d seconds.",
                 DISCOVERY_INTERVAL_SEC);
        network_notify_notice(NETWORK_NOTICE_INFO, message);
    } else {
        network_notify_notice(NETWORK_NOTICE_ERROR, "UDP discovery socket is unavailable.");
    }

    network_notify_notice(NETWORK_NOTICE_INFO,
                          "Firewall rules cannot be verified reliably from this process.");
    network_notify_notice(NETWORK_NOTICE_INFO,
                          "If peers are not found, allow inbound TCP 45871 and UDP 45872.");
    network_notify_notice(NETWORK_NOTICE_INFO,
                          "Failed TCP connection attempts are retried on later announcements.");
}


static network_events_t g_events;

void network_set_events(const network_events_t *events)
{
    if (events != NULL) {
        g_events = *events;
    } else {
        memset(&g_events, 0, sizeof(g_events));
    }
}

void network_notify_peer_status(bool online, const char *name)
{
    if (g_events.peer_status != NULL) {
        g_events.peer_status(online, name);
    }
}

void network_notify_message(const char *name, const char *message)
{
    if (g_events.message_received != NULL) {
        g_events.message_received(name, message);
    }
}

void network_notify_notice(int level, const char *message)
{
    if (g_events.notice != NULL) {
        g_events.notice((network_notice_level_t)level, message);
    }
}

bool network_start_workers(void)
{
    thread_t accept_thread;
    thread_t discovery_thread;
    if (!thread_start_detached(&accept_thread, accept_worker, NULL)) {
        network_notify_notice(NETWORK_NOTICE_ERROR, "Could not start TCP accept worker.");
        return false;
    }
    if (!thread_start_detached(&discovery_thread, discovery_worker, NULL)) {
        network_notify_notice(NETWORK_NOTICE_ERROR, "Could not start UDP discovery worker.");
        return false;
    }
    return true;
}

size_t network_send_message(const char *message)
{
    return broadcast_message(message);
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
