/* The floor plan. Drawn from shapes every frame: flat fills and thin lines, no
 * bitmaps, so zooming stays sharp and only changed rooms are redrawn. */
#include <stdio.h>
#include <string.h>
#include "ui_int.h"

#define VIEW_Y (HEAD_H + 10)
#define VIEW_H PLAN_H
#define OPEN_W BESIDE_W
#define ZOOM 1000

static home_t *home;
static lv_obj_t *plan;
static void (*room_cb)(int);
static int floor_i, next_floor, selected = -1, highlighted = -1;
static int zoom, glow, shade = 100, slide;     /* animated: 0 to ZOOM, 0 to 100, 0 to 100, px */
static float scale;
/* What each room last showed. A room is redrawn only when this changes, and only that room. */
#define MAX_ROOMS MAX_AREAS
typedef struct { uint32_t seen; int glow, to, warm, appear, pop, bx, by; } cell_t;   /* glow 0 to 28, appear and pop 0 to 100; where its bulb is */
static cell_t cells[MAX_FLOORS][MAX_ROOMS];
static int veil = 100;          /* the room being drawn may still be arriving */
static bool changing;           /* between floors: taps would land on the wrong one */
static int ox, oy;
static int beat;                /* flames flicker on this */
#define ROOM    0x272A31        /* a room's floor */
#define UNLIT   0x10151E        /* a room this panel does not have, or one still arriving */
#define GLOW    72
static uint8_t glow_px[GLOW * GLOW];            /* the light around a bulb: made once, then only copied */
static lv_image_dsc_t glow_img = { .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = GLOW, .h = GLOW, .stride = GLOW },
    .data_size = sizeof glow_px, .data = glow_px };
static void glow_make(void) {
    for (int y = 0; y < GLOW; y++)
        for (int x = 0; x < GLOW; x++) {
            int dx = 2 * x - GLOW + 1, dy = 2 * y - GLOW + 1, far = (dx * dx + dy * dy) * 100 / (GLOW * GLOW);
            glow_px[y * GLOW + x] = far >= 100 ? 0 : (uint8_t)((100 - far) * (100 - far) * (100 - far) / 1000000.0 * 150);
        }
}

static floor_t none;
static floor_t *cur(void) { return floor_i < home->floor_count ? &home->floors[floor_i] : &none; }
static void measure(void) {
    int w = 1, h = 1;
    const floor_t *f = cur();
    for (int i = 0; i < f->wall_count; i++) {
        rect_t q = f->walls[i];
        if (q.x + q.w > w) w = q.x + q.w;
        if (q.y + q.h > h) h = q.y + q.h;
    }
    float wide = (float)PLAN_W / w, tall = (float)VIEW_H / h, small = (float)(OPEN_W - 32) / w;
    if (wide > tall) wide = tall;
    if (small > wide) small = wide;
    float t = (float)zoom / ZOOM;
    scale = wide + (small - wide) * t;
    float view = PANEL_W + (OPEN_W - PANEL_W) * t;
    ox = (int)((view - w * scale) / 2) + slide;
    oy = VIEW_Y + (int)((VIEW_H - h * scale) / 2);
}
static int sx(int x) { return ox + (int)(x * scale + 0.5f); }
static int sy(int y) { return oy + (int)(y * scale + 0.5f); }
static uint32_t ink(uint32_t c) { return mix(C_BG, veil < 100 ? mix(UNLIT, c, veil) : c, shade); }

