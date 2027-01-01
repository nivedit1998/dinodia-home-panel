#include <stdio.h>
#include <string.h>
#include "bench.h"
#include "bsp/esp-bsp.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ui.h"
#ifndef CONFIG_PANEL_SAMPLE
#include "port.h"
#include "wifi.h"
#include "link.h"
#include "update.h"
static void hex(const char *what, const uint8_t *d, size_t n) { printf("%s ", what); while (n--) printf("%02x", *d++); printf("\n"); }
/* the security code on the real chip, with throwaway values; tools/check_crypto.py checks them on the Mac */
static void crypto(void) {
    uint8_t key[PUBLIC_KEY], sig[64], out[32], r[32];
    port_key_t *k = port_key_new(key);
    hex("KEY", key, sizeof key);
    hex("SIG", sig, k && port_sign(k, "panel check", 11, sig) ? 64 : 0);
    port_hmac("key", 3, "message", 7, out); hex("HMAC", out, 32);
    port_sha256("abc", 3, out); hex("SHA256", out, 32);
    port_sha1("abc", 3, out); hex("SHA1", out, 20);
    port_random(r, 32); hex("RANDOM", r, 32);
    if (!link_paired()) {                 /* save, read back, sign with what came back, forget */
        char a[40] = "record", b[40] = ""; uint8_t s2[64];
        port_key_t *again = k && port_save(a, sizeof a, k) ? port_load(b, sizeof b) : NULL;
        hex("SAVED", s2, again && !strcmp(a, b) && port_sign(again, "panel check", 11, s2) ? 64 : 0);
        port_key_free(again);
        printf("FORGOT %d\n", port_forget() && !port_load(b, sizeof b));
    }
    port_key_free(k);
}
/* "image N", then N bytes over the cable; then "update {the signed details}" installs them as if they came from the Hub */
static uint8_t *image; static size_t image_n;
static void said(int percent) { if (percent % 25 == 0 || percent > 99) printf("INSTALL %d\n", percent); }
static void receive(size_t n) {
    free(image); image = malloc(n); image_n = image ? n : 0;
    printf("READY\n");
    for (size_t at = 0; image && at < n;) { int k = uart_read_bytes(UART_NUM_0, image + at, n - at < 4096 ? n - at : 4096, pdMS_TO_TICKS(3000)); if (k <= 0) { image_n = 0; break; } at += (size_t)k; }
    printf("GOT %u\n", (unsigned)image_n);
}
static void update(const char *json) {
    cJSON *j = cJSON_Parse(json); update_t u;
    bool offered = update_offer(j, port_board(), port_version(), &u) && u.size == image_n, done = offered && update_install(&u, image, said);
    cJSON_Delete(j);
    printf("UPDATE %s\n", !offered ? "refused" : done ? "restarting" : "failed");
    if (done) port_restart();
}
static void look(void) {
    static network_t n[MAX_NETWORKS]; int k;
    wifi_look();
    for (int i = 0; (k = wifi_found(n, MAX_NETWORKS)) < 0 && i < 100; i++) vTaskDelay(pdMS_TO_TICKS(100));
    printf("NETWORKS %d, state %d\n", k, wifi_state());          /* how many, not which */
}
#endif

