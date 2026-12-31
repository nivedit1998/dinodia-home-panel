/* A pretend Hub for the simulator and tests. It speaks the same messages as the real one
 * and keeps its own copy, so the panel only ever learns things the way it will in a home. */
#ifndef HUB_H
#define HUB_H
#include "model.h"
bool hub_start(home_t *home, const char *folder);
bool hub_tick(int ms);                 /* true if the panel was sent something */
void hub_connect(bool on);             /* dropping the link loses messages; reconnecting re-reads everything */
void hub_wifi(bool on);
void hub_start_up(int ms);             /* forget everything and connect again, as after a restart */
void hub_update(void);                 /* pretend new software arrives */
void hub_remove(void);                 /* this panel is removed on the Hub */
void hub_slow(int ms);                 /* how long devices take to answer; 0 for normal */
void hub_all_rooms(bool chosen);
void hub_automatic(bool on);
void hub_rename(void);                 /* as if renamed in the app */
void hub_room(const char *area_id, bool chosen);
void hub_say_no(bool on);              /* devices refuse every command */
void hub_lose_events(int count);       /* change something without telling the panel, then restart the stream */
void hub_log(const char *path);        /* every message both ways, one JSON per line */
extern int hub_commands;
void hub_ask(ask_t what);              /* what the screens asked for */
void hub_pairing(pairing_t *out);
#endif
