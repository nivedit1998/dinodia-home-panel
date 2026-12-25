#ifndef UI_INT_H
#define UI_INT_H
#include "lvgl.h"
#include "ui.h"

/* Black background: fades mix towards black, which needs no blending. */
#define C_BG      0x000000
#define C_CARD    0x1C1C1E
#define C_RAISED  0x2C2C2E
#define C_KEY     0x3A3A3C
#define C_LINE    0x48484A
#define C_TEXT    0xFFFFFF
#define C_MUTED   0x98989D
#define C_BLUE    0x0A84FF
#define C_ORANGE  0xFF9F0A
#define C_YELLOW  0xFFD60A
#define C_RED     0xFF453A
#define C_GREEN   0x30D158

#define MS_FAST 160
#define MS_MOVE 280

#define I_BULB    "\uEA51"
#define I_BULB_ON "\uF66A"
#define I_LAMP    "\uEFAB"
#define I_FLAME   "\U000100C6"
#define I_WIFI    "\uEB52"
#define I_NOWIFI  "\uECFA"
#define I_CLOSE   "\uEB55"
#define I_LEFT    "\uEA60"
#define I_RIGHT   "\uEA61"
#define I_GEAR    "\uEB20"
#define I_LOCK    "\uEAE2"
#define I_CHECK   "\uEA5E"
#define I_MINUS   "\uEAF2"
#define I_PLUS    "\uEB0B"
#define I_POWER   "\uEB0D"
#define I_EYE     "\uEA9A"
#define I_NOEYE   "\uECF0"
#define I_HOME    "\uEAC1"
#define I_SUN     "\uEB30"
#define I_PLUG    "\uEBD9"
#define I_FAN     "\uEEC4"
#define I_BLIND   "\uEF06"
#define I_SPEAKER "\uEA8B"
#define I_SENSOR  "\uEF67"
#define I_UNLOCK  "\uEAE1"
#define I_DEVICE  "\uEA95"

LV_FONT_DECLARE(inter_15) LV_FONT_DECLARE(inter_18) LV_FONT_DECLARE(inter_18b)
LV_FONT_DECLARE(inter_26b) LV_FONT_DECLARE(inter_48) LV_FONT_DECLARE(inter_132)
LV_FONT_DECLARE(icons_22) LV_FONT_DECLARE(icons_30) LV_FONT_DECLARE(icons_64)

/* widgets.c */
uint32_t mix(uint32_t from, uint32_t to, int percent);
lv_obj_t *w_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius);
lv_obj_t *w_text(lv_obj_t *parent, const char *s, const lv_font_t *font, uint32_t color);
lv_obj_t *w_button(lv_obj_t *parent, const char *s, const lv_font_t *font, int x, int y, int w, int h, uint32_t color);
void w_tap(lv_obj_t *o, lv_event_cb_t cb, void *data);
void w_enable(lv_obj_t *o, bool on);           /* dims and ignores taps when off */
void w_anim(void *o, lv_anim_exec_xcb_t exec, int from, int to, int ms, int delay, lv_anim_completed_cb_t done);
void ax_x(void *o, int32_t v);
void ax_y(void *o, int32_t v);
void ax_opa(void *o, int32_t v);
void w_delete_done(lv_anim_t *a);

/* plan.c */
lv_obj_t *plan_create(lv_obj_t *parent, home_t *home, void (*on_room)(int room));
void plan_select(int room);                    /* -1 clears and zooms back out */
void plan_zoom(bool beside_sheet);
void plan_floor(int floor, bool animate);
void plan_refresh(void);
void plan_reveal(void);

/* sheet.c */
void sheet_create(lv_obj_t *parent, home_t *home, void (*on_close)(void), void (*backlight)(int));
void sheet_room(room_t *room);
void sheet_settings(void);
void sheet_close(void);
void sheet_sync(void);
void sheet_rebuild(void);                      /* rooms or devices came or went */

/* setup.c */
void setup_start(lv_obj_t *parent, home_t *home, void (*done)(void));
#endif
