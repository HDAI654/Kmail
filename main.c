#define _POSIX_C_SOURCE 200809L

/*
 * Kmail 1.0.0
 * --------------------------------------------------------------------------
 * A small, decentralized LAN group chat.
 *
 * Each running instance:
 *   1. Listens for TCP connections on TCP_PORT.
 *   2. Announces itself and discovers peers with UDP broadcast.
 *   3. Establishes one TCP connection per peer (deterministic direction).
 *   4. Broadcasts each typed message to every connected peer.
 *
 * No central server, internet connection, or third-party networking library
 * is required. All peers must be on the same LAN and allow the two UDP/TCP
 * ports through their firewalls.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #include <windows.h>
    typedef SOCKET socket_t;
    #define SOCKET_INVALID INVALID_SOCKET
    #define THREAD_RETURN DWORD
    #define THREAD_CALL WINAPI
    typedef HANDLE thread_t;
    typedef CRITICAL_SECTION mutex_t;
#else
    #include <sys/types.h>
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <unistd.h>
    #include <errno.h>
    #include <sys/time.h>
    #include <pthread.h>
    typedef int socket_t;
    #define SOCKET_INVALID (-1)
    #define THREAD_RETURN void *
    #define THREAD_CALL
    typedef pthread_t thread_t;
    typedef pthread_mutex_t mutex_t;
#endif

/* ------------------------------ Configuration ---------------------------- */

#define APP_NAME                 "Kmail"
#define APP_VERSION              "1.0.1"
#define TCP_PORT                 45871
#define UDP_DISCOVERY_PORT       45872
#define DISCOVERY_INTERVAL_SEC   2
#define MAX_NAME_LENGTH          63
#define MAX_MESSAGE_LENGTH       1024
#define MAX_LINE_LENGTH          1200
#define MAX_PEERS                128
#define PEER_ID_LENGTH           32

/* ---------------------------- Shared application state ------------------- */

typedef struct {
    bool active;
    socket_t socket_fd;
    char id[PEER_ID_LENGTH + 1];
    char name[MAX_NAME_LENGTH + 1];
} peer_t;

typedef struct {
    socket_t socket_fd;
    bool inbound;
    char id[PEER_ID_LENGTH + 1];
    char name[MAX_NAME_LENGTH + 1];
} connection_context_t;

static volatile bool g_running = true;
static socket_t g_listen_socket = SOCKET_INVALID;
static socket_t g_discovery_socket = SOCKET_INVALID;
static char g_local_id[PEER_ID_LENGTH + 1];
static char g_local_name[MAX_NAME_LENGTH + 1];
static peer_t g_peers[MAX_PEERS];
static mutex_t g_peers_mutex;
static mutex_t g_output_mutex;

