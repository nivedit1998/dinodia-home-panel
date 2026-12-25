/* The card on the right: a room, one device in detail, or settings. */
#include <stdio.h>
#include <string.h>
#include "ui_int.h"
#define W 372
#define H 572
#define X_OPEN (PANEL_W - W - 14)
#define PAD 16
#define TILE_W 166
#define TILE_H 104

static home_t *home;
static room_t *room;
static int device = -1;
static void (*close_cb)(void);
static void (*light_cb)(int);
static int brightness = 80;
static bool open, syncing;

static lv_obj_t *sheet, *list, *detail;
/* room page */
static lv_obj_t *dial, *dial_target, *dial_now, *dial_flame, *dial_step[2];
static struct { lv_obj_t *box, *ring, *icon, *name, *state, *more, *dot; } tile[4];
/* detail page */
static lv_obj_t *big_text, *big_slider, *big_extra[4], *big_power;

static bool usable(const device_t *d) { return home->hub_connected && !d->offline; }
static const char *icon_of(const device_t *d) {
    switch (d->kind) {
        case DEVICE_LAMP: return I_LAMP;
        case DEVICE_PLUG: return I_PLUG;
        case DEVICE_BLIND: return I_BLIND;
        default: return d->on ? I_BULB_ON : I_BULB;
    }
}
static bool lit(const device_t *d) { return d->kind == DEVICE_BLIND ? d->level > 0 : d->on; }
static void state_of(const device_t *d, char *out, size_t n) {
    if (d->offline) snprintf(out, n, "No response");
    else if (d->kind == DEVICE_BLIND) {
        if (d->moving && home->hub_connected) snprintf(out, n, "%s %d%%", d->goal > d->level ? "Opening" : "Closing", d->level);
        else if (d->level == 0) snprintf(out, n, "Closed");
        else if (d->level == 100) snprintf(out, n, "Open");
        else snprintf(out, n, "%d%% open", d->level);
    }
    else if (!d->on) snprintf(out, n, "Off");
    else if (d->level != NONE) snprintf(out, n, "%d%%", d->level);
    else snprintf(out, n, "On");
}
static void put(lv_obj_t *l, const char *s) { if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s); }
static void tint(lv_obj_t *l, uint32_t c) { lv_obj_set_style_text_color(l, lv_color_hex(c), 0); }
static void paint(lv_obj_t *o, uint32_t c) { lv_obj_set_style_bg_color(o, lv_color_hex(c), 0); }

