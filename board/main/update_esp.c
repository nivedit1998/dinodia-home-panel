/* Two software slots. A new version runs on trial: unless it reaches the Hub in time, the one before it comes back. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "sodium.h"
#include "board.h"
#include "port.h"
static const char *TAG = "update";
#ifndef CONFIG_PANEL_BREAK
#define CONFIG_PANEL_BREAK 0
#endif
#define TRIES 3                         /* for one version, so a bad one cannot restart the panel for ever */

const char *port_board(void) { return "waveshare-p4-7b"; }
const char *port_version(void) { return esp_app_get_description()->version; }
bool port_release_signed(const void *in, size_t n, const uint8_t sig[64]) {
    uint8_t key[32]; size_t got = 0;
    return !sodium_hex2bin(key, sizeof key, CONFIG_PANEL_RELEASE_KEY, strlen(CONFIG_PANEL_RELEASE_KEY), NULL, &got, NULL) && got == 32
        && !crypto_sign_verify_detached(sig, in, n, key);
}
typedef struct { char version[16]; uint8_t tries; } tried_t;
bool port_update_try(const char *version) {
    tried_t t = {0}; size_t n = sizeof t; nvs_handle_t h;
    if (nvs_open("update", NVS_READWRITE, &h) != ESP_OK) return false;
    if (nvs_get_blob(h, "tried", &t, &n) != ESP_OK || n != sizeof t || strcmp(t.version, version)) { t = (tried_t){0}; strlcpy(t.version, version, sizeof t.version); }
    bool ok = t.tries < TRIES;
    if (ok) { t.tries++; ok = nvs_set_blob(h, "tried", &t, sizeof t) == ESP_OK && nvs_commit(h) == ESP_OK; }
    nvs_close(h);
    if (!ok) ESP_LOGW(TAG, "%s was tried %d times already", version, t.tries);
    return ok;
}
bool port_update_write(const uint8_t *image, size_t n, const char *version, void (*say)(int)) {
    const esp_partition_t *to = esp_ota_get_next_update_partition(NULL);
    esp_ota_handle_t h; esp_app_desc_t d;
    if (!to || n > to->size || esp_ota_begin(to, OTA_WITH_SEQUENTIAL_WRITES, &h) != ESP_OK) return false;
    for (size_t at = 0; at < n; at += 16384) {
        if (esp_ota_write(h, image + at, n - at < 16384 ? n - at : 16384) != ESP_OK) { esp_ota_abort(h); return false; }
        say((int)(at * 99 / n));
        vTaskDelay(1);
    }
    return esp_ota_end(h) == ESP_OK && esp_ota_get_partition_description(to, &d) == ESP_OK && !strcmp(d.version, version)
        && !strcmp(d.project_name, esp_app_get_description()->project_name) && esp_ota_set_boot_partition(to) == ESP_OK;
}
void port_restart(void) { vTaskDelay(pdMS_TO_TICKS(1500)); esp_restart(); }

static volatile bool trial;
static void limit(void *u) {
    (void)u;
    for (int s = 0; s < CONFIG_PANEL_TRIAL_SECONDS && trial; s++) vTaskDelay(pdMS_TO_TICKS(1000));
    if (trial) { ESP_LOGE(TAG, "this version never reached the Hub: going back"); esp_ota_mark_app_invalid_rollback_and_reboot(); }
    vTaskDelete(NULL);
}
void update_trial(void) {
    esp_ota_img_states_t s;
    ESP_LOGI(TAG, "version %s in %s", port_version(), esp_ota_get_running_partition()->label);
    trial = esp_ota_get_state_partition(esp_ota_get_running_partition(), &s) == ESP_OK && s == ESP_OTA_IMG_PENDING_VERIFY;
    if (trial) { ESP_LOGW(TAG, "on trial"); xTaskCreate(limit, "trial", 4096, NULL, 10, NULL); }
}
void port_update_good(void) {
    if (!trial || CONFIG_PANEL_BREAK == 2) return;
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) { trial = false; ESP_LOGI(TAG, "kept"); }
}
