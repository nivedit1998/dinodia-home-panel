/* The panel's screens. Plain LVGL, so the same files build for the board. */
#ifndef UI_H
#define UI_H
#include <stdbool.h>
#include "model.h"
#define PANEL_W 1024
#define PANEL_H 600
/* backlight: called with 1 to 100 */
void ui_init(home_t *home, bool setup, void (*backlight)(int percent));
void ui_set_time(int hour, int minute);
void ui_hub_changed(void);
const char *ui_message(void);      /* the one at the top, or "none" */
const char *ui_showing(void);      /* "plan", "room" or "settings", for tests */         /* call after hub_connected or any Hub message */
void ui_set_idle_seconds(int seconds);
#endif
