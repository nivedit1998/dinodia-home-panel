/* Home screen: header, floor plan, floor switcher, idle clock. */
#include <stdio.h>
#include <string.h>
#include "ui_int.h"
#define TICK_MS 50

static home_t *home;
static lv_obj_t *page, *clock_text, *floor_title, *link_dot, *link_text, *seg, *pill, *seg_text[MAX_FLOORS], *idle, *idle_clock, *idle_info, *gear_icon;
static int seg_w = 156, floor_i, hour = -1, minute, idle_seconds = 60;
static bool idle_on, ready;
static uint32_t plan_id;
static const char *shown_floor = "";       /* names are constants */

static void seg_move(int ms) {
    w_put(floor_title, home->floor_count ? home->floors[floor_i].name : "");
    w_anim(pill, ax_x, lv_obj_get_x(pill), 4 + floor_i * seg_w, ms, 0, NULL);
    for (int i = 0; i < home->floor_count; i++)
        lv_obj_set_style_text_color(seg_text[i], lv_color_hex(i == floor_i ? C_TEXT : C_MUTED), 0);
}
static void seg_center(bool open) {
    int w = lv_obj_get_width(seg);
    w_anim(seg, ax_x, lv_obj_get_x(seg), ((open ? BESIDE_W : PANEL_W) - w) / 2, MS_MOVE, 0, NULL);
}
static void closed(void) { w_tint(gear_icon, C_MUTED); plan_select(-1); seg_center(false); status_center(false); }
static void on_room(int i) {
    const floor_t *f = &home->floors[floor_i];
    if (i < 0 || i >= f->room_count || !f->rooms[i].shown || sheet_shows(&f->rooms[i])) {     /* the open room again closes it */ sheet_close(); return; }
    w_tint(gear_icon, C_MUTED);
    plan_select(i);
    seg_center(true);
    status_center(true);
    sheet_room(&home->floors[floor_i].rooms[i]);
}
const char *ui_message(void) { return status_message(); }
const char *ui_showing(void) { return sheet_shows_settings() ? "settings" : sheet_is_open() ? "room" : "plan"; }
static void on_floor(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i == floor_i) return;
    sheet_close();
    floor_i = i; shown_floor = home->floors[i].name;
    seg_move(220);
    plan_floor(i, true);
}
static void on_gear(lv_event_t *e) {
    (void)e;
    if (sheet_shows_settings()) { sheet_close(); return; }
    w_tint(gear_icon, C_BLUE);
    plan_select(-1); plan_zoom(true); seg_center(true); status_center(true); sheet_settings();
}

