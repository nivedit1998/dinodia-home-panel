/* Wi-Fi for the board. The radio is an ESP32-C6 beside the P4; esp_wifi_remote makes it look like the chip's own. */
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mdns.h"
#include "nvs.h"
#include "board.h"
#include "port.h"
#include "wifi.h"
static const char *TAG = "wifi";
#define SPACE "wifi"
typedef struct { char name[33], password[65]; } net_t;

static portMUX_TYPE guard = portMUX_INITIALIZER_UNLOCKED;
static volatile wifi_state_t state = WIFI_OFF;
static volatile bool looking, want, trying_new;
static net_t saved, now;                        /* `now` is being used; it is saved once it has worked */
static network_t seen[MAX_NETWORKS]; static int seen_n;
static esp_timer_handle_t again;
static int tries;

bool wifi_on(void) { return state == WIFI_ON; }
bool wifi_known(void) { return saved.name[0]; }
const char *wifi_name(void) { return saved.name; }
wifi_state_t wifi_state(void) { return state; }

static void keep(void) {
    nvs_handle_t h;
    if (!memcmp(&saved, &now, sizeof now) || nvs_open(SPACE, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, "network", &now, sizeof now) == ESP_OK && nvs_commit(h) == ESP_OK) saved = now;
    nvs_close(h);
}
static void connect_now(void *u) { (void)u; if (want) esp_wifi_connect(); }
static void use(const net_t *n) {
    wifi_config_t c = { .sta = { .threshold.authmode = n->password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN, .sae_pwe_h2e = WPA3_SAE_PWE_BOTH, .pmf_cfg.capable = true,
                                 .scan_method = WIFI_ALL_CHANNEL_SCAN, .sort_method = WIFI_CONNECT_AP_BY_SIGNAL } };
    memcpy(c.sta.ssid, n->name, strnlen(n->name, 32)); memcpy(c.sta.password, n->password, strnlen(n->password, 64));
    now = *n; tries = 0;
    esp_err_t e = esp_wifi_set_config(WIFI_IF_STA, &c);
    port_wipe(&c, sizeof c);
    if (e != ESP_OK) ESP_LOGW(TAG, "settings refused: %s", esp_err_to_name(e));
    want = true;
    connect_now(NULL);
}
static void collect(void) {
    uint16_t n = 40;
    wifi_ap_record_t *all = calloc(n, sizeof *all);
    network_t out[MAX_NETWORKS]; int k = 0;
    if (all && esp_wifi_scan_get_ap_records(&n, all) == ESP_OK)     /* strongest first */
        for (int i = 0; i < n && k < MAX_NETWORKS; i++) {
            bool twice = !all[i].ssid[0];
            for (int j = 0; j < k; j++) twice |= !strcmp(out[j].name, (char *)all[i].ssid);
            if (twice) continue;
            strlcpy(out[k].name, (char *)all[i].ssid, sizeof out[k].name);
            out[k++].locked = all[i].authmode != WIFI_AUTH_OPEN && all[i].authmode != WIFI_AUTH_OWE;
        }
    free(all);
    taskENTER_CRITICAL(&guard); memcpy(seen, out, sizeof seen); seen_n = k; looking = false; taskEXIT_CRITICAL(&guard);
}
static void happened(void *u, esp_event_base_t base, int32_t id, void *data) {
    (void)u;
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) { tries = 0; trying_new = false; keep(); state = WIFI_ON; ESP_LOGI(TAG, "joined"); return; }
    if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) { if (state == WIFI_ON) state = WIFI_TRYING; return; }
    if (base != WIFI_EVENT) return;
    if (id == WIFI_EVENT_SCAN_DONE) collect();
    else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        int why = ((wifi_event_sta_disconnected_t *)data)->reason;
        ESP_LOGW(TAG, "not connected, reason %d", why);
        if (!want) return;
        tries++;
        if (!trying_new) { state = WIFI_TRYING; esp_timer_stop(again); esp_timer_start_once(again, (tries < 5 ? 1000 : 10000) * 1000ULL); return; }   /* the saved network: for as long as it takes */
        bool wrong = why == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || why == WIFI_REASON_HANDSHAKE_TIMEOUT || why == WIFI_REASON_AUTH_FAIL || why == WIFI_REASON_MIC_FAILURE;
        if (tries < (wrong ? 2 : 4)) { esp_timer_stop(again); esp_timer_start_once(again, 300 * 1000ULL); return; }
        want = trying_new = false;
        state = wrong ? WIFI_WRONG : WIFI_FAILED;
    }
}
void wifi_look(void) {
    taskENTER_CRITICAL(&guard); bool busy = looking; looking = true; taskEXIT_CRITICAL(&guard);
    if (busy) return;
    if (state != WIFI_ON) { want = false; esp_wifi_disconnect(); state = WIFI_OFF; }        /* it cannot look while it is trying to join */
    if (esp_wifi_scan_start(NULL, false) != ESP_OK) { ESP_LOGW(TAG, "could not look for networks"); looking = false; seen_n = 0; }
}
int wifi_found(network_t *out, int max) {
    taskENTER_CRITICAL(&guard);
    int n = looking ? -1 : seen_n < max ? seen_n : max;
    if (n > 0) memcpy(out, seen, (size_t)n * sizeof *out);
    taskEXIT_CRITICAL(&guard);
    return n;
}
void wifi_join(const char *name, const char *password) {
    net_t n = {0};
    strlcpy(n.name, name, sizeof n.name); strlcpy(n.password, password, sizeof n.password);
    state = WIFI_TRYING;
    want = false; esp_wifi_disconnect(); esp_timer_stop(again);
    trying_new = true;
    use(&n);
    port_wipe(&n, sizeof n);
}
void wifi_start(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_set_hostname(esp_netif_create_default_wifi_sta(), "dinodia-panel");
    wifi_init_config_t c = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&c));
    esp_wifi_set_storage(WIFI_STORAGE_RAM);                 /* the network is kept here, once, not in the radio too */
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, happened, NULL);
    esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, happened, NULL);
    esp_timer_create(&(esp_timer_create_args_t){ .callback = connect_now, .name = "wifi" }, &again);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);                          /* it is on mains power, and a tap should be quick */
    if (mdns_init() == ESP_OK) mdns_hostname_set("dinodia-panel");
    nvs_handle_t h; size_t n = sizeof saved;
    if (nvs_open(SPACE, NVS_READONLY, &h) == ESP_OK) { if (nvs_get_blob(h, "network", &saved, &n) != ESP_OK || n != sizeof saved) memset(&saved, 0, sizeof saved); nvs_close(h); }
    if (saved.name[0]) { state = WIFI_TRYING; use(&saved); }
}
