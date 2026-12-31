#ifndef KMAIL_PRESENTATION_H
#define KMAIL_PRESENTATION_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    UI_INFO,
    UI_SUCCESS,
    UI_WARNING,
    UI_ERROR,
    UI_MUTED
} ui_level_t;

void presentation_initialize(void);
void presentation_shutdown_message(void);
void presentation_show_welcome(const char *name, int tcp_port, int udp_port,
                               int discovery_interval);
void presentation_show_peer_status(bool online, const char *name);
void presentation_show_local_message(const char *message);
void presentation_show_remote_message(const char *name, const char *message);
void presentation_show_notice(ui_level_t level, const char *message);
void presentation_show_async_notice(ui_level_t level, const char *message);
void presentation_show_prompt(void);
int presentation_read_line(char *buffer, size_t capacity);

#endif
