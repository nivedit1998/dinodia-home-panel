/* The wall screen: starts the display, touch and Wi-Fi, then runs the same screens and Hub connection as the Mac simulator. */
#include <stdlib.h>
#include <time.h>
#include "bsp/esp-bsp.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "bench.h"
#include "board.h"
#include "link.h"
#include "ui.h"
static const char *TAG = "panel";
static void backlight(int percent) { bsp_display_brightness_set(percent); }

#ifdef CONFIG_PANEL_SAMPLE
#include "esp_spiffs.h"
#include "hub.h"
#include "wifi.h"
void panel_ask(ask_t what) { hub_ask(what); }
void panel_pairing(pairing_t *out) { hub_pairing(out); }
void wifi_look(void) {}
int wifi_found(network_t *out, int max) { (void)max; out[0] = (network_t){ "Home Wi-Fi", true }; return 1; }
void wifi_join(const char *name, const char *password) { (void)name; (void)password; }
wifi_state_t wifi_state(void) { return WIFI_ON; }
static home_t *begin(bool *setup) {
    esp_vfs_spiffs_conf_t files = { .base_path = "/sample", .partition_label = "sample", .max_files = 2 };
    *setup = false;
    home_t *h = sample_home();
    if (esp_vfs_spiffs_register(&files) != ESP_OK || !hub_start(h, "/sample")) return NULL;
    hub_start_up(2600);
    return h;
}
static bool arrived(home_t *h, int ms) { (void)h; return hub_tick(ms); }
#else
static home_t home;                 /* nearly 1 MB: in PSRAM, so it cannot start ready-made */
void panel_ask(ask_t what) { link_ask(what == ASK_SETUP_DONE ? ASK_RECONNECT : what); }
void panel_pairing(pairing_t *out) { link_pairing(out); }
static void *big(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }       /* messages have thousands of small parts: keep them out of the fast memory */
static home_t *begin(bool *setup) {
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) { ESP_ERROR_CHECK(nvs_flash_erase()); e = nvs_flash_init(); }
    ESP_ERROR_CHECK(e);
    port_start();
    update_trial();
#if CONFIG_PANEL_BREAK == 1
    abort();
#endif
    cJSON_InitHooks(&(cJSON_Hooks){ .malloc_fn = big, .free_fn = free });
    setenv("TZ", "GMT0BST,M3.5.0/1,M10.5.0", 1); tzset();
    home.name = "Home"; home.version = esp_app_get_description()->version; home.update = NONE; home.link = LINK_JOINING; home.plan = PLAN_LOADING;
    home_forget(&home);
    wifi_start();
    home.wifi = wifi_name();
    if (!link_start()) return NULL;
    *setup = !link_paired() || !wifi_known();
    return &home;
}
static bool arrived(home_t *h, int ms) {
    static int without;                                 /* how long Wi-Fi has been away */
    link_quiet(lv_display_get_inactive_time(NULL) > CONFIG_PANEL_QUIET_SECONDS * 1000);
    bool changed = link_poll(h);
    if (wifi_on()) {
        without = 0;
        if (h->link == LINK_NO_WIFI) { home_link(h, LINK_JOINING); link_ask(ASK_RECONNECT); changed = true; }
    } else if ((without += ms) > 12000 && !h->hub_connected && h->link != LINK_NO_WIFI) { home_link(h, LINK_NO_WIFI); changed = true; }
    return changed;
}
#endif
bool panel_has_wifi(void) { return true; }

void app_main(void) {
    bool setup;
    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = { .task_priority = 4, .task_stack = 16384, .task_affinity = 1, .task_max_sleep_ms = 20, .timer_period_ms = 2, .task_stack_caps = MALLOC_CAP_INTERNAL },
        .buffer_size = BSP_LCD_H_RES * BSP_LCD_V_RES, .double_buffer = true,
    };
    lv_display_t *d = bsp_display_start_with_config(&cfg);
    home_t *h = d ? begin(&setup) : NULL;
    if (!h) { ESP_LOGE(TAG, "could not start"); return; }
    bsp_display_lock(0);
    ui_init(h, setup, backlight);
    bench_start(d);
    bsp_display_unlock();
    backlight(90);
    ESP_LOGI(TAG, "started; free memory: internal %u, PSRAM %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    for (int64_t last = esp_timer_get_time();;) {
        vTaskDelay(pdMS_TO_TICKS(8));
        int64_t now = esp_timer_get_time();
        time_t t = time(NULL);
        struct tm c;
        localtime_r(&t, &c);
        bsp_display_lock(0);
        if (c.tm_year > 120) ui_set_time(c.tm_hour, c.tm_min);
        if (arrived(h, (int)((now - last) / 1000))) ui_hub_changed();
        bsp_display_unlock();
        last = now;
    }
}
