/* What shows when the home itself cannot: starting, no Wi-Fi, no Hub, no rooms, removed, updating.
 * Every screen follows from the live data, never from a button. */
#include <stdio.h>
#include "ui_int.h"
#define BLIP_MS 900             /* a link that is back sooner than this is not worth a message */
#define START_MS 1900           /* long enough for the mark to draw itself */

typedef enum { NOTHING, STARTING, NO_WIFI, NO_HUB, UNKNOWN, NO_ROOMS, REMOVED, UPDATING, UPDATED } kind_t;
static home_t *home;
static lv_obj_t *root, *view, *pill, *pill_icon, *pill_text, *pill_spin, *pill_try, *ring, *percent;
static void (*home_cb)(void), (*setup_cb)(bool);
static kind_t kind;
static uint32_t since, back_at, away_at;
static link_t told = LINK_LIVE;
static bool pill_down, lost, beside;
static void pill_move(bool down);

static kind_t wanted(void) {
    if (home->removed) return REMOVED;
    if (home->update == 100) return UPDATED;
    if (home->update != NONE) return UPDATING;
    if (home->link == LINK_UNKNOWN) return UNKNOWN;
    if (!home->store.loaded) return home->link == LINK_NO_WIFI ? NO_WIFI : home->link == LINK_NO_HUB ? NO_HUB : STARTING;
    return home_empty(home) ? NO_ROOMS : !home->floor_count ? STARTING : NOTHING;
}
static void on_try(lv_event_t *e) { (void)e; panel_ask(ASK_RECONNECT); status_sync(); }
static void on_pill(lv_event_t *e) {             /* only a lost link can be tried again */
    if (home->link == LINK_LIVE) { lost = false; pill_move(false); }
    else if (home->link != LINK_JOINING) on_try(e);
}
static void on_wifi(lv_event_t *e) { (void)e; setup_cb(true); }
static void on_setup(lv_event_t *e) { (void)e; setup_cb(false); }

static lv_obj_t *middle(const char *s, const lv_font_t *font, uint32_t c, int y, int delay) {
    lv_obj_t *t = w_text(view, s, font, c);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, y);
    w_fade_in(t, 320, delay);
    return t;
}
static void waiting(const char *s, int y, int delay) {
    lv_obj_t *t = middle(s, &inter_18, C_MUTED, y, delay), *spin = brand_spinner(view, 22, 2);
    lv_obj_align_to(spin, t, LV_ALIGN_OUT_LEFT_MID, -12, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 17, y);
    lv_obj_align_to(spin, t, LV_ALIGN_OUT_LEFT_MID, -12, 0);
    w_fade_in(spin, 320, delay);
}
static void build(kind_t k) {
    bool fresh = kind == NOTHING;
    if (view) { lv_anim_delete(view, ax_opa); w_anim(view, ax_opa, lv_obj_get_style_opa(view, 0), 0, 160, 0, w_delete_done); }
    ring = percent = NULL;
    view = w_box(root, 0, 0, PANEL_W, PANEL_H, C_BG, 0);
    lv_obj_set_style_bg_opa(view, LV_OPA_TRANSP, 0);
    int x = (PANEL_W - MARK) / 2;
    if (k == STARTING) {
        brand_mark(view, x, 176, fresh, true);
        w_fade_in(brand_words(view, 346), 500, fresh ? 750 : 0);
        waiting("Connecting to your home", 430, fresh ? 1700 : 200);
        return;
    }
    if (k == UPDATING || k == UPDATED) {
        ring = brand_ring(view, 236, 6);
        lv_obj_align(ring, LV_ALIGN_TOP_MID, 0, 110);
        brand_mark(view, x, 160, false, k == UPDATING);
        middle(k == UPDATED ? "Up to date" : "Updating", &inter_26b, C_TEXT, 384, 0);
        percent = middle(k == UPDATED ? "Starting again" : "0%", &inter_18, C_MUTED, 426, 0);
        if (k == UPDATING) middle("Keep the panel plugged in", &inter_15, C_MUTED, 540, 300);
        return;
    }
    static const struct { const char *title, *note; } say[] = {
        [NO_WIFI] = { "No Wi-Fi", "The panel can't join your network" }, [NO_HUB] = { "Can't find your Hub", "Check that it is switched on" },
        [UNKNOWN] = { "Pair this panel again", "Your Hub was restored or changed" },
        [NO_ROOMS] = { "No rooms yet", "Choose this panel's rooms on the Hub" }, [REMOVED] = { "Panel removed", "Set it up again to use it here" },
    };
    brand_mark(view, x, 104, false, k == NO_ROOMS);
    middle(say[k].title, &inter_26b, C_TEXT, 272, 60);
    middle(say[k].note, &inter_18, C_MUTED, 314, 120);
    if (k == NO_ROOMS) { waiting("Waiting for rooms", 420, 300); return; }
    lv_obj_t *b = brand_button(view, k == REMOVED ? "Set up" : k == UNKNOWN ? "Pair again" : "Try again", (PANEL_W - 220) / 2, 392, 220, 60);
    w_tap(b, k == REMOVED || k == UNKNOWN ? on_setup : on_try, NULL);
    w_fade_in(b, 320, 180);
    if (k != REMOVED && k != UNKNOWN && panel_has_wifi()) {
        b = w_button(view, "Choose Wi-Fi", &inter_18b, (PANEL_W - 220) / 2, 466, 220, 56, C_CARD);
        w_tap(b, on_wifi, NULL);
        w_fade_in(b, 320, 240);
    }
}
static void uncovered(lv_anim_t *a) {
    (void)a;
    if (kind != NOTHING) return;
    lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clean(root);
    view = NULL;
}

