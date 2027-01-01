/* What first-time setup needs from Wi-Fi. board/main/wifi_esp.c is the real one; sim/wifi_sim.c pretends. */
#ifndef WIFI_H
#define WIFI_H
#include <stdbool.h>
#define MAX_NETWORKS 16
typedef struct { char name[33]; bool locked; } network_t;
typedef enum { WIFI_OFF, WIFI_TRYING, WIFI_ON, WIFI_WRONG, WIFI_FAILED } wifi_state_t;      /* wrong: the password */
void wifi_look(void);                                   /* start looking around */
int wifi_found(network_t *out, int max);                /* strongest first; -1 while still looking */
void wifi_join(const char *name, const char *password); /* kept only once it has worked */
wifi_state_t wifi_state(void);
#endif
