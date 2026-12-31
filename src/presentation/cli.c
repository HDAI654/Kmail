#include "kmail.h"
#include "presentation.h"

/* ANSI colors are confined to the presentation layer. */
#define COLOR_RESET  "\033[0m"
#define COLOR_GREEN  "\033[32m"
#define COLOR_WHITE  "\033[97m"
#define COLOR_GREY   "\033[90m"
#define COLOR_YELLOW "\033[33m"
#define COLOR_RED    "\033[31m"
#define COLOR_BLUE   "\033[34m"
#define COLOR_CYAN   "\033[36m"

static bool g_prompt_active = false;

static const char *level_color(ui_level_t level)
{
    switch (level) {
        case UI_SUCCESS: return COLOR_GREEN;
        case UI_WARNING: return COLOR_YELLOW;
        case UI_ERROR:   return COLOR_RED;
        case UI_MUTED:   return COLOR_GREY;
        case UI_INFO:
        default:         return COLOR_BLUE;
    }
}

static void output_begin(void)
{
    mutex_lock(&g_output_mutex);
}

static void output_end(void)
{
    fflush(stdout);
    mutex_unlock(&g_output_mutex);
}

static void presentation_enable_colors(void)
{
#ifdef _WIN32
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (output != INVALID_HANDLE_VALUE && GetConsoleMode(output, &mode)) {
        SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
#endif
}

void presentation_initialize(void)
{
    presentation_enable_colors();
    output_begin();
    printf(COLOR_CYAN "%s %s" COLOR_GREY " — Global LAN Chat\n" COLOR_RESET,
           APP_NAME, APP_VERSION);
    printf(COLOR_WHITE "Enter your display name" COLOR_GREY " (max %d characters): " COLOR_RESET,
           MAX_NAME_LENGTH);
    output_end();
}

void presentation_show_welcome(const char *name, int tcp_port, int udp_port,
                               int discovery_interval)
{
    output_begin();
    printf("\n" COLOR_GREEN "Welcome, %s!\n" COLOR_RESET, name);
    printf(COLOR_GREY "Kmail is discovering users on your local network.\n"
                      "TCP port: %d | UDP discovery port: %d\n"
                      "Broadcast interval: %d seconds\n" COLOR_RESET,
           tcp_port, udp_port, discovery_interval);
    printf(COLOR_GREY "------------------------------------------------------------\n" COLOR_RESET);
    output_end();
}

void presentation_show_peer_status(bool online, const char *name)
{
    output_begin();
    if (g_prompt_active) printf("\r\033[2K");
    printf("%s[%s] %s %s the chat.%s\n",
           online ? COLOR_GREEN : COLOR_GREY,
           online ? "ONLINE" : "OFFLINE", name,
           online ? "joined" : "left", COLOR_RESET);
    if (g_prompt_active) printf(COLOR_BLUE "> " COLOR_RESET);
    output_end();
}

void presentation_show_local_message(const char *message)
{
    output_begin();
    printf(COLOR_GREEN "You: " COLOR_WHITE "%s\n" COLOR_RESET, message);
    output_end();
}

void presentation_show_remote_message(const char *name, const char *message)
{
    output_begin();
    if (g_prompt_active) printf("\r\033[2K");
    printf(COLOR_CYAN "%s: " COLOR_WHITE "%s\n" COLOR_RESET, name, message);
    if (g_prompt_active) printf(COLOR_BLUE "> " COLOR_RESET);
    output_end();
}

static void show_notice(ui_level_t level, const char *message, bool restore_prompt)
{
    output_begin();
    if (restore_prompt && g_prompt_active) printf("\r\033[2K");
    printf("%s[%s] %s%s\n",
           level_color(level),
           level == UI_ERROR ? "ERROR" :
           level == UI_WARNING ? "WARNING" :
           level == UI_SUCCESS ? "OK" : "INFO",
           message, COLOR_RESET);
    if (restore_prompt && g_prompt_active) printf(COLOR_BLUE "> " COLOR_RESET);
    output_end();
}

void presentation_show_notice(ui_level_t level, const char *message)
{
    show_notice(level, message, false);
}

void presentation_show_async_notice(ui_level_t level, const char *message)
{
    show_notice(level, message, true);
}

void presentation_show_prompt(void)
{
    output_begin();
    g_prompt_active = true;
    printf(COLOR_BLUE "> " COLOR_RESET);
    fflush(stdout);
    mutex_unlock(&g_output_mutex);
}

void presentation_clear_submitted_line(void)
{
    output_begin();
    /* Erase the line echoed by the terminal after the user presses Enter. */
    printf("\033[1A\r\033[2K");
    output_end();
}

void presentation_shutdown_message(void)
{
    output_begin();
    printf("\n" COLOR_GREY "Shutting down Kmail..." COLOR_RESET "\n");
    output_end();
}
