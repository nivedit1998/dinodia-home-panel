#pragma once
#include <stdbool.h>
void port_start(void);
void wifi_start(void);              /* joins the saved network, if there is one */
bool wifi_on(void);
bool wifi_known(void);              /* a network is saved */
const char *wifi_name(void);
