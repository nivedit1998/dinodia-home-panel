/* The board's side of src/port.h, with mbedTLS, mDNS and the flash's own storage. Same rules as sim/port_mac.c. */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "bootloader_random.h"
#include "esp_log.h"
#include "esp_random.h"
#include "mbedtls/constant_time.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/md.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/pk.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/sha1.h"
#include "mbedtls/sha256.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "mdns.h"
#include "nvs.h"
#include "port.h"
#include "store.h"
#include "board.h"
#define WAIT_S 5
static const char *TAG = "port";

/* Wi-Fi is a separate chip here, so its radio noise never reaches the P4: the generator's own noise source must stay on. */
void port_start(void) { bootloader_random_enable(); }
void port_random(void *out, size_t n) { esp_fill_random(out, n); }
uint32_t panel_random(void) { return esp_random(); }
static int dice(void *u, unsigned char *out, size_t n) { (void)u; esp_fill_random(out, n); return 0; }
void port_sha256(const void *in, size_t n, uint8_t out[32]) { if (mbedtls_sha256(in, n, out, 0)) abort(); }
void port_sha1(const void *in, size_t n, uint8_t out[20]) { if (mbedtls_sha1(in, n, out)) abort(); }
void port_hmac(const void *key, size_t key_n, const void *in, size_t n, uint8_t out[32]) { if (mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, key_n, in, n, out)) abort(); }
bool port_same(const void *a, const void *b, size_t n) { return !mbedtls_ct_memcmp(a, b, n); }
void port_wipe(void *p, size_t n) { mbedtls_platform_zeroize(p, n); }

/* ---- the panel's own key ---- */
static bool spki(mbedtls_pk_context *k, uint8_t out[PUBLIC_KEY]) {
    uint8_t der[160];
    int n = mbedtls_pk_write_pubkey_der(k, der, sizeof der);            /* written at the end */
    if (n != PUBLIC_KEY) return false;
    memcpy(out, der + sizeof der - n, PUBLIC_KEY);
    return true;
}
void port_key_free(port_key_t *k) { if (k) { mbedtls_pk_free((mbedtls_pk_context *)k); free(k); } }
port_key_t *port_key_new(uint8_t out[PUBLIC_KEY]) {
    mbedtls_pk_context *k = malloc(sizeof *k);
    if (!k) return NULL;
    mbedtls_pk_init(k);
    if (!mbedtls_pk_setup(k, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) && !mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(*k), dice, NULL) && spki(k, out)) return (port_key_t *)k;
    port_key_free((port_key_t *)k);
    return NULL;
}
bool port_sign(port_key_t *key, const void *in, size_t n, uint8_t out[64]) {
    mbedtls_ecp_keypair *e = mbedtls_pk_ec(*(mbedtls_pk_context *)key);
    uint8_t hash[32]; mbedtls_mpi r, s, d; mbedtls_ecp_group g;
    mbedtls_mpi_init(&r); mbedtls_mpi_init(&s); mbedtls_mpi_init(&d); mbedtls_ecp_group_init(&g);
    port_sha256(in, n, hash);
    bool ok = !mbedtls_ecp_export(e, &g, &d, NULL) && !mbedtls_ecdsa_sign(&g, &r, &s, &d, hash, sizeof hash, dice, NULL)
        && !mbedtls_mpi_write_binary(&r, out, 32) && !mbedtls_mpi_write_binary(&s, out + 32, 32);
    mbedtls_mpi_free(&r); mbedtls_mpi_free(&s); mbedtls_mpi_free(&d); mbedtls_ecp_group_free(&g);
    return ok;
}

