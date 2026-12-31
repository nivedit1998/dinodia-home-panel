/* The Mac's side of src/port.h, with OpenSSL 3. Talks to one address, set by port_hub(). Keys live in memory only. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <openssl/core_names.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include "port.h"
#include "port_mac.h"
#define WAIT_S 5

static int hub_port;
static char host[32];
void port_hub(int port) { hub_port = port; snprintf(host, sizeof host, "127.0.0.1:%d", port); signal(SIGPIPE, SIG_IGN); }
const char *port_host(void) { return host; }

void port_random(void *out, size_t n) { if (RAND_bytes(out, (int)n) != 1) abort(); }
void port_sha256(const void *in, size_t n, uint8_t out[32]) { if (!EVP_Digest(in, n, out, NULL, EVP_sha256(), NULL)) abort(); }
void port_sha1(const void *in, size_t n, uint8_t out[20]) { if (!EVP_Digest(in, n, out, NULL, EVP_sha1(), NULL)) abort(); }
void port_hmac(const void *key, size_t key_n, const void *in, size_t n, uint8_t out[32]) { if (!HMAC(EVP_sha256(), key, (int)key_n, in, n, out, NULL)) abort(); }
bool port_same(const void *a, const void *b, size_t n) { return !CRYPTO_memcmp(a, b, n); }
void port_wipe(void *p, size_t n) { OPENSSL_cleanse(p, n); }

port_key_t *port_key_new(uint8_t out[PUBLIC_KEY]) {
    EVP_PKEY *k = EVP_EC_gen("P-256");
    uint8_t *p = out;
    if (k && i2d_PUBKEY(k, NULL) == PUBLIC_KEY && i2d_PUBKEY(k, &p) == PUBLIC_KEY) return (port_key_t *)k;
    EVP_PKEY_free(k);
    return NULL;
}
void port_key_free(port_key_t *k) { EVP_PKEY_free((EVP_PKEY *)k); }
bool port_sign(port_key_t *k, const void *in, size_t n, uint8_t out[64]) {
    uint8_t der[80]; const uint8_t *p = der; size_t len = sizeof der;
    EVP_MD_CTX *m = EVP_MD_CTX_new();
    ECDSA_SIG *s = NULL;
    bool ok = m && EVP_DigestSignInit(m, NULL, EVP_sha256(), NULL, (EVP_PKEY *)k) == 1 && EVP_DigestSign(m, der, &len, in, n) == 1
        && (s = d2i_ECDSA_SIG(NULL, &p, (long)len)) && BN_bn2binpad(ECDSA_SIG_get0_r(s), out, 32) == 32 && BN_bn2binpad(ECDSA_SIG_get0_s(s), out + 32, 32) == 32;
    ECDSA_SIG_free(s); EVP_MD_CTX_free(m);
    return ok;
}

struct port_conn { int fd; SSL *ssl; };
void port_close(port_conn_t *c) {
    if (!c) return;
    if (c->ssl) { SSL_shutdown(c->ssl); SSL_free(c->ssl); }
    if (c->fd >= 0) close(c->fd);
    free(c);
}
port_conn_t *port_connect(uint8_t seen[32]) {
    static SSL_CTX *ctx;
    if (!ctx) {
        ctx = SSL_CTX_new(TLS_client_method());
        if (!ctx) return NULL;
        SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
        SSL_CTX_set_verify(ctx, SSL_VERIFY_NONE, NULL);     /* trust comes from comparing `seen`, never from an issuer */
        SSL_CTX_set_session_cache_mode(ctx, SSL_SESS_CACHE_OFF);
    }
    port_conn_t *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons((uint16_t)hub_port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    struct timeval wait = { .tv_sec = WAIT_S };
    c->fd = socket(AF_INET, SOCK_STREAM, 0);
    X509 *x = NULL; uint8_t *spki = NULL; int n = 0;
    if (c->fd >= 0) { setsockopt(c->fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait); setsockopt(c->fd, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait); }
    bool ok = c->fd >= 0 && !connect(c->fd, (struct sockaddr *)&to, sizeof to)
        && (c->ssl = SSL_new(ctx)) && SSL_set_fd(c->ssl, c->fd) && SSL_connect(c->ssl) == 1
        && (x = SSL_get1_peer_certificate(c->ssl)) && (n = i2d_X509_PUBKEY(X509_get_X509_PUBKEY(x), &spki)) > 0;
    if (ok) port_sha256(spki, (size_t)n, seen);
    OPENSSL_free(spki); X509_free(x);
    if (ok) return c;
    port_close(c);
    return NULL;
}

