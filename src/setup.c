/* First-time setup. Networks come from wifi.h; finding the Hub and the QR from panel_pairing(). */
#include <string.h>
#include "ui_int.h"
#include "wifi.h"

typedef enum { HELLO, WIFI, PASSWORD, JOINING, NOT_JOINED, FINDING, NO_HUB, SCAN, ROOMS, DONE } step_t;
static home_t *home;
static void (*done_cb)(void);
static lv_obj_t *root, *view, *entry, *join, *rows;
static lv_timer_t *timer;               /* the one step waiting to happen */
static bool scanned, wrong, short_way;
static lv_obj_t *qr, *hint;
static uint32_t joining;
static int shown;                       /* which QR is on screen */
static char network[33];
static bool moving;                     /* ignore taps while pages change */
static void show(step_t step, bool back);

static network_t networks[MAX_NETWORKS];
static int network_n;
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
/* decided at the tap: a remembered network needs a few seconds after switching on */
static void set_up(lv_event_t *e) {
    (void)e;
    wifi_state_t s = wifi_state();
    *network = 0;
    if (!moving) show(!panel_has_wifi() || s == WIFI_ON ? FINDING : s == WIFI_TRYING ? JOINING : WIFI, false);
}
static void go_back(lv_event_t *e) { if (!moving) show((step_t)(intptr_t)lv_event_get_user_data(e), true); }
static void timed(lv_timer_t *t) {
    step_t next = (step_t)(intptr_t)lv_timer_get_user_data(t);
    timer = NULL;                       /* LVGL removes it after this one run */
    show(next, false);
}
static void after(int ms, step_t step) {
    timer = lv_timer_create(timed, (uint32_t)ms, (void *)(intptr_t)step);
    lv_timer_set_repeat_count(timer, 1);
}
static void pick(lv_event_t *e) {
    if (moving) return;
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    strcpy(network, networks[i].name);
    wrong = false;
    if (!networks[i].locked) wifi_join(network, "");
    show(networks[i].locked ? PASSWORD : JOINING, false);
}
static void on_join(lv_event_t *e) {
    (void)e;
    if (moving || !entry || strlen(lv_textarea_get_text(entry)) < 8) return;
    wifi_join(network, lv_textarea_get_text(entry));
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
    if (network_n > 5) lv_obj_add_flag(rows, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < network_n; i++) {
        lv_obj_t *r = w_box(rows, 0, i * 84, 500, 74, C_CARD, 22), *n = w_text(r, networks[i].name, &inter_18, C_TEXT);
        lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
        lv_obj_set_size(n, 380, 24);
        lv_obj_align(n, LV_ALIGN_LEFT_MID, 24, 0);
        lv_obj_align(w_text(r, I_WIFI, &icons_22, C_TEXT), LV_ALIGN_RIGHT_MID, -22, 0);
        if (networks[i].locked) lv_obj_align(w_text(r, I_LOCK, &icons_22, C_MUTED), LV_ALIGN_RIGHT_MID, -58, 0);
        w_tap(r, pick, (void *)(intptr_t)i);
        if (!scanned && i < 5) w_fade_in(r, 260, i * 80);
    }
    scanned = true;
}
static void found(lv_timer_t *t) {
    (void)t;
    if (moving) return;
    int n = wifi_found(networks, MAX_NETWORKS);
    if (!n) wifi_look();                /* nothing heard yet: keep looking */
    if (n <= 0) return;
    network_n = n;
    lv_timer_delete(timer); timer = NULL;
    networks_in();
}
static void joined(lv_timer_t *t) {
    (void)t;
    if (moving) return;
    wifi_state_t s = wifi_state();
    if (s == WIFI_ON) { if (*network) home->wifi = network; show(short_way ? DONE : FINDING, false); }
    else if (s == WIFI_WRONG) { wrong = true; show(PASSWORD, true); }
    else if (s != WIFI_TRYING) show(NOT_JOINED, false);
    else if (!*network && lv_tick_elaps(joining) > 20000) show(WIFI, false);      /* the remembered one is not here */
}
static void wifi_page(void) {
    title("Choose Wi-Fi", 70);
    rows = w_box(view, 262, 140, 500, 420, C_BG, 0);
    lv_obj_set_scroll_dir(rows, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(rows, LV_SCROLLBAR_MODE_OFF);
    if (scanned) { networks_in(); return; }
    wifi_look();
    for (int i = 0; i < 3; i++) {
        lv_obj_t *r = w_box(rows, 0, i * 84, 500, 74, C_CARD, 22);
        w_box(r, 24, 28, 190 - i * 30, 18, C_KEY, 9);
        w_box(r, 454, 26, 22, 22, C_KEY, 11);
        w_loop(r, ax_opa, 255, 120, 620 + i * 60, true);
    }
    timer = lv_timer_create(found, 100, NULL);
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

/* ---- the QR an installer photographs in Hub OS ---- */
#define QR_SIZE 328                     /* 41 squares of 8 pixels */
static void qr_put(const pairing_t *p) {
    if (!qr || p->count == shown) return;
    lv_qrcode_update(qr, p->qr, (uint32_t)strlen(p->qr));
    w_put(hint, p->count > 1 ? "New code. Scan this one" : "Hub page, then Add panel");
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 512);
    if (shown) w_fade_in(qr, 400, 0);
    shown = p->count;
}
static void follow(lv_timer_t *t) {
    static pairing_t p;
    step_t at = (step_t)(intptr_t)lv_timer_get_user_data(t);
    if (moving) return;
    panel_pairing(&p);
    if (p.state == PAIR_NO_HUB) show(NO_HUB, false);
    else if (p.state == PAIR_DONE) show(ROOMS, false);
    else if (p.state == PAIR_SCAN && at == FINDING) show(SCAN, false);
    else if (p.state == PAIR_SCAN) qr_put(&p);
    lv_memzero(p.qr, sizeof p.qr);
}
static void scan_page(void) {
    static pairing_t p;
    title("Scan to add this panel", 34);
    lv_obj_t *card = w_box(view, (PANEL_W - QR_SIZE - 64) / 2, 96, QR_SIZE + 64, QR_SIZE + 64, 0xFFFFFF, 24);   /* the white edge is part of the code */
    qr = lv_qrcode_create(card);
    lv_qrcode_set_size(qr, QR_SIZE);
    lv_qrcode_set_dark_color(qr, lv_color_black());
    lv_qrcode_set_light_color(qr, lv_color_white());
    lv_obj_center(qr);
    hint = note("", 512);
    w_fade_in(card, 300, 200);
    shown = 0;
    panel_pairing(&p);
    qr_put(&p);
    lv_memzero(p.qr, sizeof p.qr);
    timer = lv_timer_create(follow, 100, (void *)(intptr_t)SCAN);
}

static void show(step_t step, bool back) {
    if (timer) { lv_timer_delete(timer); timer = NULL; }
    if (step == DONE) { moving = true; w_anim(root, ax_opa, 255, 0, 300, 0, on_done); return; }
    lv_obj_t *old = view;
    if (old) { moving = true; w_anim(old, ax_x, 0, back ? PANEL_W : -PANEL_W, MS_MOVE + 40, 0, gone); }
    entry = rows = qr = hint = NULL;    /* the password and the code go with their page */
    view = w_box(root, 0, 0, PANEL_W, PANEL_H, C_BG, 0);
    switch (step) {
        case HELLO: {
            brand_mark(view, (PANEL_W - MARK) / 2, 116, true, false);
            w_fade_in(brand_words(view, 284), 600, 900);
            lv_obj_t *n = note("Welcome home", 344);
            lv_obj_t *b = brand_button(view, "Set up", (PANEL_W - 220) / 2, 430, 220, 60);
            w_tap(b, set_up, NULL);
            w_fade_in(n, 600, 1300);
            w_fade_in(b, 500, 1600);
            return;
        }
        case WIFI: wifi_page(); break;
        case PASSWORD: password_page(); break;
        case JOINING: joining = lv_tick_get(); busy_page("Joining Wi-Fi"); timer = lv_timer_create(joined, 100, NULL); break;
        case NOT_JOINED: scanned = false; problem_page("Couldn't join", "The Wi-Fi didn't answer", "Try again", WIFI, false); break;
        case FINDING:
            busy_page("Finding your Hub");
            panel_ask(ASK_PAIR);
            timer = lv_timer_create(follow, 100, (void *)(intptr_t)FINDING);
            break;
        case NO_HUB: problem_page("Can't find your Hub", "It must be on the same Wi-Fi", "Try again", FINDING, panel_has_wifi()); break;
        case SCAN: scan_page(); break;
        case ROOMS: {
            lv_obj_t *a = brand_ring(view, 124, 6);
            lv_obj_align(a, LV_ALIGN_TOP_MID, 0, 178);
            w_anim(a, brand_ring_set, 0, 1000, 620, 250, NULL);
            lv_obj_t *c = w_text(view, I_CHECK, &icons_64, C_TEXT);
            lv_obj_align(c, LV_ALIGN_TOP_MID, 0, 208);
            w_fade_in(c, 250, 760);
            title("Connected", 336);
            note("Getting your rooms", 378);
            after(2000, DONE);
            break;
        }
        default: break;
    }
    if (old) w_anim(view, ax_x, back ? -PANEL_W : PANEL_W, 0, MS_MOVE + 40, 0, NULL);
}

void setup_start(lv_obj_t *parent, home_t *h, bool wifi_only, void (*done)(void)) {
    home = h; done_cb = done; view = NULL;
    moving = scanned = wrong = false;
    short_way = wifi_only;
    root = w_box(parent, 0, 0, PANEL_W, PANEL_H, C_BG, 0);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    show(wifi_only ? WIFI : HELLO, false);
}
