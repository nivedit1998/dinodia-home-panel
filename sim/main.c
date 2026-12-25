/* Mac simulator.
 *   panel_sim [--all-types] [--setup] [--offline] [--idle SECONDS]     window; H drops or restores the Hub,
 *                                                        B automatic boiler, N renames a room
 * With --script, no window opens and these run in order (times in ms):
 *   --tap X,Y  --hold X,Y  --drag X1,Y1,X2,Y2  --wait MS  --hub 0|1  --auto 0|1  --rename  --refuse 0|1
 *   --room AREA_ID,0|1 (chosen for this panel or not)  --shot FILE.bmp  --log FILE (messages to and from the Hub)
 *   --film DIR (every frame at 30 fps)  --stats (pixels redrawn per frame) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL.h>
#include "lvgl.h"
#include "ui.h"
#include "hub.h"

static uint32_t frame[PANEL_W * PANEL_H];
static uint32_t now_ms;
static int px, py; static bool down;
static volatile bool toggle_hub, toggle_auto, rename_now;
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
        if (hub_tick(4)) ui_hub_changed();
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
        else if (!strcmp(a, "--hub")) { hub_connect(atoi(v)); ui_hub_changed(); i++; }
        else if (!strcmp(a, "--auto")) { hub_automatic(atoi(v)); ui_hub_changed(); i++; }
        else if (!strcmp(a, "--rename")) { hub_rename(); ui_hub_changed(); }
        else if (!strcmp(a, "--refuse")) { hub_say_no(atoi(v)); i++; }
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
    if (e->type != SDL_KEYDOWN) return 0;
    if (e->key.keysym.sym == SDLK_h) toggle_hub = true;
    if (e->key.keysym.sym == SDLK_b) toggle_auto = true;
    if (e->key.keysym.sym == SDLK_n) rename_now = true;
    return 0;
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
    home_t *home = sample_home();
    const char *sample = SAMPLE_DIR;           /* --all-types adds one of every other device kind */
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--all-types")) sample = SAMPLE_DIR "/all-types";
    if (!hub_start(home, sample)) { fputs("sample data missing or damaged\n", stderr); return 1; }
    bool setup = false, scripted = false;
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
        if (toggle_hub) { toggle_hub = false; hub_connect(!home->hub_connected); ui_hub_changed(); }
        if (toggle_auto) { toggle_auto = false; hub_automatic(!home->boiler_automatic); ui_hub_changed(); }
        if (rename_now) { rename_now = false; hub_rename(); ui_hub_changed(); }
        uint32_t now = SDL_GetTicks();
        if (hub_tick((int)(now - now_ms))) ui_hub_changed();
        now_ms = now;
        lv_timer_handler();
        SDL_Delay(4);
    }
    return 0;
}