/* one line, without its ending; false if it is too long or the connection ends */
static bool read_line(SSL *s, char *out, size_t size) {
    for (size_t n = 0; n < size; n++) {
        if (SSL_read(s, out + n, 1) != 1) return false;
        if (out[n] == '\n') { out[n && out[n - 1] == '\r' ? n - 1 : n] = 0; return true; }
    }
    return false;
}
static bool read_all(SSL *s, char *out, size_t n) {
    for (size_t at = 0; at < n;) { int got = SSL_read(s, out + at, (int)(n - at)); if (got <= 0) return false; at += (size_t)got; }
    return true;
}
static bool read_size(const char *t, int base, size_t limit, size_t *out) {
    char *end;
    if (!strchr("0123456789abcdefABCDEF", *t) || !*t) return false;
    unsigned long long v = strtoull(t, &end, base);
    if ((*end && *end != ';' && *end != ' ') || v > limit) return false;
    *out = (size_t)v;
    return true;
}
bool port_ready(port_conn_t *c, int ms) {
    struct pollfd p = { .fd = c->fd, .events = POLLIN };
    return SSL_pending(c->ssl) > 0 || poll(&p, 1, ms) > 0;
}
bool port_read(port_conn_t *c, void *out, size_t n) { return read_all(c->ssl, out, n); }
bool port_write(port_conn_t *c, const void *in, size_t n) { return SSL_write(c->ssl, in, (int)n) == (int)n; }
int port_request(port_conn_t *c, const char *method, const char *path, const char *bearer, const char *body, size_t limit, char **reply) {
    char head[1024], line[1024];
    size_t n = 0, total = 0, length = body ? strlen(body) : 0;
    int status, used = snprintf(head, sizeof head, "%s %s HTTP/1.1\r\nHost: %s\r\nX-Dinodia-Panel-Contract: 1\r\n%s%s%s", method, path, host,
                                bearer ? "Authorization: Bearer " : "", bearer ? bearer : "", bearer ? "\r\n" : "");
    if (body) used += snprintf(head + used, sizeof head - (size_t)used, "Content-Type: application/json\r\nContent-Length: %zu\r\n", length);
    *reply = NULL;
    if ((size_t)used + 3 > sizeof head) return -1;
    strcpy(head + used, "\r\n");
    bool sent = SSL_write(c->ssl, head, used + 2) == used + 2 && (!length || SSL_write(c->ssl, body, (int)length) == (int)length);
    port_wipe(head, sizeof head);
    if (!sent || !read_line(c->ssl, line, sizeof line) || sscanf(line, "HTTP/1.1 %3d", &status) != 1) return -1;
    bool chunked = false, sized = false;
    int lines = 0;
    for (;;) {
        if (++lines > 60 || !read_line(c->ssl, line, sizeof line)) return -1;
        if (!*line) break;
        if (!strncasecmp(line, "Transfer-Encoding: chunked", 26)) chunked = true;
        if (!strncasecmp(line, "Content-Length: ", 16)) { if (!read_size(line + 16, 10, limit, &total)) return -1; sized = true; }
    }
    if (chunked == sized) return -1;
    char *out = calloc(1, limit + 1);
    if (!out) return -1;
    bool ok;
    if (sized) ok = read_all(c->ssl, out, total);
    else for (;;) {
        ok = read_line(c->ssl, line, sizeof line) && read_size(line, 16, limit - n, &total);
        if (!ok) break;
        if (!total) { while ((ok = read_line(c->ssl, line, sizeof line)) && *line) if (++lines > 80) { ok = false; break; } break; }
        ok = read_all(c->ssl, out + n, total) && read_line(c->ssl, line, sizeof line) && !*line;
        if (!ok) break;
        n += total;
    }
    if (!ok) { free(out); return -1; }
    *reply = out;
    return status;
}