static void terminal_enable_ansi(void)
{
#ifdef _WIN32
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (output != INVALID_HANDLE_VALUE && GetConsoleMode(output, &mode)) {
        SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
#endif
}

/* Remove the terminal-echoed input line after Enter. */
static void terminal_clear_submitted_line(void)
{
    printf("\033[1A\r\033[2K");
    fflush(stdout);
}

/* ------------------------------ Mutex helpers ---------------------------- */

static void mutex_initialize(mutex_t *mutex)
{
#ifdef _WIN32
    InitializeCriticalSection(mutex);
#else
    pthread_mutex_init(mutex, NULL);
#endif
}

static void mutex_lock(mutex_t *mutex)
{
#ifdef _WIN32
    EnterCriticalSection(mutex);
#else
    pthread_mutex_lock(mutex);
#endif
}

static void mutex_unlock(mutex_t *mutex)
{
#ifdef _WIN32
    LeaveCriticalSection(mutex);
#else
    pthread_mutex_unlock(mutex);
#endif
}

static void mutex_destroy(mutex_t *mutex)
{
#ifdef _WIN32
    DeleteCriticalSection(mutex);
#else
    pthread_mutex_destroy(mutex);
#endif
}

/* ------------------------------ Thread helpers --------------------------- */

static bool thread_start_detached(
    thread_t *thread,
    THREAD_RETURN (THREAD_CALL *entry)(void *),
    void *argument
)
{
#ifdef _WIN32
    *thread = CreateThread(NULL, 0, entry, argument, 0, NULL);
    if (*thread == NULL) {
        return false;
    }
    CloseHandle(*thread);
    return true;
#else
    pthread_attr_t attributes;
    if (pthread_attr_init(&attributes) != 0) {
        return false;
    }
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    int result = pthread_create(thread, &attributes, entry, argument);
    pthread_attr_destroy(&attributes);
    return result == 0;
#endif
}

/* ------------------------------ Socket helpers --------------------------- */

static void socket_close(socket_t socket_fd)
{
    if (socket_fd == SOCKET_INVALID) {
        return;
    }
#ifdef _WIN32
    closesocket(socket_fd);
#else
    close(socket_fd);
#endif
}

static void socket_shutdown(socket_t socket_fd)
{
    if (socket_fd == SOCKET_INVALID) {
        return;
    }
#ifdef _WIN32
    shutdown(socket_fd, SD_BOTH);
#else
    shutdown(socket_fd, SHUT_RDWR);
#endif
}

static bool socket_send_all(socket_t socket_fd, const char *data, size_t length)
{
    size_t sent_total = 0;

    while (sent_total < length) {
        size_t remaining = length - sent_total;
        int chunk = remaining > 4096 ? 4096 : (int)remaining;
#ifdef _WIN32
        int sent = send(socket_fd, data + sent_total, chunk, 0);
        if (sent == SOCKET_ERROR) {
            return false;
        }
#else
        int send_flags = 0;
#ifdef MSG_NOSIGNAL
        send_flags |= MSG_NOSIGNAL;
#endif
#ifdef SO_NOSIGPIPE
        int no_sigpipe = 1;
        setsockopt(socket_fd, SOL_SOCKET, SO_NOSIGPIPE,
                   &no_sigpipe, (socklen_t)sizeof(no_sigpipe));
#endif
        ssize_t sent = send(socket_fd, data + sent_total, (size_t)chunk, send_flags);
        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
#endif
        if (sent == 0) {
            return false;
        }
        sent_total += (size_t)sent;
    }

    return true;
}

/* Read one newline-terminated TCP frame. Returns 1, 0 on disconnect, -1 on error. */
static int socket_receive_line(socket_t socket_fd, char *buffer, size_t capacity)
{
    size_t used = 0;

    if (capacity < 2) {
        return -1;
    }

    while (used + 1 < capacity) {
        char byte;
#ifdef _WIN32
        int received = recv(socket_fd, &byte, 1, 0);
        if (received == SOCKET_ERROR) {
            return -1;
        }
#else
        ssize_t received = recv(socket_fd, &byte, 1, 0);
        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
#endif
        if (received == 0) {
            return 0;
        }
        if (byte == '\n') {
            buffer[used] = '\0';
            return 1;
        }
        if (byte != '\r') {
            buffer[used++] = byte;
        }
    }

    /* Oversized frames are rejected rather than truncated ambiguously. */
    return -1;
}

/* ------------------------------ Peer management -------------------------- */

static bool peer_is_known(const char *peer_id)
{
    bool found = false;
    mutex_lock(&g_peers_mutex);
    for (size_t i = 0; i < MAX_PEERS; ++i) {
        if (g_peers[i].active && strcmp(g_peers[i].id, peer_id) == 0) {
            found = true;
            break;
        }
    }
    mutex_unlock(&g_peers_mutex);
    return found;
}

static bool peer_add(socket_t socket_fd, const char *peer_id, const char *peer_name)
{
    bool added = false;

    mutex_lock(&g_peers_mutex);

    /* A peer ID is unique; ignore an accidental duplicate connection. */
    for (size_t i = 0; i < MAX_PEERS; ++i) {
        if (g_peers[i].active && strcmp(g_peers[i].id, peer_id) == 0) {
            mutex_unlock(&g_peers_mutex);
            return false;
        }
    }

    for (size_t i = 0; i < MAX_PEERS; ++i) {
        if (!g_peers[i].active) {
            g_peers[i].active = true;
            g_peers[i].socket_fd = socket_fd;
            snprintf(g_peers[i].id, sizeof(g_peers[i].id), "%s", peer_id);
            snprintf(g_peers[i].name, sizeof(g_peers[i].name), "%s", peer_name);
            added = true;
            break;
        }
    }

    mutex_unlock(&g_peers_mutex);

    if (added) {
        mutex_lock(&g_output_mutex);
        printf("\r\033[2K[ONLINE] %s joined the chat.\n> ", peer_name);
        fflush(stdout);
        mutex_unlock(&g_output_mutex);
    }

    return added;
}

static void peer_remove(socket_t socket_fd, const char *peer_name)
{
    bool removed = false;

    mutex_lock(&g_peers_mutex);
    for (size_t i = 0; i < MAX_PEERS; ++i) {
        if (g_peers[i].active && g_peers[i].socket_fd == socket_fd) {
            g_peers[i].active = false;
            g_peers[i].socket_fd = SOCKET_INVALID;
            removed = true;
            break;
        }
    }
    mutex_unlock(&g_peers_mutex);

    if (removed) {
        mutex_lock(&g_output_mutex);
        printf("\r\033[2K[OFFLINE] %s left the chat.\n> ", peer_name);
        fflush(stdout);
        mutex_unlock(&g_output_mutex);
    }
}

static void broadcast_message(const char *message)
{
    char frame[MAX_LINE_LENGTH];
    int frame_length = snprintf(
        frame,
        sizeof(frame),
        "MSG|%s|%s|%s\n",
        g_local_id,
        g_local_name,
        message
    );

    if (frame_length < 0 || (size_t)frame_length >= sizeof(frame)) {
        return;
    }

    size_t delivered_to = 0;
    mutex_lock(&g_peers_mutex);

    for (size_t i = 0; i < MAX_PEERS; ++i) {
        if (g_peers[i].active) {
            if (socket_send_all(g_peers[i].socket_fd, frame, (size_t)frame_length)) {
                ++delivered_to;
            } else {
                /* Wake the receive thread so it can remove the failed peer. */
                socket_shutdown(g_peers[i].socket_fd);
            }
        }
    }

    mutex_unlock(&g_peers_mutex);

    if (delivered_to == 0) {
        mutex_lock(&g_output_mutex);
        puts("[INFO] No other users are connected yet; message was not delivered.");
        mutex_unlock(&g_output_mutex);
    }
}

/* ------------------------------ Connection workers ----------------------- */

static THREAD_RETURN THREAD_CALL connection_worker(void *argument)
{
    connection_context_t *context = (connection_context_t *)argument;
    socket_t socket_fd = context->socket_fd;
    char peer_id[PEER_ID_LENGTH + 1] = {0};
    char peer_name[MAX_NAME_LENGTH + 1] = {0};

    if (context->inbound) {
        /* The connecting peer must identify itself before chat data is accepted. */
        char hello[MAX_LINE_LENGTH];
        int result = socket_receive_line(socket_fd, hello, sizeof(hello));
        if (result != 1 || sscanf(hello, "HELLO|%32[^|]|%63[^\n]", peer_id, peer_name) != 2) {
            socket_close(socket_fd);
            free(context);
            return 0;
        }
    } else {
        snprintf(peer_id, sizeof(peer_id), "%s", context->id);
        snprintf(peer_name, sizeof(peer_name), "%s", context->name);

        char hello[MAX_LINE_LENGTH];
        int length = snprintf(hello, sizeof(hello), "HELLO|%s|%s\n", g_local_id, g_local_name);
        if (length < 0 || (size_t)length >= sizeof(hello) ||
            !socket_send_all(socket_fd, hello, (size_t)length)) {
            socket_close(socket_fd);
            free(context);
            return 0;
        }
    }

    if (strcmp(peer_id, g_local_id) == 0 || !peer_add(socket_fd, peer_id, peer_name)) {
        socket_close(socket_fd);
        free(context);
        return 0;
    }

    free(context);

    char line[MAX_LINE_LENGTH];
    while (g_running) {
        int result = socket_receive_line(socket_fd, line, sizeof(line));
        if (result <= 0) {
            break;
        }

        /* Expected message frame: MSG|sender-id|sender-name|message text */
        if (strncmp(line, "MSG|", 4) == 0) {
            char *sender_id = line + 4;
            char *separator = strchr(sender_id, '|');
            if (separator == NULL) {
                continue;
            }
            *separator++ = '\0';
            char *sender_name = separator;
            separator = strchr(sender_name, '|');
            if (separator == NULL) {
                continue;
            }
            *separator++ = '\0';
            if (strcmp(sender_id, g_local_id) == 0) {
                continue;
            }

            mutex_lock(&g_output_mutex);
            printf("\r\033[2K%s: %s\n> ", sender_name, separator);
            fflush(stdout);
            mutex_unlock(&g_output_mutex);
        }
    }

    peer_remove(socket_fd, peer_name);
    socket_close(socket_fd);
    return 0;
}

static bool start_connection(socket_t socket_fd, bool inbound,
                             const char *peer_id, const char *peer_name)
{
    connection_context_t *context = (connection_context_t *)calloc(1, sizeof(*context));
    if (context == NULL) {
        socket_close(socket_fd);
        return false;
    }

    context->socket_fd = socket_fd;
    context->inbound = inbound;
    if (peer_id != NULL) {
        snprintf(context->id, sizeof(context->id), "%s", peer_id);
    }
    if (peer_name != NULL) {
        snprintf(context->name, sizeof(context->name), "%s", peer_name);
    }

    thread_t thread;
    if (!thread_start_detached(&thread, connection_worker, context)) {
        socket_close(socket_fd);
        free(context);
        return false;
    }
    return true;
}

/* ------------------------------ TCP accept thread ------------------------ */

static THREAD_RETURN THREAD_CALL accept_worker(void *unused)
{
    (void)unused;

    while (g_running) {
        struct sockaddr_in remote_address;
#ifdef _WIN32
        int address_length = (int)sizeof(remote_address);
#else
        socklen_t address_length = (socklen_t)sizeof(remote_address);
#endif
        socket_t client = accept(g_listen_socket,
                                 (struct sockaddr *)&remote_address,
                                 &address_length);
        if (client == SOCKET_INVALID) {
            if (!g_running) {
                break;
            }
            continue;
        }
        start_connection(client, true, NULL, NULL);
    }
    return 0;
}

/* ------------------------------ UDP discovery thread --------------------- */

static THREAD_RETURN THREAD_CALL discovery_worker(void *unused)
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

/* ------------------------------ Initialization --------------------------- */

static bool network_initialize(void)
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

static void network_doctor_report(void)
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

static void network_cleanup(void)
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

/* ------------------------------ User interface --------------------------- */

static bool valid_display_name(const char *name)
{
    size_t length = strlen(name);
    if (length == 0 || length > MAX_NAME_LENGTH) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        if (name[i] == '|' || name[i] == '\n' || name[i] == '\r') {
            return false;
        }
    }
    return true;
}