/* ---- the small message at the top, for a link lost while the home is on screen ---- */
static void pill_place(void) {
    lv_obj_update_layout(pill);
    int to = ((beside ? BESIDE_W : PANEL_W) - lv_obj_get_width(pill)) / 2;
    if (pill_down && lv_obj_get_y(pill) > 0) w_anim(pill, ax_x, lv_obj_get_x(pill), to, MS_MOVE, 0, NULL);
    else { lv_anim_delete(pill, ax_x); lv_obj_set_x(pill, to); }
}
static void pill_move(bool down) {
    if (down == pill_down) return;
    if (down) pill_place();
    pill_down = down;
    w_anim(pill, ax_y, lv_obj_get_y(pill), down ? HEAD_H + 10 : -60, MS_MOVE, 0, NULL);
}
static void pill_sync(bool covered) {
    if (covered) { pill_move(false); told = home->link; lost = false; return; }
    if (home->link != told) {
        bool live = home->link == LINK_LIVE, joining = home->link == LINK_JOINING;
        w_put(pill_text, live ? "Connected" : joining ? "Reconnecting" : home->link == LINK_NO_WIFI ? "No Wi-Fi" : "Hub not reachable");
        w_put(pill_icon, live ? I_CHECK : I_NOWIFI);
        w_tint(pill_icon, live ? C_GREEN : 0xFF8A80);
        w_show(pill_icon, !joining); w_show(pill_spin, joining); w_show(pill_try, !joining && !live);
        if (live) back_at = lv_tick_get();
        else if (told == LINK_LIVE || !lost) { lost = true; away_at = lv_tick_get(); }
        told = home->link;
        if (pill_down) pill_place();
    }
    if (told != LINK_LIVE) {
        if (!lost) { lost = true; away_at = lv_tick_get(); }            /* already so when the home came into view */
        if (lv_tick_elaps(away_at) > BLIP_MS) pill_move(true);
    }
    else if (!pill_down || lv_tick_elaps(back_at) > 1700) { lost = false; pill_move(false); }
}

bool status_sync(void) {
    kind_t k = wanted();
    /* let the mark finish before moving on; a real problem may interrupt it */
    if (kind == STARTING && k == NOTHING && lv_tick_elaps(since) < START_MS) k = STARTING;
    if (k != kind) {
        if (k == NOTHING) {
            kind = k;
            ring = percent = NULL;              /* they leave with the screen */
            w_anim(root, ax_opa, 255, 0, 260, 0, uncovered);
            home_cb();
        } else {
            build(k);
            if (kind == NOTHING) {
                lv_anim_delete(root, ax_opa);
                lv_obj_set_style_opa(root, LV_OPA_COVER, 0);
                lv_obj_remove_flag(root, LV_OBJ_FLAG_HIDDEN);
            }
            kind = k; since = lv_tick_get();
        }
    }
    if (ring) {
        brand_ring_set(ring, kind == UPDATED ? 1000 : home->update * 10);
        char t[8];
        snprintf(t, sizeof t, "%d%%", home->update);
        if (kind == UPDATING) { w_put(percent, t); lv_obj_align(percent, LV_ALIGN_TOP_MID, 0, 426); }
    }
    pill_sync(kind != NOTHING);
    return kind != NOTHING;
}
const char *status_message(void) { return pill_down ? lv_label_get_text(pill_text) : "none"; }
void status_center(bool on) { beside = on; pill_place(); }

void status_create(lv_obj_t *page, lv_obj_t *screen, home_t *h, void (*on_home)(void), void (*on_set_up)(bool)) {
    home = h; home_cb = on_home; setup_cb = on_set_up;
    pill = w_box(page, 0, -60, LV_SIZE_CONTENT, 42, C_RAISED, 21);
    lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(pill, 16, 0);
    lv_obj_set_style_pad_column(pill, 10, 0);
    pill_icon = w_text(pill, I_NOWIFI, &icons_22, 0xFF8A80);
    pill_spin = brand_spinner(pill, 22, 2);
    pill_text = w_text(pill, "", &inter_18, C_TEXT);
    pill_try = w_text(pill, "Try again", &inter_18b, C_BLUE);
    w_tap(pill, on_pill, NULL);
    root = w_box(screen, 0, 0, PANEL_W, PANEL_H, C_BG, 0);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
}
