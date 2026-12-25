/* First-time setup. Networks, joining and the code are stand-ins for now. To see each problem in the simulator:
 * password "wrongpass" is refused, "Neighbour" has no Hub, and on "Home Wi-Fi Guest" the first code runs out. */
#include <string.h>
#include "ui_int.h"

typedef enum { HELLO, WIFI, PASSWORD, JOINING, FINDING, NO_HUB, CODE, EXPIRED, ROOMS, DONE } step_t;
static home_t *home;
static void (*done_cb)(void);
static lv_obj_t *root, *view, *entry, *join, *rows;
static lv_timer_t *timer;               /* the one step waiting to happen */
static bool scanned, wrong, renewed, short_way;
static const char *network;
static bool moving;                     /* ignore taps while pages change */
static void show(step_t step, bool back);

static const struct { const char *name; bool locked; } networks[] = {
    { "Home Wi-Fi", true }, { "Home Wi-Fi Guest", false }, { "Neighbour", false },
};
#define NETWORKS 3
static void ax_shake(void *o, int32_t v);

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
static void timed(lv_timer_t *t) {
    step_t next = (step_t)(intptr_t)lv_timer_get_user_data(t);
    timer = NULL;                       /* LVGL removes it after this one run */
    show(next, next == PASSWORD);
}
static void after(int ms, step_t step) {
    timer = lv_timer_create(timed, (uint32_t)ms, (void *)(intptr_t)step);
    lv_timer_set_repeat_count(timer, 1);
}
static void pick(lv_event_t *e) {
    if (moving) return;
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    network = networks[i].name;
    wrong = false;
    show(networks[i].locked ? PASSWORD : JOINING, false);
}
static void on_join(lv_event_t *e) {
    (void)e;
    if (moving || !entry || strlen(lv_textarea_get_text(entry)) < 8) return;
    wrong = !strcmp(lv_textarea_get_text(entry), "wrongpass");
    show(JOINING, false);
}
static void typed(lv_event_t *e) {
    if (moving || !entry) return;
    if (lv_event_get_code(e) == LV_EVENT_READY) { on_join(e); return; }
    w_enable(join, strlen(lv_textarea_get_text(entry)) >= 8);
}
static void peek(lv_event_t *e) {
    if (moving || !entry) return;
    bool hide = !lv_textarea_get_password_mode(entry);
    lv_textarea_set_password_mode(entry, hide);
    lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), hide ? I_EYE : I_NOEYE);
}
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
    lv_obj_t *t = title(wrong ? "That password didn't work" : network, 32);
    if (wrong) { w_tint(t, 0xFF8A80); w_anim(t, ax_shake, 0, 1000, 480, MS_MOVE + 60, NULL); }
    wrong = false;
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
    join = brand_button(view, "Join", 708, 100, 112, 60);
    w_tap(join, on_join, NULL);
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

static void on_done(lv_anim_t *a) { lv_obj_delete_async(a->var); view = NULL; done_cb(); }
static void gone(lv_anim_t *a) { moving = false; lv_obj_delete_async(a->var); }
static void ax_shake(void *o, int32_t v) { lv_obj_set_style_translate_x(o, lv_trigo_sin((int16_t)(v * 1080 / 1000 % 360)) * 12 * (1000 - v) / 1000 / 32768, 0); }

/* ---- networks: grey rows while looking, then the real ones ---- */
static void networks_in(void) {
    lv_obj_clean(rows);
    for (int i = 0; i < NETWORKS; i++) {
        lv_obj_t *r = w_box(rows, 0, i * 84, 500, 74, C_CARD, 22);
        lv_obj_align(w_text(r, networks[i].name, &inter_18, C_TEXT), LV_ALIGN_LEFT_MID, 24, 0);
        lv_obj_align(w_text(r, I_WIFI, &icons_22, C_TEXT), LV_ALIGN_RIGHT_MID, -22, 0);
        if (networks[i].locked) lv_obj_align(w_text(r, I_LOCK, &icons_22, C_MUTED), LV_ALIGN_RIGHT_MID, -58, 0);
        w_tap(r, pick, (void *)(intptr_t)i);
        if (!scanned) w_fade_in(r, 260, i * 80);
    }
    scanned = true;
}
static void found(lv_timer_t *t) { (void)t; timer = NULL; networks_in(); }
static void wifi_page(void) {
    title("Choose Wi-Fi", 70);
    rows = w_box(view, 262, 140, 500, 420, C_BG, 0);
    if (scanned) { networks_in(); return; }
    for (int i = 0; i < NETWORKS; i++) {
        lv_obj_t *r = w_box(rows, 0, i * 84, 500, 74, C_CARD, 22);
        w_box(r, 24, 28, 190 - i * 30, 18, C_KEY, 9);
        w_box(r, 454, 26, 22, 22, C_KEY, 11);
        w_loop(r, ax_opa, 255, 120, 620 + i * 60, true);
    }
    timer = lv_timer_create(found, 1700, NULL);
    lv_timer_set_repeat_count(timer, 1);
}
static void busy_page(const char *what) {
    brand_mark(view, (PANEL_W - MARK) / 2, 180, false, true);
    title(what, 350);
}
/* something went wrong: what, and what to press */
static void problem_page(const char *what, const char *help, const char *button, step_t next, bool other_wifi) {
    brand_mark(view, (PANEL_W - MARK) / 2, 104, false, false);
    title(what, 272);
    note(help, 314);
    w_tap(brand_button(view, button, (PANEL_W - 220) / 2, 392, 220, 60), go, (void *)(intptr_t)next);
    if (other_wifi) w_tap(w_button(view, "Change Wi-Fi", &inter_18b, (PANEL_W - 220) / 2, 466, 220, 56, C_CARD), go_back, (void *)(intptr_t)WIFI);
}