static lv_display_t *screen;
static int px, py; static bool down;
static int64_t began, last;
static int64_t drawn, most;                 /* drawing alone, without waiting for the screen */
static int frames, slow; static int64_t worst, total, worst_gap;
static void timed(lv_event_t *e) {
    int64_t t = esp_timer_get_time();
    if (lv_event_get_code(e) == LV_EVENT_RENDER_START) { began = t; return; }
    if (lv_event_get_code(e) == LV_EVENT_FLUSH_START) { drawn += t - began; if (t - began > most) most = t - began; return; }
    int64_t took = t - began, gap = began - last;
    frames++; total += took;
    if (took > worst) worst = took;
    if (took > 33000) slow++;
    if (gap < 200000 && gap > worst_gap) worst_gap = gap;       /* within one movement */
    last = began;
}
static void read_finger(lv_indev_t *i, lv_indev_data_t *d) { (void)i; d->point.x = px; d->point.y = py; d->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED; }
/* the picture last shown, as runs of equal pixels: count and colour, in hex */
static void shot(void) {
    size_t n = PANEL_W * PANEL_H, b = LV_COLOR_FORMAT_GET_SIZE(lv_display_get_color_format(screen));
    uint8_t *copy = heap_caps_malloc(n * b, MALLOC_CAP_SPIRAM);
    if (!copy) return;
    bsp_display_lock(0);
    lv_refr_now(screen);
    memcpy(copy, lv_display_get_buf_active(screen)->data, n * b);
    bsp_display_unlock();
    printf("SHOT %u\n", (unsigned)b);
    for (size_t i = 0, k = 0; i < n; i += k) {
        const uint8_t *c = copy + i * b;
        for (k = 1; i + k < n && k < 0xffff && !memcmp(c, c + k * b, b); k++) { }
        printf("%x:%x,", (unsigned)k, (unsigned)(c[0] | c[1] << 8 | (b == 3 ? c[2] << 16 : 0)));
        if (i / 4096 != (i + k) / 4096) { printf("\n"); vTaskDelay(1); }
    }
    printf("\nEND\n");
    free(copy);
}
static void listen(void *u) {
    (void)u;
    static char line[500]; int n = 0, a, b, c, d;
    for (;;) {
        uint8_t ch;
        if (uart_read_bytes(UART_NUM_0, &ch, 1, portMAX_DELAY) != 1) continue;
        if (ch != '\n') { if (n < 499) line[n++] = (char)ch; continue; }
        line[n] = 0; n = 0;
        if (sscanf(line, "tap %d %d", &a, &b) == 2) { px = a; py = b; down = true; vTaskDelay(pdMS_TO_TICKS(80)); down = false; }
        else if (sscanf(line, "drag %d %d %d %d", &a, &b, &c, &d) == 4) {
            px = a; py = b; down = true; vTaskDelay(pdMS_TO_TICKS(80));
            for (int k = 1; k <= 40; k++) { px = a + (c - a) * k / 40; py = b + (d - b) * k / 40; vTaskDelay(pdMS_TO_TICKS(16)); }
            down = false;
        } else if (!strcmp(line, "stats")) {
            printf("STATS frames %d, drawing average %.1f ms, worst %.1f ms; with waiting %.1f ms, worst %.1f ms, over 33 ms %d, longest gap %.1f ms, showing %s, free internal %u\n", frames, frames ? drawn / 1e3 / frames : 0.0, most / 1e3, frames ? total / 1e3 / frames : 0.0, worst / 1e3, slow,
                   worst_gap / 1e3, ui_showing(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            frames = slow = 0; worst = total = worst_gap = drawn = most = 0;
        } else if (!strcmp(line, "shot")) shot();
#ifndef CONFIG_PANEL_SAMPLE
        else if (!strcmp(line, "crypto")) crypto();
        else if (!strcmp(line, "look")) look();
        else if (!strncmp(line, "image ", 6)) receive((size_t)atoi(line + 6));
        else if (!strncmp(line, "update ", 7)) update(line + 7);
#endif
        printf("OK\n");
    }
}
void bench_start(lv_display_t *d) {
    screen = d;
    lv_display_add_event_cb(d, timed, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(d, timed, LV_EVENT_RENDER_READY, NULL);
    lv_display_add_event_cb(d, timed, LV_EVENT_FLUSH_START, NULL);
    lv_indev_t *i = lv_indev_create();
    lv_indev_set_type(i, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(i, read_finger);
    uart_driver_install(UART_NUM_0, 32768, 0, 0, NULL, 0);
    xTaskCreate(listen, "bench", 12288, NULL, 3, NULL);
}
