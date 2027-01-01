#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "update.h"
#include "model.h"
#define ROUTE "/api/dinodia/panel/v1/firmware"
#define PIECE (64 * 1024)               /* the Hub's own size */
#define LARGEST (6 * 1024 * 1024)       /* one app slot */
#define AGAIN_S 60                      /* after a piece did not arrive */

static bool number(const char **p, int *out) {
    const char *s = *p; int v = 0;
    while (*s >= '0' && *s <= '9' && s - *p < 4) v = v * 10 + *s++ - '0';
    if (s == *p || (**p == '0' && s - *p > 1)) return false;
    *p = s; *out = v;
    return true;
}
static bool parts(const char *s, int v[3]) {
    for (int i = 0; i < 3; i++) if (!number(&s, &v[i]) || *s++ != (i < 2 ? '.' : 0)) return false;
    return true;
}
bool update_newer(const char *candidate, const char *running) {
    int a[3], b[3];
    if (!parts(candidate, a) || !parts(running, b)) return false;
    for (int i = 0; i < 3; i++) if (a[i] != b[i]) return a[i] > b[i];
    return false;
}
static const char *text(const cJSON *j, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static bool signature(const char *in, uint8_t out[64]) {        /* base64url, 86 letters */
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    uint32_t v = 0; int bits = 0, at = 0;
    if (strlen(in) != 86) return false;
    for (; *in; in++) {
        const char *p = strchr(letters, *in);
        if (!p) return false;
        v = v << 6 | (uint32_t)(p - letters); bits += 6;
        if (bits >= 8) { bits -= 8; out[at++] = (uint8_t)(v >> bits); }
    }
    return !(v & ((1u << bits) - 1));
}
bool update_offer(const cJSON *item, const char *board, const char *running, update_t *out) {
    const char *version = text(item, "version"), *sha = text(item, "sha256");
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(item, "size");
    uint8_t sig[64]; char message[200];
    if (strcmp(text(item, "board"), board) || strlen(version) >= sizeof out->version || !update_newer(version, running)) return false;
    if (strlen(sha) != 64 || strspn(sha, "0123456789abcdef") != 64 || !cJSON_IsNumber(size) || size->valuedouble < 1 || size->valuedouble > LARGEST) return false;
    update_t u = { .size = (size_t)size->valuedouble };
    strcpy(u.version, version); strcpy(u.sha256, sha);
    int n = snprintf(message, sizeof message, "DINODIA-PANEL-UPDATE-1\n%s\n%s\n%zu\n%s\n", board, u.version, u.size, u.sha256);
    if (!signature(text(item, "signature"), sig) || !port_release_signed(message, (size_t)n, sig)) return false;
    *out = u;
    return true;
}
bool update_whole(const update_t *u, const uint8_t *image) {
    uint8_t hash[32]; char hex[65];
    port_sha256(image, u->size, hash);
    for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", hash[i]);
    return !strcmp(hex, u->sha256);
}
bool update_install(const update_t *u, const uint8_t *image, void (*say)(int)) {
    if (!update_whole(u, image) || !port_update_try(u->version)) return false;
    say(0);
    if (!port_update_write(image, u->size, u->version, say)) { say(NONE); return false; }
    say(100);
    return true;
}

/* ---- from the Hub ---- */
static bool look, asked;
static update_t coming;                 /* version "" : nothing is coming */
static char refused[65];                /* not tried again until a restart */
static uint8_t *image; static size_t have;
static port_conn_t *conn;
static int64_t later;
static int64_t now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

void update_look(void) { look = true; }
void update_stop(void) { port_close(conn); conn = NULL; }
static void drop(void) { free(image); image = NULL; have = 0; coming = (update_t){0}; }
static void ask(const char *session) {
    char *reply = NULL; update_t u;
    int status = port_request(conn, "GET", ROUTE, session, NULL, 4096, &reply);
    cJSON *j = status == 200 ? cJSON_Parse(reply) : NULL;
    const cJSON *item;
    free(reply);
    asked = status > 0;                 /* an older Hub answers 404: it has none */
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(j, "updates"))
        if (update_offer(item, port_board(), port_version(), &u) && strcmp(u.sha256, refused) && strcmp(u.sha256, coming.sha256)) {
            drop();
            if ((image = malloc(u.size))) { coming = u; fprintf(stderr, "update: %s is coming\n", u.version); }
        }
    cJSON_Delete(j);
}
void update_step(port_conn_t *(*connect)(void), const char *session, bool quiet, void (*say)(int)) {
    if (!*port_version() || now_s() < later) return;
    if (look) { look = false; asked = false; }
    bool wanted = coming.version[0] && have < coming.size;
    if (!asked || wanted) {
        if (!conn && !(conn = connect())) { later = now_s() + AGAIN_S; return; }
        if (!asked) ask(session);
        else {
            char path[sizeof ROUTE + 80];
            size_t n = coming.size - have < PIECE ? coming.size - have : PIECE;
            snprintf(path, sizeof path, ROUTE "/%s/%d", coming.sha256, (int)(have / PIECE));
            if (port_fetch(conn, path, session, image + have, n)) have += n; else { update_stop(); later = now_s() + AGAIN_S; asked = false; return; }
            if (have == coming.size && !update_whole(&coming, image)) { strcpy(refused, coming.sha256); drop(); fputs("update: damaged, not used\n", stderr); }
        }
        if (!asked) { update_stop(); later = now_s() + AGAIN_S; }
        else if (!coming.version[0] || have == coming.size) update_stop();
        return;
    }
    if (!coming.version[0] || !quiet) return;
    bool ok = update_install(&coming, image, say);
    fprintf(stderr, "update: %s %s\n", coming.version, ok ? "installed, restarting" : "not installed");
    strcpy(refused, coming.sha256);
    drop();
    if (ok) port_restart();
}
