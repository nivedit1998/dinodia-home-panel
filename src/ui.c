#include <stdio.h>
#include "lvgl.h"
#include "ui.h"

#define BG      0x161a22
#define ROOM    0x2a2e37
#define PRIVATE 0x1b1f27
#define WALL    0xc3c7cf
#define LINE    0x9aa0ab
#define TEXT    0xffffff
#define MUTED   0xaab0bb
#define BLUE    0x2f8cff
#define BULB    0xffd54a
#define HEADER_H 62
#define DRAWER_W 310
#define PLAN_W 894
#define PLAN_H 332

static home_t *home;
static int floor_index, selected = -1;
static float scale;
static int ox, oy;                 /* plan origin on screen */

static int sx(int x) { return ox + (int)(x * scale + 0.5f); }
static int sy(int y) { return oy + (int)(y * scale + 0.5f); }

static void fill(lv_layer_t *l, int x1, int y1, int x2, int y2, uint32_t color, int radius, lv_opa_t opa) {
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(color); d.bg_opa = opa; d.radius = radius;
    lv_area_t a = { x1, y1, x2 - 1, y2 - 1 };
    lv_draw_rect(l, &d, &a);
}
static void line(lv_layer_t *l, int x1, int y1, int x2, int y2, uint32_t color, int width) {
    lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(color); d.width = width; d.round_start = d.round_end = 1;
    d.p1.x = x1; d.p1.y = y1; d.p2.x = x2; d.p2.y = y2;
    lv_draw_line(l, &d);
}
static void arc(lv_layer_t *l, int x, int y, int r, int from, int to, uint32_t color, int width) {
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.color = lv_color_hex(color); d.width = width; d.center.x = x; d.center.y = y;
    d.radius = r; d.start_angle = from; d.end_angle = to;
    lv_draw_arc(l, &d);
}
static void box(lv_layer_t *l, int x1, int y1, int x2, int y2, int radius) {
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_TRANSP; d.border_color = lv_color_hex(LINE); d.border_width = 1; d.radius = radius;
    lv_area_t a = { x1, y1, x2, y2 };
    lv_draw_rect(l, &d, &a);
}
static void bulb(lv_layer_t *l, int x, int y, bool on) {
    if (on) fill(l, x - 15, y - 15, x + 15, y + 15, BULB, LV_RADIUS_CIRCLE, LV_OPA_20);
    fill(l, x - 8, y - 10, x + 8, y + 6, on ? BULB : 0x6b7180, LV_RADIUS_CIRCLE, LV_OPA_COVER);
    fill(l, x - 4, y + 6, x + 4, y + 11, on ? BULB : 0x6b7180, 2, LV_OPA_COVER);
}

static void draw_plan(lv_event_t *e) {
    lv_layer_t *l = lv_event_get_layer(e);
    const floor_t *f = &home->floors[floor_index];

    for (int i = 0; i < f->room_count; i++) {
        const room_t *r = &f->rooms[i];
        uint32_t c = !r->shown ? PRIVATE : (i == selected ? 0x1f3a5f : ROOM);
        for (int a = 0; a < r->areas; a++) {
            rect_t q = r->area[a];
            fill(l, sx(q.x), sy(q.y), sx(q.x + q.w), sy(q.y + q.h), c, 0, LV_OPA_COVER);
        }
    }
    for (int i = 0; i < f->furniture_count; i++) {
        shape_t s = f->furniture[i];
        if (s.kind == SHAPE_LINE) line(l, sx(s.a), sy(s.b), sx(s.c), sy(s.d), LINE, 1);
        else if (s.kind == SHAPE_CIRCLE) arc(l, sx(s.a), sy(s.b), (int)(s.c * scale), 0, 360, LINE, 1);
        else box(l, sx(s.a), sy(s.b), sx(s.a + s.c), sy(s.b + s.d), s.kind == SHAPE_ROUND ? 6 : 0);
    }
    for (int i = 0; i < f->wall_count; i++) {
        rect_t q = f->walls[i];
        fill(l, sx(q.x), sy(q.y), sx(q.x + q.w), sy(q.y + q.h), WALL, 0, LV_OPA_COVER);
    }
    for (int i = 0; i < f->window_count; i++) {
        rect_t q = f->windows[i];
        int x1 = sx(q.x), y1 = sy(q.y), x2 = sx(q.x + q.w), y2 = sy(q.y + q.h);
        fill(l, x1, y1, x2, y2, BG, 0, LV_OPA_COVER);
        if (q.w > q.h) { line(l, x1, y1 + 1, x2, y1 + 1, TEXT, 2); line(l, x1, (y1 + y2) / 2, x2, (y1 + y2) / 2, TEXT, 1); line(l, x1, y2 - 1, x2, y2 - 1, TEXT, 2); }
        else           { line(l, x1 + 1, y1, x1 + 1, y2, TEXT, 2); line(l, (x1 + x2) / 2, y1, (x1 + x2) / 2, y2, TEXT, 1); line(l, x2 - 1, y1, x2 - 1, y2, TEXT, 2); }
    }
    for (int i = 0; i < f->door_count; i++) {
        door_t d = f->doors[i];
        int r = (int)(d.r * scale), x = sx(d.hx), y = sy(d.hy), t = (int)(6 * scale) + 1;
        /* cut the opening out of the wall */
        if (d.from == 180) fill(l, x - t, y - r, x + t + 3, y, ROOM, 0, LV_OPA_COVER);
        else if (d.from == 0) fill(l, x - t, y, x + t, y + r, ROOM, 0, LV_OPA_COVER);
        else fill(l, x, y - t, x + r, y + t, ROOM, 0, LV_OPA_COVER);
        arc(l, x, y, r, d.from, d.to, TEXT, 2);
        int leaf = d.from == 0 ? 0 : d.from;   /* the open door itself */
        if (leaf == 180) line(l, x, y, x - r, y, TEXT, 2);
        else if (leaf == 270) line(l, x, y, x, y - r, TEXT, 2);
        else line(l, x, y, x + r, y, TEXT, 2);
    }
    for (int i = 0; i < f->room_count; i++) {
        const room_t *r = &f->rooms[i];
        if (!r->shown) continue;
        if (r->device_count) bulb(l, sx(r->label.x), sy(r->label.y) - 30, room_light_on(r));
    }
    if (selected >= 0) {
        const room_t *r = &f->rooms[selected];
        for (int i = 0; i < r->points; i++) {
            point_t a = r->outline[i], b = r->outline[(i + 1) % r->points];
            line(l, sx(a.x), sy(a.y), sx(b.x), sy(b.y), BLUE, 4);
        }
    }
}

