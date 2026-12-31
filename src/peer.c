#include "kmail.h"

/* ------------------------------ Peer management -------------------------- */

bool peer_is_known(const char *peer_id)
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

bool peer_add(socket_t socket_fd, const char *peer_id, const char *peer_name)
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

void peer_remove(socket_t socket_fd, const char *peer_name)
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

void broadcast_message(const char *message)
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

THREAD_RETURN THREAD_CALL connection_worker(void *argument)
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

bool start_connection(socket_t socket_fd, bool inbound,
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

THREAD_RETURN THREAD_CALL accept_worker(void *unused)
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
