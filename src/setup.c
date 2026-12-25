/* First-time setup. Networks, joining and the code are stand-ins for now. */
#include <string.h>
#include "ui_int.h"

typedef enum { HELLO, WIFI, PASSWORD, JOINING, CODE, ROOMS, DONE } step_t;
static home_t *home;
static void (*done_cb)(void);
static lv_obj_t *root, *view, *entry, *join;
static const char *network;
static bool moving;                     /* ignore taps while pages change */
static void show(step_t step, bool back);

static const struct { const char *name; bool locked; } networks[] = {
    { "Home Wi-Fi", true }, { "Home Wi-Fi Guest", false }, { "Neighbour", true },
};

static lv_obj_t *title(const char *s, int y) {
    lv_obj_t *t = w_text(view, s, &inter_26b, C_TEXT);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, y);
    return t;
}
static lv_obj_t *note(const char *s, int y) {
    lv_obj_t *t = w_text(view, s, &inter_18, C_MUTED);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, y);
    return t;
}
static void go(lv_event_t *e) { if (!moving) show((step_t)(intptr_t)lv_event_get_user_data(e), false); }
static void go_back(lv_event_t *e) { if (!moving) show((step_t)(intptr_t)lv_event_get_user_data(e), true); }
static void timed(lv_timer_t *t) { show((step_t)(intptr_t)lv_timer_get_user_data(t), false); }
static void after(int ms, step_t step) { lv_timer_set_repeat_count(lv_timer_create(timed, ms, (void *)(intptr_t)step), 1); }
static void pick(lv_event_t *e) {
    if (moving) return;
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    network = networks[i].name;
    show(networks[i].locked ? PASSWORD : JOINING, false);
}
static void typed(lv_event_t *e) {
    if (moving || !entry) return;
    if (lv_event_get_code(e) == LV_EVENT_READY) { if (strlen(lv_textarea_get_text(entry)) >= 8) show(JOINING, false); return; }
    w_enable(join, strlen(lv_textarea_get_text(entry)) >= 8);
}
static void peek(lv_event_t *e) {
    if (moving || !entry) return;
    bool hide = !lv_textarea_get_password_mode(entry);
    lv_textarea_set_password_mode(entry, hide);
    lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), hide ? I_EYE : I_NOEYE);
}
static void ax_ring(void *o, int32_t v) { lv_arc_set_end_angle(o, v); }
static lv_obj_t *ring(int y, uint32_t color) {
    lv_obj_t *a = lv_arc_create(view);
    lv_obj_set_size(a, 120, 120);
    lv_obj_align(a, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_remove_style(a, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_rotation(a, 270);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_arc_set_angles(a, 0, 0);
    lv_obj_set_style_arc_width(a, 6, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, 6, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, lv_color_hex(C_RAISED), LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, lv_color_hex(color), LV_PART_INDICATOR);
    return a;
}
static void spin(void *o, int32_t v) { lv_arc_set_rotation(o, v); }

#define SIDE (lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_CHECKED | 3)
#define KEY  (lv_buttonmatrix_ctrl_t)2
static const char *const lower[] = { "q","w","e","r","t","y","u","i","o","p","\n", "a","s","d","f","g","h","j","k","l","\n",
    "ABC","z","x","c","v","b","n","m",LV_SYMBOL_BACKSPACE,"\n", "1#","-"," ",".",LV_SYMBOL_OK,"" };
static const char *const upper[] = { "Q","W","E","R","T","Y","U","I","O","P","\n", "A","S","D","F","G","H","J","K","L","\n",
    "abc","Z","X","C","V","B","N","M",LV_SYMBOL_BACKSPACE,"\n", "1#","_"," ",".",LV_SYMBOL_OK,"" };
static const char *const other[] = { "1","2","3","4","5","6","7","8","9","0","\n", "@","#","~","$","%","&","*","(",")","\n",
    "+","=","/","\\","!","?","\"","'",":",";",LV_SYMBOL_BACKSPACE,"\n", "abc",","," ",".",LV_SYMBOL_OK,"" };
static const lv_buttonmatrix_ctrl_t letters_ctrl[] = { KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY, KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,
    SIDE,KEY,KEY,KEY,KEY,KEY,KEY,KEY,SIDE, SIDE,KEY,(lv_buttonmatrix_ctrl_t)10,KEY,SIDE };
static const lv_buttonmatrix_ctrl_t other_ctrl[] = { KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY, KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,
    KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,KEY,SIDE, SIDE,KEY,(lv_buttonmatrix_ctrl_t)10,KEY,SIDE };

static void password_page(void) {
    w_tap(w_button(view, I_LEFT, &icons_30, 24, 20, 56, 56, C_BG), go_back, (void *)(intptr_t)WIFI);
    title(network, 32);
    entry = lv_textarea_create(view);
    lv_obj_remove_style_all(entry);
    lv_textarea_set_one_line(entry, true);
    lv_textarea_set_password_mode(entry, true);
    lv_textarea_set_password_show_time(entry, 600);
    lv_textarea_set_max_length(entry, 63);
    lv_textarea_set_placeholder_text(entry, "Password");
    lv_obj_set_size(entry, 480, 60);
    lv_obj_align(entry, LV_ALIGN_TOP_MID, -70, 100);
    lv_obj_set_style_bg_opa(entry, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(entry, lv_color_hex(C_CARD), 0);
    lv_obj_set_style_radius(entry, 18, 0);
    lv_obj_set_style_pad_hor(entry, 20, 0);
    lv_obj_set_style_pad_ver(entry, 19, 0);
    lv_obj_set_style_text_font(entry, &inter_18, 0);
    lv_obj_set_style_text_color(entry, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_text_color(entry, lv_color_hex(C_MUTED), LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_border_color(entry, lv_color_hex(C_BLUE), LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(entry, 2, LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_set_style_border_side(entry, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_add_state(entry, LV_STATE_FOCUSED);
    lv_obj_t *eye = w_button(view, I_EYE, &icons_22, 636, 100, 60, 60, C_CARD);
    w_tap(eye, peek, NULL);
    join = w_button(view, "Join", &inter_18b, 708, 100, 112, 60, C_BLUE);
    w_tap(join, go, (void *)(intptr_t)JOINING);
    w_enable(join, false);
    lv_obj_add_event_cb(entry, typed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(entry, typed, LV_EVENT_READY, NULL);

    lv_obj_t *kb = lv_keyboard_create(view);
    lv_obj_set_size(kb, 960, 380);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, -16);
    lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(kb, 0, 0);
    lv_obj_set_style_pad_all(kb, 0, 0);
    lv_obj_set_style_pad_gap(kb, 8, 0);
    lv_obj_set_style_text_font(kb, &inter_26b, LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, lv_color_hex(C_TEXT), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, lv_color_hex(C_RAISED), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, lv_color_hex(C_CARD), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(kb, lv_color_hex(C_LINE), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_text_color(kb, lv_color_hex(0xC7C7CC), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_radius(kb, 12, LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(kb, 0, LV_PART_ITEMS);
    lv_obj_set_style_border_width(kb, 0, LV_PART_ITEMS);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_LOWER, (const char **)lower, letters_ctrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_UPPER, (const char **)upper, letters_ctrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_SPECIAL, (const char **)other, other_ctrl);
    lv_keyboard_set_textarea(kb, entry);
}

static void finished(lv_anim_t *a) { lv_obj_delete_async(a->var); done_cb(); }
static void gone(lv_anim_t *a) { moving = false; lv_obj_delete_async(a->var); }
static void show(step_t step, bool back) {
    if (step == DONE) { w_anim(root, ax_opa, 255, 0, 300, 0, finished); return; }
    lv_obj_t *old = view;
    if (old) { moving = true; w_anim(old, ax_x, 0, back ? PANEL_W : -PANEL_W, MS_MOVE + 40, 0, gone); }
    entry = NULL;                       /* the password goes with its page */
    view = w_box(root, 0, 0, PANEL_W, PANEL_H, C_BG, 0);
    switch (step) {
        case HELLO: {
            lv_obj_t *t = w_text(view, "Hello", &inter_48, C_TEXT);
            lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 200);
            lv_obj_t *n = note("Welcome to your Dinodia home", 274);
            lv_obj_t *b = w_button(view, "Set up", &inter_18b, (PANEL_W - 220) / 2, 420, 220, 60, C_BLUE);
            w_tap(b, go, (void *)(intptr_t)WIFI);
            w_anim(t, ax_opa, 0, 255, 700, 200, NULL);
            w_anim(n, ax_opa, 0, 255, 700, 600, NULL);
            w_anim(b, ax_opa, 0, 255, 500, 1000, NULL);
            lv_obj_set_style_opa(t, 0, 0); lv_obj_set_style_opa(n, 0, 0); lv_obj_set_style_opa(b, 0, 0);
            return;
        }
        case WIFI:
            title("Choose Wi-Fi", 70);
            for (int i = 0; i < 3; i++) {
                lv_obj_t *r = w_box(view, 262, 140 + i * 84, 500, 74, C_CARD, 22);
                lv_obj_align(w_text(r, networks[i].name, &inter_18, C_TEXT), LV_ALIGN_LEFT_MID, 24, 0);
                lv_obj_align(w_text(r, I_WIFI, &icons_22, C_TEXT), LV_ALIGN_RIGHT_MID, -22, 0);
                if (networks[i].locked) lv_obj_align(w_text(r, I_LOCK, &icons_22, C_MUTED), LV_ALIGN_RIGHT_MID, -58, 0);
                w_tap(r, pick, (void *)(intptr_t)i);
            }
            break;
        case PASSWORD: password_page(); break;
        case JOINING: {
            home->wifi = network;
            lv_obj_t *a = ring(190, C_BLUE);
            lv_arc_set_angles(a, 0, 80);
            lv_anim_t s;
            lv_anim_init(&s);
            lv_anim_set_var(&s, a);
            lv_anim_set_exec_cb(&s, spin);
            lv_anim_set_values(&s, 0, 360);
            lv_anim_set_duration(&s, 900);
            lv_anim_set_repeat_count(&s, LV_ANIM_REPEAT_INFINITE);
            lv_anim_start(&s);
            title("Finding your Hub", 346);
            after(2200, CODE);
            break;
        }
        case CODE: {
            title(home->name, 130);
            const char *code = "482913";                /* the Hub will issue this */
            for (int i = 0; i < 6; i++) {
                char d[2] = { code[i], 0 };
                lv_obj_t *b = w_box(view, 237 + i * 88 + (i > 2 ? 30 : 0), 210, 76, 100, C_CARD, 20);
                lv_obj_center(w_text(b, d, &inter_48, C_TEXT));
                lv_obj_set_style_opa(b, 0, 0);
                w_anim(b, ax_opa, 0, 255, 220, 250 + i * 70, NULL);
            }
            note("Enter this code on the Hub", 350);
            after(5000, ROOMS);
            break;
        }
        case ROOMS: {
            lv_obj_t *a = ring(180, C_GREEN);
            w_anim(a, ax_ring, 0, 360, 500, 250, NULL);
            lv_obj_t *c = w_text(view, I_CHECK, &icons_64, C_GREEN);
            lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 208);
            lv_obj_set_style_opa(c, 0, 0);
            w_anim(c, ax_opa, 0, 255, 250, 650, NULL);
            title("Connected", 336);
            note("Now choose rooms on the Hub", 378);
            after(3200, DONE);
            break;
        }
        default: break;
    }
    if (old) w_anim(view, ax_x, back ? -PANEL_W : PANEL_W, 0, MS_MOVE + 40, 0, NULL);
}

void setup_start(lv_obj_t *parent, home_t *h, void (*done)(void)) {
    home = h; done_cb = done; view = NULL;
    root = w_box(parent, 0, 0, PANEL_W, PANEL_H, C_BG, 0);
    show(HELLO, false);
}
