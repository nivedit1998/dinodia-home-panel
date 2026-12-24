/* The panel screens. Plain LVGL, so the same file builds for the board. */
#ifndef UI_H
#define UI_H
#include "model.h"
#define PANEL_W 1024
#define PANEL_H 600
void ui_init(home_t *home);
void ui_refresh(void);
#endif
