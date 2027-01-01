/* The card on the right: a room, one device in detail, or settings. */
#include <stdio.h>
#include <string.h>
#include "ui_int.h"
#define W SHEET_W
#define H (PANEL_H - HEAD_H - 1)
#define X_OPEN (PANEL_W - W)
#define PAD 16
#define WIDE (W - 2 * PAD)
#define GAP 10
#define TILE_W ((WIDE - GAP) / 2)
#define TILE_H 134
#define DISC 56                 /* the round button that is the device */
#define HEAT_H 122
#define HERO_H 292              /* a room's only heater: its dial is on the room's own page */

static home_t *home;
static room_t *room;
static int device = -1, heat = -1;  /* the one open in detail */
static char heater[ID_SIZE];       /* the heater on the dial, by ID: its place may change */
static void (*close_cb)(void);
static void (*light_cb)(int);
static int brightness = 80;
static bool open, syncing, hero;    /* hero: the dial is on the room's page */

static lv_obj_t *sheet, *list, *detail;
/* room page */
static lv_obj_t *title;
static lv_obj_t *dial, *dial_target, *dial_now, *dial_flame, *dial_name, *dial_step[2], *dial_mode[MAX_OPTIONS];
/* Each tile looks after itself: it remembers what it shows and redraws only when that changes. */
typedef struct {
    lv_obj_t *box, *disc, *icon, *name, *state, *busy;
    uint32_t seen;
    int lit, x;                 /* lit 0 to 100: fades between off and on */
    bool on, failed;
} tile_t;
static tile_t tile[MAX_TILES];
/* A heater shows the room, the target and its steps, as in the app. Tap it for the dial. */
static struct { tile_t t; lv_obj_t *target, *step[2]; } warm_tile[MAX_HEAT];
static lv_obj_t *dial_busy, *detail_busy, *settings_value[4], *plan_key, *plan_busy;
static int dial_to;             /* where the dial is heading; NONE before its first reading */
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
    if (d->failed) { snprintf(out, n, "Didn't work"); return; }
    if (!d->known && d->has_power) { snprintf(out, n, "Unknown"); return; }
    int used = !d->has_power ? snprintf(out, n, "%s", d->info) : !d->on ? snprintf(out, n, "Off") : d->level != NONE ? snprintf(out, n, "%d%%", d->level) : snprintf(out, n, "On");
    if (d->age && used > 0 && (size_t)used < n) ago(d->age, out + used, n - (size_t)used);
}
static void one_line(lv_obj_t *l, int width) {
    lv_obj_set_width(l, width);
    lv_obj_set_height(l, lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
}
/* Names can be changed in the app at any time. A shortened label edits its own text,
 * so compare by checksum of the full name instead. */
static void put_name(lv_obj_t *l, const char *s) {
    uintptr_t sum = 5381;
    for (const char *c = s; *c; c++) sum = sum * 33 ^ (unsigned char)*c;
    if ((uintptr_t)lv_obj_get_user_data(l) == sum) return;
    lv_obj_set_user_data(l, (void *)sum);
    lv_label_set_text(l, s);
}

/* ---- tiles ---- */
static uint32_t lit_colour(const device_t *d) {
    return d->kind <= DEVICE_LAMP ? d->warmth == NONE ? 0xFFD35A : mix(0xFFE9B0, 0xFFB340, d->warmth) : d->kind == DEVICE_BOILER ? C_ORANGE : C_BLUE;
}
static void tile_colours(const tile_t *t) {
    const device_t *d = &room->devices[t - tile];
    bool pale = d->kind <= DEVICE_LAMP;
    w_paint(t->disc, mix(C_KEY, lit_colour(d), t->lit));
    w_tint(t->icon, mix(0xC2C8D4, pale ? 0x3A2A00 : C_TEXT, t->lit));
    w_tint(t->state, d->failed || d->offline ? 0xFF8A80 : mix(C_MUTED, pale ? 0xFFD98A : 0xC6DAFF, t->lit));
}
static void ax_lit(void *o, int32_t v) { tile_t *t = o; t->lit = v; tile_colours(t); }
static void ax_shake(void *o, int32_t v) {
    tile_t *t = o;
    lv_obj_set_x(t->box, t->x + lv_trigo_sin((int16_t)(v * 1080 / 1000 % 360)) * 7 * (1000 - v) / 1000 / 32768);
}
/* A switch answers at once: the button swells and settles, and a ring runs out from it. */
static void ax_pop(void *o, int32_t v) {
    int swell = lv_trigo_sin((int16_t)(v * 180 / 100)) * 5 / 32768;
    lv_obj_set_style_transform_width(o, swell, 0);
    lv_obj_set_style_transform_height(o, swell, 0);
    lv_obj_set_style_outline_pad(o, v * 16 / 100, 0);
    lv_obj_set_style_outline_opa(o, (lv_opa_t)(v >= 100 ? 0 : 200 - v * 2), 0);
}
static void pop(lv_obj_t *o, uint32_t colour) {
    lv_obj_set_style_outline_color(o, lv_color_hex(colour), 0);
    lv_obj_set_style_outline_width(o, 2, 0);
    w_anim(o, ax_pop, 0, 100, 460, 0, NULL);
}
static void ax_spin(void *o, int32_t v) { lv_obj_set_style_transform_rotation(o, v, 0); }
static void ax_bob(void *o, int32_t v) { lv_obj_set_style_translate_y(o, -v / 40, 0); w_tint(o, mix(0xFF8A00, 0xFFC04A, v)); }
static void flame(lv_obj_t *icon, bool burning) {            /* flickers only while heating */
    bool now = lv_anim_get(icon, ax_bob) != NULL;
    if (burning && !now) w_loop(icon, ax_bob, 0, 100, 520, true);
    if (!burning && now) { lv_anim_delete(icon, ax_bob); lv_obj_set_style_translate_y(icon, 0, 0); }
    if (!burning) w_tint(icon, 0xC2C8D4);
}
static uint32_t look(const device_t *d, bool on, const char *state) {
    uint32_t h = 2166136261u;
    for (const char *c = d->name; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
    for (const char *c = state; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
    int bits = on | d->pending << 1 | d->failed << 2 | d->offline << 3 | home->hub_connected << 4 | (int)d->kind << 5 | d->has_power << 9;
    return (h ^ (uint32_t)bits) * 16777619u | 1;
}
static void tile_sync(int i) {
    tile_t *t = &tile[i];
    const device_t *d = &room->devices[i];
    bool on = d->on && usable(d), first = !t->seen;
    char s[32];
    state_of(d, s, sizeof s);
    uint32_t now = look(d, on, s);
    if (now == t->seen) return;
    t->seen = now;
    w_put(t->icon, icon_of(d));
    put_name(t->name, d->name);
    w_put(t->state, s);
    if (first) { t->on = on; t->lit = on ? 100 : 0; }
    else if (on != t->on) { t->on = on; w_anim(t, ax_lit, t->lit, on ? 100 : 0, 220, 0, NULL); pop(t->disc, lit_colour(d)); }
    if (d->kind == DEVICE_FAN) {
        if (on && !lv_anim_get(t->icon, ax_spin)) w_loop(t->icon, ax_spin, 0, 3600, 1600, false);
        if (!on) { lv_anim_delete(t->icon, ax_spin); ax_spin(t->icon, 0); }
    }
    tile_colours(t);
    if (d->failed && !t->failed && !first) w_anim(t, ax_shake, 0, 1000, 420, 0, NULL);
    t->failed = d->failed;
    /* a reading stays readable when a boiler is automatic; only its switch is refused */
    w_enable(t->box, usable(d) || (!d->offline && !d->has_power));
    brand_busy(&t->busy, t->box, DISC + 10, 14 + DISC / 2, 14 + DISC / 2, d->pending);
}

/* ---- heaters ---- */
static bool heat_usable(const heat_t *h) { return home->hub_connected && !h->offline && h->adjustable; }
static void heat_state(const heat_t *h, char *t, size_t n) {
    if (h->offline) snprintf(t, n, "No response");
    else if (h->failed) snprintf(t, n, "Didn't work");
    else if (heat_locked(h) && home->hub_connected) snprintf(t, n, "Automatic");
    else if (h->off) snprintf(t, n, "Off");
    else if (!h->has_temp) snprintf(t, n, "No reading");
    else if (!home->hub_connected) snprintf(t, n, "Last %.1f°", (double)h->temp);
    else if (!h->fresh && h->reading_age >= OLD_MINUTES) {
        int used = snprintf(t, n, "%.1f°", (double)h->temp);
        ago(h->reading_age, t + used, n - (size_t)used);
    }
    else snprintf(t, n, "Now %.1f°", (double)h->temp);
}
static void heat_target(const heat_t *h, float target, bool calling, char *t, size_t n) {
    if (heat_locked(h)) snprintf(t, n, calling ? "On" : "Off");
    else if (!h->has_target && target == h->target) snprintf(t, n, "--");
    else snprintf(t, n, "%.1f°", (double)target);
}
static void heat_tile_sync(int i) {
    tile_t *t = &warm_tile[i].t;
    const heat_t *h = &room->heat[i];
    bool calling = heat_calling(h) && home->hub_connected, can = heat_usable(h), first = !t->seen;
    char state[40], target[24];
    heat_state(h, state, sizeof state);
    heat_target(h, h->target, calling, target, sizeof target);
    put_name(t->name, h->name);
    w_put(t->state, state);
    w_tint(t->state, h->failed || h->offline ? 0xFF8A80 : C_MUTED);
    w_put(warm_tile[i].target, target);
    w_tint(warm_tile[i].target, h->offline || h->off || !home->hub_connected ? C_MUTED : C_TEXT);
    w_paint(t->disc, calling ? 0x4A3318 : C_KEY);
    flame(t->icon, calling);
    for (int k = 0; k < 2; k++) {
        if (!warm_tile[i].step[k]) continue;
        w_enable(warm_tile[i].step[k], can && (k ? h->target < h->max : h->target > h->min));
    }
    if (h->failed && !t->failed && !first) w_anim(t, ax_shake, 0, 1000, 420, 0, NULL);
    t->failed = h->failed;
    t->seen = 1;
    brand_busy(&t->busy, t->box, 50, 34, 34, h->pending);
}

/* ---- heating dial ---- */
static uint32_t heat_color(int percent) { return percent < 50 ? mix(0x5AA9FF, 0xFFB340, percent * 2) : mix(0xFFB340, 0xFF5A1F, percent * 2 - 100); }
static void show_target(float target) {
    const heat_t *h = &room->heat[heat];
    heat_t asked = *h;
    if (target != h->target) { asked.target = target; asked.demand = NONE; }    /* preview while dragging */
    bool calling = heat_calling(&asked);
    char t[24];
    heat_target(h, target, calling, t, sizeof t);
    w_put(dial_target, t);
    int place = (int)((target - h->min) * 100 / (h->max - h->min));
    lv_color_t c = lv_color_hex(heat_locked(h) && !calling ? 0x68686A : heat_color(place));
    if (!lv_color_eq(lv_obj_get_style_arc_color(dial, LV_PART_INDICATOR), c)) lv_obj_set_style_arc_color(dial, c, LV_PART_INDICATOR);
    bool burning = calling && home->hub_connected;
    w_show(dial_flame, burning);
    flame(dial_flame, burning);
}

/* the dial glides to a new target, whoever changed it */
static void ax_dial(void *o, int32_t v) {
    const heat_t *h = &room->heat[heat];
    bool was = syncing;
    syncing = true;
    lv_arc_set_value(o, v);
    syncing = was;
    show_target(v == dial_to ? h->target : h->min + (float)v * h->step);
}
static void rows_sync(const device_t *d);
static void settings_sync(void);
void sheet_sync(void) {
    if (!open || syncing) return;
    if (!room) { settings_sync(); return; }
    syncing = true;
    put_name(title, room->name);
    if (dial) {
        const heat_t *h = &room->heat[heat];
        strcpy(heater, home->store.device[h->source].id);
        bool usable_heat = heat_usable(h);
        put_name(dial_name, h->name);
        if (!lv_obj_has_state(dial, LV_STATE_PRESSED)) {
            int to = (int)((h->target - h->min) / h->step + 0.5f), from = lv_arc_get_value(dial);
            if (to != dial_to) {
                bool first = dial_to == NONE;
                dial_to = to;
                w_anim(dial, ax_dial, from, to, first ? 520 : 200, first ? 120 : 0, NULL);
            } else if (!lv_anim_get(dial, ax_dial)) { lv_arc_set_value(dial, to); show_target(h->target); }
        }
        char t[40];
        heat_state(h, t, sizeof t);
        w_put(dial_now, t);
        w_tint(dial_now, h->failed || h->offline ? 0xFF8A80 : C_MUTED);
        brand_busy(&dial_busy, lv_obj_get_parent(dial), 26, WIDE - 30, 30, h->pending);
        w_enable(dial, usable_heat);
        w_show(dial_step[0], h->adjustable); w_show(dial_step[1], h->adjustable);
        w_enable(dial_step[0], usable_heat && h->target > h->min);
        w_enable(dial_step[1], usable_heat && h->target < h->max);
        const control_t *mode = &home->store.device[h->source].control[ROLE_MODE];
        for (int i = 0; i < MAX_OPTIONS && dial_mode[i]; i++) {
            w_paint(dial_mode[i], (mode->known || mode->waiting) && (int)control_value(mode) == i ? C_BLUE : C_KEY);
            w_enable(dial_mode[i], home->hub_connected && !h->offline);
        }
    }
    for (int i = 0; i < room->heat_count && warm_tile[i].t.box; i++) heat_tile_sync(i);
    for (int i = 0; i < room->device_count && tile[i].box; i++) tile_sync(i);
    if (detail && device >= 0) brand_busy(&detail_busy, detail, 24, W - 34, 36, room->devices[device].pending);
    if (detail && device >= 0 && !big_slider) rows_sync(&room->devices[device]);
    if (detail && device >= 0 && big_slider) {
        const device_t *d = &room->devices[device];
        char t[32];
        state_of(d, t, sizeof t);
        put_name(big_name, d->name);
        if (!lv_obj_has_state(big_slider, LV_STATE_PRESSED)) {
            w_put(big_text, t);
            lv_slider_set_value(big_slider, d->on ? d->level : 0, LV_ANIM_ON);
        }
        w_tint(big_text, d->failed ? 0xFF8A80 : C_TEXT);
        lv_color_t fill = lv_color_hex(d->warmth == NONE ? 0xF2F2F7 : mix(0xEAF1FF, 0xFFBE6B, d->warmth));   /* the light's own warmth */
        if (!lv_color_eq(lv_obj_get_style_bg_color(big_slider, LV_PART_INDICATOR), fill)) lv_obj_set_style_bg_color(big_slider, fill, LV_PART_INDICATOR);
        w_enable(big_slider, usable(d));
        for (int i = 0; i < 4; i++) {
            if (!big_extra[i]) continue;
            w_enable(big_extra[i], usable(d));
            int step = d->warmth >= 84 ? 3 : d->warmth >= 50 ? 2 : d->warmth >= 17 ? 1 : 0;
            int edge = i == step && d->on ? 3 : 0;
            if (lv_obj_get_style_border_width(big_extra[i], 0) != edge) lv_obj_set_style_border_width(big_extra[i], edge, 0);
        }
        w_enable(big_power, usable(d));
        w_paint(big_power, d->on ? C_BLUE : C_KEY);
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
        w_put(big_text, v == 0 ? "Off" : t);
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
    bool can = usable(d) && !device_locked(d);
    for (int i = 0; i < SLOTS; i++) {
        const control_t *c = &data->control[i];
        if (!row[i].value) continue;
        char t[40];
        if (c->secure) { control_text(c, t, sizeof t - 16); strcat(t, " · use app"); }
        else control_text(c, t, sizeof t);
        w_put(row[i].value, c->failed_ms > 0 ? "Didn't work" : c->kind == VAL_ACTION ? "" : t);
        w_tint(row[i].value, c->failed_ms > 0 ? 0xFF8A80 : C_MUTED);
        if (!row[i].key && !row[i].option[0]) continue;
        double v = control_value(c);
        if (c->kind == VAL_NUMBER) {
            if (!lv_obj_has_state(row[i].key, LV_STATE_PRESSED)) lv_slider_set_value(row[i].key, (int)((v - c->min) / c->step + 0.5), LV_ANIM_ON);
        } else if (c->kind == VAL_BOOL) w_paint(row[i].key, v && (c->known || c->waiting) ? C_BLUE : C_KEY);
        if (row[i].key) w_enable(row[i].key, can);
        for (int k = 0; k < c->option_count && row[i].option[k]; k++) {
            w_paint(row[i].option[k], (c->known || c->waiting) && (int)v == k ? C_BLUE : C_KEY);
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
    lv_obj_t *area = w_box(detail, 0, 74, W, H - 74, C_BG, 0);
    lv_obj_set_style_bg_opa(area, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(area, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(area, LV_DIR_VER);
    int y = 0;
    for (int i = 0; i < SLOTS; i++) {
        const control_t *c = &data->control[i];
        if (!c->present) continue;
        int inner = W - 2 * PAD - 32;
        int options = c->writable && c->kind == VAL_OPTION ? c->option_count : 0;
        int h = !c->writable ? 56 : c->kind == VAL_NUMBER ? 104 : options ? 56 + 48 * ((options + 2) / 3) : 68;
        lv_obj_t *card = w_card(area, PAD, y, WIDE, h);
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
            lv_obj_set_style_anim_duration(s, 200, 0);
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
    if (!hero) { if (dial) lv_anim_delete(dial, ax_dial); dial = dial_busy = NULL; heat = -1; }
    detail = detail_busy = NULL; device = -1;
    w_anim(old, ax_x, 0, W, MS_MOVE - 40, 0, w_delete_done);
    lv_obj_remove_flag(list, LV_OBJ_FLAG_HIDDEN);
    w_anim(list, ax_x, -W / 3, 0, MS_MOVE - 40, 0, NULL);
    sheet_sync();
}
static void page(void) {
    detail = w_box(sheet, W, 0, W - 1, H, C_BG, 0);
    lv_obj_add_flag(detail, LV_OBJ_FLAG_CLICKABLE);
    w_tap(w_button(detail, I_LEFT, &icons_30, 8, 10, 52, 52, C_BG), on_back, NULL);
    big_name = w_text(detail, "", &inter_26b, C_TEXT);
    one_line(big_name, W - 66 - 56);
    lv_obj_set_pos(big_name, 66, 21);
    big_slider = big_power = NULL;
    memset(big_extra, 0, sizeof big_extra);
    memset(row, 0, sizeof row);
}
static void page_in(void) {
    sheet_sync();
    w_anim(detail, ax_x, W, 0, MS_MOVE, 0, NULL);
    w_anim(list, ax_x, 0, -W / 3, MS_MOVE, 0, covered);
}
static void open_device(int i) {
    device = i;
    const device_t *d = &room->devices[i];
    page();
    if (d->level == NONE) { rows_build(d); page_in(); return; }
    big_text = w_text(detail, "", &inter_48, C_TEXT);
    lv_obj_align(big_text, LV_ALIGN_TOP_MID, 0, 74);

    big_slider = lv_slider_create(detail);
    lv_obj_remove_style_all(big_slider);
    lv_obj_set_size(big_slider, 124, 272);
    lv_obj_set_style_anim_duration(big_slider, 260, 0);
    lv_obj_align(big_slider, LV_ALIGN_TOP_MID, 0, 138);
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
        big_extra[k] = w_box(detail, 96 + k * 64, 440, 52, 52, c[k], 26);
        lv_obj_set_style_border_color(big_extra[k], lv_color_hex(C_BLUE), 0);
        w_tap(big_extra[k], on_warmth, (void *)(intptr_t)(k * 33));
    }
    big_power = w_button(detail, I_POWER, &icons_30, warm ? 18 : (W - 64) / 2, 434, 64, 64, C_KEY);
    w_tap(big_power, on_power, NULL);
    page_in();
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
    lv_anim_delete(dial, ax_dial);
    dial_to = lv_arc_get_value(dial);
    show_target(v);                                     /* preview while dragging */
    if (lv_event_get_code(e) == LV_EVENT_RELEASED && v != h->target) { set_target(home, room, heat, v); changed(); }
}
static void on_step(lv_event_t *e) {
    int code = (int)(intptr_t)lv_event_get_user_data(e), i = code / 2;
    const heat_t *h = &room->heat[i];
    set_target(home, room, i, h->target + (code % 2 ? h->step : -h->step));
    changed();
}
static void on_mode(lv_event_t *e) { set_mode(home, room, heat, (int)(intptr_t)lv_event_get_user_data(e)); changed(); }
static void dial_range(void) {
    const heat_t *h = &room->heat[heat];
    lv_arc_set_range(dial, 0, (int)((h->max - h->min) / h->step + 0.5f));
}
/* returns where the next thing below it goes */
static int dial_card(lv_obj_t *parent, int which, int top) {
    heat = which; dial_to = NONE;
    lv_obj_t *card = w_card(parent, PAD, top, WIDE, HERO_H);
    lv_obj_set_style_radius(card, 24, 0);
    dial_name = w_text(card, "", &inter_18b, C_TEXT);
    one_line(dial_name, WIDE - 80);
    lv_obj_set_pos(dial_name, 20, 18);
    dial = lv_arc_create(card);
    lv_obj_set_size(dial, 226, 226);
    lv_obj_align(dial, LV_ALIGN_TOP_MID, 0, 50);
    dial_range();
    for (int part = 0; part < 2; part++) lv_obj_set_style_arc_width(dial, 16, part ? LV_PART_INDICATOR : LV_PART_MAIN);
    lv_obj_set_style_arc_color(dial, lv_color_hex(0x2C3340), LV_PART_MAIN);
    lv_obj_set_style_bg_color(dial, lv_color_hex(C_TEXT), LV_PART_KNOB);
    lv_obj_set_style_pad_all(dial, 6, LV_PART_KNOB);
    lv_obj_remove_flag(dial, LV_OBJ_FLAG_SCROLL_CHAIN_VER);
    lv_obj_set_ext_click_area(dial, 0);
    lv_obj_add_event_cb(dial, on_dial, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(dial, on_dial, LV_EVENT_RELEASED, NULL);
    dial_flame = w_text(card, I_FLAME, &icons_30, C_ORANGE);
    lv_obj_align(dial_flame, LV_ALIGN_TOP_MID, 0, 88);
    dial_target = w_text(card, "", &inter_48, C_TEXT);
    lv_obj_align(dial_target, LV_ALIGN_TOP_MID, 5, 128);
    dial_now = w_text(card, "", &inter_15, C_MUTED);
    lv_obj_align(dial_now, LV_ALIGN_TOP_MID, 0, 188);
    for (int i = 0; i < 2; i++) {
        dial_step[i] = w_button(card, i ? I_PLUS : I_MINUS, &icons_22, i ? WIDE - 72 : 14, HERO_H - 72, 56, 56, C_KEY);
        w_tap(dial_step[i], on_step, (void *)(intptr_t)(heat * 2 + i));
    }
    top += HERO_H + GAP;
    const control_t *mode = &home->store.device[room->heat[heat].source].control[ROLE_MODE];
    memset(dial_mode, 0, sizeof dial_mode);
    for (int i = 0, n = mode->option_count, across = n < 3 ? n : 3; room->heat[heat].has_modes && i < n; i++) {
        int w = (WIDE - (across - 1) * 8) / across;
        lv_obj_t *b = dial_mode[i] = w_box(parent, PAD + i % across * (w + 8), top + i / across * 54, w, 46, C_KEY, 23);
        lv_obj_t *t = w_text(b, "", &inter_18, C_TEXT);
        one_line(t, w - 12);
        lv_label_set_text(t, mode->option[i].label);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(t);
        w_tap(b, on_mode, (void *)(intptr_t)i);
        if (i == n - 1) return top + (i / across + 1) * 54;
    }
    return top;
}
static void dial_build(int which) {
    page();
    dial_card(detail, which, 78);
    put_name(big_name, room->heat[which].name);
    w_show(dial_name, false);
}
static void on_heat(lv_event_t *e) {
    if (detail) return;
    dial_build((int)(intptr_t)lv_event_get_user_data(e));
    page_in();
}
static void on_close(lv_event_t *e) { (void)e; sheet_close(); }

static void header(lv_obj_t *p, const char *text) {
    title = w_text(p, text, &inter_26b, C_TEXT);
    one_line(title, W - 22 - 72);
    lv_obj_set_pos(title, 20, 19);
    w_tap(w_button(p, I_CLOSE, &icons_22, W - 62, 10, 50, 50, C_BG), on_close, NULL);
}
static void clear(void) {
    lv_anim_delete(sheet, ax_x);
    for (int i = 0; i < MAX_TILES; i++) { lv_anim_delete(&tile[i], ax_lit); lv_anim_delete(&tile[i], ax_shake); }
    for (int i = 0; i < MAX_HEAT; i++) lv_anim_delete(&warm_tile[i].t, ax_shake);
    if (dial) lv_anim_delete(dial, ax_dial);
    dial_busy = detail_busy = plan_key = plan_busy = NULL;
    dial_to = NONE;
    memset(settings_value, 0, sizeof settings_value);
    if (detail) { lv_obj_delete_async(detail); lv_obj_add_flag(detail, LV_OBJ_FLAG_HIDDEN); }
    if (list) { lv_obj_delete_async(list); lv_obj_add_flag(list, LV_OBJ_FLAG_HIDDEN); }
    list = detail = dial = NULL; device = heat = -1; hero = false;
    memset(tile, 0, sizeof tile);
    memset(row, 0, sizeof row);
    memset(warm_tile, 0, sizeof warm_tile);
    list = w_box(sheet, 0, 0, W - 1, H, C_BG, 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
}
static void slide_in(void) {
    int x = open ? lv_obj_get_x(sheet) : PANEL_W;
    open = true;
    lv_obj_remove_flag(sheet, LV_OBJ_FLAG_HIDDEN);
    if (x != X_OPEN) w_anim(sheet, ax_x, x, X_OPEN, MS_MOVE, 0, NULL);
}

static void arrive(lv_obj_t *b, int top, int n, bool arriving) {       /* one after another */
    if (arriving) { lv_obj_set_y(b, top + 30); w_anim(b, ax_y, top + 30, top, 300, 80 + n * 45, NULL); }
}
static void tile_build(lv_obj_t *grid, int i, int left, int top) {
    const device_t *d = &room->devices[i];
    tile_t *t = &tile[i];
    lv_obj_t *b = t->box = w_card(grid, left, top, TILE_W, TILE_H);
    lv_obj_set_style_radius(b, 24, 0);
    t->x = left;
    t->disc = w_box(b, 13, 13, DISC, DISC, C_KEY, DISC / 2);
    lv_obj_remove_flag(t->disc, LV_OBJ_FLAG_CLICKABLE);      /* the whole tile is the button */
    t->icon = w_text(t->disc, icon_of(d), &icons_30, C_MUTED);
    lv_obj_center(t->icon);
    lv_obj_set_style_transform_pivot_x(t->icon, lv_pct(50), 0);
    lv_obj_set_style_transform_pivot_y(t->icon, lv_pct(50), 0);
    t->name = w_text(b, "", &inter_18, C_TEXT);
    one_line(t->name, TILE_W - 30);
    lv_obj_set_pos(t->name, 15, 79);
    t->state = w_text(b, "", &inter_15, C_MUTED);
    one_line(t->state, TILE_W - 30);
    lv_obj_set_pos(t->state, 15, 102);
    w_tap(b, on_tile, (void *)(intptr_t)i);
    lv_obj_add_event_cb(b, on_more, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
    if (d->more) {
        lv_obj_t *m = w_button(b, I_RIGHT, &icons_22, TILE_W - 62, 2, 60, 60, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(m, 0), lv_color_hex(0x7B8394), 0);
        lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0);
        w_tap(m, on_more, (void *)(intptr_t)i);
    }
}
static void heat_build(lv_obj_t *grid, int i, int top) {
    const heat_t *h = &room->heat[i];
    tile_t *t = &warm_tile[i].t;
    lv_obj_t *b = t->box = w_card(grid, PAD, top, WIDE, HEAT_H);
    lv_obj_set_style_radius(b, 24, 0);
    t->x = PAD;
    t->disc = w_box(b, 13, 13, 40, 40, C_KEY, 20);
    lv_obj_remove_flag(t->disc, LV_OBJ_FLAG_CLICKABLE);
    t->icon = w_text(t->disc, I_FLAME, &icons_22, C_MUTED);
    lv_obj_center(t->icon);
    t->name = w_text(b, "", &inter_18, C_TEXT);
    one_line(t->name, 158);
    lv_obj_set_pos(t->name, 64, 21);
    t->state = w_text(b, "", &inter_15, C_MUTED);
    lv_obj_align(t->state, LV_ALIGN_TOP_RIGHT, -18, 24);
    warm_tile[i].target = w_text(b, "", &inter_26b, C_TEXT);
    lv_obj_align(warm_tile[i].target, LV_ALIGN_TOP_MID, 0, 72);
    for (int k = 0; k < 2 && h->adjustable; k++) {
        warm_tile[i].step[k] = w_button(b, k ? I_PLUS : I_MINUS, &icons_22, k ? WIDE - 66 : 14, 62, 50, 50, C_KEY);
        w_tap(warm_tile[i].step[k], on_step, (void *)(intptr_t)(i * 2 + k));
    }
    w_tap(b, on_heat, (void *)(intptr_t)i);
}
void sheet_room(room_t *r) {
    bool was_open = open;
    const room_t *before = room;
    clear();
    room = r;
    header(list, r->name);
    int y = 68;
    lv_obj_t *grid = w_box(list, 0, y, W - 1, H - y, C_BG, 0);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(grid, LV_DIR_VER);
    bool arriving = !was_open || r != before;
    /* lights, then heating, then the rest */
    int top = 0, n = 0;
    for (int part = 0; part < 3; part++) {
        if (part == 1 && r->heat_count == 1) { hero = true; top = dial_card(grid, 0, top); n++; }
        for (int i = 0; part == 1 && !hero && i < r->heat_count; i++) { heat_build(grid, i, top); arrive(warm_tile[i].t.box, top, n++, arriving); top += HEAT_H + GAP; }
        int across = 0;
        for (int i = 0; part != 1 && i < r->device_count; i++) {
            if ((r->devices[i].kind <= DEVICE_LAMP) != (part == 0)) continue;
            tile_build(grid, i, PAD + across % 2 * (TILE_W + GAP), top); arrive(tile[i].box, top, n++, arriving);
            if (across++ % 2) top += TILE_H + GAP;
        }
        if (across % 2) top += TILE_H + GAP;
    }
    lv_obj_set_style_pad_bottom(grid, 12, 0);
    if (!r->heat_count && !r->device_count) {
        lv_obj_t *none = w_text(list, I_DEVICE, &icons_30, C_LINE);
        lv_obj_align(none, LV_ALIGN_TOP_MID, 0, 232);
        lv_obj_align(w_text(list, "No devices yet", &inter_18, C_MUTED), LV_ALIGN_TOP_MID, 0, 278);
    }
    slide_in();
    sheet_sync();
    if (was_open) w_anim(list, ax_opa, 60, 255, MS_FAST, 0, NULL);
}

void sheet_rebuild(void) {
    if (!open || !room) return;
    if (!room->shown) { sheet_close(); return; }
    char was[ID_SIZE];
    strcpy(was, dial && !hero ? heater : "");
    sheet_room(room);
    for (int i = 0; was[0] && !hero && i < room->heat_count; i++) /* stay on the same heater, so the next tap is for it */
        if (!strcmp(home->store.device[room->heat[i].source].id, was)) {
            dial_build(i);
            lv_obj_set_x(detail, 0);
            lv_obj_add_flag(list, LV_OBJ_FLAG_HIDDEN);
            sheet_sync();
            break;
        }
}

static void on_brightness(lv_event_t *e) {
    brightness = lv_slider_get_value(lv_event_get_target(e));
    if (light_cb) light_cb(brightness);
}
static void on_plan(lv_event_t *e) { (void)e; panel_ask(ASK_FLOOR_PLAN); settings_sync(); }
void sheet_settings(void) {
    clear();
    room = NULL;
    header(list, "Panel");
    lv_obj_t *card = w_card(list, PAD, 68, WIDE, 96);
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

    static const char *const k[4] = { "Wi-Fi", "Hub", "Floor plan", "Version" };
    lv_obj_t *rows = w_card(list, PAD, 174, WIDE, 4 * 58);
    for (int i = 0; i < 4; i++) {
        lv_obj_align(w_text(rows, k[i], &inter_18, C_TEXT), LV_ALIGN_TOP_LEFT, 18, 18 + i * 58);
        settings_value[i] = w_text(rows, "", &inter_18, C_MUTED);
        lv_obj_align(settings_value[i], LV_ALIGN_TOP_RIGHT, -18, 18 + i * 58);
        if (i) w_box(rows, 18, i * 58, WIDE - 36, 1, C_LINE, 0);
    }
    plan_key = w_box(rows, W - 2 * PAD - 114, 2 * 58 + 8, 100, 42, C_KEY, 21);
    lv_obj_center(w_text(plan_key, "Refresh", &inter_15, C_TEXT));
    w_tap(plan_key, on_plan, NULL);
    lv_obj_t *logo = lv_image_create(list), *word = lv_image_create(list);
    lv_image_set_src(logo, &art_mark_small);
    lv_image_set_src(word, &art_name);
    lv_obj_set_style_image_recolor(word, lv_color_hex(C_MUTED), 0);
    lv_obj_set_style_image_recolor_opa(word, LV_OPA_COVER, 0);
    lv_obj_set_pos(logo, (W - 138) / 2, H - 70);
    lv_obj_set_pos(word, (W - 138) / 2 + 42, H - 62);
    slide_in();
    settings_sync();
}
/* Refresh, then the spinner, then how it went for a moment, then Refresh again */
#define RESULT_MS 2500
static void result_read(lv_timer_t *t) { (void)t; settings_sync(); }
static void settings_sync(void) {
    if (!settings_value[0]) return;
    static bool asked, telling;
    static uint32_t told_at;
    bool loading = home->plan == PLAN_LOADING;
    w_put(settings_value[0], home->link == LINK_NO_WIFI ? "Not connected" : home->wifi);
    w_put(settings_value[1], home->hub_connected ? home->name : home->link == LINK_JOINING ? "Connecting" : "Not reachable");
    w_put(settings_value[2], loading ? "" : home->plan == PLAN_FAILED ? "Couldn't refresh" : "Up to date");
    w_put(settings_value[3], home->version);
    if (asked && !loading) {
        telling = true; told_at = lv_tick_get();
        lv_timer_set_repeat_count(lv_timer_create(result_read, RESULT_MS + 20, NULL), 1);
    }
    asked = loading;
    if (telling && lv_tick_elaps(told_at) > RESULT_MS) telling = false;
    w_tint(settings_value[2], home->plan == PLAN_FAILED ? 0xFF8A80 : C_MUTED);
    w_show(plan_key, !loading && !telling && home->hub_connected);
    w_show(settings_value[2], !loading && lv_obj_has_flag(plan_key, LV_OBJ_FLAG_HIDDEN));
    brand_busy(&plan_busy, lv_obj_get_parent(plan_key), 24, W - 2 * PAD - 32, 2 * 58 + 29, loading);
}

bool sheet_is_open(void) { return open; }
bool sheet_shows_settings(void) { return open && settings_value[0]; }
bool sheet_shows(const room_t *r) { return open && room == r; }
static void hidden(lv_anim_t *a) { (void)a; if (!open) lv_obj_add_flag(sheet, LV_OBJ_FLAG_HIDDEN); }
void sheet_close(void) {
    if (!open) return;
    open = false;
    w_anim(sheet, ax_x, lv_obj_get_x(sheet), PANEL_W, MS_MOVE - 40, 0, hidden);
    close_cb();
}
void sheet_create(lv_obj_t *parent, home_t *h, void (*on_closed)(void), void (*backlight)(int)) {
    home = h; close_cb = on_closed; light_cb = backlight;
    sheet = w_box(parent, PANEL_W, HEAD_H + 1, W, H, C_BG, 0);
    lv_obj_set_style_border_color(sheet, lv_color_hex(C_LINE), 0);
    lv_obj_set_style_border_width(sheet, 1, 0);
    lv_obj_set_style_border_side(sheet, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_HIDDEN);
}
