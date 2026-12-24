/* Mac simulator.
 *   panel_sim                    window; press H to drop or restore the Hub
 *   panel_sim [--offline] [--tap X,Y]... --shot file.bmp   no window, for checks */
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#include "lvgl.h"
#include "ui.h"

static uint32_t frame[PANEL_W * PANEL_H];
static uint32_t fake_ms;
static uint32_t fake_tick(void) { return fake_ms; }
static int tap_x, tap_y; static bool tap_down;
static volatile bool toggle_hub;

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) { (void)a; (void)px; lv_display_flush_ready(d); }
static void read_tap(lv_indev_t *i, lv_indev_data_t *data) {
    (void)i;
    data->point.x = tap_x; data->point.y = tap_y;
    data->state = tap_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static void run(int ms) { for (int t = 0; t < ms; t += 5) { fake_ms += 5; lv_timer_handler(); } }

static int write_bmp(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    uint32_t size = 54 + sizeof frame;
    uint8_t h[54] = { 'B', 'M' };
    int32_t w = PANEL_W, height = -PANEL_H;   /* negative: rows run top to bottom */
    uint32_t off = 54, info = 40; uint16_t planes = 1, bits = 32;
    memcpy(h + 2, &size, 4); memcpy(h + 10, &off, 4); memcpy(h + 14, &info, 4);
    memcpy(h + 18, &w, 4); memcpy(h + 22, &height, 4); memcpy(h + 26, &planes, 2); memcpy(h + 28, &bits, 2);
    fwrite(h, 1, sizeof h, f); fwrite(frame, 1, sizeof frame, f);
    return fclose(f) ? 1 : 0;
}

static int key_watch(void *u, SDL_Event *e) {
    (void)u;
    if (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_h) toggle_hub = true;
    return 0;
}

int main(int argc, char **argv) {
    home_t *home = sample_home();
    const char *shot = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--offline")) home->hub_connected = false;
    }
    lv_init();
    if (shot) {
        lv_tick_set_cb(fake_tick);
        lv_display_t *d = lv_display_create(PANEL_W, PANEL_H);
        lv_display_set_buffers(d, frame, NULL, sizeof frame, LV_DISPLAY_RENDER_MODE_DIRECT);
        lv_display_set_flush_cb(d, flush);
        lv_indev_t *in = lv_indev_create();
        lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(in, read_tap);
        ui_init(home);
        run(200);
        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "--tap") || i + 1 >= argc || sscanf(argv[++i], "%d,%d", &tap_x, &tap_y) != 2) continue;
            tap_down = true; run(100); tap_down = false; run(300);
        }
        run(500);
        lv_refr_now(d);
        return write_bmp(shot);
    }
    lv_sdl_window_create(PANEL_W, PANEL_H);
    lv_sdl_mouse_create();
    SDL_AddEventWatch(key_watch, NULL);
    ui_init(home);
    while (lv_display_get_next(NULL)) {
        if (toggle_hub) { toggle_hub = false; home->hub_connected = !home->hub_connected; ui_refresh(); }
        lv_timer_handler();
        SDL_Delay(5);
    }
    return 0;
}