static void redraw(void *unused) { (void)unused; ui_refresh(); }
static void later(void) { lv_async_call(redraw, NULL); }   /* never delete a widget inside its own event */

static void on_plan_tap(lv_event_t *e) {
    (void)e;
    lv_point_t p; lv_indev_get_point(lv_indev_active(), &p);
    selected = room_at(&home->floors[floor_index], (int)((p.x - ox) / scale), (int)((p.y - oy) / scale));
    later();
}
static void on_close(lv_event_t *e) { (void)e; selected = -1; later(); }
static void on_floor(lv_event_t *e) { floor_index = (int)(intptr_t)lv_event_get_user_data(e); selected = -1; later(); }
static void on_switch(lv_event_t *e) {
    toggle_device(home, &home->floors[floor_index].rooms[selected], (int)(intptr_t)lv_event_get_user_data(e));
    later();
}
static void on_step(lv_event_t *e) {
    change_target(home, &home->floors[floor_index].rooms[selected], (int)(intptr_t)lv_event_get_user_data(e));
    later();
}

static lv_obj_t *panel(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y); lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}
static lv_obj_t *text(lv_obj_t *parent, const char *s, const lv_font_t *font, uint32_t color) {
    lv_obj_t *o = lv_label_create(parent);
    lv_label_set_text(o, s);
    lv_obj_set_style_text_font(o, font, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(color), 0);
    return o;
}
static lv_obj_t *button(lv_obj_t *parent, const char *s, int x, int y, int w, int h, uint32_t color) {
    lv_obj_t *o = panel(parent, x, y, w, h, color);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(o, 10, 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(0x4a505c), 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(0x5a6170), LV_STATE_PRESSED);
    lv_obj_center(text(o, s, &lv_font_montserrat_20, TEXT));
    return o;
}

static void draw_drawer(lv_obj_t *screen, room_t *r) {
    lv_obj_t *d = panel(screen, PANEL_W - DRAWER_W, HEADER_H, DRAWER_W, PANEL_H - HEADER_H, 0x1b2029);
    lv_obj_add_flag(d, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(text(d, r->name, &lv_font_montserrat_24, TEXT), 16, 18);
    lv_obj_t *x = button(d, LV_SYMBOL_CLOSE, DRAWER_W - 60, 8, 48, 48, 0x1b2029);
    lv_obj_set_style_border_width(x, 0, 0);
    lv_obj_add_event_cb(x, on_close, LV_EVENT_CLICKED, NULL);

    int y = 66;
    for (int i = 0; i < r->device_count; i++, y += 70) {
        lv_obj_t *row = panel(d, 14, y, DRAWER_W - 28, 60, 0x252b36);
        lv_obj_set_style_radius(row, 12, 0);
        lv_obj_set_pos(text(row, r->devices[i].name, &lv_font_montserrat_16, TEXT), 16, 21);
        lv_obj_t *sw = lv_switch_create(row);
        lv_obj_set_size(sw, 66, 34); lv_obj_set_pos(sw, DRAWER_W - 28 - 80, 13);
        lv_obj_set_style_bg_color(sw, lv_color_hex(BLUE), LV_PART_INDICATOR | LV_STATE_CHECKED);
        if (r->devices[i].on) lv_obj_add_state(sw, LV_STATE_CHECKED);
        if (!home->hub_connected) lv_obj_add_state(sw, LV_STATE_DISABLED);
        lv_obj_add_event_cb(sw, on_switch, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);
    }
    if (!r->heating) return;

    lv_obj_t *card = panel(d, 14, y, DRAWER_W - 28, 176, 0x252b36);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_pos(text(card, "Heating", &lv_font_montserrat_20, TEXT), 16, 14);
    char buf[24];
    lv_obj_set_pos(text(card, "Room", &lv_font_montserrat_14, MUTED), 40, 48);
    lv_obj_set_pos(text(card, "Target", &lv_font_montserrat_14, MUTED), 180, 48);
    snprintf(buf, sizeof buf, "%.1f\xC2\xB0""C", (double)r->temp);
    lv_obj_set_pos(text(card, buf, &lv_font_montserrat_24, TEXT), 30, 70);
    snprintf(buf, sizeof buf, "%d\xC2\xB0""C", r->target);
    lv_obj_set_pos(text(card, buf, &lv_font_montserrat_24, TEXT), 180, 70);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = button(card, i ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS, 16 + i * 132, 110, 118, 52, 0x323946);
        lv_obj_add_event_cb(b, on_step, LV_EVENT_CLICKED, (void *)(intptr_t)(i ? 1 : -1));
        if (!home->hub_connected) { lv_obj_add_state(b, LV_STATE_DISABLED); lv_obj_set_style_opa(b, LV_OPA_40, 0); }
    }
}