static void show_target(float target) {
    char t[24];
    snprintf(t, sizeof t, "%.1f°", (double)target);
    put(dial_target, t);
    bool calling = target > room->temp + 0.2f;
    lv_obj_set_style_arc_color(dial, lv_color_hex(calling ? C_ORANGE : C_LINE + 0x202020), LV_PART_INDICATOR);
    if (calling && home->hub_connected) lv_obj_remove_flag(dial_flame, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(dial_flame, LV_OBJ_FLAG_HIDDEN);
}

void sheet_sync(void) {
    if (!open || !room || syncing) return;
    syncing = true;
    if (dial) {
        if (!lv_obj_has_state(dial, LV_STATE_PRESSED)) {
            lv_arc_set_value(dial, (int)(room->target * 2 + 0.5f));
            show_target(room->target);
        }
        char t[40];
        if (!home->hub_connected) snprintf(t, sizeof t, "Last %.1f°", (double)room->temp);
        else if (room->reading_age > STALE_MINUTES)
            snprintf(t, sizeof t, "%.1f° · %dh ago", (double)room->temp, (room->reading_age + 30) / 60);
        else snprintf(t, sizeof t, "Now %.1f°", (double)room->temp);
        put(dial_now, t);
        w_enable(dial, home->hub_connected);
        w_enable(dial_step[0], home->hub_connected && room->target > TARGET_MIN);
        w_enable(dial_step[1], home->hub_connected && room->target < TARGET_MAX);
    }
    for (int i = 0; i < room->device_count && tile[i].box; i++) {
        const device_t *d = &room->devices[i];
        bool on = lit(d) && usable(d);
        char t[32];
        state_of(d, t, sizeof t);
        paint(tile[i].box, on ? 0xF2F2F7 : C_RAISED);
        paint(tile[i].ring, on ? (d->kind == DEVICE_BLIND || d->kind == DEVICE_PLUG ? C_BLUE : 0xFFB340) : C_KEY);
        put(tile[i].icon, icon_of(d));
        tint(tile[i].icon, on ? C_TEXT : C_MUTED);
        tint(tile[i].name, on ? 0x000000 : C_TEXT);
        put(tile[i].state, t);
        tint(tile[i].state, on ? 0x6C6C70 : d->offline ? 0xFF8A80 : C_MUTED);
        if (tile[i].more) tint(lv_obj_get_child(tile[i].more, 0), on ? 0x8E8E93 : C_MUTED);
        w_enable(tile[i].box, usable(d));
        if (d->pending_ms) lv_obj_remove_flag(tile[i].dot, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(tile[i].dot, LV_OBJ_FLAG_HIDDEN);
    }
    if (detail && device >= 0) {
        const device_t *d = &room->devices[device];
        char t[32];
        state_of(d, t, sizeof t);
        if (!lv_obj_has_state(big_slider, LV_STATE_PRESSED)) {
            put(big_text, t);
            lv_slider_set_value(big_slider, d->kind != DEVICE_BLIND && !d->on ? 0 : d->level, LV_ANIM_OFF);
        }
        w_enable(big_slider, usable(d));
        for (int i = 0; i < 4; i++) {
            if (!big_extra[i]) continue;
            w_enable(big_extra[i], usable(d));
            if (d->kind != DEVICE_BLIND) {
                int step = d->warmth >= 84 ? 3 : d->warmth >= 50 ? 2 : d->warmth >= 17 ? 1 : 0;
                lv_obj_set_style_border_width(big_extra[i], i == step && d->on ? 3 : 0, 0);
            }
        }
        if (big_power) { w_enable(big_power, usable(d)); paint(big_power, d->on ? 0xFFB340 : C_KEY); }
    }
    syncing = false;
}
static void changed(void) { sheet_sync(); plan_refresh(); }

/* ---- one device ---- */
static void on_big(lv_event_t *e) {
    if (syncing) return;
    int v = lv_slider_get_value(big_slider);
    device_t *d = &room->devices[device];
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {      /* preview while dragging */
        char t[24];
        snprintf(t, sizeof t, d->kind == DEVICE_BLIND ? "%d%% open" : "%d%%", v);
        put(big_text, d->kind != DEVICE_BLIND && v == 0 ? "Off" : t);
        return;
    }
    if (d->kind != DEVICE_BLIND && v == 0) set_power(home, room, device, false);   /* one command on release */
    else set_level(home, room, device, v);
    changed();
}
static void on_power(lv_event_t *e) { (void)e; set_power(home, room, device, !room->devices[device].on); changed(); }
static void on_warmth(lv_event_t *e) { set_warmth(home, room, device, (int)(intptr_t)lv_event_get_user_data(e)); changed(); }
static void on_blind(lv_event_t *e) {
    int to = (int)(intptr_t)lv_event_get_user_data(e);
    if (to < 0) stop_blind(home, room, device); else set_level(home, room, device, to);
    changed();
}
static void covered(lv_anim_t *a) { if (detail) lv_obj_add_flag(a->var, LV_OBJ_FLAG_HIDDEN); }
static void on_back(lv_event_t *e) {
    (void)e;
    if (!detail) return;
    lv_obj_t *old = detail;
    detail = NULL; device = -1;
    w_anim(old, ax_x, 0, W, MS_MOVE - 40, 0, w_delete_done);
    lv_obj_remove_flag(list, LV_OBJ_FLAG_HIDDEN);
    w_anim(list, ax_x, -W / 3, 0, MS_MOVE - 40, 0, NULL);
    sheet_sync();
}
static void open_device(int i) {
    device = i;
    const device_t *d = &room->devices[i];
    detail = w_box(sheet, W, 0, W, H, C_CARD, 28);
    lv_obj_add_flag(detail, LV_OBJ_FLAG_CLICKABLE);
    w_tap(w_button(detail, I_LEFT, &icons_30, 8, 10, 52, 52, C_CARD), on_back, NULL);
    lv_obj_set_pos(w_text(detail, d->name, &inter_26b, C_TEXT), 66, 21);
    big_text = w_text(detail, "", &inter_48, C_TEXT);
    lv_obj_align(big_text, LV_ALIGN_TOP_MID, 0, 74);
    if (d->kind == DEVICE_BLIND) lv_obj_set_style_text_font(big_text, &inter_26b, 0);

    big_slider = lv_slider_create(detail);
    lv_obj_remove_style_all(big_slider);
    lv_obj_set_size(big_slider, 124, 290);
    lv_obj_align(big_slider, LV_ALIGN_TOP_MID, 0, 144);
    lv_slider_set_range(big_slider, 0, 100);
    lv_obj_set_style_radius(big_slider, 34, 0);
    lv_obj_set_style_bg_opa(big_slider, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(big_slider, lv_color_hex(C_RAISED), 0);
    lv_obj_set_style_radius(big_slider, 34, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(big_slider, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(big_slider, lv_color_hex(d->kind == DEVICE_BLIND ? 0x64B5FF : 0xF2F2F7), LV_PART_INDICATOR);
    lv_obj_add_event_cb(big_slider, on_big, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(big_slider, on_big, LV_EVENT_RELEASED, NULL);

    memset(big_extra, 0, sizeof big_extra);
    big_power = NULL;
    if (d->kind == DEVICE_BLIND) {
        const char *s[3] = { I_DOWN, I_STOP, I_UP };
        const int to[3] = { 0, -1, 100 };
        for (int k = 0; k < 3; k++) {
            big_extra[k] = w_button(detail, s[k], &icons_30, 74 + k * 80, 466, 64, 64, C_KEY);
            w_tap(big_extra[k], on_blind, (void *)(intptr_t)to[k]);
        }
    } else {
        bool warm = d->warmth != NONE;
        const uint32_t c[4] = { 0xDCE8FF, 0xFFF4E0, 0xFFD9A0, 0xFFB454 };
        for (int k = 0; warm && k < 4; k++) {
            big_extra[k] = w_box(detail, 96 + k * 64, 472, 52, 52, c[k], 26);
            lv_obj_set_style_border_color(big_extra[k], lv_color_hex(C_BLUE), 0);
            w_tap(big_extra[k], on_warmth, (void *)(intptr_t)(k * 33));
        }
        big_power = w_button(detail, I_POWER, &icons_30, warm ? 18 : (W - 64) / 2, 466, 64, 64, C_KEY);
        w_tap(big_power, on_power, NULL);
    }
    sheet_sync();
    w_anim(detail, ax_x, W, 0, MS_MOVE, 0, NULL);
    w_anim(list, ax_x, 0, -W / 3, MS_MOVE, 0, covered);
}

/* ---- one room ---- */
static bool has_detail(const device_t *d) { return d->level != NONE; }
static void on_tile(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (detail) return;
    if (room->devices[i].kind == DEVICE_BLIND) { open_device(i); return; }
    set_power(home, room, i, !room->devices[i].on);
    changed();
}
static void on_more(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!detail && usable(&room->devices[i]) && has_detail(&room->devices[i])) open_device(i);
}
static void on_dial(lv_event_t *e) {
    if (syncing) return;
    float v = lv_arc_get_value(dial) / 2.0f;
    show_target(v);                                     /* preview while dragging */
    if (lv_event_get_code(e) == LV_EVENT_RELEASED && v != room->target) { set_target(home, room, v); changed(); }
}
static void on_step(lv_event_t *e) {
    set_target(home, room, room->target + (float)(int)(intptr_t)lv_event_get_user_data(e) * TARGET_STEP);
    changed();
}
static void on_close(lv_event_t *e) { (void)e; sheet_close(); }

static void header(lv_obj_t *p, const char *title) {
    lv_obj_set_pos(w_text(p, title, &inter_26b, C_TEXT), 22, 21);
    w_tap(w_button(p, I_CLOSE, &icons_22, W - 60, 14, 44, 44, C_RAISED), on_close, NULL);
}
static void clear(void) {
    lv_anim_delete(sheet, ax_x);
    if (detail) { lv_obj_delete_async(detail); lv_obj_add_flag(detail, LV_OBJ_FLAG_HIDDEN); }
    if (list) { lv_obj_delete_async(list); lv_obj_add_flag(list, LV_OBJ_FLAG_HIDDEN); }
    list = detail = dial = NULL; device = -1;
    memset(tile, 0, sizeof tile);
    list = w_box(sheet, 0, 0, W, H, C_CARD, 28);
}
static void slide_in(void) {
    int x = open ? lv_obj_get_x(sheet) : PANEL_W;
    open = true;
    lv_obj_remove_flag(sheet, LV_OBJ_FLAG_HIDDEN);
    if (x != X_OPEN) w_anim(sheet, ax_x, x, X_OPEN, MS_MOVE, 0, NULL);
}

void sheet_room(room_t *r) {
    bool was_open = open;
    clear();
    room = r;
    header(list, r->name);
    int y = 74;
    if (r->heating) {
        lv_obj_t *card = w_box(list, PAD, y, W - 2 * PAD, 214, C_RAISED, 22);
        dial = lv_arc_create(card);
        lv_obj_set_size(dial, 186, 186);
        lv_obj_align(dial, LV_ALIGN_TOP_MID, 0, 16);
        lv_arc_set_range(dial, (int)(TARGET_MIN * 2), (int)(TARGET_MAX * 2));
        for (int part = 0; part < 2; part++) {
            lv_style_selector_t s = part ? LV_PART_INDICATOR : LV_PART_MAIN;
            lv_obj_set_style_arc_width(dial, 14, s);
        }
        lv_obj_set_style_arc_color(dial, lv_color_hex(C_KEY), LV_PART_MAIN);
        lv_obj_set_style_bg_color(dial, lv_color_hex(C_TEXT), LV_PART_KNOB);
        lv_obj_set_style_pad_all(dial, 5, LV_PART_KNOB);
        lv_obj_set_ext_click_area(dial, 0);
        lv_obj_add_event_cb(dial, on_dial, LV_EVENT_VALUE_CHANGED, NULL);
        lv_obj_add_event_cb(dial, on_dial, LV_EVENT_RELEASED, NULL);
        dial_target = w_text(card, "", &inter_48, C_TEXT);
        lv_obj_align(dial_target, LV_ALIGN_TOP_MID, 4, 70);
        dial_now = w_text(card, "", &inter_15, C_MUTED);
        lv_obj_align(dial_now, LV_ALIGN_TOP_MID, 0, 128);
        dial_flame = w_text(card, I_FLAME, &icons_30, C_ORANGE);
        lv_obj_align(dial_flame, LV_ALIGN_TOP_MID, 0, 166);
        for (int i = 0; i < 2; i++) {
            dial_step[i] = w_button(card, i ? I_PLUS : I_MINUS, &icons_22, i ? W - 2 * PAD - 66 : 12, 146, 54, 54, C_KEY);
            w_tap(dial_step[i], on_step, (void *)(intptr_t)(i ? 1 : -1));
        }
        y += 214 + 8;
    }
    for (int i = 0; i < r->device_count; i++) {
        lv_obj_t *b = w_box(list, PAD + (i % 2) * (TILE_W + 8), y + (i / 2) * (TILE_H + 8), TILE_W, TILE_H, C_RAISED, 20);
        tile[i].box = b;
        tile[i].ring = w_box(b, 12, 10, 40, 40, C_KEY, 20);
        tile[i].icon = w_text(tile[i].ring, "", &icons_22, C_MUTED);
        lv_obj_center(tile[i].icon);
        tile[i].name = w_text(b, r->devices[i].name, &inter_18, C_TEXT);
        lv_obj_set_pos(tile[i].name, 14, 55);
        tile[i].state = w_text(b, "", &inter_15, C_MUTED);
        lv_obj_set_pos(tile[i].state, 14, 77);
        tile[i].dot = w_box(b, 60, 26, 8, 8, C_BLUE, 4);
        w_tap(b, on_tile, (void *)(intptr_t)i);
        lv_obj_add_event_cb(b, on_more, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
        if (has_detail(&r->devices[i])) {
            lv_obj_t *m = w_button(b, I_RIGHT, &icons_22, TILE_W - 56, 0, 56, 56, 0);
            lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0);
            w_tap(m, on_more, (void *)(intptr_t)i);
            tile[i].more = m;
        }
    }
    slide_in();
    sheet_sync();
    if (was_open) w_anim(list, ax_opa, 60, 255, MS_FAST, 0, NULL);
}

static void on_brightness(lv_event_t *e) {
    brightness = lv_slider_get_value(lv_event_get_target(e));
    if (light_cb) light_cb(brightness);
}
void sheet_settings(void) {
    clear();
    room = NULL;
    header(list, "Panel");
    lv_obj_t *card = w_box(list, PAD, 74, W - 2 * PAD, 96, C_RAISED, 22);
    lv_obj_align(w_text(card, I_SUN, &icons_30, C_MUTED), LV_ALIGN_LEFT_MID, 18, 0);
    lv_obj_t *s = lv_slider_create(card);
    lv_obj_remove_style_all(s);
    lv_obj_set_size(s, 244, 44);
    lv_obj_align(s, LV_ALIGN_LEFT_MID, 68, 0);
    lv_slider_set_range(s, 5, 100);
    lv_slider_set_value(s, brightness, LV_ANIM_OFF);
    for (int part = 0; part < 2; part++) {
        lv_style_selector_t q = part ? LV_PART_INDICATOR : LV_PART_MAIN;
        lv_obj_set_style_radius(s, 16, q);
        lv_obj_set_style_bg_opa(s, LV_OPA_COVER, q);
        lv_obj_set_style_bg_color(s, lv_color_hex(part ? 0xF2F2F7 : C_KEY), q);
    }
    lv_obj_add_event_cb(s, on_brightness, LV_EVENT_VALUE_CHANGED, NULL);

    const char *k[3] = { "Wi-Fi", "Hub", "Version" };
    const char *v[3] = { home->wifi, home->hub_connected ? home->name : "Not reachable", "Simulator" };
    lv_obj_t *rows = w_box(list, PAD, 178, W - 2 * PAD, 3 * 58, C_RAISED, 22);
    for (int i = 0; i < 3; i++) {
        lv_obj_align(w_text(rows, k[i], &inter_18, C_TEXT), LV_ALIGN_TOP_LEFT, 18, 18 + i * 58);
        lv_obj_align(w_text(rows, v[i], &inter_18, C_MUTED), LV_ALIGN_TOP_RIGHT, -18, 18 + i * 58);
        if (i) w_box(rows, 18, i * 58, W - 2 * PAD - 36, 1, C_KEY, 0);
    }
    slide_in();
}

static void hidden(lv_anim_t *a) { (void)a; if (!open) lv_obj_add_flag(sheet, LV_OBJ_FLAG_HIDDEN); }
void sheet_close(void) {
    if (!open) return;
    open = false;
    w_anim(sheet, ax_x, lv_obj_get_x(sheet), PANEL_W, MS_MOVE - 40, 0, hidden);
    close_cb();
}
void sheet_create(lv_obj_t *parent, home_t *h, void (*on_closed)(void), void (*backlight)(int)) {
    home = h; close_cb = on_closed; light_cb = backlight;
    sheet = w_box(parent, PANEL_W, 14, W, H, C_CARD, 28);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_HIDDEN);
}