static void generate_peer_id(void)
{
    /* A per-process random identifier; display names do not need to be unique. */
    unsigned long a = (unsigned long)time(NULL);
    unsigned long b = (unsigned long)rand();
    unsigned long c = (unsigned long)rand();
    unsigned long d = (unsigned long)rand();
    snprintf(g_local_id, sizeof(g_local_id), "%08lx%08lx%08lx%08lx",
             a & 0xffffffffUL, b & 0xffffffffUL,
             c & 0xffffffffUL, d & 0xffffffffUL);
}

int main(void)
{
    terminal_enable_ansi();
    printf("%s %s — Global LAN Chat\n", APP_NAME, APP_VERSION);
    printf("Enter your display name (max %d characters): ", MAX_NAME_LENGTH);
    fflush(stdout);

    if (fgets(g_local_name, sizeof(g_local_name), stdin) == NULL) {
        return EXIT_FAILURE;
    }
    g_local_name[strcspn(g_local_name, "\r\n")] = '\0';
    if (!valid_display_name(g_local_name)) {
        fprintf(stderr, "Invalid name. Use 1-%d characters; '|' is not allowed.\n", MAX_NAME_LENGTH);
        return EXIT_FAILURE;
    }

    srand((unsigned)time(NULL) ^ (unsigned)(uintptr_t)&g_local_name);
    generate_peer_id();
    mutex_initialize(&g_peers_mutex);
    mutex_initialize(&g_output_mutex);

    if (!network_initialize()) {
#ifdef _WIN32
        WSACleanup();
#endif
        mutex_destroy(&g_peers_mutex);
        mutex_destroy(&g_output_mutex);
        return EXIT_FAILURE;
    }

    thread_t accept_thread;
    thread_t discovery_thread;
    if (!thread_start_detached(&accept_thread, accept_worker, NULL) ||
        !thread_start_detached(&discovery_thread, discovery_worker, NULL)) {
        fprintf(stderr, "Could not start networking threads.\n");
        network_cleanup();
        mutex_destroy(&g_peers_mutex);
        mutex_destroy(&g_output_mutex);
        return EXIT_FAILURE;
    }

    printf("\nWelcome, %s!\n", g_local_name);
    printf("Kmail is discovering users on your local network.\n");
    printf("TCP port: %d | UDP discovery port: %d\n", TCP_PORT, UDP_DISCOVERY_PORT);
    network_doctor_report();
    printf("Type a message and press Enter to send. Type /quit to exit.\n");
    printf("------------------------------------------------------------\n> ");
    fflush(stdout);

    char input[MAX_MESSAGE_LENGTH + 2];
    while (g_running && fgets(input, sizeof(input), stdin) != NULL) {
        terminal_clear_submitted_line();
        size_t length = strlen(input);
        if (length > 0 && input[length - 1] == '\n') {
            input[--length] = '\0';
        } else if (length == sizeof(input) - 1) {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) { }
            puts("[ERROR] Message is too long; maximum is 1024 characters.");
            printf("> ");
            fflush(stdout);
            continue;
        }
        if (length > 0 && input[length - 1] == '\r') {
            input[--length] = '\0';
        }

        if (strcmp(input, "/quit") == 0) {
            break;
        }
        if (length == 0) {
            printf("> ");
            fflush(stdout);
            continue;
        }

        /* Display locally, then send the same message to every connected peer. */
        mutex_lock(&g_output_mutex);
        printf("You: %s\n", input);
        mutex_unlock(&g_output_mutex);
        broadcast_message(input);

        printf("> ");
        fflush(stdout);
    }

    puts("\nShutting down Kmail...");
    network_cleanup();
    /* Detached workers terminate as the process exits. */
    mutex_destroy(&g_peers_mutex);
    mutex_destroy(&g_output_mutex);
    return EXIT_SUCCESS;
}