/* one button for each floor; short names once they would not fit */
static void floors_build(void) {
    int n = home->floor_count;
    lv_obj_clean(seg);
    lv_anim_delete(seg, NULL);
    seg_w = n > 3 ? 600 / n : 156;
    lv_obj_set_width(seg, n * seg_w + 8);
    lv_obj_set_x(seg, (PANEL_W - n * seg_w - 8) / 2);
    pill = w_card(seg, 4, 3, seg_w, 42);
    w_paint(pill, 0x4A5060);
#if SOFT
    lv_obj_set_style_bg_grad_color(pill, lv_color_hex(0x363C49), 0);
#endif
    lv_obj_set_style_border_color(pill, lv_color_hex(0x757C8C), 0);
    for (int i = 0; i < n; i++) {
        lv_obj_t *b = w_box(seg, 4 + i * seg_w, 0, seg_w, 48, 0, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
        char name[24];
        snprintf(name, sizeof name, "%s", home->floors[i].name);
        char *end = strchr(name, ' ');
        if (n > 3 && end) *end = 0;                     /* Ground, 1st, Other */
        seg_text[i] = w_text(b, name, n > 5 ? &inter_15 : &inter_18, C_MUTED);
        lv_obj_center(seg_text[i]);
        w_tap(b, on_floor, (void *)(intptr_t)i);
    }
    if (n) seg_move(1); else w_put(floor_title, "");
    w_show(seg, n > 1);
}
/* stay on the floor with the same name, if the new plan has it */
static void new_plan(void) {
    plan_id = home->plan_id;
    sheet_close();
    floor_i = 0;
    for (int i = 0; i < home->floor_count; i++) if (!strcmp(home->floors[i].name, shown_floor)) floor_i = i;
    floors_build();
    plan_replaced(floor_i);
}

static void show_time(void) {
    char t[8];
    if (hour < 0) *t = 0; else snprintf(t, sizeof t, "%d:%02d", hour, minute);      /* not known until the Hub answers */
    lv_label_set_text(clock_text, t);
    lv_label_set_text(idle_clock, t);
    /* move a little each minute so nothing burns in */
    lv_obj_align(idle_clock, LV_ALIGN_CENTER, (minute % 5 - 2) * 14, -30 + (minute % 3 - 1) * 12);
    lv_obj_align_to(idle_info, idle_clock, LV_ALIGN_OUT_BOTTOM_MID, 0, 16);
}
static void idle_text(void) {
    char t[32] = "";
    float warm;
    if (home_temperature(home, &warm)) snprintf(t, sizeof t, "%.1f° inside", (double)warm);
    w_put(idle_info, home->hub_connected ? t : "Hub not reachable");
}
static void summary(void) {
    bool joining = home->link == LINK_JOINING;
    w_put(link_text, home->hub_connected ? "Hub connected" : joining ? "Reconnecting" : home->link == LINK_NO_WIFI ? "No Wi-Fi" : "Hub not reachable");
    w_paint(link_dot, home->hub_connected ? 0x4ADE80 : joining ? C_YELLOW : 0xFF6961);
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
    if (home_tick(home, TICK_MS)) { sheet_sync(); plan_refresh(); summary(); }
    if (ready && !status_sync() && !idle_on && lv_display_get_inactive_time(NULL) > (uint32_t)idle_seconds * 1000) sleep_now();
}
static void home_ready(void) { plan_reveal(); }
static void setup_done(void) {
    ready = true;
    lv_obj_remove_flag(page, LV_OBJ_FLAG_HIDDEN);
    panel_ask(ASK_SETUP_DONE);
    if (!status_sync()) plan_reveal();
}
static void set_up(bool wifi_only) {
    if (!ready) return;
    ready = false;
    sheet_close();
    setup_start(lv_screen_active(), home, wifi_only, setup_done);
}

void ui_set_time(int h, int m) {
    if (h == hour && m == minute) return;
    hour = h; minute = m;
    show_time();
}
void ui_set_idle_seconds(int s) { idle_seconds = s; }
void ui_hub_changed(void) {
    static uint32_t layout;
    if (plan_id != home->plan_id) { new_plan(); layout = home->layout; }
    if (layout && layout != home->layout) sheet_rebuild();
    layout = home->layout;
    sheet_sync(); plan_refresh(); idle_text(); summary();
    if (ready) status_sync();
    if (idle_on && ready && status_sync()) wake(NULL);
}

void ui_init(home_t *h, bool setup, void (*backlight)(int)) {
    home = h;
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(C_BG), 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    page = w_box(screen, 0, 0, PANEL_W, PANEL_H, C_BG, 0);

    plan_create(page, home, on_room);
    lv_obj_t *mark = lv_image_create(page), *brand = lv_image_create(page);
    lv_image_set_src(mark, &art_mark_small);
    lv_obj_set_pos(mark, 26, 14);
    lv_image_set_src(brand, &art_name);
    lv_obj_set_style_image_recolor(brand, lv_color_hex(0xF2F4F8), 0);
    lv_obj_set_style_image_recolor_opa(brand, LV_OPA_COVER, 0);
    lv_obj_set_pos(brand, 68, 22);
    w_box(page, 186, 14, 1, 32, C_LINE, 0);
    w_box(page, 0, HEAD_H, PANEL_W, 1, C_LINE, 0);
    floor_title = w_text(page, "", &inter_18b, C_TEXT);
    lv_obj_set_width(floor_title, 300);
    lv_obj_set_style_text_align(floor_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(floor_title, LV_ALIGN_TOP_MID, 0, 20);
    lv_obj_t *info = w_box(page, 0, 0, LV_SIZE_CONTENT, 40, C_BG, 0);
    lv_obj_set_style_bg_opa(info, LV_OPA_TRANSP, 0);
    lv_obj_align(info, LV_ALIGN_TOP_RIGHT, -74, 11);
    lv_obj_set_flex_flow(info, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(info, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(info, 10, 0);
    link_dot = w_box(info, 0, 0, 10, 10, C_MUTED, 5);
    link_text = w_text(info, "", &inter_15, 0xD5D9E2);
    lv_obj_set_style_margin_right(link_text, 16, 0);
    clock_text = w_text(info, "", &inter_18b, C_TEXT);
    lv_obj_t *gear = w_button(page, I_GEAR, &icons_22, PANEL_W - 64, 6, 52, 48, C_BG);
    gear_icon = lv_obj_get_child(gear, 0);
    w_tint(gear_icon, C_MUTED);
    w_tap(gear, on_gear, NULL);

    seg = w_card(page, 0, 536, 0, 50);
    lv_obj_set_style_radius(seg, 18, 0);
    plan_id = home->plan_id;
    floors_build();
    status_create(page, screen, home, home_ready, set_up);
    sheet_create(page, home, closed, backlight);

    idle = w_box(screen, 0, 0, PANEL_W, PANEL_H, 0x000000, 0);
    lv_obj_add_flag(idle, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(idle, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(idle, wake, LV_EVENT_CLICKED, NULL);
    idle_clock = w_text(idle, "", &inter_132, 0xB0B0B5);
    idle_info = w_text(idle, "", &inter_18, C_MUTED);
    lv_obj_t *small = lv_image_create(idle);
    lv_image_set_src(small, &art_mark_small);
    lv_obj_set_style_opa(small, LV_OPA_60, 0);
    lv_obj_align(small, LV_ALIGN_BOTTOM_MID, 0, -34);
    idle_text();
    show_time();

    lv_timer_create(tick, TICK_MS, NULL);
    ui_hub_changed();
    if (setup) { lv_obj_add_flag(page, LV_OBJ_FLAG_HIDDEN); setup_start(screen, home, false, setup_done); }
    else { ready = true; if (!status_sync()) plan_reveal(); }
}
