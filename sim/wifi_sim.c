/* Pretend networks. Password "wrongpass" is refused, "Neighbour" has no Hub, and on "Home Wi-Fi Guest" the first code runs out. */
#include <string.h>
#include "lvgl.h"
#include "wifi.h"
static uint32_t since; static wifi_state_t then = WIFI_OFF; static bool looked;
void wifi_look(void) { since = lv_tick_get(); looked = false; }
int wifi_found(network_t *out, int max) {
    static const network_t all[] = { { "Home Wi-Fi", true }, { "Home Wi-Fi Guest", false }, { "Neighbour", false } };
    if (!looked && lv_tick_elaps(since) < 1700) return -1;
    looked = true;
    int n = max < 3 ? max : 3;
    memcpy(out, all, (size_t)n * sizeof *all);
    return n;
}
void wifi_join(const char *name, const char *password) { (void)name; since = lv_tick_get(); then = strcmp(password, "wrongpass") ? WIFI_ON : WIFI_WRONG; }
wifi_state_t wifi_state(void) { return then == WIFI_OFF ? WIFI_OFF : lv_tick_elaps(since) < 1700 ? WIFI_TRYING : then; }
