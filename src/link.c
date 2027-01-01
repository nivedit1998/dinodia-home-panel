#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "link.h"
#include "cJSON.h"
#include "events.h"
#include "update.h"
#define ROUTE "/api/dinodia/panel/v1"
#define QR_MS (5 * 60 * 1000)
#define POLL_MS 4000                    /* a Hub allows 20 requests a minute */
#define AGAIN_MS 5000                   /* after a failure */
#define PING_MS 10000                   /* and as long again for an answer */
#define RENEW_MS (9 * 60 * 1000)        /* sign in again before the Hub's 10 minutes are up */
#define MAX_COMMANDS 8
#define MAX_HUBS 8
#define LOOK_MS 15000                   /* look for new Hubs while a code is shown */
#define MAX_MESSAGES 256
#define PLAN_AGAIN_MS 30000             /* after a floor plan could not be read */
#define FORGET_MS (24LL * 3600 * 1000)
#define SMALL 4096
#define LARGE (512 * 1024)
#define PLAN_LARGE (32 * 1024)

/* ---- encoding ---- */
static const char b64_url[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
static void to_b64(const uint8_t *in, size_t n, char *out) {
    uint32_t v = 0; int bits = 0;
    for (size_t i = 0; i < n; i++) {
        v = v << 8 | in[i]; bits += 8;
        while (bits >= 6) { bits -= 6; *out++ = b64_url[v >> bits & 63]; }
    }
    if (bits) *out++ = b64_url[v << (6 - bits) & 63];
    *out = 0;
}
/* exactly n bytes, written the one correct way */
static bool from_b64(const char *in, uint8_t *out, size_t n) {
    if (!in || strlen(in) != (n * 8 + 5) / 6) return false;
    uint32_t v = 0; int bits = 0; size_t at = 0;
    for (; *in; in++) {
        const char *p = strchr(b64_url, *in);
        if (!p) return false;
        v = v << 6 | (uint32_t)(p - b64_url); bits += 6;
        if (bits >= 8) { bits -= 8; out[at++] = (uint8_t)(v >> bits); }
    }
    return !(v & ((1u << bits) - 1));
}
/* the Hub writes pins as sha256/ and ordinary base64 */
static void to_pin(const uint8_t hash[32], char out[52]) {
    strcpy(out, "sha256/");
    to_b64(hash, 32, out + 7);
    for (char *p = out + 7; *p; p++) *p = *p == '-' ? '+' : *p == '_' ? '/' : *p;
    strcat(out, "=");
}
static bool good_pin(const char *pin) {
    uint8_t hash[32]; char text[44];
    if (!pin || strlen(pin) != 51 || strncmp(pin, "sha256/", 7) || pin[50] != '=' || strpbrk(pin, "-_")) return false;
    memcpy(text, pin + 7, 43); text[43] = 0;
    for (char *p = text; *p; p++) *p = *p == '+' ? '-' : *p == '/' ? '_' : *p;
    return from_b64(text, hash, 32);
}

/* a list of parts, each with its length first */
typedef struct { uint8_t data[1400]; size_t n; } parts_t;
static void part(parts_t *p, const void *d, size_t n) {
    if (p->n + 4 + n > sizeof p->data) abort();         /* every field has a checked maximum, so this cannot happen */
    uint8_t *o = p->data + p->n;
    o[0] = (uint8_t)(n >> 24); o[1] = (uint8_t)(n >> 16); o[2] = (uint8_t)(n >> 8); o[3] = (uint8_t)n;
    if (n) memcpy(o + 4, d, n);
    p->n += 4 + n;
}
static void part_text(parts_t *p, const char *s) { part(p, s, strlen(s)); }
static void part_number(parts_t *p, int64_t v) { char t[24]; snprintf(t, sizeof t, "%lld", (long long)v); part_text(p, t); }

/* ---- reading ---- */
static const cJSON *get(const cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
static const char *text(const cJSON *o, const char *k) { const cJSON *v = get(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static bool read_id(const cJSON *o, const char *k, char out[ID_SIZE]) {
    const char *s = text(o, k);
    if (!s || !*s || strlen(s) >= ID_SIZE) return false;
    strcpy(out, s);
    return true;
}
static bool read_count(const cJSON *o, const char *k, int64_t *out) {
    const cJSON *v = get(o, k);
    if (!cJSON_IsNumber(v) || v->valuedouble < 1 || v->valuedouble > 9007199254740991.0 || v->valuedouble != (double)(int64_t)v->valuedouble) return false;
    *out = (int64_t)v->valuedouble;
    return true;
}
static bool read_pin(const cJSON *j, pin_t *out) {
    const char *pin = text(j, "pin");
    if (!good_pin(pin) || !read_count(j, "generation", &out->generation)) return false;
    strcpy(out->pin, pin);
    return true;
}
static bool read_pins(const cJSON *j, pin_t *current, pin_t *next) {
    const cJSON *n = get(j, "next");
    *next = (pin_t){0};
    return read_pin(get(j, "current"), current)
        && (cJSON_IsNull(n) || (read_pin(n, next) && next->generation > current->generation && strcmp(next->pin, current->pin)));
}

/* ---- pairing ---- */
void link_qr(const attempt_t *a, char out[96]) {
    static const char letters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    char secret[27], print[44]; uint8_t hash[32];
    uint32_t v = 0; int bits = 0, at = 0;
    for (int i = 0; i < 16; i++) {
        v = v << 8 | a->secret[i]; bits += 8;
        while (bits >= 5) { bits -= 5; secret[at++] = letters[v >> bits & 31]; }
    }
    secret[at++] = letters[v << (5 - bits) & 31];
    secret[at] = 0;
    port_sha256(a->public_key, PUBLIC_KEY, hash);
    to_b64(hash, 32, print);
    snprintf(out, 96, "DINODIA-PANEL:1:%s:%s", secret, print);
    port_wipe(secret, sizeof secret);
}
char *link_request(const attempt_t *a) {
    char key[128], nonce[48], out[256];
    to_b64(a->public_key, PUBLIC_KEY, key); to_b64(a->nonce, 32, nonce);
    snprintf(out, sizeof out, "{\"panelPublicKey\":\"%s\",\"panelNonce\":\"%s\"}", key, nonce);
    return strdup(out);
}
static void proof(const attempt_t *a, const char *who, uint8_t out[32]) {
    parts_t p = {0};
    part_text(&p, who); part(&p, a->transcript, 32);
    port_hmac(a->secret, 16, p.data, p.n, out);
}
bool link_answer(attempt_t *a, const char *json, const uint8_t seen[32]) {
    cJSON *j = json ? cJSON_Parse(json) : NULL;
    const cJSON *b = get(j, "binding");
    trust_t t = {0};
    uint8_t nonce[32], scope[32], given[32], right[32];
    char pin[52];
    to_pin(seen, pin);
    bool ok = read_id(j, "pairingId", a->pairing_id) && read_id(b, "hubId", t.hub_id) && read_id(b, "installationId", t.installation_id)
        && read_id(b, "homeId", t.home_id) && read_count(b, "identityGeneration", &t.identity_generation) && read_pins(get(j, "pins"), &t.current, &t.next)
        && from_b64(text(j, "hubNonce"), nonce, 32) && from_b64(text(j, "scopeHash"), scope, 32) && from_b64(text(j, "hubProof"), given, 32)
        && !strpbrk(a->pairing_id, "/?#% \r\n") && !strcmp(t.current.pin, pin);
    cJSON_Delete(j);
    if (!ok) return false;
    parts_t p = {0};
    part_text(&p, "dinodia-panel-pairing-v1"); part_text(&p, a->pairing_id);
    part_text(&p, t.hub_id); part_text(&p, t.installation_id); part_text(&p, t.home_id); part_number(&p, t.identity_generation);
    part(&p, a->public_key, PUBLIC_KEY);
    part_text(&p, t.current.pin); part_number(&p, t.current.generation);
    part_text(&p, t.next.pin);
    if (t.next.pin[0]) part_number(&p, t.next.generation); else part_text(&p, "");
    part(&p, a->nonce, 32); part(&p, nonce, 32); part(&p, scope, 32);
    port_sha256(p.data, p.n, a->transcript);
    proof(a, "hub", right);
    if (!port_same(right, given, 32)) return false;
    a->trust = t;
    return true;
}
char *link_confirm(const attempt_t *a, port_key_t *key) {
    uint8_t mac[32], signature[64]; char m[48], s[92], out[256];
    proof(a, "panel", mac);
    if (!port_sign(key, a->transcript, 32, signature)) return NULL;
    to_b64(mac, 32, m); to_b64(signature, 64, s);
    snprintf(out, sizeof out, "{\"panelProof\":\"%s\",\"signature\":\"%s\"}", m, s);
    return strdup(out);
}
bool link_done(attempt_t *a, const char *json) {
    cJSON *j = json ? cJSON_Parse(json) : NULL;
    int64_t revision; uint8_t given[32], right[32]; char id[ID_SIZE];
    bool ok = read_id(j, "panelId", id) && read_count(j, "viewRevision", &revision) && from_b64(text(j, "done"), given, 32);
    cJSON_Delete(j);
    if (!ok) return false;
    parts_t p = {0};
    part_text(&p, "done"); part(&p, a->transcript, 32); part_text(&p, id); part_number(&p, revision);
    port_hmac(a->secret, 16, p.data, p.n, right);
    if (!port_same(right, given, 32)) return false;
    strcpy(a->trust.panel_id, id);
    return true;
}

/* ---- after pairing ---- */
size_t link_session_message(const trust_t *t, const char *json, char challenge_id[ID_SIZE], uint8_t out[1400]) {
    cJSON *j = json ? cJSON_Parse(json) : NULL;
    uint8_t nonce[32];
    bool ok = read_id(j, "challengeId", challenge_id) && from_b64(text(j, "nonce"), nonce, 32);
    cJSON_Delete(j);
    if (!ok) return 0;
    parts_t p = {0};
    part_text(&p, "dinodia-panel-session-v1"); part_text(&p, t->hub_id); part_text(&p, t->installation_id); part_text(&p, t->home_id);
    part_number(&p, t->identity_generation); part_text(&p, t->panel_id); part_text(&p, challenge_id); part(&p, nonce, 32);
    memcpy(out, p.data, p.n);
    return p.n;
}
bool link_seen(trust_t *t, const uint8_t seen[32]) {
    char pin[52];
    to_pin(seen, pin);
    if (!strcmp(pin, t->current.pin)) return true;
    if (!t->next.pin[0] || strcmp(pin, t->next.pin)) return false;
    t->current = t->next;
    t->next = (pin_t){0};
    return true;
}
bool link_new_pins(trust_t *t, const char *json) {
    cJSON *j = json ? cJSON_Parse(json) : NULL;
    pin_t current, next;
    bool ok = read_pins(get(j, "pins"), &current, &next) && current.generation == t->current.generation && !strcmp(current.pin, t->current.pin);
    cJSON_Delete(j);
    if (!ok) return false;
    if (!next.pin[0]) return true;                      /* nothing announced: keep what is held */
    if (t->next.pin[0] && next.generation <= t->next.generation) return next.generation == t->next.generation && !strcmp(next.pin, t->next.pin);
    t->next = next;
    return true;
}

/* ---- the connection's own thread ----
 * Shared with the screens under `lock`; the trust, key and secret stay on this thread. */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t nudge = PTHREAD_COND_INITIALIZER;
static struct {
    pairing_t pairing;
    bool pair, hurry;                                   /* asked for by the screens */
    link_t link;
    char home_id[ID_SIZE], panel_id[ID_SIZE];
    bool removed, forget, changed;
    struct { enum { SNAPSHOT, EVENT, RESULT, PLAN, NO_PLAN } kind; char *json; } message[MAX_MESSAGES];     /* for the screens, in order */
    int messages;
    char *command[MAX_COMMANDS];                        /* from the screens, not sent yet */
    int commands;
    char question[MAX_COMMANDS][40];                    /* outcomes to ask for, once each */
    int questions;
    bool replan, plan_bad, plan_asked;                  /* read the floor plan now; later; someone is waiting for it */
    bool plan_fetch;                                    /* and have the Hub look for a newer one: only ever a person's tap */
    int update; bool quiet;                             /* see update.h */
    bool resnap, refused;                               /* the screens need a snapshot; they could not use the last one */
} shared = { .link = LINK_JOINING, .update = NONE };

static int64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static void rest(int ms) {                              /* or until the screens ask for something */
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += ms / 1000; t.tv_nsec += (ms % 1000) * 1000000L;
    if (t.tv_nsec >= 1000000000L) { t.tv_sec++; t.tv_nsec -= 1000000000L; }
    pthread_mutex_lock(&lock);
    while (!shared.pair && !shared.hurry) if (pthread_cond_timedwait(&nudge, &lock, &t)) break;
    shared.hurry = false;
    pthread_mutex_unlock(&lock);
}
static bool asked_to_pair(void) { pthread_mutex_lock(&lock); bool yes = shared.pair; pthread_mutex_unlock(&lock); return yes; }
static void say_pairing(pair_state_t state, const char *qr) {
    pthread_mutex_lock(&lock);
    shared.pairing.state = state;
    snprintf(shared.pairing.qr, sizeof shared.pairing.qr, "%s", qr ? qr : "");
    if (qr) shared.pairing.count++;
    pthread_mutex_unlock(&lock);
}
static void say_link(link_t link) {
    pthread_mutex_lock(&lock);
    if (shared.link != link) { shared.link = link; shared.changed = true; }
    pthread_mutex_unlock(&lock);
}

static void clear_all(void) {                           /* with the lock */
    while (shared.messages) free(shared.message[--shared.messages].json);
    while (shared.commands) free(shared.command[--shared.commands]);
    shared.questions = 0; shared.resnap = shared.refused = shared.replan = shared.plan_bad = shared.plan_asked = shared.plan_fetch = false;
}
static void hand_over(int kind, char *json) {           /* takes the text */
    pthread_mutex_lock(&lock);
    if (shared.messages == MAX_MESSAGES) { shared.resnap = true; free(json); }          /* the screens stopped reading */
    else { shared.message[shared.messages].kind = kind; shared.message[shared.messages++].json = json; }
    shared.changed = true;
    pthread_mutex_unlock(&lock);
}
static void outcome(const char *id, const char *status) {
    char t[120];
    snprintf(t, sizeof t, "{\"commandId\":\"%s\",\"status\":\"%s\"}", id, status);
    hand_over(RESULT, strdup(t));
}

typedef enum { WAIT, PAIRED, FRESH_CODE } outcome_t;
/* Ask the Hub once. Only a Hub that proves the secret, on a connection whose certificate it names, gets the confirmation. */
static outcome_t try_hub(port_hub_t *at, attempt_t *a, port_key_t *key, int64_t until) {
    uint8_t seen[32], again[32];
    port_conn_t *c = port_connect(at, seen);
    if (!c) return WAIT;
    char *body = link_request(a), *reply = NULL;
    int status = port_request(c, "POST", ROUTE "/pairing", NULL, body, SMALL, &reply);
    free(body);
    bool proved = status == 200 && link_answer(a, reply, seen);
    free(reply); reply = NULL;
    if (!proved) { port_close(c); return WAIT; }
    char path[ID_SIZE + 64];
    snprintf(path, sizeof path, ROUTE "/pairing/%s/confirm", a->pairing_id);
    body = link_confirm(a, key);
    outcome_t out = FRESH_CODE;
    while (body && now_ms() < until && !asked_to_pair()) {
        status = c ? port_request(c, "POST", path, NULL, body, SMALL, &reply) : -1;
        if (status == 200) { if (link_done(a, reply)) out = PAIRED; break; }
        if (status != -1 && status != 429 && status < 500) break;
        /* the answer was lost: the very same confirmation, only to the very same certificate */
        free(reply); reply = NULL;
        port_close(c);
        rest(POLL_MS);
        c = port_connect(at, again);
        if (c && !port_same(seen, again, 32)) { port_close(c); c = NULL; }
    }
    free(body); free(reply);
    port_close(c);
    return out;
}

/* What is saved with the key. Every change is written before it is used. */
#define RECORD 0x44500001u                              /* changes with the layout */
typedef struct { uint32_t layout; char hub[64]; trust_t trust; } record_t;
static record_t saved;                                  /* this thread's own copy */
static port_hub_t hub;                                  /* where it was last found; port 0: look again */
static bool save(const trust_t *t, const char *name, port_key_t *k) {
    record_t r;
    memset(&r, 0, sizeof r);
    r.layout = RECORD; r.trust = *t;
    snprintf(r.hub, sizeof r.hub, "%s", name);
    if (!port_save(&r, sizeof r, k)) return false;
    saved = r;
    return true;
}
static bool whole(const char *s, size_t n) { return memchr(s, 0, n) && *s; }
static port_key_t *load(trust_t *t) {
    record_t r;
    port_key_t *k = port_load(&r, sizeof r);
    if (!k) return NULL;
    const trust_t *o = &r.trust;
    if (r.layout == RECORD && whole(r.hub, sizeof r.hub) && whole(o->hub_id, ID_SIZE) && whole(o->installation_id, ID_SIZE) && whole(o->home_id, ID_SIZE)
        && whole(o->panel_id, ID_SIZE) && o->identity_generation > 0 && whole(o->current.pin, 52) && good_pin(o->current.pin) && o->current.generation > 0
        && (!o->next.pin[0] || (whole(o->next.pin, 52) && good_pin(o->next.pin) && o->next.generation > o->current.generation))) {
        saved = r; *t = r.trust;
        return k;
    }
    port_key_free(k);
    return NULL;
}

static bool pair(trust_t *trust, port_key_t **key) {
    pthread_mutex_lock(&lock);
    shared.pair = false; shared.pairing.count = 0;
    pthread_mutex_unlock(&lock);
    say_pairing(PAIR_FINDING, NULL);
    port_hub_t at[MAX_HUBS];
    int hubs = port_find(at, MAX_HUBS);
    bool any = false;
    for (int i = 0; i < hubs && !any; i++) {            /* does one answer at all? nothing is sent */
        uint8_t seen[32];
        port_conn_t *c = port_connect(&at[i], seen);
        any = c; port_close(c);
    }
    if (!any) { say_pairing(PAIR_NO_HUB, NULL); return false; }
    int64_t looked = now_ms();
    while (!asked_to_pair()) {
        attempt_t a = {0};
        port_key_t *k = port_key_new(a.public_key);
        if (!k) return false;
        port_random(a.secret, sizeof a.secret); port_random(a.nonce, sizeof a.nonce);
        char qr[96];
        link_qr(&a, qr);
        say_pairing(PAIR_SCAN, qr);
        port_wipe(qr, sizeof qr);
        int64_t until = now_ms() + QR_MS;
        outcome_t out = WAIT;
        while (out == WAIT && now_ms() < until && !asked_to_pair()) {
            int used = 0;
            for (; used < hubs && !asked_to_pair(); used++) if ((out = try_hub(&at[used], &a, k, until)) != WAIT) break;
            if (out == PAIRED && !save(&a.trust, at[used].name, k)) out = FRESH_CODE;       /* never use what could not be kept */
            if (out == PAIRED) { *trust = a.trust; hub = at[used]; }
            if (out != WAIT) break;
            rest(POLL_MS);
            if (now_ms() - looked > LOOK_MS) { hubs = port_find(at, MAX_HUBS); looked = now_ms(); }
        }
        port_wipe(&a, sizeof a);
        if (out == PAIRED) {
            port_key_free(*key); *key = k;
            pthread_mutex_lock(&lock);
            strcpy(shared.home_id, trust->home_id); strcpy(shared.panel_id, trust->panel_id);
            shared.forget = shared.changed = true; shared.removed = false; shared.link = LINK_JOINING;
            clear_all();
            pthread_mutex_unlock(&lock);
            say_pairing(PAIR_DONE, NULL);
            return true;
        }
        port_key_free(k);
    }
    return false;
}

/* a new connection, used only if it shows a saved certificate */
static port_conn_t *pinned(trust_t *t, port_key_t *key) {
    uint8_t seen[32];
    if (!hub.port) {
        port_hub_t at[MAX_HUBS];
        int n = port_find(at, MAX_HUBS);
        for (int i = 0; i < n; i++) if (!strcmp(at[i].name, saved.hub)) hub = at[i];
        if (!hub.port) return NULL;
    }
    trust_t now = *t;
    port_conn_t *c = port_connect(&hub, seen);
    if (c && link_seen(&now, seen) && (!memcmp(&now, t, sizeof now) || save(&now, saved.hub, key))) { *t = now; return c; }
    port_close(c);
    hub.port = 0;                                       /* it may have a new address */
    return NULL;
}
typedef enum { SIGNED_IN, NOT_NOW, REMOVED_HERE } sign_t;
#define REFUSALS 3                                      /* in a row, before telling someone to pair again */
static int refusals;
static sign_t sign_in(port_conn_t *c, trust_t *t, port_key_t *key, char session[44]) {
    char *body = NULL, *reply = NULL, id[ID_SIZE], sig[92];
    uint8_t message[1400], signature[64], raw[32];
    sign_t out = NOT_NOW;
    cJSON *j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "panelId", t->panel_id);
    body = cJSON_PrintUnformatted(j);
    size_t n = port_request(c, "POST", ROUTE "/session/challenge", NULL, body, SMALL, &reply) == 200 ? link_session_message(t, reply, id, message) : 0;
    cJSON_free(body); free(reply); reply = NULL;
    if (n && port_sign(key, message, n, signature)) {
        to_b64(signature, 64, sig);
        cJSON_AddStringToObject(j, "challengeId", id);
        cJSON_AddStringToObject(j, "signature", sig);
        body = cJSON_PrintUnformatted(j);
        int status = port_request(c, "POST", ROUTE "/session", NULL, body, SMALL, &reply);
        cJSON_free(body);
        cJSON *r = reply ? cJSON_Parse(reply) : NULL;
        const char *given = text(r, "session"), *code = text(get(r, "error"), "code");
        if (status == 200 && from_b64(given, raw, 32)) {
            strcpy(session, given);
            trust_t now = *t;
            if (link_new_pins(&now, reply)) { if (!memcmp(&now, t, sizeof now) || save(&now, saved.hub, key)) *t = now; }
            else fputs("The Hub's certificate details conflict with the saved ones. Keeping the saved ones.\n", stderr);
            out = SIGNED_IN; refusals = 0;
        } else if (status == 403 && code && !strcmp(code, "PANEL_REMOVED")) out = REMOVED_HERE;
        else if (status == 401 && refusals < REFUSALS) refusals++;      /* a Hub that was restored or put back a version; nothing is erased */
        cJSON_Delete(r);
        if (reply) port_wipe(reply, strlen(reply));
        free(reply);
    }
    cJSON_Delete(j);
    return out;
}

/* ---- once paired ---- */
static trust_t trust;
static port_key_t *key;
static char session[44];
static int64_t session_at, good_at;                     /* signed in; last known to be in touch */

static bool command_id(const char *json, char id[40]) {
    cJSON *j = cJSON_Parse(json);
    const char *s = text(j, "commandId");
    bool ok = s && strlen(s) == 36;
    if (ok) strcpy(id, s);
    cJSON_Delete(j);
    return ok;
}
/* Send what is waiting, once each. False: an answer was lost, so the snapshot and then the outcome must be read. */
static bool send_commands(void) {
    port_conn_t *c = NULL;
    bool ok = true;
    for (;;) {
        pthread_mutex_lock(&lock);
        char *body = shared.commands ? shared.command[0] : NULL;
        if (body) memmove(shared.command, shared.command + 1, (size_t)--shared.commands * sizeof *shared.command);
        pthread_mutex_unlock(&lock);
        if (!body) break;
        char id[40] = "", *reply = NULL, back[40] = "";
        command_id(body, id);
        if (!c) c = pinned(&trust, key);
        if (!c) { outcome(id, "failed"); free(body); continue; }          /* nothing was sent */
        int status = port_request(c, "POST", ROUTE "/commands", session, body, SMALL, &reply);
        free(body);
        if (status == -1) { ok = false; break; }
        if (status / 100 == 2 && command_id(reply, back) && !strcmp(id, back)) { hand_over(RESULT, reply); continue; }
        free(reply);
        outcome(id, "failed");
    }
    port_close(c);
    return ok;
}
static void ask_outcomes(void) {
    char id[MAX_COMMANDS][40]; int n;
    pthread_mutex_lock(&lock);
    n = shared.questions; memcpy(id, shared.question, sizeof id); shared.questions = 0;
    pthread_mutex_unlock(&lock);
    port_conn_t *c = n ? pinned(&trust, key) : NULL;
    for (int i = 0; c && i < n; i++) {
        char path[100], back[40] = "", *reply = NULL;
        snprintf(path, sizeof path, ROUTE "/commands/%s", id[i]);
        int status = port_request(c, "GET", path, session, NULL, SMALL, &reply);
        if (status == 200 && command_id(reply, back) && !strcmp(id[i], back)) { hand_over(RESULT, reply); continue; }
        free(reply);
        outcome(id[i], "uncertain");
        if (status == -1) break;
    }
    port_close(c);
}
/* From the Hub's own copy: this never causes a cloud call. */
static bool plan_wanted = true;
static int64_t plan_tried;
static uint32_t plan_rooms;                             /* the rooms it was last read for */
static void read_plan(port_conn_t *c) {
    char *reply = NULL;
    int status = port_request(c, "GET", ROUTE "/floorplan", session, NULL, PLAN_LARGE, &reply);
    plan_wanted = status != 200; plan_tried = now_ms();
    if (status == 200) hand_over(PLAN, reply);
    else { free(reply); hand_over(NO_PLAN, strdup("")); }
}
/* The Hub answers at once and says so on the feed if the plan turns out to be newer. Its answer changes nothing here. */
static void fetch_plan(port_conn_t *c) {
    char *reply = NULL;
    port_request(c, "POST", ROUTE "/floorplan/refresh", session, "{}", SMALL, &reply);
    free(reply);
}
static uint32_t rooms_of(const cJSON *snapshot) {
    uint32_t h = 2166136261u;
    const cJSON *a;
    cJSON_ArrayForEach(a, get(get(snapshot, "data"), "areas")) for (const char *p = text(a, "id"); p && *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    return h;
}
static void removed_here(void) {
    plan_wanted = true; plan_rooms = 0; refusals = 0;
    if (!port_forget()) fputs("The saved Hub could not be deleted.\n", stderr);
    port_wipe(&saved, sizeof saved); hub.port = 0;
    port_key_free(key); key = NULL;
    port_wipe(&trust, sizeof trust); port_wipe(session, sizeof session);
    pthread_mutex_lock(&lock);
    clear_all();
    shared.removed = shared.forget = shared.changed = true; shared.link = LINK_JOINING;
    pthread_mutex_unlock(&lock);
}
/* Sign in if needed, hand over a snapshot and open the feed that continues from it. */
typedef enum { OPEN, FAILED, SESSION_OVER, AGAIN } visit_t;
static visit_t visit(port_conn_t **feed) {
    char *reply = NULL, path[ID_SIZE * 3 + 100];
    port_conn_t *c = pinned(&trust, key);
    if (!c) return FAILED;
    if (!session[0]) {
        sign_t in = sign_in(c, &trust, key, session);
        if (in != SIGNED_IN) { port_close(c); if (in == REMOVED_HERE) removed_here(); return FAILED; }
        session_at = now_ms();
    }
    int status = port_request(c, "GET", ROUTE "/snapshot", session, NULL, LARGE, &reply);
    if (status != 200) { port_close(c); free(reply); return status == 401 ? SESSION_OVER : FAILED; }
    cJSON *j = cJSON_Parse(reply);
    const char *stream = text(j, "streamId");
    const cJSON *after = get(j, "sequence");
    bool ok = stream && strlen(stream) < ID_SIZE && cJSON_IsNumber(after);
    int n = snprintf(path, sizeof path, ROUTE "/events?stream=");
    for (const char *p = stream; ok && *p; p++) n += snprintf(path + n, sizeof path - (size_t)n, strchr("-_.", *p) || (*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'z') ? "%c" : "%%%02X", (unsigned char)*p);
    if (ok) snprintf(path + n, sizeof path - (size_t)n, "&after=%.0f", after->valuedouble);
    uint32_t rooms = rooms_of(j);
    cJSON_Delete(j);
    if (!ok) { port_close(c); free(reply); return FAILED; }
    pthread_mutex_lock(&lock);
    bool replan = shared.replan;
    plan_wanted |= shared.plan_bad;
    shared.resnap = shared.refused = shared.replan = shared.plan_bad = false;
    pthread_mutex_unlock(&lock);
    hand_over(SNAPSHOT, reply);
    if (plan_wanted || replan || rooms != plan_rooms) { plan_rooms = rooms; read_plan(c); }
    port_close(c);
    c = pinned(&trust, key);
    if (!c) return FAILED;
    status = events_open(c, path, session);
    if (status == 101) { *feed = c; return OPEN; }
    port_close(c);
    return status == 401 ? SESSION_OVER : status == 409 ? AGAIN : FAILED;
}
static port_conn_t *to_hub(void) { return pinned(&trust, key); }
static void say_update(int percent) {
    pthread_mutex_lock(&lock);
    if (shared.update != percent) { shared.update = percent; shared.changed = true; }
    pthread_mutex_unlock(&lock);
}
/* Stay on the feed until it ends or a new snapshot is needed. */
static visit_t follow(port_conn_t *feed) {
    int64_t heard = now_ms(), pinged = heard;
    for (;;) {
        char *event; int code;
        feed_t f = events_next(feed, 30, &event, &code);
        int64_t t = now_ms();
        if (f == FEED_CLOSED) return code == 4401 ? SESSION_OVER : AGAIN;
        if (f == FEED_TEXT) hand_over(EVENT, event);
        pthread_mutex_lock(&lock);
        bool stop = shared.pair, again = shared.resnap, refused = shared.refused, work = shared.commands, ask = shared.questions;
        bool replan = shared.replan, fetch = shared.plan_fetch, quiet = shared.quiet;
        plan_wanted |= replan || shared.plan_bad;
        shared.hurry = shared.replan = shared.plan_bad = shared.plan_fetch = false;
        pthread_mutex_unlock(&lock);
        if (stop) return AGAIN;
        if (refused) return FAILED;
        if (again) return AGAIN;
        if (work && !send_commands()) return AGAIN;
        if (ask) ask_outcomes();
        if (plan_wanted && (replan || t - plan_tried > PLAN_AGAIN_MS)) {
            port_conn_t *c = pinned(&trust, key);
            plan_tried = now_ms();
            if (c && fetch) fetch_plan(c);
            if (c) read_plan(c); else hand_over(NO_PLAN, strdup(""));
            port_close(c);
        }
        if (!work && !ask) update_step(to_hub, session, quiet, say_update);
        if (!work && t - session_at > RENEW_MS) return SESSION_OVER;
        t = now_ms();
        if (f == FEED_TEXT || events_heard()) heard = pinged = good_at = t;
        else if (t - heard > 2 * PING_MS) return FAILED;
        else if (t - pinged > PING_MS) { pinged = t; if (!events_ping(feed)) return AGAIN; }
    }
}
static void *worker(void *unused) {
    (void)unused;
    bool renewed = false;                               /* a new session did not help once already */
    for (;;) {
        if (asked_to_pair()) {
            if (pair(&trust, &key)) { port_wipe(session, sizeof session); good_at = now_ms(); refusals = 0; }
            else if (!asked_to_pair()) rest(1 << 20);
            continue;
        }
        if (!trust.panel_id[0]) { rest(1 << 20); continue; }
        port_conn_t *feed = NULL;
        int64_t started = now_ms();
        visit_t v = visit(&feed);
        if (!trust.panel_id[0]) continue;
        if (v == OPEN) {
            good_at = now_ms(); renewed = false;
            say_link(LINK_LIVE);
            update_look();
            v = follow(feed);
            update_stop();
            port_close(feed);
        }
        if (v == SESSION_OVER) { port_wipe(session, sizeof session); if (!renewed) { renewed = true; continue; } v = FAILED; }
        if (v == AGAIN) { if (now_ms() - started < 1000) rest(1000); continue; }
        pthread_mutex_lock(&lock);                      /* out of touch: nothing waits to be sent later */
        while (shared.commands) free(shared.command[--shared.commands]);
        pthread_mutex_unlock(&lock);
        say_link(refusals == REFUSALS ? LINK_UNKNOWN : LINK_NO_HUB);
        if (now_ms() - good_at > FORGET_MS) { pthread_mutex_lock(&lock); clear_all(); shared.forget = shared.changed = true; pthread_mutex_unlock(&lock); plan_wanted = true; }
        rest(AGAIN_MS);
    }
    return NULL;
}

/* ---- what the screens call ---- */
bool link_start(void) {
    pthread_t t;
    if ((key = load(&trust))) {
        strcpy(shared.home_id, trust.home_id); strcpy(shared.panel_id, trust.panel_id);
        good_at = now_ms(); shared.changed = true;
    }
    return !pthread_create(&t, NULL, worker, NULL) && !pthread_detach(t);
}
bool link_paired(void) { return shared.panel_id[0]; }
static bool queue_command(const char *json) {
    pthread_mutex_lock(&lock);
    bool ok = shared.link == LINK_LIVE && shared.commands < MAX_COMMANDS && (shared.command[shared.commands] = strdup(json));
    if (ok) shared.commands++;
    pthread_mutex_unlock(&lock);
    return ok;
}
bool link_poll(home_t *home) {
    static struct { int kind; char *json; } in[MAX_MESSAGES];
    pthread_mutex_lock(&lock);
    bool changed = shared.changed, removed = shared.removed, forget = shared.forget, fresh = false, refused = false;
    int count = shared.messages, update = shared.update;
    link_t link = shared.link;
    char home_id[ID_SIZE], panel_id[ID_SIZE];
    strcpy(home_id, shared.home_id); strcpy(panel_id, shared.panel_id);
    for (int i = 0; i < count; i++) { in[i].kind = shared.message[i].kind; in[i].json = shared.message[i].json; }
    if (shared.plan_asked) home->plan = PLAN_LOADING;
    shared.messages = 0; shared.changed = shared.forget = shared.plan_asked = false;
    pthread_mutex_unlock(&lock);
    if (!changed) return false;
    if (forget) home_forget(home);
    home->removed = removed;
    home->update = update;
    home->store.send = queue_command;
    store_expect(&home->store, home_id, panel_id);
    bool plan_bad = false;
    for (int i = 0; i < count; i++) {
        if (in[i].kind == PLAN) plan_bad = !home_plan(home, in[i].json);
        else if (in[i].kind == NO_PLAN) home_plan(home, NULL);
        else if (in[i].kind == SNAPSHOT) { refused = !home_snapshot(home, in[i].json); fresh = !refused; }
        else if (in[i].kind == EVENT) home_event(home, in[i].json);
        else home_result(home, in[i].json);
        free(in[i].json);
    }
    pthread_mutex_lock(&lock);
    shared.plan_bad |= plan_bad;
    shared.replan |= home->store.needs_plan; home->store.needs_plan = false;
    if (refused) shared.refused = true;                 /* not this Home or panel, or damaged */
    else if (home->store.needs_snapshot) shared.resnap = true;
    if (fresh) {                                        /* ask what became of commands already sent */
        char id[8][40], queued[40];
        int n = store_waiting(&home->store, id);
        shared.questions = 0;
        for (int i = 0; i < n; i++) {
            bool unsent = false;
            for (int k = 0; k < shared.commands; k++) unsent |= command_id(shared.command[k], queued) && !strcmp(queued, id[i]);
            if (!unsent) strcpy(shared.question[shared.questions++], id[i]);
        }
    }
    pthread_mutex_unlock(&lock);
    home_link(home, refused ? LINK_NO_HUB : link);
    if (fresh) port_update_good();                      /* the screens, Wi-Fi and the Hub all work */
    return true;
}
void link_ask(ask_t what) {
    pthread_mutex_lock(&lock);
    if (what == ASK_PAIR) { shared.pair = true; shared.pairing = (pairing_t){ .state = PAIR_FINDING }; }
    else if (what == ASK_RECONNECT && shared.link != LINK_LIVE) { shared.hurry = true; shared.link = LINK_JOINING; shared.changed = true; }
    else if (what == ASK_FLOOR_PLAN && shared.link == LINK_LIVE) shared.replan = shared.plan_fetch = shared.plan_asked = shared.changed = true;
    pthread_cond_signal(&nudge);
    pthread_mutex_unlock(&lock);
}
void link_quiet(bool quiet) { pthread_mutex_lock(&lock); shared.quiet = quiet; pthread_mutex_unlock(&lock); }
void link_pairing(pairing_t *out) { pthread_mutex_lock(&lock); *out = shared.pairing; pthread_mutex_unlock(&lock); }
