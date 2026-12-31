/* The Hub's live feed: a small WebSocket client on a connection whose certificate was already checked. */
#ifndef EVENTS_H
#define EVENTS_H
#include "port.h"
#define EVENT_MAX (16 * 1024)
#define FEED_LOST 0                /* close code when there was none: the connection failed */

typedef enum { FEED_QUIET, FEED_TEXT, FEED_CLOSED } feed_t;
int events_open(port_conn_t *c, const char *path, const char *bearer);      /* HTTP status, 101 when open; -1 if no answer */
feed_t events_next(port_conn_t *c, int wait_ms, char **text, int *code);    /* free *text */
bool events_ping(port_conn_t *c);
bool events_heard(void);           /* true once after any frame arrived */
#endif
