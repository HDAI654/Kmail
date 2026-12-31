#include "kmail.h"
#include "presentation.h"

#ifdef _WIN32
    #include <conio.h>
    #include <io.h>
#else
    #include <unistd.h>
    #include <termios.h>
#endif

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
static char g_input_line[MAX_MESSAGE_LENGTH + 1];
static size_t g_input_length = 0;

static void redraw_input_line(void)
{
    printf(COLOR_BLUE "> " COLOR_RESET);
    if (g_input_length > 0) {
        printf(COLOR_WHITE "%s" COLOR_RESET, g_input_line);
    }
}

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
    if (g_prompt_active) redraw_input_line();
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
    if (g_prompt_active) redraw_input_line();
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
    if (restore_prompt && g_prompt_active) redraw_input_line();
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
    g_input_length = 0;
    g_input_line[0] = '\0';
    g_prompt_active = true;
    redraw_input_line();
    fflush(stdout);
    mutex_unlock(&g_output_mutex);
}

/* Read keystrokes ourselves so asynchronous output can redraw the live input. */
int presentation_read_line(char *buffer, size_t capacity)
{
    if (buffer == NULL || capacity < 2) {
        return 0;
    }

    /* Clear previous input before reading a new line. */
    buffer[0] = '\0';

#ifdef _WIN32
    if (!_isatty(_fileno(stdin))) {
        if (fgets(buffer, (int)capacity, stdin) == NULL) return 0;
        buffer[strcspn(buffer, "\r\n")] = '\0';
        return 1;
    }
#else
    if (!isatty(STDIN_FILENO)) {
        if (fgets(buffer, (int)capacity, stdin) == NULL) return 0;
        buffer[strcspn(buffer, "\r\n")] = '\0';
        return 1;
    }
    struct termios original_settings;
    struct termios input_settings;
    if (tcgetattr(STDIN_FILENO, &original_settings) != 0) return 0;
    input_settings = original_settings;
    input_settings.c_lflag &= (tcflag_t) ~(ICANON | ECHO);
    input_settings.c_cc[VMIN] = 1;
    input_settings.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &input_settings) != 0) return 0;
#endif

    size_t used = 0;
    bool too_long = false;
    int result = 1;

    for (;;) {
        int ch;
#ifdef _WIN32
        ch = _getch();
        if (ch == 0 || ch == 0xE0) {
            (void)_getch();
            continue;
        }
#else
        unsigned char byte;
        ssize_t count;
        do {
            count = read(STDIN_FILENO, &byte, 1);
        } while (count < 0 && errno == EINTR);
        if (count <= 0) {
            result = 0;
            break;
        }
        ch = byte;
#endif

        if (ch == '\r' || ch == '\n') {
            buffer[used] = '\0';
            output_begin();

            /* Remove the typed line before showing its single confirmation. */
            printf("\r\033[2K");

            g_prompt_active = false;
            g_input_length = 0;
            g_input_line[0] = '\0';

            output_end();
            break;
        }

        if (ch == 3) { /* Ctrl-C */
            result = 0;
            break;
        }

        if (ch == 8 || ch == 127) {
            output_begin();
            if (used > 0) {
                --used;
                buffer[used] = '\0';
                g_input_length = used;
                g_input_line[used] = '\0';
                printf("\b \b");
            }
            output_end();
            continue;
        }

        if (ch < 32 || ch == 127) {
            continue;
        }

        if (used + 1 < capacity && used < MAX_MESSAGE_LENGTH) {
            buffer[used++] = (char)ch;
            buffer[used] = '\0';
            output_begin();
            g_input_length = used;
            memcpy(g_input_line, buffer, used + 1);
            printf(COLOR_WHITE "%c" COLOR_RESET, ch);
            output_end();
        } else {
            too_long = true;
        }
    }

#ifndef _WIN32
    (void)tcsetattr(STDIN_FILENO, TCSANOW, &original_settings);
#endif

    if (result == 0) {
        output_begin();
        g_prompt_active = false;
        output_end();
        return 0;
    }
    if (too_long) return -1;
    return 1;
}

void presentation_shutdown_message(void)
{
    output_begin();
    printf("\n" COLOR_GREY "Shutting down Kmail..." COLOR_RESET "\n");
    output_end();
}
