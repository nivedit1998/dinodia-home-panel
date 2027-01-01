/* New panel software, handed on by the Hub and signed by the owner's release key. No LVGL here.
 * It arrives in pieces while the panel keeps working, and is installed only when nobody has touched the panel for a while. */
#ifndef UPDATE_H
#define UPDATE_H
#include "cJSON.h"
#include "port.h"
void update_look(void);                                 /* ask the Hub at the next step */
/* One small piece of work on the connection's thread. connect: a new connection to the paired Hub. say: NONE, or 0 to 100. */
void update_step(port_conn_t *(*connect)(void), const char *session, bool quiet, void (*say)(int));
void update_stop(void);                                 /* the connection was lost: keep nothing open */

/* ---- the rules, shared with the tests ---- */
typedef struct { char version[16], sha256[65]; size_t size; } update_t;
bool update_newer(const char *candidate, const char *running);
bool update_offer(const cJSON *item, const char *board, const char *running, update_t *out);    /* ours, newer and signed */
bool update_whole(const update_t *u, const uint8_t *image);
bool update_install(const update_t *u, const uint8_t *image, void (*say)(int));                 /* false: nothing changed */
#endif
