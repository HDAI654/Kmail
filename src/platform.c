#include "kmail.h"

void terminal_enable_ansi(void)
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
void terminal_clear_submitted_line(void)
{
    printf("\033[1A\r\033[2K");
    fflush(stdout);
}

/* ------------------------------ Mutex helpers ---------------------------- */

void mutex_initialize(mutex_t *mutex)
{
#ifdef _WIN32
    InitializeCriticalSection(mutex);
#else
    pthread_mutex_init(mutex, NULL);
#endif
}

void mutex_lock(mutex_t *mutex)
{
#ifdef _WIN32
    EnterCriticalSection(mutex);
#else
    pthread_mutex_lock(mutex);
#endif
}

void mutex_unlock(mutex_t *mutex)
{
#ifdef _WIN32
    LeaveCriticalSection(mutex);
#else
    pthread_mutex_unlock(mutex);
#endif
}

void mutex_destroy(mutex_t *mutex)
{
#ifdef _WIN32
    DeleteCriticalSection(mutex);
#else
    pthread_mutex_destroy(mutex);
#endif
}

/* ------------------------------ Thread helpers --------------------------- */

bool thread_start_detached(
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

void socket_close(socket_t socket_fd)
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

void socket_shutdown(socket_t socket_fd)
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

bool socket_send_all(socket_t socket_fd, const char *data, size_t length)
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
int socket_receive_line(socket_t socket_fd, char *buffer, size_t capacity)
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