static void fill(lv_layer_t *l, int x1, int y1, int x2, int y2, uint32_t c) {
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(ink(c));
    lv_area_t a = { x1, y1, x2 - 1, y2 - 1 };
    lv_draw_rect(l, &d, &a);
}
static void shine(lv_layer_t *l, int cx, int cy, uint32_t c, int percent) {
    lv_draw_image_dsc_t d; lv_draw_image_dsc_init(&d);
    d.src = &glow_img; d.recolor = lv_color_hex(c); d.recolor_opa = LV_OPA_COVER;
    d.opa = (lv_opa_t)(255 * percent / 100 * veil / 100 * shade / 100);
    lv_area_t a = { cx - GLOW / 2, cy - GLOW / 2, cx + GLOW / 2 - 1, cy + GLOW / 2 - 1 };
    lv_draw_image(l, &d, &a);
}
static void line(lv_layer_t *l, int x1, int y1, int x2, int y2, uint32_t c, int w) {
    lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(ink(c)); d.width = w; d.round_start = d.round_end = w > 2;
    d.p1.x = x1; d.p1.y = y1; d.p2.x = x2; d.p2.y = y2;
    lv_draw_line(l, &d);
}
static void arc(lv_layer_t *l, int x, int y, int r, int from, int to, uint32_t c, int w) {
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.color = lv_color_hex(ink(c)); d.width = w; d.center.x = x; d.center.y = y;
    d.radius = r; d.start_angle = from; d.end_angle = to;
    lv_draw_arc(l, &d);
}
/* a room's floor: a little light from above */
static void floor_fill(lv_layer_t *l, int x1, int y1, int x2, int y2, uint32_t c) {
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
#if SOFT
    d.bg_grad.dir = LV_GRAD_DIR_VER; d.bg_grad.stops_count = 2;
    d.bg_grad.stops[0] = (lv_gradient_stop_t){ .color = lv_color_hex(ink(mix(c, 0xFFFFFF, 5))), .opa = LV_OPA_COVER, .frac = 0 };
    d.bg_grad.stops[1] = (lv_gradient_stop_t){ .color = lv_color_hex(ink(mix(c, 0x000000, 14))), .opa = LV_OPA_COVER, .frac = 255 };
#else
    d.bg_color = lv_color_hex(ink(c));
#endif
    lv_area_t a = { x1, y1, x2 - 1, y2 - 1 };
    lv_draw_rect(l, &d, &a);
}
static void disc(lv_layer_t *l, int x, int y, int r, uint32_t c) {
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(ink(c)); d.radius = r;
    lv_area_t a = { x - r, y - r, x + r - 1, y + r - 1 };
    lv_draw_rect(l, &d, &a);
}
static void box(lv_layer_t *l, int x1, int y1, int x2, int y2, int radius, uint32_t c) {
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_TRANSP; d.border_color = lv_color_hex(ink(c)); d.border_width = 1; d.radius = radius;
    lv_area_t a = { x1, y1, x2, y2 };
    lv_draw_rect(l, &d, &a);
}
static void label(lv_layer_t *l, int cx, int y, const char *s, const lv_font_t *font, uint32_t c) {
    lv_point_t size;
    lv_text_get_size(&size, s, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_draw_label_dsc_t d; lv_draw_label_dsc_init(&d);
    d.font = font; d.color = lv_color_hex(ink(c)); d.text = s; d.text_local = 1;
    lv_area_t a = { cx - size.x / 2, y, cx - size.x / 2 + size.x, y + size.y };
    lv_draw_label(l, &d, &a);
}

#define ICON 44                 /* the bulb or flame, and the space under it */
/* A lit room takes on a little of the light's own brightness and warmth; the open room is blue. */
static uint32_t room_color(const room_t *r, int i) {
    if (!r->shown) return UNLIT;
    const cell_t *q = &cells[floor_i][i];
    uint32_t c = mix(UNLIT, mix(ROOM, mix(0xFFE9C8, 0xFF9A30, q->warm), q->glow * 2 / 3), q->appear);
    return i == highlighted ? mix(c, 0x1B3F6E, glow * 85 / 100) : c;
}
static bool in_hidden_room(const floor_t *f, shape_t s) {
    int x = s.a, y = s.b;
    if (s.kind == SHAPE_LINE) { x = (s.a + s.c) / 2; y = (s.b + s.d) / 2; }
    else if (s.kind != SHAPE_CIRCLE) { x += s.c / 2; y += s.d / 2; }
    for (int i = 0; i < f->room_count; i++)
        for (int a = 0; a < f->rooms[i].areas && !f->rooms[i].shown; a++) {
            rect_t q = f->rooms[i].area[a];
            if (x >= q.x && x < q.x + q.w && y >= q.y && y < q.y + q.h) return true;
        }
    return false;
}

/* floor colour of the room a door swings into */
static uint32_t color_at(const floor_t *f, int x, int y) {
    for (int i = 0; i < f->room_count; i++)
        for (int a = 0; a < f->rooms[i].areas; a++) {
            rect_t q = f->rooms[i].area[a];
            if (x >= q.x && x < q.x + q.w && y >= q.y && y < q.y + q.h) return room_color(&f->rooms[i], i);
        }
    return ROOM;
}

#define NAME_MAX_BYTES 200
/* room for a centred name inside the part of the room it sits in */
static int room_width(const room_t *r) {
    for (int a = 0; a < r->areas; a++) {
        rect_t q = r->area[a];
        int left = r->label.x - q.x, right = q.x + q.w - r->label.x;
        if (left > 0 && right > 0 && r->label.y >= q.y && r->label.y < q.y + q.h)
            return (int)((left < right ? left : right) * 2 * scale) - 12;
    }
    return 100;
}
/* names come from the Hub and may be long: shorten without splitting a character */
static void fit(char *out, const char *name, const lv_font_t *font, int width) {
    size_t n = strlen(name);
    if (n > NAME_MAX_BYTES - 4) n = NAME_MAX_BYTES - 4;
    bool cut = n < strlen(name);
    for (;;) {
        while (n && ((unsigned char)name[n] & 0xC0) == 0x80) n--;
        memcpy(out, name, n);
        strcpy(out + n, cut ? "..." : "");
        if (!n || lv_text_get_width(out, (uint32_t)strlen(out), font, 0) <= width) return;
        n--; cut = true;
    }
}

static void draw(lv_event_t *e) {
    lv_layer_t *l = lv_event_get_layer(e);
    const floor_t *f = cur();
    const uint32_t wall = 0xC3C6D3, thin = 0x8E95A5;
    measure();
    for (int i = 0; i < f->room_count; i++)
        for (int a = 0; a < f->rooms[i].areas; a++) {
            rect_t q = f->rooms[i].area[a];
            floor_fill(l, sx(q.x), sy(q.y), sx(q.x + q.w), sy(q.y + q.h), room_color(&f->rooms[i], i));
        }
    for (int i = 0; i < f->furniture_count; i++) {
        shape_t s = f->furniture[i];
        if (in_hidden_room(f, s)) continue;
        if (s.kind == SHAPE_LINE) line(l, sx(s.a), sy(s.b), sx(s.c), sy(s.d), thin, 1);
        else if (s.kind == SHAPE_CIRCLE) arc(l, sx(s.a), sy(s.b), (int)(s.c * scale), 0, 360, thin, 1);
        else box(l, sx(s.a), sy(s.b), sx(s.a + s.c), sy(s.b + s.d), s.kind == SHAPE_ROUND ? 6 : 1, thin);
    }
    for (int i = 0; i < f->wall_count; i++) {
        rect_t q = f->walls[i];
        fill(l, sx(q.x), sy(q.y), sx(q.x + q.w), sy(q.y + q.h), wall);
    }
    for (int i = 0; i < f->window_count; i++) {
        rect_t q = f->windows[i];
        int x1 = sx(q.x), y1 = sy(q.y), x2 = sx(q.x + q.w), y2 = sy(q.y + q.h);
        fill(l, x1, y1, x2, y2, C_BG);
        bool flat = q.w > q.h;
        for (int k = 0; k < 3; k++) {
            int p = flat ? y1 + (y2 - y1 - 1) * k / 2 : x1 + (x2 - x1 - 1) * k / 2;
            if (flat) fill(l, x1, p, x2, p + 1, 0xC3C6D3); else fill(l, p, y1, p + 1, y2, 0xC3C6D3);
        }
    }
    for (int i = 0; i < f->door_count; i++) {
        door_t d = f->doors[i];
        int r = (int)(d.r * scale), x = sx(d.hx), y = sy(d.hy), t = (int)(6 * scale) + 1;
        uint32_t c = color_at(f, d.hx + (d.from == 180 ? -20 : 20), d.hy + (d.from == 0 ? 20 : -20));
        if (d.from == 180) { fill(l, x - t, y - r, x + t + 3, y, c); line(l, x, y, x - r, y, wall, 2); }
        else if (d.from == 0) { fill(l, x - t, y, x + t, y + r, c); line(l, x, y, x + r, y, wall, 2); }
        else { fill(l, x, y - t, x + r, y + t, c); line(l, x, y, x, y - r, wall, 2); }
        arc(l, x, y, r, d.from, d.to, thin, 1);
    }
    bool small = zoom > ZOOM / 2;
    for (int i = 0; i < f->room_count; i++) {
        const room_t *r = &f->rooms[i];
        if (!r->shown || cells[floor_i][i].appear < 5) continue;
        veil = cells[floor_i][i].appear;
        int cx = sx(r->label.x), cy = sy(r->label.y), tall = (int)(r->area[0].h * scale);     /* a low room shows less */
        const heat_t *h = tall > 62 ? room_heat(r) : NULL;
        bool warm = h && h->has_temp, lit = room_light_on(r), bulb = tall >= 92 && (lit || room_has_light(r)), flame = tall >= 92 && (room_boiler_on(r) || room_calling(r));
        /* the icon, the name, then the temperature, centred together */
        char name[NAME_MAX_BYTES];
        int room_for = room_width(r), name_h = small ? 20 : 24;
        const lv_font_t *font = small || lv_text_get_width(r->name, (uint32_t)strlen(r->name), &inter_18b, 0) > room_for ? &inter_15 : &inter_18b;
        int y = cy - (name_h + (warm ? 22 : 0) + (bulb || flame ? ICON : 0)) / 2;
        if (bulb || flame) {
            int bx = cx - (flame && bulb ? 24 : 0), fx = cx + (flame && bulb ? 24 : 0), iy = y + 19;
            cell_t *q = &cells[floor_i][i];
            uint32_t under = room_color(r, i);
            q->bx = q->by = 0;
            if (bulb) {                                  /* a button: tap it to switch the room's lights */
                bool on = lit && home->hub_connected;
                int grow = q->pop && q->pop < 100 ? lv_trigo_sin((int16_t)(q->pop * 180 / 100)) * 4 / 32768 : 0;
                q->bx = bx; q->by = iy;
                if (on) shine(l, bx, iy, mix(0xFFE9A8, 0xFFB638, q->warm), 60 + q->glow);
                if (q->pop && q->pop < 100) arc(l, bx, iy, 19 + q->pop * 15 / 100, 0, 360, mix(on ? C_YELLOW : C_MUTED, under, q->pop), 2);
                disc(l, bx, iy, 18 + grow, on ? mix(0xFFE27A, 0xFFC24A, q->warm) : mix(under, 0xFFFFFF, 13));
                label(l, bx, iy - 11, on ? I_BULB_ON : I_BULB, &icons_22, on ? 0x3A2A00 : 0xC2C8D4);
            }
            if (flame) {
                static const signed char lift[6] = { 0, -1, -2, -1, 0, -1 };
                int k = (beat + i * 2) % 6;
                disc(l, fx, iy, 18, mix(under, C_ORANGE, 20));
                label(l, fx, iy - 11 + (home->hub_connected ? lift[k] : 0), I_FLAME, &icons_22, home->hub_connected ? mix(0xFF8A00, 0xFFC04A, k < 3 ? k * 40 : (6 - k) * 35) : C_MUTED);
            }
            y += ICON;
        }
        fit(name, r->name, font, room_for);
        label(l, cx, y, name, font, C_TEXT);
        if (warm) {
            char t[16];
            snprintf(t, sizeof t, "%.1f°", (double)h->temp);
            label(l, cx, y + name_h, t, small ? &inter_15 : &inter_18, heat_stale(home, h) ? C_MUTED : room_calling(r) ? 0xFFB54D : 0xD5D9E2);
        }
    }
    veil = 100;
    if (highlighted >= 0 && highlighted < f->room_count && glow) {
        const room_t *r = &f->rooms[highlighted];
        for (int i = 0; i < r->points; i++) {
            point_t a = r->outline[i], b = r->outline[(i + 1) % r->points];
            line(l, sx(a.x), sy(a.y), sx(b.x), sy(b.y), mix(wall, C_BLUE, glow), 4);
        }
    }
}

static void room_dirty(int i) {
    const room_t *r = &cur()->rooms[i];
    measure();
    for (int a = 0; a < r->areas; a++) {
        rect_t q = r->area[a];
        lv_area_t z = { sx(q.x) - 10, sy(q.y) - 10, sx(q.x + q.w) + 10, sy(q.y + q.h) + 10 };   /* walls and doors too */
        lv_obj_invalidate_area(plan, &z);
    }
}
static void cell_dirty(cell_t *q) {
    int at = (int)(q - &cells[0][0]);
    if (at / MAX_ROOMS == floor_i) room_dirty(at % MAX_ROOMS);
}
static void ax_cell(void *o, int32_t v) { ((cell_t *)o)->glow = v; cell_dirty(o); }
static void ax_appear(void *o, int32_t v) { ((cell_t *)o)->appear = v; cell_dirty(o); }
static void ax_pop(void *o, int32_t v) { ((cell_t *)o)->pop = v; cell_dirty(o); }
static uint32_t add(uint32_t h, int v) { return (h ^ (uint32_t)v) * 16777619u; }
static uint32_t look(const room_t *r) {
    uint32_t h = 2166136261u;
    for (const char *c = r->name; *c; c++) h = add(h, *c);
    const heat_t *t = room_heat(r);
    h = add(add(add(h, r->shown), home->hub_connected), room_light_on(r) + 2 * room_boiler_on(r) + 4 * room_calling(r) + 8 * room_has_light(r));
    return t && t->has_temp ? add(add(h, (int)(t->temp * 10)), heat_stale(home, t)) : h;
}

static void ax_zoom(void *o, int32_t v) { zoom = v; lv_obj_invalidate(o); }
static void ax_glow(void *o, int32_t v) { glow = v; lv_obj_invalidate(o); }
static void ax_shade(void *o, int32_t v) { shade = v; slide = (100 - v) / 4 * (next_floor > floor_i ? -1 : 1); lv_obj_invalidate(o); }

static void tapped(lv_event_t *e) {
    (void)e;
    if (changing) return;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    measure();
    for (int i = 0; i < cur()->room_count && i < MAX_ROOMS; i++) {
        const cell_t *q = &cells[floor_i][i];
        room_t *r = &cur()->rooms[i];
        if (!q->by || !r->shown || LV_ABS(p.x - q->bx) > 26 || LV_ABS(p.y - q->by) > 24 || !room_has_light(r)) continue;
        if (home->hub_connected) { set_lights(home, r, !room_light_on(r)); sheet_sync(); plan_refresh(); }
        return;
    }
    room_cb(room_at(cur(), (int)((p.x - ox) / scale), (int)((p.y - oy) / scale)));
}

/* Only the flames are drawn again, a few times a second, and only while something is heating. */
static void flicker(lv_timer_t *t) {
    (void)t;
    if (!home->hub_connected || changing || lv_display_get_inactive_time(NULL) > 60000) return;
    beat++;
    for (int i = 0; i < cur()->room_count && i < MAX_ROOMS; i++) {
        const room_t *r = &cur()->rooms[i];
        const cell_t *q = &cells[floor_i][i];
        if (!r->shown || q->appear < 100 || !(room_boiler_on(r) || room_calling(r))) continue;
        int cx = sx(r->label.x) + (room_light_on(r) || room_has_light(r) ? 24 : 0), cy = sy(r->label.y);
        lv_area_t z = { cx - 19, cy - 48, cx + 19, cy + 12 };
        lv_obj_invalidate_area(plan, &z);
    }
}

lv_obj_t *plan_create(lv_obj_t *parent, home_t *h, void (*on_room)(int)) {
    home = h; room_cb = on_room;
    glow_make();
    for (int i = 0; i < MAX_FLOORS * MAX_ROOMS; i++) (&cells[0][0])[i] = (cell_t){ .warm = 50, .appear = 100 };
    plan = w_box(parent, 0, VIEW_Y - 4, PANEL_W, VIEW_H + 8, C_BG, 0);
    lv_obj_set_style_bg_opa(plan, LV_OPA_TRANSP, 0);      /* the page behind is this colour already: painting it twice costs the board a third of a frame */
    lv_obj_add_flag(plan, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(plan, draw, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_add_event_cb(plan, tapped, LV_EVENT_CLICKED, NULL);
    lv_timer_create(flicker, 130, NULL);
    return plan;
}
void plan_select(int room) {
    selected = room;
    if (room >= 0) highlighted = room;
    w_anim(plan, ax_glow, room >= 0 ? 30 : glow, room >= 0 ? 100 : 0, MS_FAST, 0, NULL);
    plan_zoom(room >= 0);
}
void plan_zoom(bool in) {
    int to = in ? ZOOM : 0;
    if (zoom != to) w_anim(plan, ax_zoom, zoom, to, MS_MOVE, 0, NULL);
}
static void faded_out(lv_anim_t *a) {
    (void)a;
    int old = floor_i;
    floor_i = next_floor; highlighted = selected = -1; glow = 0;
    changing = false;            /* it can be tapped as it arrives */
    next_floor = old;            /* the new floor arrives from the other side */
    w_anim(plan, ax_shade, 0, 100, MS_FAST + 60, 0, NULL);
}
void plan_floor(int floor, bool animate) {
    if (!animate) { floor_i = next_floor = floor; lv_obj_invalidate(plan); return; }
    next_floor = floor;
    changing = true;
    w_anim(plan, ax_shade, shade, 0, 110, 0, faded_out);
}
/* a different plan: nothing on the old one may still be moving */
void plan_replaced(int floor) {
    lv_anim_delete(plan, NULL);
    for (int i = 0; i < MAX_FLOORS * MAX_ROOMS; i++) {
        lv_anim_delete(&(&cells[0][0])[i], NULL);
        (&cells[0][0])[i] = (cell_t){ .warm = 50, .appear = 100 };
    }
    floor_i = next_floor = floor; highlighted = selected = -1;
    zoom = glow = slide = 0; shade = 100; changing = false;
    plan_refresh();
    lv_obj_invalidate(plan);
}
/* the walls first, then the rooms one after another */
void plan_reveal(void) {
    next_floor = floor_i;
    plan_refresh();
    w_anim(plan, ax_shade, 0, 100, 420, 0, NULL);
    for (int i = 0; i < cur()->room_count && i < MAX_ROOMS; i++) {
        cells[floor_i][i].appear = 0;
        w_anim(&cells[floor_i][i], ax_appear, 0, 100, 380, 260 + i * 90, NULL);
    }
}
void plan_refresh(void) {
    for (int f = 0; f < home->floor_count && f < MAX_FLOORS; f++)
        for (int i = 0; i < home->floors[f].room_count && i < MAX_ROOMS; i++) {
            const room_t *r = &home->floors[f].rooms[i];
            cell_t *q = &cells[f][i];
            int level = room_light_level(r), to = level ? 8 + level / 5 : 0, warm = q->warm;
            for (int k = 0; level && k < r->device_count; k++) {
                const device_t *d = &r->devices[k];
                if (d->on && d->kind <= DEVICE_LAMP && d->warmth != NONE) { warm = d->warmth; break; }
            }
            uint32_t now = look(r);
            bool dirty = now != q->seen || warm != q->warm;
            bool first = !q->seen;
            q->seen = now; q->warm = warm;
            if (to != q->to) {
                if (!q->to != !to && f == floor_i && !first) w_anim(q, ax_pop, 1, 100, 520, 0, NULL);
                q->to = to;
                if (f == floor_i && !first) w_anim(q, ax_cell, q->glow, to, 260, 0, NULL);
                else { lv_anim_delete(q, ax_cell); q->glow = to; }
            }
            if (dirty && f == floor_i) room_dirty(i);
        }
}
