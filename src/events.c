#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "events.h"

static bool heard;
bool events_heard(void) { bool was = heard; heard = false; return was; }
static void base64(const uint8_t *in, size_t n, char *out) {
    static const char l[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        *out++ = l[v >> 18]; *out++ = l[v >> 12 & 63];
        *out++ = i + 1 < n ? l[v >> 6 & 63] : '='; *out++ = i + 2 < n ? l[v & 63] : '=';
    }
    *out = 0;
}
static bool line(port_conn_t *c, char *out, size_t size) {
    for (size_t n = 0; n < size; n++) {
        if (!port_read(c, out + n, 1)) return false;
        if (out[n] == '\n') { out[n && out[n - 1] == '\r' ? n - 1 : n] = 0; return true; }
    }
    return false;
}
int events_open(port_conn_t *c, const char *path, const char *bearer) {
    uint8_t nonce[16], hash[20];
    char key[28], text[80], right[32], head[1200], given[64] = "";
    int status;
    port_random(nonce, sizeof nonce);
    base64(nonce, sizeof nonce, key);
    snprintf(text, sizeof text, "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
    port_sha1(text, strlen(text), hash);
    base64(hash, sizeof hash, right);
    int n = snprintf(head, sizeof head, "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
                     "Sec-WebSocket-Key: %s\r\nX-Dinodia-Panel-Contract: 1\r\nAuthorization: Bearer %s\r\n\r\n", path, port_host(c), key, bearer);
    bool sent = n > 0 && (size_t)n < sizeof head && port_write(c, head, (size_t)n);
    port_wipe(head, sizeof head);
    if (!sent || !line(c, head, sizeof head) || sscanf(head, "HTTP/1.1 %3d", &status) != 1) return -1;
    if (status != 101) return status;
    for (int i = 0; ; i++) {
        if (i > 40 || !line(c, head, sizeof head)) return -1;
        if (!*head) break;
        if (!strncasecmp(head, "Sec-WebSocket-Accept: ", 22)) snprintf(given, sizeof given, "%.63s", head + 22);
        if (!strncasecmp(head, "Sec-WebSocket-Extensions:", 25)) return -1;     /* none was asked for */
    }
    return strcmp(given, right) ? -1 : 101;
}
static bool put(port_conn_t *c, int opcode, const uint8_t *data, size_t n) {    /* a panel only sends short control frames */
    uint8_t f[6 + 125];
    f[0] = (uint8_t)(0x80 | opcode); f[1] = (uint8_t)(0x80 | n);
    port_random(f + 2, 4);
    for (size_t i = 0; i < n; i++) f[6 + i] = data[i] ^ f[2 + i % 4];
    return port_write(c, f, 6 + n);
}
bool events_ping(port_conn_t *c) { return put(c, 9, NULL, 0); }
feed_t events_next(port_conn_t *c, int wait_ms, char **text, int *code) {
    uint8_t h[4], small[125];
    *text = NULL; *code = FEED_LOST;
    if (!port_ready(c, wait_ms)) return FEED_QUIET;
    if (!port_read(c, h, 2) || (h[0] & 0xF0) != 0x80 || h[1] & 0x80) return FEED_CLOSED;    /* whole, plain, unmasked frames only */
    heard = true;
    int opcode = h[0] & 15; size_t n = h[1];
    if (opcode == 1) {
        if (n == 127) return FEED_CLOSED;
        if (n == 126) { if (!port_read(c, h + 2, 2)) return FEED_CLOSED; n = (size_t)h[2] << 8 | h[3]; }
        if (n > EVENT_MAX || !(*text = malloc(n + 1))) return FEED_CLOSED;
        if (n && !port_read(c, *text, n)) { free(*text); *text = NULL; return FEED_CLOSED; }
        (*text)[n] = 0;
        return FEED_TEXT;
    }
    if (n > 125 || (n && !port_read(c, small, n))) return FEED_CLOSED;
    if (opcode == 8) {
        if (n >= 2) *code = small[0] << 8 | small[1];
        put(c, 8, small, n >= 2 ? 2 : 0);
        return FEED_CLOSED;
    }
    if (opcode == 9) return put(c, 10, small, n) ? FEED_QUIET : FEED_CLOSED;
    return opcode == 10 ? FEED_QUIET : FEED_CLOSED;
}
