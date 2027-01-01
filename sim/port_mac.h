#ifndef PORT_MAC_H
#define PORT_MAC_H
#include "port.h"
void port_hub(int port);                                    /* only the Hub on this Mac: 127.0.0.1 and this port */
void port_network(bool here);                               /* every Hub mDNS finds; `here`: only those this Mac itself announces, for tests */
void port_keep_in(const char *file, const char *item);      /* a file, a Keychain item, or neither: forget on closing */
int find_hubs(port_hub_t *out, int max, bool here);
#endif
