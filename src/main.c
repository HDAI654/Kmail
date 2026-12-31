#include "kmail.h"

/* Create the per-process identifier used to distinguish peers on the LAN. */
static void generate_peer_id(void)
{
    unsigned long a = (unsigned long)time(NULL);
    unsigned long b = (unsigned long)rand();
    unsigned long c = (unsigned long)rand();
    unsigned long d = (unsigned long)rand();
    snprintf(g_local_id, sizeof(g_local_id), "%08lx%08lx%08lx%08lx",
             a & 0xffffffffUL, b & 0xffffffffUL,
             c & 0xffffffffUL, d & 0xffffffffUL);
}

/* ------------------------------ User interface --------------------------- */

bool valid_display_name(const char *name)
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
