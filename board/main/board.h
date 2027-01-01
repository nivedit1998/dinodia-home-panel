#pragma once
#include <stdbool.h>
void port_start(void);
void update_trial(void);            /* first of all: a new version has to prove itself */
void wifi_start(void);              /* joins the saved network, if there is one */
bool wifi_on(void);
bool wifi_known(void);              /* a network is saved */
const char *wifi_name(void);
