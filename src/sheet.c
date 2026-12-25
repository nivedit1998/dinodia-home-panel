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
static int device = -1, heat;
static void (*close_cb)(void);
static void (*light_cb)(int);
static int brightness = 80;
static bool open, syncing;

static lv_obj_t *sheet, *list, *detail;
/* room page */
static lv_obj_t *title, *tab[3];
static lv_obj_t *dial, *dial_target, *dial_now, *dial_flame, *dial_step[2];
static struct { lv_obj_t *box, *ring, *icon, *name, *state, *more, *dot; } tile[MAX_TILES];
/* one card per control on the page for devices that are not dimmable lights */
static struct { lv_obj_t *value, *key, *option[MAX_OPTIONS]; } row[SLOTS];
/* detail page */
static lv_obj_t *big_text, *big_slider, *big_name, *big_extra[4], *big_power;

static bool usable(const device_t *d) { return home->hub_connected && !d->offline; }
static const char *icon_of(const device_t *d) {
    switch (d->kind) {
        case DEVICE_LAMP: return I_LAMP;
        case DEVICE_LIGHT: return d->on ? I_BULB_ON : I_BULB;
        case DEVICE_PLUG: return I_PLUG;
        case DEVICE_FAN: return I_FAN;
        case DEVICE_BLIND: return I_BLIND;
        case DEVICE_SPEAKER: return I_SPEAKER;
        case DEVICE_SENSOR: return I_SENSOR;
        case DEVICE_LOCK: return strcmp(d->info, "Unlocked") ? I_LOCK : I_UNLOCK;
        case DEVICE_BOILER: return I_FLAME;
        case DEVICE_SWITCH: return I_POWER;
        default: return I_DEVICE;
    }
}
static void ago(int minutes, char *out, size_t n) {
    if (minutes < 60) snprintf(out, n, " · %d min ago", minutes);
    else if (minutes < 24 * 60) snprintf(out, n, " · %dh ago", minutes / 60);
    else snprintf(out, n, " · %dd ago", minutes / (24 * 60));
}
static void state_of(const device_t *d, char *out, size_t n) {
    if (d->offline) { snprintf(out, n, "No response"); return; }
    if (!d->known && d->has_power) { snprintf(out, n, "Unknown"); return; }
    int used = !d->has_power ? snprintf(out, n, "%s", d->info) : !d->on ? snprintf(out, n, "Off") : d->level != NONE ? snprintf(out, n, "%d%%", d->level) : snprintf(out, n, "On");
    if (d->age && used > 0 && (size_t)used < n) ago(d->age, out + used, n - (size_t)used);
}
static void one_line(lv_obj_t *l, int width) {
    lv_obj_set_width(l, width);
    lv_obj_set_height(l, lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
}
static void show(lv_obj_t *o, bool on) { if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
static void put(lv_obj_t *l, const char *s) { if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s); }
/* Names can be changed in the app at any time. A shortened label edits its own text,
 * so compare by checksum of the full name instead. */
static void put_name(lv_obj_t *l, const char *s) {
    uintptr_t sum = 5381;
    for (const char *c = s; *c; c++) sum = sum * 33 ^ (unsigned char)*c;
    if ((uintptr_t)lv_obj_get_user_data(l) == sum) return;
    lv_obj_set_user_data(l, (void *)sum);
    lv_label_set_text(l, s);
}
static void tint(lv_obj_t *l, uint32_t c) { lv_obj_set_style_text_color(l, lv_color_hex(c), 0); }
static void paint(lv_obj_t *o, uint32_t c) { lv_obj_set_style_bg_color(o, lv_color_hex(c), 0); }

static void show_target(float target) {
    const heat_t *h = &room->heat[heat];
    heat_t asked = *h;
    if (target != h->target) { asked.target = target; asked.demand = NONE; }    /* preview while dragging */
    bool calling = heat_calling(&asked);
    char t[24];
    if (heat_locked(home, h)) snprintf(t, sizeof t, calling ? "On" : "Off");
    else if (!h->has_target && target == h->target) snprintf(t, sizeof t, "--");
    else snprintf(t, sizeof t, "%.1f°", (double)target);
    put(dial_target, t);
    lv_obj_set_style_arc_color(dial, lv_color_hex(calling ? C_ORANGE : C_LINE + 0x202020), LV_PART_INDICATOR);
    show(dial_flame, calling && home->hub_connected);
}

static void rows_sync(const device_t *d);
void sheet_sync(void) {
    if (!open || !room || syncing) return;
    syncing = true;
    put_name(title, room->name);
    if (dial) {
        const heat_t *h = &room->heat[heat];
        bool locked = heat_locked(home, h), usable_heat = home->hub_connected && !h->offline && !locked;
        if (!lv_obj_has_state(dial, LV_STATE_PRESSED)) {
            lv_arc_set_value(dial, (int)((h->target - h->min) / h->step + 0.5f));
            show_target(h->target);
        }
        char t[40];
        if (h->offline) snprintf(t, sizeof t, "No response");
        else if (locked && home->hub_connected) snprintf(t, sizeof t, "Automatic");
        else if (!h->has_temp) snprintf(t, sizeof t, "No reading");
        else if (!home->hub_connected) snprintf(t, sizeof t, "Last %.1f°", (double)h->temp);
        else if (!h->fresh && h->reading_age) {
            int used = snprintf(t, sizeof t, "%.1f°", (double)h->temp);
            ago(h->reading_age, t + used, sizeof t - (size_t)used);
        }
        else snprintf(t, sizeof t, "Now %.1f°", (double)h->temp);
        put(dial_now, t);
        w_enable(dial, usable_heat);
        show(dial_step[0], !locked); show(dial_step[1], !locked);
        w_enable(dial_step[0], usable_heat && h->target > h->min);
        w_enable(dial_step[1], usable_heat && h->target < h->max);
        for (int i = 0; i < room->heat_count && tab[i]; i++) {
            put_name(lv_obj_get_child(tab[i], 0), room->heat[i].name);
            paint(tab[i], i == heat ? C_KEY : C_RAISED);
        }
    }
    for (int i = 0; i < room->device_count && tile[i].box; i++) {
        const device_t *d = &room->devices[i];
        bool on = d->on && usable(d);
        char t[32];
        state_of(d, t, sizeof t);
        paint(tile[i].box, on ? 0xF2F2F7 : C_RAISED);
        paint(tile[i].ring, on ? 0xFFB340 : C_KEY);
        put(tile[i].icon, icon_of(d));
        tint(tile[i].icon, on ? C_TEXT : C_MUTED);
        tint(tile[i].name, on ? 0x000000 : C_TEXT);
        put_name(tile[i].name, d->name);
        put(tile[i].state, t);
        tint(tile[i].state, on ? 0x6C6C70 : d->offline ? 0xFF8A80 : C_MUTED);
        if (tile[i].more) tint(lv_obj_get_child(tile[i].more, 0), on ? 0x8E8E93 : C_MUTED);
        /* a reading stays readable when a boiler is automatic; only its switch is refused */
        w_enable(tile[i].box, usable(d) || (!d->offline && !d->has_power));
        show(tile[i].dot, d->pending);
    }
    if (detail && device >= 0 && !big_slider) rows_sync(&room->devices[device]);
    if (detail && device >= 0 && big_slider) {
        const device_t *d = &room->devices[device];
        char t[32];
        state_of(d, t, sizeof t);
        put_name(big_name, d->name);
        if (!lv_obj_has_state(big_slider, LV_STATE_PRESSED)) {
            put(big_text, t);
            lv_slider_set_value(big_slider, d->on ? d->level : 0, LV_ANIM_OFF);
        }
        w_enable(big_slider, usable(d));
        for (int i = 0; i < 4; i++) {
            if (!big_extra[i]) continue;
            w_enable(big_extra[i], usable(d));
            int step = d->warmth >= 84 ? 3 : d->warmth >= 50 ? 2 : d->warmth >= 17 ? 1 : 0;
            lv_obj_set_style_border_width(big_extra[i], i == step && d->on ? 3 : 0, 0);
        }
        w_enable(big_power, usable(d));
        paint(big_power, d->on ? 0xFFB340 : C_KEY);
    }
    syncing = false;
}
static void changed(void) { sheet_sync(); plan_refresh(); }

/* ---- one device ---- */
static void on_big(lv_event_t *e) {
    if (syncing) return;
    int v = lv_slider_get_value(big_slider);
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {      /* preview while dragging */
        char t[24];
        snprintf(t, sizeof t, "%d%%", v);
        put(big_text, v == 0 ? "Off" : t);
        return;
    }
    if (v == 0) set_power(home, room, device, false);   /* one command on release */
    else set_level(home, room, device, v);
    changed();
}
static void on_power(lv_event_t *e) { (void)e; set_power(home, room, device, !room->devices[device].on); changed(); }
static void on_warmth(lv_event_t *e) { set_warmth(home, room, device, (int)(intptr_t)lv_event_get_user_data(e)); changed(); }
static void rows_sync(const device_t *d) {
    const stored_device_t *data = device_data(home, d);
    put_name(big_name, d->name);
    bool can = usable(d) && !device_locked(home, d);
    for (int i = 0; i < SLOTS; i++) {
        const control_t *c = &data->control[i];
        if (!row[i].value) continue;
        char t[40];
        if (c->secure) { control_text(c, t, sizeof t - 16); strcat(t, " · use app"); }
        else control_text(c, t, sizeof t);
        put(row[i].value, c->kind == VAL_ACTION ? "" : t);
        if (!row[i].key && !row[i].option[0]) continue;
        double v = control_value(c);
        if (c->kind == VAL_NUMBER) {
            if (!lv_obj_has_state(row[i].key, LV_STATE_PRESSED)) lv_slider_set_value(row[i].key, (int)((v - c->min) / c->step + 0.5), LV_ANIM_OFF);
        } else if (c->kind == VAL_BOOL) paint(row[i].key, v && (c->known || c->waiting) ? 0xFFB340 : C_KEY);
        if (row[i].key) w_enable(row[i].key, can);
        for (int k = 0; k < c->option_count && row[i].option[k]; k++) {
            paint(row[i].option[k], (c->known || c->waiting) && (int)v == k ? C_BLUE : C_KEY);
            w_enable(row[i].option[k], can);
        }
    }
}
static void on_row(lv_event_t *e) {
    if (syncing) return;
    int code = (int)(intptr_t)lv_event_get_user_data(e), slot = code & 0xFF, option = code >> 8;
    const control_t *c = &device_data(home, &room->devices[device])->control[slot];
    double v = c->kind == VAL_NUMBER ? c->min + lv_slider_get_value(row[slot].key) * c->step
             : c->kind == VAL_OPTION ? option : c->kind == VAL_BOOL ? !(control_value(c) != 0) : 0;
    set_control(home, room, device, slot, v);
    changed();
}
static void rows_build(const device_t *d) {
    const stored_device_t *data = device_data(home, d);
    lv_obj_t *area = w_box(detail, 0, 74, W, H - 102, C_CARD, 0);
    lv_obj_add_flag(area, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(area, LV_DIR_VER);
    int y = 0;
    for (int i = 0; i < SLOTS; i++) {
        const control_t *c = &data->control[i];
        if (!c->present) continue;
        int inner = W - 2 * PAD - 32;
        int options = c->writable && c->kind == VAL_OPTION ? c->option_count : 0;
        int h = !c->writable ? 56 : c->kind == VAL_NUMBER ? 104 : options ? 56 + 48 * ((options + 2) / 3) : 68;
        lv_obj_t *card = w_box(area, PAD, y, W - 2 * PAD, h, C_RAISED, 18);
        y += h + 8;
        lv_obj_t *label = w_text(card, "", &inter_18, C_TEXT);
        one_line(label, 170);
        lv_label_set_text(label, c->label);
        lv_obj_set_pos(label, 16, c->writable && c->kind != VAL_NUMBER && !options ? 24 : 18);
        row[i].value = w_text(card, "", &inter_18, C_MUTED);
        lv_obj_align(row[i].value, LV_ALIGN_TOP_RIGHT, -16 - (c->writable && c->kind != VAL_NUMBER && !options ? 68 : 0),
                     c->writable && c->kind != VAL_NUMBER && !options ? 24 : 18);
        if (!c->writable) continue;
        if (c->kind == VAL_NUMBER) {
            lv_obj_t *s = row[i].key = lv_slider_create(card);
            lv_obj_remove_style_all(s);
            lv_obj_set_size(s, inner, 40);
            lv_obj_set_pos(s, 16, 52);
            lv_slider_set_range(s, 0, (int)((c->max - c->min) / c->step + 0.5));
            for (int part = 0; part < 2; part++) {
                lv_style_selector_t q = part ? LV_PART_INDICATOR : LV_PART_MAIN;
                lv_obj_set_style_radius(s, 16, q);
                lv_obj_set_style_bg_opa(s, LV_OPA_COVER, q);
                lv_obj_set_style_bg_color(s, lv_color_hex(part ? 0xF2F2F7 : C_KEY), q);
            }
            lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLL_CHAIN_VER);
            lv_obj_add_event_cb(s, on_row, LV_EVENT_RELEASED, (void *)(intptr_t)i);
        } else if (options) {
            for (int k = 0; k < options; k++) {
                lv_obj_t *b = row[i].option[k] = w_box(card, 16 + (k % 3) * (inner / 3), 50 + (k / 3) * 48, inner / 3 - 6, 42, C_KEY, 14);
                lv_obj_t *t = w_text(b, "", &inter_15, C_TEXT);
                one_line(t, inner / 3 - 18);
                lv_label_set_text(t, c->option[k].label);
                lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_center(t);
                w_tap(b, on_row, (void *)(intptr_t)(i | k << 8));
            }
        } else {
            row[i].key = w_button(card, c->kind == VAL_ACTION ? I_CHECK : I_POWER, &icons_22, W - 2 * PAD - 68, 8, 52, 52, C_KEY);
            w_tap(row[i].key, on_row, (void *)(intptr_t)i);
        }
    }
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
    big_name = w_text(detail, "", &inter_26b, C_TEXT);
    one_line(big_name, W - 66 - 22);
    lv_obj_set_pos(big_name, 66, 21);
    big_slider = big_power = NULL;
    memset(big_extra, 0, sizeof big_extra);
    memset(row, 0, sizeof row);
    if (d->level == NONE) { rows_build(d); goto in; }
    big_text = w_text(detail, "", &inter_48, C_TEXT);
    lv_obj_align(big_text, LV_ALIGN_TOP_MID, 0, 74);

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
    lv_obj_set_style_bg_color(big_slider, lv_color_hex(0xF2F2F7), LV_PART_INDICATOR);
    lv_obj_add_event_cb(big_slider, on_big, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(big_slider, on_big, LV_EVENT_RELEASED, NULL);

    memset(big_extra, 0, sizeof big_extra);
    bool warm = d->warmth != NONE;
    const uint32_t c[4] = { 0xDCE8FF, 0xFFF4E0, 0xFFD9A0, 0xFFB454 };
    for (int k = 0; warm && k < 4; k++) {
        big_extra[k] = w_box(detail, 96 + k * 64, 472, 52, 52, c[k], 26);
        lv_obj_set_style_border_color(big_extra[k], lv_color_hex(C_BLUE), 0);
        w_tap(big_extra[k], on_warmth, (void *)(intptr_t)(k * 33));
    }
    big_power = w_button(detail, I_POWER, &icons_30, warm ? 18 : (W - 64) / 2, 466, 64, 64, C_KEY);
    w_tap(big_power, on_power, NULL);
in:
    sheet_sync();
    w_anim(detail, ax_x, W, 0, MS_MOVE, 0, NULL);
    w_anim(list, ax_x, 0, -W / 3, MS_MOVE, 0, covered);
}

/* ---- one room ---- */
static void on_tile(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (detail) return;
    if (!room->devices[i].has_power) { open_device(i); return; }
    set_power(home, room, i, !room->devices[i].on);
    changed();
}
static void on_more(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!detail && usable(&room->devices[i]) && room->devices[i].more) open_device(i);
}
static void on_dial(lv_event_t *e) {
    if (syncing) return;
    const heat_t *h = &room->heat[heat];
    float v = h->min + (float)lv_arc_get_value(dial) * h->step;
    show_target(v);                                     /* preview while dragging */
    if (lv_event_get_code(e) == LV_EVENT_RELEASED && v != h->target) { set_target(home, room, heat, v); changed(); }
}
static void on_step(lv_event_t *e) {
    const heat_t *h = &room->heat[heat];
    set_target(home, room, heat, h->target + (float)(int)(intptr_t)lv_event_get_user_data(e) * h->step);
    changed();
}
static void dial_range(void) {
    const heat_t *h = &room->heat[heat];
    lv_arc_set_range(dial, 0, (int)((h->max - h->min) / h->step + 0.5f));
}
static void on_tab(lv_event_t *e) {
    heat = (int)(intptr_t)lv_event_get_user_data(e);
    syncing = true; dial_range(); syncing = false;
    sheet_sync();
}
static void on_close(lv_event_t *e) { (void)e; sheet_close(); }

static void header(lv_obj_t *p, const char *text) {
    title = w_text(p, text, &inter_26b, C_TEXT);
    one_line(title, W - 22 - 72);
    lv_obj_set_pos(title, 22, 21);
    w_tap(w_button(p, I_CLOSE, &icons_22, W - 60, 14, 44, 44, C_RAISED), on_close, NULL);
}
static void clear(void) {
    lv_anim_delete(sheet, ax_x);
    if (detail) { lv_obj_delete_async(detail); lv_obj_add_flag(detail, LV_OBJ_FLAG_HIDDEN); }
    if (list) { lv_obj_delete_async(list); lv_obj_add_flag(list, LV_OBJ_FLAG_HIDDEN); }
    list = detail = dial = NULL; device = -1; heat = 0;
    memset(tile, 0, sizeof tile);
    memset(row, 0, sizeof row);
    memset(tab, 0, sizeof tab);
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
    if (r->heat_count > 1) {                            /* more than one radiator, or a boiler too */
        lv_obj_t *bar = w_box(list, PAD, y, W - 2 * PAD, 46, C_RAISED, 23);
        int each = (W - 2 * PAD - 8) / r->heat_count;
        for (int i = 0; i < r->heat_count; i++) {
            tab[i] = w_box(bar, 4 + i * each, 4, each, 38, C_RAISED, 19);
            lv_obj_t *l = w_text(tab[i], "", &inter_15, C_TEXT);
            one_line(l, each - 16);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_center(l);
            w_tap(tab[i], on_tab, (void *)(intptr_t)i);
        }
        y += 46 + 8;
    }
    if (r->heat_count) {
        lv_obj_t *card = w_box(list, PAD, y, W - 2 * PAD, 214, C_RAISED, 22);
        dial = lv_arc_create(card);
        lv_obj_set_size(dial, 186, 186);
        lv_obj_align(dial, LV_ALIGN_TOP_MID, 0, 16);
        dial_range();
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
    lv_obj_t *grid = w_box(list, 0, y, W, H - y - 28, C_CARD, 0);
    lv_obj_add_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(grid, LV_DIR_VER);
    for (int i = 0; i < r->device_count; i++) {
        lv_obj_t *b = w_box(grid, PAD + (i % 2) * (TILE_W + 8), (i / 2) * (TILE_H + 8), TILE_W, TILE_H, C_RAISED, 20);
        tile[i].box = b;
        tile[i].ring = w_box(b, 12, 10, 40, 40, C_KEY, 20);
        tile[i].icon = w_text(tile[i].ring, "", &icons_22, C_MUTED);
        lv_obj_center(tile[i].icon);
        tile[i].name = w_text(b, "", &inter_18, C_TEXT);
        one_line(tile[i].name, TILE_W - 28);
        lv_obj_set_pos(tile[i].name, 14, 55);
        tile[i].state = w_text(b, "", &inter_15, C_MUTED);
        lv_obj_set_pos(tile[i].state, 14, 77);
        tile[i].dot = w_box(b, 60, 26, 8, 8, C_BLUE, 4);
        w_tap(b, on_tile, (void *)(intptr_t)i);
        lv_obj_add_event_cb(b, on_more, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
        if (r->devices[i].more) {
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

void sheet_rebuild(void) {
    if (!open || !room) return;
    if (room->shown) sheet_room(room); else sheet_close();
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
