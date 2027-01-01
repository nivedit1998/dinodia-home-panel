#include <string.h>
#include "ui_int.h"

uint32_t mix(uint32_t a, uint32_t b, int p) {
    uint32_t out = 0;
    for (int s = 0; s <= 16; s += 8) {
        int x = (a >> s) & 255, y = (b >> s) & 255;
        out |= (uint32_t)(x + (y - x) * p / 100) << s;
    }
    return out;
}

lv_obj_t *w_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t *w_card(lv_obj_t *parent, int x, int y, int w, int h) {
    lv_obj_t *o = w_box(parent, x, y, w, h, 0x202632, 16);
#if SOFT
    lv_obj_set_style_bg_grad_color(o, lv_color_hex(0x171C26), 0);
    lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
#else
    lv_obj_set_style_bg_color(o, lv_color_hex(0x1B212C), 0);
#endif
    lv_obj_set_style_border_color(o, lv_color_hex(0x343C4A), 0);
    lv_obj_set_style_border_width(o, 1, 0);
    return o;
}

lv_obj_t *w_text(lv_obj_t *parent, const char *s, const lv_font_t *font, uint32_t color) {
    lv_obj_t *o = lv_label_create(parent);
    lv_label_set_text(o, s);
    lv_obj_set_style_text_font(o, font, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(color), 0);
    return o;
}

/* Press feedback: shrink a few pixels and brighten. Redraws only the button. */
void w_tap(lv_obj_t *o, lv_event_cb_t cb, void *data) {
    static const lv_style_prop_t props[] = { LV_STYLE_TRANSFORM_WIDTH, LV_STYLE_TRANSFORM_HEIGHT, 0 };
    static lv_style_transition_dsc_t press;
    static bool ready;
    if (!ready) { lv_style_transition_dsc_init(&press, props, lv_anim_path_ease_out, 90, 0, NULL); ready = true; }
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_transition(o, &press, LV_STATE_PRESSED);
    lv_obj_set_style_transition(o, &press, 0);
    lv_obj_set_style_transform_width(o, -3, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(o, -3, LV_STATE_PRESSED);
    lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, data);     /* a slow press counts too */
}

lv_obj_t *w_button(lv_obj_t *parent, const char *s, const lv_font_t *font, int x, int y, int w, int h, uint32_t color) {
    lv_obj_t *o = w_box(parent, x, y, w, h, color, h / 2);
    lv_obj_center(w_text(o, s, font, C_TEXT));
    return o;
}

void w_enable(lv_obj_t *o, bool on) {
    if (on == lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE) && lv_obj_get_style_opa(o, 0) == (on ? LV_OPA_COVER : LV_OPA_40)) return;
    if (on) lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE); else lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_opa(o, on ? LV_OPA_COVER : LV_OPA_40, 0);
}

void w_anim(void *o, lv_anim_exec_xcb_t exec, int from, int to, int ms, int delay, lv_anim_completed_cb_t done) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    if (done) lv_anim_set_completed_cb(&a, done);
    lv_anim_start(&a);
}
void ax_x(void *o, int32_t v) { lv_obj_set_x(o, v); }
void ax_y(void *o, int32_t v) { lv_obj_set_y(o, v); }
void ax_opa(void *o, int32_t v) { lv_obj_set_style_opa(o, (lv_opa_t)v, 0); }
void w_delete_done(lv_anim_t *a) { lv_obj_delete_async(a->var); }

void w_put(lv_obj_t *l, const char *s) { if (strcmp(lv_label_get_text(l), s)) lv_label_set_text(l, s); }
void w_tint(lv_obj_t *l, uint32_t c) {
    lv_color_t to = lv_color_hex(c);
    if (!lv_color_eq(lv_obj_get_style_text_color(l, 0), to)) lv_obj_set_style_text_color(l, to, 0);
}
void w_paint(lv_obj_t *o, uint32_t c) {
    lv_color_t to = lv_color_hex(c);
    if (!lv_color_eq(lv_obj_get_style_bg_color(o, 0), to)) lv_obj_set_style_bg_color(o, to, 0);
}
void w_show(lv_obj_t *o, bool on) {
    if (on != lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}
void w_fade_in(lv_obj_t *o, int ms, int delay) {
    lv_obj_set_style_opa(o, 0, 0);
    w_anim(o, ax_opa, 0, 255, ms, delay, NULL);
}
void w_loop(void *o, lv_anim_exec_xcb_t exec, int from, int to, int ms, bool back) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    if (back) { lv_anim_set_playback_duration(&a, ms); lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out); }
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}
