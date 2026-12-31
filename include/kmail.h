#ifndef KMAIL_H
#define KMAIL_H

#define _POSIX_C_SOURCE 200809L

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

/* Application configuration shared by the modules. */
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

/* Shared process state. Defined once in state.c. */
extern volatile bool g_running;
extern socket_t g_listen_socket;
extern socket_t g_discovery_socket;
extern char g_local_id[PEER_ID_LENGTH + 1];
extern char g_local_name[MAX_NAME_LENGTH + 1];
extern peer_t g_peers[MAX_PEERS];
extern mutex_t g_peers_mutex;
extern mutex_t g_output_mutex;

/* Terminal and input helpers. */
void terminal_enable_ansi(void);
void terminal_clear_submitted_line(void);
bool valid_display_name(const char *name);

/* Platform, thread, mutex, and socket helpers. */
void mutex_initialize(mutex_t *mutex);
void mutex_lock(mutex_t *mutex);
void mutex_unlock(mutex_t *mutex);
void mutex_destroy(mutex_t *mutex);
bool thread_start_detached(thread_t *thread,
                           THREAD_RETURN (THREAD_CALL *entry)(void *),
                           void *argument);
void socket_close(socket_t socket_fd);
void socket_shutdown(socket_t socket_fd);
bool socket_send_all(socket_t socket_fd, const char *data, size_t length);
int socket_receive_line(socket_t socket_fd, char *buffer, size_t capacity);

/* Peer and connection operations. */
bool peer_is_known(const char *peer_id);
bool peer_add(socket_t socket_fd, const char *peer_id, const char *peer_name);
void peer_remove(socket_t socket_fd, const char *peer_name);
void broadcast_message(const char *message);
THREAD_RETURN THREAD_CALL connection_worker(void *argument);
bool start_connection(socket_t socket_fd, bool inbound,
                      const char *peer_id, const char *peer_name);
THREAD_RETURN THREAD_CALL accept_worker(void *unused);

/* Discovery and network lifecycle. */
THREAD_RETURN THREAD_CALL discovery_worker(void *unused);
bool network_initialize(void);
void network_doctor_report(void);
void network_cleanup(void);

#endif
