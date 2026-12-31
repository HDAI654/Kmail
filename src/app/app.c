#include "kmail.h"
#include "app.h"
#include "network.h"
#include "presentation.h"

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

/* This identifier is local to one running Kmail instance. */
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

static void on_peer_status(bool online, const char *name)
{
    presentation_show_peer_status(online, name);
}

static void on_message_received(const char *name, const char *message)
{
    presentation_show_remote_message(name, message);
}

static void on_network_notice(network_notice_level_t level, const char *message)
{
    ui_level_t ui_level = UI_INFO;
    if (level == NETWORK_NOTICE_WARNING) ui_level = UI_WARNING;
    if (level == NETWORK_NOTICE_ERROR) ui_level = UI_ERROR;
    presentation_show_async_notice(ui_level, message);
}

int app_run(void)
{
    mutex_initialize(&g_peers_mutex);
    mutex_initialize(&g_output_mutex);
    presentation_initialize();

    if (fgets(g_local_name, sizeof(g_local_name), stdin) == NULL) {
        mutex_destroy(&g_peers_mutex);
        mutex_destroy(&g_output_mutex);
        return EXIT_FAILURE;
    }
    g_local_name[strcspn(g_local_name, "\r\n")] = '\0';
    if (!valid_display_name(g_local_name)) {
        presentation_show_notice(UI_ERROR,
            "Invalid name. Use 1-63 characters; the '|' character is not allowed.");
        mutex_destroy(&g_peers_mutex);
        mutex_destroy(&g_output_mutex);
        return EXIT_FAILURE;
    }

    srand((unsigned)time(NULL) ^ (unsigned)(uintptr_t)&g_local_name);
    generate_peer_id();
    const network_events_t events = {
        .peer_status = on_peer_status,
        .message_received = on_message_received,
        .notice = on_network_notice
    };
    network_set_events(&events);

    if (!network_initialize()) {
        network_cleanup();
        mutex_destroy(&g_peers_mutex);
        mutex_destroy(&g_output_mutex);
        return EXIT_FAILURE;
    }

    presentation_show_welcome(g_local_name, TCP_PORT, UDP_DISCOVERY_PORT,
                              DISCOVERY_INTERVAL_SEC);
    network_doctor_report();

    if (!network_start_workers()) {
        network_cleanup();
        mutex_destroy(&g_peers_mutex);
        mutex_destroy(&g_output_mutex);
        return EXIT_FAILURE;
    }

    presentation_show_notice(UI_INFO,
        "Type a message and press Enter. Type /quit to exit.");
    presentation_show_prompt();

    char input[MAX_MESSAGE_LENGTH + 2];
    while (g_running && fgets(input, sizeof(input), stdin) != NULL) {
        presentation_clear_submitted_line();
        size_t length = strlen(input);
        if (length > 0 && input[length - 1] == '\n') {
            input[--length] = '\0';
        } else if (length == sizeof(input) - 1) {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) { }
            presentation_show_notice(UI_ERROR,
                "Message is too long; maximum is 1024 characters.");
            continue;
        }
        if (length > 0 && input[length - 1] == '\r') {
            input[--length] = '\0';
        }

        if (strcmp(input, "/quit") == 0) {
            break;
        }
        if (length == 0) {
            presentation_show_prompt();
            continue;
        }

        presentation_show_local_message(input);
        if (network_send_message(input) == 0) {
            presentation_show_notice(UI_INFO,
                "No other users are connected yet; message was not delivered.");
        }
        presentation_show_prompt();
    }

    presentation_shutdown_message();
    network_cleanup();
    mutex_destroy(&g_peers_mutex);
    mutex_destroy(&g_output_mutex);
    return EXIT_SUCCESS;
}
