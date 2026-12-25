/* Home screen: header, floor plan, floor switcher, idle clock. */
#include <stdio.h>
#include "ui_int.h"
#define SEG_W 156
#define TICK_MS 50

static home_t *home;
static lv_obj_t *page, *clock_text, *offline, *seg, *pill, *seg_text[4], *idle, *idle_clock, *idle_info;
static int floor_i, hour = 9, minute = 41, idle_seconds = 60;
static bool idle_on, ready;

static void seg_move(int ms) {
    w_anim(pill, ax_x, lv_obj_get_x(pill), 4 + floor_i * SEG_W, ms, 0, NULL);
    for (int i = 0; i < home->floor_count && i < 4; i++)
        lv_obj_set_style_text_color(seg_text[i], lv_color_hex(i == floor_i ? C_TEXT : C_MUTED), 0);
}
static void seg_center(bool open) {
    int w = lv_obj_get_width(seg);
    w_anim(seg, ax_x, lv_obj_get_x(seg), ((open ? 624 : PANEL_W) - w) / 2, MS_MOVE, 0, NULL);
}
static void closed(void) { plan_select(-1); seg_center(false); }
static void on_room(int i) {
    const floor_t *f = &home->floors[floor_i];
    if (i < 0 || i >= f->room_count || !f->rooms[i].shown) { sheet_close(); return; }
    plan_select(i);
    seg_center(true);
    sheet_room(&home->floors[floor_i].rooms[i]);
}
static void on_floor(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i == floor_i) return;
    sheet_close();
    floor_i = i;
    seg_move(220);
    plan_floor(i, true);
}
static void on_gear(lv_event_t *e) { (void)e; plan_select(-1); plan_zoom(true); seg_center(true); sheet_settings(); }

static void show_time(void) {
    char t[8];
    snprintf(t, sizeof t, "%d:%02d", hour, minute);
    lv_label_set_text(clock_text, t);
    lv_label_set_text(idle_clock, t);
    /* move a little each minute so nothing burns in */
    lv_obj_align(idle_clock, LV_ALIGN_CENTER, (minute % 5 - 2) * 14, -30 + (minute % 3 - 1) * 12);
    lv_obj_align_to(idle_info, idle_clock, LV_ALIGN_OUT_BOTTOM_MID, 0, 16);
}
static void idle_text(void) {
    float sum = 0; int n = 0;
    for (int f = 0; f < home->floor_count; f++)
        for (int r = 0; r < home->floors[f].room_count; r++) {
            const room_t *q = &home->floors[f].rooms[r];
            const heat_t *h = q->shown ? room_heat(q) : NULL;
            if (h && h->kind == HEAT_RADIATOR && h->has_temp && !heat_stale(home, h)) { sum += h->temp; n++; }
        }
    char t[32] = "";
    if (n) snprintf(t, sizeof t, "%.1f° inside", (double)(sum / n));
    lv_label_set_text(idle_info, home->hub_connected ? t : "Hub not reachable");
}
static void idle_hidden(lv_anim_t *a) { (void)a; lv_obj_add_flag(idle, LV_OBJ_FLAG_HIDDEN); }
static void wake(lv_event_t *e) {
    (void)e;
    if (!idle_on) return;
    idle_on = false;
    w_anim(idle, ax_opa, 255, 0, 220, 0, idle_hidden);
}
static void sleep_now(void) {
    idle_on = true;
    sheet_close();
    idle_text();
    show_time();
    lv_obj_remove_flag(idle, LV_OBJ_FLAG_HIDDEN);
    w_anim(idle, ax_opa, 0, 255, 500, 0, NULL);
}
static void tick(lv_timer_t *t) {
    (void)t;
    if (home_tick(home, TICK_MS)) { sheet_sync(); plan_refresh(); }
    if (ready && !idle_on && lv_display_get_inactive_time(NULL) > (uint32_t)idle_seconds * 1000) sleep_now();
}
static void setup_done(void) {
    ready = true;
    lv_obj_remove_flag(page, LV_OBJ_FLAG_HIDDEN);
    plan_reveal();
}

void ui_set_time(int h, int m) {
    if (h == hour && m == minute) return;
    hour = h; minute = m;
    show_time();
}
void ui_set_idle_seconds(int s) { idle_seconds = s; }
void ui_hub_changed(void) {
    static bool was = true;
    static uint32_t layout;
    if (was != home->hub_connected) w_anim(offline, ax_y, lv_obj_get_y(offline), home->hub_connected ? -50 : 14, MS_MOVE, 0, NULL);
    was = home->hub_connected;
    if (layout && layout != home->layout) sheet_rebuild();
    layout = home->layout;
    sheet_sync(); plan_refresh(); idle_text();
}

void ui_init(home_t *h, bool setup, void (*backlight)(int)) {
    home = h;
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(C_BG), 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    page = w_box(screen, 0, 0, PANEL_W, PANEL_H, C_BG, 0);

    plan_create(page, home, on_room);
    lv_obj_t *brand = w_text(page, "DINODIA", &inter_15, C_MUTED);
    lv_obj_set_style_text_letter_space(brand, 4, 0);
    lv_obj_set_pos(brand, 30, 26);
    clock_text = w_text(page, "", &inter_18b, C_TEXT);
    lv_obj_align(clock_text, LV_ALIGN_TOP_RIGHT, -84, 24);
    lv_obj_t *gear = w_button(page, I_GEAR, &icons_22, PANEL_W - 72, 10, 52, 48, C_BG);
    lv_obj_set_style_text_color(lv_obj_get_child(gear, 0), lv_color_hex(C_MUTED), 0);
    w_tap(gear, on_gear, NULL);

    offline = w_box(page, (PANEL_W - 230) / 2, -50, 230, 40, 0x3A1512, 20);
    lv_obj_t *t = w_text(offline, "Hub not reachable", &inter_18, 0xFF8A80);
    lv_obj_align(t, LV_ALIGN_CENTER, 14, 0);
    lv_obj_align_to(w_text(offline, I_NOWIFI, &icons_22, 0xFF8A80), t, LV_ALIGN_OUT_LEFT_MID, -8, 0);

    int w = home->floor_count * SEG_W + 8;
    seg = w_box(page, (PANEL_W - w) / 2, 532, w, 52, C_CARD, 26);
    pill = w_box(seg, 4, 4, SEG_W, 44, C_KEY, 22);
    for (int i = 0; i < home->floor_count && i < 4; i++) {
        lv_obj_t *b = w_box(seg, 4 + i * SEG_W, 0, SEG_W, 52, 0, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
        seg_text[i] = w_text(b, home->floors[i].name, &inter_18, C_MUTED);
        lv_obj_center(seg_text[i]);
        w_tap(b, on_floor, (void *)(intptr_t)i);
    }
    seg_move(1);
    if (home->floor_count < 2) lv_obj_add_flag(seg, LV_OBJ_FLAG_HIDDEN);
    sheet_create(page, home, closed, backlight);

    idle = w_box(screen, 0, 0, PANEL_W, PANEL_H, C_BG, 0);
    lv_obj_add_flag(idle, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(idle, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(idle, wake, LV_EVENT_CLICKED, NULL);
    idle_clock = w_text(idle, "", &inter_132, 0xB0B0B5);
    idle_info = w_text(idle, "", &inter_18, C_MUTED);
    idle_text();
    show_time();

    lv_timer_create(tick, TICK_MS, NULL);
    ui_hub_changed();
    if (setup) { lv_obj_add_flag(page, LV_OBJ_FLAG_HIDDEN); setup_start(screen, home, setup_done); }
    else setup_done();
}