static void show(step_t step, bool back) {
    if (timer) { lv_timer_delete(timer); timer = NULL; }
    if (step == DONE) { moving = true; w_anim(root, ax_opa, 255, 0, 300, 0, on_done); return; }
    lv_obj_t *old = view;
    if (old) { moving = true; w_anim(old, ax_x, 0, back ? PANEL_W : -PANEL_W, MS_MOVE + 40, 0, gone); }
    entry = rows = NULL;                /* the password goes with its page */
    view = w_box(root, 0, 0, PANEL_W, PANEL_H, C_BG, 0);
    switch (step) {
        case HELLO: {
            brand_mark(view, (PANEL_W - MARK) / 2, 116, true, false);
            w_fade_in(brand_words(view, 284), 600, 900);
            lv_obj_t *n = note("Welcome home", 344);
            lv_obj_t *b = brand_button(view, "Set up", (PANEL_W - 220) / 2, 430, 220, 60);
            w_tap(b, go, (void *)(intptr_t)WIFI);
            w_fade_in(n, 600, 1300);
            w_fade_in(b, 500, 1600);
            return;
        }
        case WIFI: wifi_page(); break;
        case PASSWORD: password_page(); break;
        case JOINING: home->wifi = network; busy_page("Joining Wi-Fi"); after(1700, wrong ? PASSWORD : short_way ? DONE : FINDING); break;
        case FINDING:
            busy_page("Finding your Hub");
            after(2200, !strcmp(network, "Neighbour") ? NO_HUB : CODE);
            break;
        case NO_HUB: problem_page("Can't find your Hub", "It must be on the same Wi-Fi", "Try again", FINDING, true); break;
        case CODE: {
            title(home->name, 116);
            const char *code = renewed ? "705318" : "482913";   /* the Hub will issue this */
            for (int i = 0; i < 6; i++) {
                char d[2] = { code[i], 0 };
                lv_obj_t *b = w_box(view, 237 + i * 88 + (i > 2 ? 30 : 0), 190, 76, 100, C_CARD, 20);
                lv_obj_center(w_text(b, d, &inter_48, C_TEXT));
                w_fade_in(b, 220, 250 + i * 70);
            }
            note("Enter this code on the Hub", 326);
            lv_obj_t *s = brand_spinner(view, 34, 3);
            lv_obj_align(s, LV_ALIGN_TOP_MID, 0, 420);
            bool expires = !renewed && !strcmp(network, "Home Wi-Fi Guest");
            after(5000, expires ? EXPIRED : ROOMS);
            break;
        }
        case EXPIRED: renewed = true; problem_page("That code ran out", "Codes last a few minutes", "New code", CODE, false); break;
        case ROOMS: {
            lv_obj_t *a = brand_ring(view, 124, 6);
            lv_obj_align(a, LV_ALIGN_TOP_MID, 0, 178);
            w_anim(a, brand_ring_set, 0, 1000, 620, 250, NULL);
            lv_obj_t *c = w_text(view, I_CHECK, &icons_64, C_TEXT);
            lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 208);
            w_fade_in(c, 250, 760);
            title("Connected", 336);
            note("Now choose rooms on the Hub", 378);
            after(3000, DONE);
            break;
        }
        default: break;
    }
    if (old) w_anim(view, ax_x, back ? -PANEL_W : PANEL_W, 0, MS_MOVE + 40, 0, NULL);
}

void setup_start(lv_obj_t *parent, home_t *h, bool wifi_only, void (*done)(void)) {
    home = h; done_cb = done; view = NULL;
    moving = scanned = wrong = renewed = false;
    short_way = wifi_only;
    root = w_box(parent, 0, 0, PANEL_W, PANEL_H, C_BG, 0);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    show(wifi_only ? WIFI : HELLO, false);
}