/* ---- saved pairing: one blob, which NVS replaces whole or not at all ---- */
#define SPACE "panel"
#define ITEM "paired"
bool port_save(const void *record, size_t n, port_key_t *key) {
    uint8_t all[2048], der[160]; nvs_handle_t h;
    int k = mbedtls_pk_write_key_der((mbedtls_pk_context *)key, der, sizeof der);
    bool ok = k > 0 && n + (size_t)k <= sizeof all && nvs_open(SPACE, NVS_READWRITE, &h) == ESP_OK;
    if (ok) {
        memcpy(all, record, n); memcpy(all + n, der + sizeof der - k, (size_t)k);
        ok = nvs_set_blob(h, ITEM, all, n + (size_t)k) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
    }
    port_wipe(all, sizeof all); port_wipe(der, sizeof der);
    if (!ok) ESP_LOGE(TAG, "the pairing could not be saved");
    return ok;
}
port_key_t *port_load(void *record, size_t n) {
    uint8_t all[2048]; size_t got = sizeof all; nvs_handle_t h;
    if (nvs_open(SPACE, NVS_READONLY, &h) != ESP_OK) return NULL;
    bool ok = nvs_get_blob(h, ITEM, all, &got) == ESP_OK && got > n;
    nvs_close(h);
    mbedtls_pk_context *k = ok ? malloc(sizeof *k) : NULL;
    if (k) {
        mbedtls_pk_init(k);
        if (mbedtls_pk_parse_key(k, all + n, got - n, NULL, 0, dice, NULL) || mbedtls_pk_get_bitlen(k) != 256) { port_key_free((port_key_t *)k); k = NULL; }
        else memcpy(record, all, n);
    }
    port_wipe(all, sizeof all);
    return (port_key_t *)k;
}
bool port_forget(void) {
    nvs_handle_t h;
    if (nvs_open(SPACE, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t e = nvs_erase_key(h, ITEM);
    bool ok = (e == ESP_OK || e == ESP_ERR_NVS_NOT_FOUND) && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

/* ---- finding Hubs. A name here is only a hint ---- */
int port_find(port_hub_t *out, int max) {
    mdns_result_t *all = NULL;
    int n = 0;
    if (!wifi_on() || mdns_query_ptr("_https", "_tcp", 2500, 20, &all) != ESP_OK) return 0;
    for (mdns_result_t *r = all; r && n < max; r = r->next) {
        const char *name = r->instance_name;
        if (!name || strlen(name) >= sizeof out->name || strncmp(name, "Dinodia OS ", 11) || !strncmp(name, "Dinodia OS Setup ", 17) || !r->port) continue;
        bool twice = false;
        for (int k = 0; k < n; k++) twice |= !strcmp(out[k].name, name);
        for (mdns_ip_addr_t *a = r->addr; a && !twice; a = a->next) {
            if (a->addr.type != ESP_IPADDR_TYPE_V4) continue;
            uint32_t ip = ntohl(a->addr.u_addr.ip4.addr);
            if (ip >> 24 != 10 && ip >> 20 != 0xAC1 && ip >> 16 != 0xC0A8) continue;            /* only ever a private address */
            out[n] = (port_hub_t){ .ip = ip, .port = r->port };
            strcpy(out[n++].name, name);
            break;
        }
    }
    mdns_query_results_free(all);
    return n;
}

/* ---- one TLS connection ---- */
struct port_conn { int fd; mbedtls_ssl_context ssl; char host[64]; };
const char *port_host(const port_conn_t *c) { return c->host; }
void port_close(port_conn_t *c) {
    if (!c) return;
    if (c->fd >= 0) { mbedtls_ssl_close_notify(&c->ssl); close(c->fd); }
    mbedtls_ssl_free(&c->ssl);
    free(c);
}
/* a socket time-out ends the connection, as it does on the Mac */
static int give(void *u, const unsigned char *d, size_t n) { int r = send(*(int *)u, d, n, 0); return r < 0 ? MBEDTLS_ERR_NET_SEND_FAILED : r; }
static int take(void *u, unsigned char *d, size_t n) { int r = recv(*(int *)u, d, n, 0); return r < 0 ? MBEDTLS_ERR_NET_RECV_FAILED : r; }
/* the Hub's own name: dinodia-, 20 hex digits, .local */
static bool own_name(const mbedtls_x509_crt *x, char out[64]) {
    for (const mbedtls_x509_sequence *s = &x->subject_alt_names; s; s = s->next) {
        if ((s->buf.tag & 0x1f) != MBEDTLS_X509_SAN_DNS_NAME || s->buf.len != 34) continue;
        memcpy(out, s->buf.p, 34); out[34] = 0;
        if (!strncmp(out, "dinodia-", 8) && strspn(out + 8, "0123456789abcdef") == 20 && !strcmp(out + 28, ".local")) return true;
    }
    return false;
}
static const mbedtls_ssl_config *rules(void) {
    static mbedtls_ssl_config c; static bool ready;
    if (ready) return &c;
    mbedtls_ssl_config_init(&c);
    if (mbedtls_ssl_config_defaults(&c, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) return NULL;
    mbedtls_ssl_conf_authmode(&c, MBEDTLS_SSL_VERIFY_NONE);             /* trust comes from comparing `seen`, never from an issuer */
    mbedtls_ssl_conf_rng(&c, dice, NULL);
    mbedtls_ssl_conf_min_tls_version(&c, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_session_tickets(&c, MBEDTLS_SSL_SESSION_TICKETS_DISABLED);     /* always a whole handshake, so always a certificate */
    ready = true;
    return &c;
}
static port_conn_t *connect_as(const port_hub_t *at, const char *name, uint8_t seen[32], char own[64]) {
    const mbedtls_ssl_config *conf = rules();
    port_conn_t *c = conf ? calloc(1, sizeof *c) : NULL;
    if (!c) return NULL;
    mbedtls_ssl_init(&c->ssl);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(at->port), .sin_addr.s_addr = htonl(at->ip) };
    struct timeval wait = { .tv_sec = WAIT_S };
    char ip[16];
    snprintf(c->host, sizeof c->host, "%s:%d", name ? name : inet_ntoa_r(to.sin_addr, ip, sizeof ip), at->port);
    c->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (c->fd < 0) { port_close(c); return NULL; }
    int flags = fcntl(c->fd, F_GETFL, 0), error = 0, one = 1; socklen_t size = sizeof error;
    setsockopt(c->fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait); setsockopt(c->fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
    setsockopt(c->fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    fcntl(c->fd, F_SETFL, flags | O_NONBLOCK);              /* an address nobody answers must not hold everything up */
    fd_set w; FD_ZERO(&w); FD_SET(c->fd, &w);
    bool ok = !connect(c->fd, (struct sockaddr *)&to, sizeof to)
        || (errno == EINPROGRESS && select(c->fd + 1, NULL, &w, NULL, &wait) > 0 && !getsockopt(c->fd, SOL_SOCKET, SO_ERROR, &error, &size) && !error);
    fcntl(c->fd, F_SETFL, flags);
    ok = ok && !mbedtls_ssl_setup(&c->ssl, conf) && !mbedtls_ssl_set_hostname(&c->ssl, name);
    if (ok) mbedtls_ssl_set_bio(&c->ssl, &c->fd, give, take, NULL);
    int r = ok ? mbedtls_ssl_handshake(&c->ssl) : -1;
    const mbedtls_x509_crt *x = r ? NULL : mbedtls_ssl_get_peer_cert(&c->ssl);
    if (!x) { if (ok) ESP_LOGW(TAG, "no secure connection (-0x%x)", -r); port_close(c); return NULL; }
    port_sha256(x->pk_raw.p, x->pk_raw.len, seen);
    if (!own_name(x, own)) own[0] = 0;
    return c;
}
/* A Hub answers only to its own name, which its certificate gives. So the first time greet once to read it, then again by that name. */
port_conn_t *port_connect(port_hub_t *at, uint8_t seen[32]) {
    uint8_t first[32]; char own[64];
    if (!at->host[0]) {
        port_conn_t *c = connect_as(at, NULL, first, own);
        if (!c || !own[0]) { if (c) memcpy(seen, first, 32); return c; }
        port_close(c);
        strcpy(at->host, own);
    }
    return connect_as(at, at->host, seen, own);
}
bool port_ready(port_conn_t *c, int ms) {
    if (mbedtls_ssl_check_pending(&c->ssl)) return true;
    struct timeval t = { .tv_sec = ms / 1000, .tv_usec = ms % 1000 * 1000 };
    fd_set r; FD_ZERO(&r); FD_SET(c->fd, &r);
    return select(c->fd + 1, &r, NULL, NULL, &t) > 0;
}
bool port_read(port_conn_t *c, void *out, size_t n) {
    for (size_t at = 0; at < n;) { int got = mbedtls_ssl_read(&c->ssl, (uint8_t *)out + at, n - at); if (got <= 0) return false; at += (size_t)got; }
    return true;
}
bool port_write(port_conn_t *c, const void *in, size_t n) {
    for (size_t at = 0; at < n;) { int put = mbedtls_ssl_write(&c->ssl, (const uint8_t *)in + at, n - at); if (put <= 0) return false; at += (size_t)put; }
    return true;
}

/* The clock on the wall comes from the Hub's answers, so it is right without internet. Nothing is trusted because of it. */
void port_date(const char *http) {
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    struct tm t = {0}; char m[4];
    if (sscanf(http, "%*3s, %2d %3s %4d %2d:%2d:%2d GMT", &t.tm_mday, m, &t.tm_year, &t.tm_hour, &t.tm_min, &t.tm_sec) != 6) return;
    const char *at = strstr(months, m);
    if (!at || (at - months) % 3 || t.tm_year < 2026 || t.tm_year > 2100) return;
    int y = t.tm_year, mo = (int)(at - months) / 3 + 1;     /* days since 1970 */
    y -= mo <= 2;
    long era = y / 400, yoe = y - era * 400, doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + t.tm_mday - 1;
    time_t now = (time_t)(era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec;
    long off = (long)(now - time(NULL));
    if (off > 2 || off < -2) settimeofday(&(struct timeval){ .tv_sec = now }, NULL);
}
