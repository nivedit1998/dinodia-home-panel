/* Mac simulator. These replace the pretend Hub with a real connection:
 *   --test-hub [PORT]   the disposable test Hub on this Mac; forgotten on closing unless --saved FILE or --keychain NAME
 *   --network           Hubs on the home network, remembered in the Mac's Keychain
 *   --here              like --network, but only Hubs this Mac announces to itself (tests); add --saved or --keychain
 *   panel_sim [--all-types] [--setup] [--offline] [--idle SECONDS]     window; H drops or restores the Hub,
 *                                                        B automatic boiler, N renames a room, W Wi-Fi,
 *                                                        F devices refuse, S devices answer slowly, U update,
 *                                                        E no rooms chosen, R panel removed, 0 starts again
 * With --script, no window opens and these run in order (times in ms):
 *   --tap X,Y  --hold X,Y  --drag X1,Y1,X2,Y2  --wait MS  --hub 0|1  --auto 0|1  --rename  --refuse 0|1
 *   --room AREA_ID,0|1 (chosen for this panel or not)  --shot FILE.bmp  --log FILE (messages to and from the Hub)
 *   --boot MS (start again)  --wifi 0|1  --slow MS  --rooms 0|1  --update  --remove
 *   --until live|scan|removed|lost (test Hub only: wait up to 30 s for it, else fail)
 *   --see TEXT (test Hub only: wait up to 25 s until the state in words, see words(), contains TEXT; prints "saw TEXT")
 *   --film DIR (every frame at 30 fps)  --stats (pixels redrawn per frame) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL.h>
#include "lvgl.h"
#include "ui.h"
#include "hub.h"
#include "link.h"
#include "port_mac.h"

/* the rooms, floor plan, names and devices all come from the test Hub */
static home_t test_home = { .name = "Test home", .wifi = "Home Wi-Fi", .version = "Simulator", .update = NONE, .link = LINK_JOINING, .plan = PLAN_LOADING };
static bool live, on_network;                    /* a real connection; to Hubs found by mDNS */
static home_t *shown_home;
void panel_ask(ask_t what) { if (live) link_ask(what); else hub_ask(what); }
void panel_pairing(pairing_t *out) { if (live) link_pairing(out); else hub_pairing(out); }
bool panel_has_wifi(void) { return !on_network; }
static bool arrived(int ms) {
    if (!live) return hub_tick(ms);
    link_quiet(lv_display_get_inactive_time(NULL) > 6000);
    return link_poll(shown_home);
}

static uint32_t frame[PANEL_W * PANEL_H];
static uint32_t now_ms;
static int px, py; static bool down;
static volatile SDL_Keycode pressed;
static const char *film; static int film_n, film_ms;
static long frame_px, worst_px, total_px; static int frames;
static double worst_ms, total_ms;