void ui_refresh(void) {
    lv_obj_t *screen = lv_screen_active();
    lv_obj_clean(screen);
    lv_obj_set_style_bg_color(screen, lv_color_hex(BG), 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    floor_t *f = &home->floors[floor_index];

    int width = selected >= 0 ? PANEL_W - DRAWER_W : PANEL_W;
    float fit_w = (float)(width - 36) / PLAN_W, fit_h = (float)(PANEL_H - HEADER_H - 100) / PLAN_H;
    scale = fit_w < fit_h ? fit_w : fit_h;
    int plan_w = 0;   /* floors differ in width: centre each on its own walls */
    for (int i = 0; i < f->wall_count; i++)
        if (f->walls[i].x + f->walls[i].w > plan_w) plan_w = f->walls[i].x + f->walls[i].w;
    ox = (width - (int)(plan_w * scale)) / 2;
    oy = HEADER_H + (PANEL_H - HEADER_H - 76 - (int)(PLAN_H * scale)) / 2;

    lv_obj_t *plan = panel(screen, 0, HEADER_H, width, PANEL_H - HEADER_H, BG);
    lv_obj_set_style_bg_opa(plan, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(plan, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(plan, draw_plan, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(plan, on_plan_tap, LV_EVENT_CLICKED, NULL);

    const lv_font_t *name_font = selected >= 0 ? &lv_font_montserrat_16 : &lv_font_montserrat_20;
    for (int i = 0; i < f->room_count; i++) {
        const room_t *r = &f->rooms[i];
        if (!r->shown) continue;
        lv_obj_t *n = text(screen, r->name, name_font, TEXT);
        lv_obj_update_layout(n);
        lv_obj_set_pos(n, sx(r->label.x) - lv_obj_get_width(n) / 2, sy(r->label.y) - 14);
        if (!r->heating) continue;
        char buf[16]; snprintf(buf, sizeof buf, "%.1f\xC2\xB0", (double)r->temp);
        lv_obj_t *t = text(screen, buf, &lv_font_montserrat_16, MUTED);
        lv_obj_update_layout(t);
        lv_obj_set_pos(t, sx(r->label.x) - lv_obj_get_width(t) / 2, sy(r->label.y) + 10);
    }

    lv_obj_t *head = panel(screen, 0, 0, PANEL_W, HEADER_H, BG);
    lv_obj_set_style_border_side(head, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(head, 1, 0);
    lv_obj_set_style_border_color(head, lv_color_hex(0x323844), 0);
    lv_obj_t *brand = text(head, "DINODIA", &lv_font_montserrat_20, TEXT);
    lv_obj_set_style_text_letter_space(brand, 2, 0);
    lv_obj_align(brand, LV_ALIGN_LEFT_MID, 28, 0);
    lv_obj_align(text(head, f->name, &lv_font_montserrat_20, TEXT), LV_ALIGN_CENTER, 0, 0);
    lv_obj_t *status = text(head, home->hub_connected ? "Hub connected" : "Hub not reachable", &lv_font_montserrat_16, TEXT);
    lv_obj_align(status, LV_ALIGN_RIGHT_MID, -28, 0);
    lv_obj_t *dot = panel(head, 0, 0, 12, 12, home->hub_connected ? 0x4cd964 : 0xff6b5a);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_align_to(dot, status, LV_ALIGN_OUT_LEFT_MID, -10, 0);

    int sw_x = (width - 2 * 170) / 2;
    for (int i = 0; i < home->floor_count; i++) {
        lv_obj_t *b = button(screen, home->floors[i].name, sw_x + i * 170, PANEL_H - 62, 166, 48,
                             i == floor_index ? 0x3a404c : 0x1b2029);
        lv_obj_add_event_cb(b, on_floor, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    if (selected >= 0) draw_drawer(screen, &f->rooms[selected]);
}

void ui_init(home_t *h) { home = h; ui_refresh(); }
