/* Finds Hubs with the Mac's own mDNS. A name here is only a hint: nothing is trusted until pairing or a saved pin says so. */
#include <dns_sd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "port_mac.h"

typedef struct { port_hub_t *out; int n, max; } list_t;
static int64_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
/* answers until `done` or the time is up */
static void listen_to(DNSServiceRef r, int wait, const bool *done) {
    int64_t end = ms() + wait;
    for (int64_t left; !(done && *done) && (left = end - ms()) > 0;) {
        struct pollfd p = { .fd = DNSServiceRefSockFD(r), .events = POLLIN };
        if (poll(&p, 1, (int)left) <= 0 || DNSServiceProcessResult(r) != kDNSServiceErr_NoError) break;
    }
    DNSServiceRefDeallocate(r);
}
static void DNSSD_API named(DNSServiceRef r, DNSServiceFlags f, uint32_t i, DNSServiceErrorType e, const char *name, const char *type, const char *domain, void *to) {
    (void)r; (void)i; (void)type; (void)domain;
    list_t *l = to;
    if (e || !(f & kDNSServiceFlagsAdd) || l->n == l->max || strlen(name) >= sizeof l->out->name) return;
    if (strncmp(name, "Dinodia OS ", 11) || !strncmp(name, "Dinodia OS Setup ", 17)) return;
    for (int k = 0; k < l->n; k++) if (!strcmp(l->out[k].name, name)) return;
    strcpy(l->out[l->n++].name, name);
}
typedef struct { char host[kDNSServiceMaxDomainName]; uint16_t port; uint32_t ip; bool here, done; } where_t;
static void DNSSD_API placed(DNSServiceRef r, DNSServiceFlags f, uint32_t i, DNSServiceErrorType e, const char *full, const char *host, uint16_t port, uint16_t n, const unsigned char *txt, void *to) {
    (void)r; (void)f; (void)i; (void)full; (void)n; (void)txt;     /* its path is the tenant app's, not the panel's */
    where_t *w = to;
    if (e || w->done) return;
    snprintf(w->host, sizeof w->host, "%s", host); w->port = ntohs(port); w->done = true;
}
static void DNSSD_API addressed(DNSServiceRef r, DNSServiceFlags f, uint32_t i, DNSServiceErrorType e, const char *host, const struct sockaddr *a, uint32_t ttl, void *to) {
    (void)r; (void)i; (void)host; (void)ttl;
    where_t *w = to;
    if (e || w->done || !(f & kDNSServiceFlagsAdd) || !a || a->sa_family != AF_INET) return;
    uint32_t ip = ntohl(((const struct sockaddr_in *)a)->sin_addr.s_addr);
    bool home = ip >> 24 == 10 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8;
    if (w->here ? ip >> 24 != 127 : !home) return;                  /* only ever a private address */
    w->ip = ip; w->done = true;
}
int find_hubs(port_hub_t *out, int max, bool here) {
    uint32_t on = here ? kDNSServiceInterfaceIndexLocalOnly : kDNSServiceInterfaceIndexAny;
    list_t l = { out, 0, max };
    DNSServiceRef r;
    if (DNSServiceBrowse(&r, 0, on, "_https._tcp", "local.", named, &l)) return 0;
    listen_to(r, 1200, NULL);
    int good = 0;
    for (int k = 0; k < l.n; k++) {
        where_t w = { .here = here };
        if (DNSServiceResolve(&r, 0, on, out[k].name, "_https._tcp", "local.", placed, &w)) continue;
        listen_to(r, 1500, &w.done);
        if (!w.done || !w.port) continue;
        w.done = false;
        if (DNSServiceGetAddrInfo(&r, 0, on, kDNSServiceProtocol_IPv4, w.host, addressed, &w)) continue;
        listen_to(r, 1500, &w.done);
        if (!w.done) continue;
        port_hub_t h = { .ip = w.ip, .port = w.port };
        strcpy(h.name, out[k].name);
        out[good++] = h;
    }
    return good;
}
