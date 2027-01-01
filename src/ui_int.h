#ifndef UI_INT_H
#define UI_INT_H
#include "lvgl.h"
#include "ui.h"
#define SOFT (LV_COLOR_DEPTH > 16)        /* the board draws in 16-bit colour, where a soft fade shows stripes: plain there */

/* Deep navy, the design's own. One flat colour: fades mix towards it, which needs no blending. */
#define C_BG      0x0B0F17
#define C_CARD    0x171C26
#define C_RAISED  0x1F2530
#define C_KEY     0x333A48
#define C_LINE    0x2B323F
#define C_TEXT    0xFFFFFF
#define C_MUTED   0x9CA3B1
#define C_BLUE    0x3B8BFF
#define C_ORANGE  0xFF9F0A
#define C_YELLOW  0xFFD84A
#define C_RED     0xFF453A
#define C_GREEN   0x30D158

#define HEAD_H   60             /* the header; always in view */
#define SHEET_W  372            /* the room's controls, on the right */
#define BESIDE_W (PANEL_W - SHEET_W)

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

/* brand_art.c, made from the logo */
typedef struct { short x, y, w; } trace_point_t;      /* w 0 starts a new line */
extern const trace_point_t art_trace[];
extern const int art_trace_count;
LV_IMAGE_DECLARE(art_mark); LV_IMAGE_DECLARE(art_mark_small); LV_IMAGE_DECLARE(art_words); LV_IMAGE_DECLARE(art_name);

LV_FONT_DECLARE(inter_15) LV_FONT_DECLARE(inter_18) LV_FONT_DECLARE(inter_18b)
LV_FONT_DECLARE(inter_26b) LV_FONT_DECLARE(inter_48) LV_FONT_DECLARE(inter_132)
LV_FONT_DECLARE(icons_22) LV_FONT_DECLARE(icons_30) LV_FONT_DECLARE(icons_64)

/* widgets.c */
uint32_t mix(uint32_t from, uint32_t to, int percent);
lv_obj_t *w_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius);
lv_obj_t *w_card(lv_obj_t *parent, int x, int y, int w, int h);      /* glass: a soft gradient with a fine edge */
lv_obj_t *w_text(lv_obj_t *parent, const char *s, const lv_font_t *font, uint32_t color);
lv_obj_t *w_button(lv_obj_t *parent, const char *s, const lv_font_t *font, int x, int y, int w, int h, uint32_t color);
void w_tap(lv_obj_t *o, lv_event_cb_t cb, void *data);
void w_enable(lv_obj_t *o, bool on);           /* dims and ignores taps when off */
void w_anim(void *o, lv_anim_exec_xcb_t exec, int from, int to, int ms, int delay, lv_anim_completed_cb_t done);
void ax_x(void *o, int32_t v);
void ax_y(void *o, int32_t v);
void ax_opa(void *o, int32_t v);
void w_delete_done(lv_anim_t *a);
/* these change nothing, and so redraw nothing, when the value is already there */
void w_put(lv_obj_t *label, const char *s);
void w_tint(lv_obj_t *label, uint32_t color);
void w_paint(lv_obj_t *o, uint32_t color);
void w_show(lv_obj_t *o, bool on);
void w_fade_in(lv_obj_t *o, int ms, int delay);
void w_loop(void *o, lv_anim_exec_xcb_t exec, int from, int to, int ms, bool there_and_back);

/* brand.c */
#define MARK 136
uint32_t brand_color(int percent);                     /* cyan, blue, violet */
lv_obj_t *brand_mark(lv_obj_t *parent, int x, int y, bool draw_itself, bool busy);
lv_obj_t *brand_words(lv_obj_t *parent, int y);
lv_obj_t *brand_spinner(lv_obj_t *parent, int size, int width);
lv_obj_t *brand_ring(lv_obj_t *parent, int size, int width);
void brand_ring_set(void *ring, int32_t thousandth);
lv_obj_t *brand_button(lv_obj_t *parent, const char *s, int x, int y, int w, int h);
void brand_busy(lv_obj_t **slot, lv_obj_t *parent, int size, int cx, int cy, bool on);   /* a small spinner, once a wait is noticeable */

/* status.c */
void status_create(lv_obj_t *page, lv_obj_t *screen, home_t *home, void (*on_home)(void), void (*on_setup)(bool wifi_only));
bool status_sync(void);                        /* true while a full screen covers the home */
const char *status_message(void);
void status_center(bool beside_sheet);

/* plan.c */
lv_obj_t *plan_create(lv_obj_t *parent, home_t *home, void (*on_room)(int room));
void plan_select(int room);                    /* -1 clears and zooms back out */
void plan_zoom(bool beside_sheet);
void plan_floor(int floor, bool animate);
void plan_replaced(int floor);                  /* the saved plan changed */
void plan_refresh(void);
void plan_reveal(void);

/* sheet.c */
void sheet_create(lv_obj_t *parent, home_t *home, void (*on_close)(void), void (*backlight)(int));
void sheet_room(room_t *room);
void sheet_settings(void);
bool sheet_is_open(void);
bool sheet_shows_settings(void);
bool sheet_shows(const room_t *room);
void sheet_close(void);
void sheet_sync(void);
void sheet_rebuild(void);                      /* rooms or devices came or went */

/* setup.c */
void setup_start(lv_obj_t *parent, home_t *home, bool wifi_only, void (*done)(void));
#endif