static uint32_t script_tick(void) { return now_ms; }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *buf) {
    (void)buf;
    frame_px += lv_area_get_size(a);
    if (lv_display_flush_is_last(d)) {
        if (frame_px > worst_px) worst_px = frame_px;
        total_px += frame_px; frames++; frame_px = 0;
    }
    lv_display_flush_ready(d);
}
static void read_pointer(lv_indev_t *i, lv_indev_data_t *data) {
    (void)i;
    data->point.x = px; data->point.y = py;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static int write_bmp(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    uint32_t size = 54 + sizeof frame, off = 54, info = 40;
    int32_t w = PANEL_W, h = -PANEL_H;          /* negative: rows run top to bottom */
    uint16_t planes = 1, bits = 32;
    uint8_t head[54] = { 'B', 'M' };
    memcpy(head + 2, &size, 4); memcpy(head + 10, &off, 4); memcpy(head + 14, &info, 4);
    memcpy(head + 18, &w, 4); memcpy(head + 22, &h, 4); memcpy(head + 26, &planes, 2); memcpy(head + 28, &bits, 2);
    fwrite(head, 1, sizeof head, f); fwrite(frame, 1, sizeof frame, f);
    return fclose(f) ? 1 : 0;
}
static void run(int ms) {
    for (int t = 0; t < ms; t += 4) {
        now_ms += 4;
        if (live) SDL_Delay(4);                 /* a real Hub answers in real time */
        if (arrived(4)) ui_hub_changed();
        struct timespec a, b;
        int before = frames;
        clock_gettime(CLOCK_MONOTONIC, &a);
        lv_timer_handler();
        clock_gettime(CLOCK_MONOTONIC, &b);
        if (frames != before) {
            double took = (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6;
            total_ms += took;
            if (took > worst_ms) worst_ms = took;
        }
        film_ms += 4;
        if (film && film_ms >= 33) {
            char p[512];
            film_ms -= 33;
            snprintf(p, sizeof p, "%s/%05d.bmp", film, film_n++);
            write_bmp(p);
        }
    }
}
static bool reached(const char *what) {
    static pairing_t p;
    link_pairing(&p);
    bool scan = p.state == PAIR_SCAN;
    port_wipe(&p, sizeof p);
    return !strcmp(what, "scan") ? scan : !strcmp(what, "removed") ? shown_home->removed
         : !strcmp(what, "lost") ? shown_home->link == LINK_NO_HUB : shown_home->hub_connected && shown_home->store.loaded;
}
/* what the panel holds, for tests: "live | Hallway: Hall light on 35%; | Study: Radiator 21.0 now 19.5;" */
static const char *words(void) {
    static char t[8000];
    int n = snprintf(t, sizeof t, "%s", shown_home->removed ? "removed" : shown_home->hub_connected ? "live" : shown_home->link == LINK_NO_HUB ? "lost" : shown_home->link == LINK_UNKNOWN ? "unknown here" : "joining");
    for (int f = 0; f < shown_home->floor_count; f++) for (int i = 0; i < shown_home->floors[f].room_count; i++) {
        const room_t *r = &shown_home->floors[f].rooms[i];
        if (!r->shown) continue;
        n += snprintf(t + n, sizeof t - (size_t)n, " | %s:", r->name);
        for (int k = 0; k < r->device_count; k++) {
            const device_t *d = &r->devices[k];
            n += snprintf(t + n, sizeof t - (size_t)n, " %s %s", d->name, d->offline ? "offline" : !d->has_power ? d->info : !d->known ? "unknown" : d->on ? "on" : "off");
            if (d->on && d->level != NONE) n += snprintf(t + n, sizeof t - (size_t)n, " %d%%", d->level);
            n += snprintf(t + n, sizeof t - (size_t)n, "%s%s;", d->pending ? " waiting" : "", d->failed ? " failed" : "");
        }
        for (int k = 0; k < r->heat_count; k++) {
            const heat_t *h = &r->heat[k];
            n += snprintf(t + n, sizeof t - (size_t)n, " %s %.1f now %.1f%s%s%s%s%s;", h->name, (double)h->target, (double)h->temp, h->off ? " off" : "", h->offline ? " offline" : "", h->automatic ? " automatic" : "", h->pending ? " waiting" : "", h->failed ? " failed" : "");
        }
    }
    for (int f = 0; f < shown_home->floor_count; f++) {
        n += snprintf(t + n, sizeof t - (size_t)n, " [%s", shown_home->floors[f].name);
        for (int i = 0; i < shown_home->floors[f].room_count; i++) { const room_t *r = &shown_home->floors[f].rooms[i]; n += snprintf(t + n, sizeof t - (size_t)n, " %s %dx%d", r->name, r->area[0].w, r->area[0].h); }
        n += snprintf(t + n, sizeof t - (size_t)n, "]");
    }
    if (shown_home->update != NONE) n += snprintf(t + n, sizeof t - (size_t)n, " updating %d", shown_home->update);
    snprintf(t + n, sizeof t - (size_t)n, " <%s> message: %s", ui_showing(), ui_message());
    return t;
}
static int script(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        int x2, y2;
        if (!strcmp(a, "--tap") || !strcmp(a, "--hold")) {
            if (sscanf(v, "%d,%d", &px, &py) != 2) return 2;
            down = true; run(a[2] == 'h' ? 700 : 70); down = false; run(40); i++;
        } else if (!strcmp(a, "--drag")) {
            int x1, y1;
            if (sscanf(v, "%d,%d,%d,%d", &x1, &y1, &x2, &y2) != 4) return 2;
            px = x1; py = y1; down = true; run(60);
            for (int k = 1; k <= 20; k++) { px = x1 + (x2 - x1) * k / 20; py = y1 + (y2 - y1) * k / 20; run(28); }
            run(60); down = false; run(40); i++;
        } else if (!strcmp(a, "--wait")) { run(atoi(v)); i++; }
        else if (!strcmp(a, "--until")) { int k = 0; while (!reached(v) && k++ < 300) run(100); if (k > 300) { fprintf(stderr, "never: %s\n", v); return 3; } i++; }
        else if (!strcmp(a, "--see")) {
            int k = 0;
            while (!strstr(words(), v) && k++ < 1100) run(20);
            if (k > 1100) { fprintf(stderr, "never saw: %s\nlast: %s\n", v, words()); return 3; }
            printf("saw %s\n", v); fflush(stdout); i++;
        }
        else if (!strcmp(a, "--hub")) { hub_connect(atoi(v)); ui_hub_changed(); i++; }
        else if (!strcmp(a, "--auto")) { hub_automatic(atoi(v)); ui_hub_changed(); i++; }
        else if (!strcmp(a, "--rename")) { hub_rename(); ui_hub_changed(); }
        else if (!strcmp(a, "--refuse")) { hub_say_no(atoi(v)); i++; }
        else if (!strcmp(a, "--boot")) { hub_start_up(atoi(v)); ui_hub_changed(); i++; }
        else if (!strcmp(a, "--wifi")) { hub_wifi(atoi(v)); ui_hub_changed(); i++; }
        else if (!strcmp(a, "--rooms")) { hub_all_rooms(atoi(v)); ui_hub_changed(); i++; }
        else if (!strcmp(a, "--slow")) { hub_slow(atoi(v)); i++; }
        else if (!strcmp(a, "--update")) hub_update();
        else if (!strcmp(a, "--remove")) { hub_remove(); ui_hub_changed(); }
        else if (!strcmp(a, "--log")) { hub_log(v); i++; }
        else if (!strcmp(a, "--room")) {
            char id[80];
            if (sscanf(v, "%79[^,],%d", id, &x2) != 2) return 2;
            hub_room(id, x2); ui_hub_changed(); i++;
        }
        else if (!strcmp(a, "--film")) { film = v; i++; }
        else if (!strcmp(a, "--shot")) { if (write_bmp(v)) return 1; i++; }
        else if (!strcmp(a, "--stats")) {
            printf("frames %d, worst redraw %ld%% of screen, average %ld%%, Mac draw time worst %.1f ms, average %.1f ms\n", frames,
                   worst_px * 100 / (PANEL_W * PANEL_H), frames ? total_px / frames * 100 / (PANEL_W * PANEL_H) : 0,
                   worst_ms, frames ? total_ms / frames : 0);
            frames = 0; worst_px = total_px = 0; worst_ms = total_ms = 0;
        }
    }
    return 0;
}
static int key_watch(void *u, SDL_Event *e) {
    (void)u;
    if (e->type == SDL_KEYDOWN && !e->key.repeat) pressed = e->key.keysym.sym;
    return 0;
}
static void key(home_t *home, SDL_Keycode k) {
    if (live) return;
    static bool refuse, slow, none;
    if (k == SDLK_h) hub_connect(!home->hub_connected);
    else if (k == SDLK_w) hub_wifi(!home->hub_connected);
    else if (k == SDLK_b) hub_automatic(!home->boiler_automatic);
    else if (k == SDLK_n) hub_rename();
    else if (k == SDLK_f) hub_say_no(refuse = !refuse);
    else if (k == SDLK_s) hub_slow((slow = !slow) ? 3000 : 0);
    else if (k == SDLK_u) hub_update();
    else if (k == SDLK_e) hub_all_rooms(!(none = !none));
    else if (k == SDLK_r) hub_remove();
    else if (k == SDLK_0) hub_start_up(2600);
    ui_hub_changed();
}
/* The Mac has no panel backlight, so darken the picture instead. */
static void backlight(int percent) {
    static lv_obj_t *shade;
    if (!shade) {
        shade = lv_obj_create(lv_layer_sys());
        lv_obj_remove_style_all(shade);
        lv_obj_set_size(shade, PANEL_W, PANEL_H);
        lv_obj_set_style_bg_color(shade, lv_color_black(), 0);
        lv_obj_remove_flag(shade, LV_OBJ_FLAG_CLICKABLE);
    }
    lv_obj_set_style_bg_opa(shade, (lv_opa_t)((100 - percent) * 2), 0);
}

int main(int argc, char **argv) {
    int port = 0;
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--test-hub")) port = i + 1 < argc && atoi(argv[i + 1]) ? atoi(argv[i + 1]) : 8449;
    const char *file = NULL, *item = NULL;
    bool here = false;
    for (int i = 1; i < argc; i++) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(argv[i], "--network")) { on_network = true; item = "Dinodia Home Panel"; }
        else if (!strcmp(argv[i], "--here")) on_network = here = true;
        else if (!strcmp(argv[i], "--saved")) file = v;
        else if (!strcmp(argv[i], "--keychain")) item = v;
    }
    port_keep_in(file, item);
    live = port > 0 || on_network;
    home_t *home = shown_home = live ? &test_home : sample_home();
    const char *sample = SAMPLE_DIR;           /* --all-types adds one of every other device kind */
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--all-types")) sample = SAMPLE_DIR "/all-types";
    if (live) { home_forget(home); if (on_network) port_network(here); else port_hub(port); if (!link_start()) return 1; }
    else if (!hub_start(home, sample)) { fputs("sample data missing or damaged\n", stderr); return 1; }
    bool setup = live && !link_paired(), scripted = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--script")) scripted = true;
        else if (!strcmp(argv[i], "--setup")) setup = true;
        else if (!strcmp(argv[i], "--offline")) hub_connect(false);
        else if (!strcmp(argv[i], "--idle") && i + 1 < argc) ui_set_idle_seconds(atoi(argv[i + 1]));
    }
    lv_init();
    if (scripted) {
        lv_tick_set_cb(script_tick);
        lv_display_t *d = lv_display_create(PANEL_W, PANEL_H);
        lv_display_set_buffers(d, frame, NULL, sizeof frame, LV_DISPLAY_RENDER_MODE_DIRECT);
        lv_display_set_flush_cb(d, flush);
        lv_indev_t *in = lv_indev_create();
        lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(in, read_pointer);
        ui_init(home, setup, backlight);
        return script(argc, argv);
    }
    if (!setup && home->hub_connected) hub_start_up(2600);      /* as when the panel is plugged in */
    lv_display_t *d = lv_sdl_window_create(PANEL_W, PANEL_H);
    lv_sdl_window_set_title(d, "Dinodia Home Panel");
    lv_sdl_mouse_create();
    SDL_AddEventWatch(key_watch, NULL);
    ui_init(home, setup, backlight);
    now_ms = SDL_GetTicks();
    while (lv_display_get_next(NULL)) {
        time_t t = time(NULL);
        struct tm *c = localtime(&t);
        ui_set_time(c->tm_hour, c->tm_min);
        if (pressed) { SDL_Keycode k = pressed; pressed = 0; key(home, k); }
        uint32_t now = SDL_GetTicks();
        if (arrived((int)(now - now_ms))) ui_hub_changed();
        now_ms = now;
        lv_timer_handler();
        static uint32_t slow_at;
        uint32_t took = SDL_GetTicks() - now;
        if (took > 50 && now > 3000) { printf("slow %u ms, %u ms after the last one\n", took, now - slow_at); fflush(stdout); slow_at = now; }   /* seen as a stutter */
        SDL_Delay(4);
    }
    return 0;
}
