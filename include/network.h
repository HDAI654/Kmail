#ifndef KMAIL_NETWORK_H
#define KMAIL_NETWORK_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    NETWORK_NOTICE_INFO,
    NETWORK_NOTICE_WARNING,
    NETWORK_NOTICE_ERROR
} network_notice_level_t;

typedef struct {
    void (*peer_status)(bool online, const char *name);
    void (*message_received)(const char *name, const char *message);
    void (*notice)(network_notice_level_t level, const char *message);
} network_events_t;

/* The network layer reports events through callbacks; it never owns the UI. */
void network_set_events(const network_events_t *events);
bool network_initialize(void);
bool network_start_workers(void);
void network_doctor_report(void);
size_t network_send_message(const char *message);
void network_cleanup(void);

#endif
