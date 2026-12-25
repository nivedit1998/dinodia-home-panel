/* The Dinodia mark, colours and waiting signs. Lines and arcs only, so each redraws just its own square. */
#include <stdlib.h>
#include "ui_int.h"
#define UNITS 640               /* the mark's own drawing units across */
#define COMET 11

uint32_t brand_color(int p) {
    p = p < 0 ? 0 : p > 100 ? 100 : p;
    return p < 50 ? mix(0x4AD6F5, 0x6C95FF, p * 2) : mix(0x6C95FF, 0xA06BFF, p * 2 - 100);
}

/* ---- the mark: it draws itself, then a light runs along its lines while busy ---- */
typedef struct { int drawn, comet; bool solid, busy; lv_obj_t *image; } mark_t;
static void ax_drawn(void *o, int32_t v) { ((mark_t *)lv_obj_get_user_data(o))->drawn = v; lv_obj_invalidate(o); }
static void ax_comet(void *o, int32_t v) { ((mark_t *)lv_obj_get_user_data(o))->comet = v; lv_obj_invalidate(o); }
static void mark_solid(lv_anim_t *a) {
    lv_obj_t *o = lv_obj_get_parent(a->var);
    mark_t *m = lv_obj_get_user_data(o);
    m->solid = true;
    lv_obj_invalidate(o);
    if (m->busy) w_loop(o, ax_comet, 0, art_trace_count + COMET * 3, 1900, false);
}
static void mark_drawn(lv_anim_t *a) { w_anim(((mark_t *)lv_obj_get_user_data(a->var))->image, ax_opa, 0, 255, 380, 0, mark_solid); }
static void mark_draw(lv_event_t *e) {
    lv_obj_t *o = lv_event_get_target(e);
    const mark_t *m = lv_obj_get_user_data(o);
    lv_layer_t *l = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    int last = m->solid ? 0 : art_trace_count * m->drawn / 1000;
    for (int i = 1; i < art_trace_count; i++) {
        trace_point_t p = art_trace[i - 1], q = art_trace[i];
        int behind = m->comet - i;
        bool lit = m->solid && m->busy && behind >= 0 && behind < COMET;
        if (!q.w || (!lit && i > last)) continue;
        lv_draw_line_dsc_t d;
        lv_draw_line_dsc_init(&d);
        d.p1.x = a.x1 + p.x * MARK / UNITS; d.p1.y = a.y1 + p.y * MARK / UNITS;
        d.p2.x = a.x1 + q.x * MARK / UNITS; d.p2.y = a.y1 + q.y * MARK / UNITS;
        d.width = q.w * MARK / UNITS;
        d.round_start = d.round_end = 1;
        d.color = lv_color_hex(lit ? 0xFFFFFF : brand_color((q.x + q.y) * 100 / 1180));
        if (lit) d.opa = (lv_opa_t)((COMET - behind) * 190 / COMET);
        lv_draw_line(l, &d);
    }
}
static void mark_gone(lv_event_t *e) { free(lv_obj_get_user_data(lv_event_get_target(e))); }
lv_obj_t *brand_mark(lv_obj_t *parent, int x, int y, bool draw_itself, bool busy) {
    lv_obj_t *o = w_box(parent, x, y, MARK, MARK, C_BG, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    mark_t *m = calloc(1, sizeof *m);
    m->busy = busy;
    lv_obj_set_user_data(o, m);
    lv_obj_add_event_cb(o, mark_draw, LV_EVENT_DRAW_POST, NULL);
    lv_obj_add_event_cb(o, mark_gone, LV_EVENT_DELETE, NULL);
    m->image = lv_image_create(o);
    lv_image_set_src(m->image, &art_mark);
    if (draw_itself) {
        lv_obj_set_style_opa(m->image, 0, 0);
        w_anim(o, ax_drawn, 0, 1000, 1050, 150, mark_drawn);
    } else {
        m->solid = true;
        if (busy) w_loop(o, ax_comet, 0, art_trace_count + COMET * 3, 1900, false);
    }
    return o;
}
lv_obj_t *brand_words(lv_obj_t *parent, int y) {
    lv_obj_t *o = lv_image_create(parent);
    lv_image_set_src(o, &art_words);
    lv_obj_set_style_image_recolor(o, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_style_image_recolor_opa(o, LV_OPA_COVER, 0);
    lv_obj_align(o, LV_ALIGN_TOP_MID, 0, y);
    return o;
}

/* ---- arcs in the brand colours ---- */
static void piece(lv_layer_t *l, const lv_area_t *a, int width, int from, int to, uint32_t c, lv_opa_t opa) {
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    int size = a->x2 - a->x1 + 1;
    d.center.x = a->x1 + size / 2; d.center.y = a->y1 + size / 2;
    d.radius = (uint16_t)(size / 2); d.width = width;
    d.start_angle = (from + 270) % 360; d.end_angle = (to + 270) % 360;
    if (to - from >= 360) { d.start_angle = 0; d.end_angle = 360; }
    d.color = lv_color_hex(c); d.opa = opa;
    lv_draw_arc(l, &d);
}
static void ax_turn(void *o, int32_t v) { lv_obj_set_user_data(o, (void *)(intptr_t)v); lv_obj_invalidate(o); }
static void spinner_draw(lv_event_t *e) {
    lv_obj_t *o = lv_event_get_target(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    int turn = (int)(intptr_t)lv_obj_get_user_data(o), width = (int)(intptr_t)lv_event_get_user_data(e);
    int seen = lv_obj_get_style_opa_recursive(o, 0);
    for (int i = 0; i < 12; i++)                        /* a tail that fades away behind the head */
        piece(lv_event_get_layer(e), &a, width, turn + i * 20, turn + i * 20 + 21, brand_color(i * 9), (lv_opa_t)((i + 1) * seen / 12));
}
lv_obj_t *brand_spinner(lv_obj_t *parent, int size, int width) {
    lv_obj_t *o = w_box(parent, 0, 0, size, size, C_BG, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(o, spinner_draw, LV_EVENT_DRAW_MAIN, (void *)(intptr_t)width);
    w_loop(o, ax_turn, 0, 360, 1150, false);
    return o;
}
void brand_ring_set(void *o, int32_t v) {
    if ((int32_t)(intptr_t)lv_obj_get_user_data(o) == v) return;
    lv_obj_set_user_data(o, (void *)(intptr_t)v);
    lv_obj_invalidate(o);
}
static void ring_draw(lv_event_t *e) {
    lv_obj_t *o = lv_event_get_target(e);
    lv_layer_t *l = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    int to = (int)(intptr_t)lv_obj_get_user_data(o) * 360 / 1000, width = (int)(intptr_t)lv_event_get_user_data(e);
    int seen = lv_obj_get_style_opa_recursive(o, 0);
    piece(l, &a, width, 0, 360, C_RAISED, (lv_opa_t)seen);
    for (int d = 0; d < to; d += 10)                    /* there and back, so the ends meet in the same colour */
        piece(l, &a, width, d, d + 11 < to ? d + 11 : to, brand_color(d < 180 ? d * 100 / 180 : (360 - d) * 100 / 180), (lv_opa_t)seen);
}
lv_obj_t *brand_ring(lv_obj_t *parent, int size, int width) {
    lv_obj_t *o = w_box(parent, 0, 0, size, size, C_BG, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(o, ring_draw, LV_EVENT_DRAW_MAIN, (void *)(intptr_t)width);
    return o;
}
lv_obj_t *brand_button(lv_obj_t *parent, const char *s, int x, int y, int w, int h) {
    lv_obj_t *o = w_button(parent, s, &inter_18b, x, y, w, h, 0x2F74F0);
    lv_obj_set_style_bg_grad_color(o, lv_color_hex(0x7A3FF2), 0);
    lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_HOR, 0);
    return o;
}
void brand_busy(lv_obj_t **slot, lv_obj_t *parent, int size, int cx, int cy, bool on) {
    if (on == (*slot != NULL)) return;
    if (!on) { lv_obj_delete(*slot); *slot = NULL; return; }
    *slot = brand_spinner(parent, size, size > 40 ? 3 : 2);
    lv_obj_set_pos(*slot, cx - size / 2, cy - size / 2);
    w_fade_in(*slot, 160, 280);
}
