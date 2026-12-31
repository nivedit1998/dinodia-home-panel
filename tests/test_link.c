/* The panel's half of pairing and sign-in against the agreed examples, then against altered ones. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "link.h"

uint32_t panel_random(void) { return 4; }
static cJSON *load(const char *name) {
    static char text[20000]; char path[600];
    snprintf(path, sizeof path, "%s/%s.json", CONTRACT_DIR, name);
    FILE *f = fopen(path, "rb");
    assert(f);
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    return cJSON_Parse(text);
}
static cJSON *at(cJSON *o, const char *path) {
    char p[100]; strcpy(p, path);
    for (char *k = strtok(p, "."); k; k = strtok(NULL, ".")) o = cJSON_GetObjectItemCaseSensitive(o, k);
    assert(o);
    return o;
}
static void raw(const char *s, uint8_t *out) {          /* any base64 */
    static const char l[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    uint32_t v = 0; int bits = 0;
    for (; *s && *s != '='; s++) {
        char c = *s == '+' ? '-' : *s == '/' ? '_' : *s;
        v = v << 6 | (uint32_t)(strchr(l, c) - l); bits += 6;
        if (bits >= 8) { bits -= 8; *out++ = (uint8_t)(v >> bits); }
    }
}
static attempt_t start;
static uint8_t seen[32];
static bool answer(cJSON *j, const uint8_t cert[32]) {
    attempt_t a = start;
    char *t = cJSON_PrintUnformatted(j);
    bool ok = link_answer(&a, t, cert);
    if (!ok) assert(!a.trust.home_id[0]);               /* nothing kept from a refused Hub */
    free(t);
    return ok;
}
static void refuse(cJSON *whole, const char *path, cJSON *value) {
    cJSON *copy = cJSON_Duplicate(whole, true), *o = copy;
    char p[100]; strcpy(p, path);
    char *dot = strrchr(p, '.');
    if (dot) { *dot = 0; o = at(copy, p); }
    cJSON_ReplaceItemInObjectCaseSensitive(o, dot ? dot + 1 : p, value);
    if (answer(copy, seen)) { fprintf(stderr, "accepted altered %s\n", path); abort(); }
    cJSON_Delete(copy);
}

int main(void) {
    cJSON *pair = load("pairing"), *good = at(pair, "answer");
    const char *qr = at(pair, "qr")->valuestring, *letters = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    uint32_t v = 0; int bits = 0, n = 0;
    for (int i = 0; i < 26; i++) { v = v << 5 | (uint32_t)(strchr(letters, qr[16 + i]) - letters); bits += 5; if (bits >= 8) { bits -= 8; if (n < 16) start.secret[n++] = (uint8_t)(v >> bits); } }
    raw(at(pair, "request.panelPublicKey")->valuestring, start.public_key);
    raw(at(pair, "request.panelNonce")->valuestring, start.nonce);
    raw(at(pair, "seenPin")->valuestring + 7, seen);

    /* the agreed example, byte for byte */
    char text[96];
    link_qr(&start, text); assert(!strcmp(text, qr));
    char *request = link_request(&start), *want = cJSON_PrintUnformatted(at(pair, "request"));
    assert(!strcmp(request, want)); free(request); free(want);
    attempt_t a = start;
    char *t = cJSON_PrintUnformatted(good);
    assert(link_answer(&a, t, seen)); free(t);
    uint8_t mine[PUBLIC_KEY];
    port_key_t *key = port_key_new(mine);
    char *confirm = link_confirm(&a, key);
    cJSON *sent = cJSON_Parse(confirm);
    assert(!strcmp(at(sent, "panelProof")->valuestring, at(pair, "confirm.panelProof")->valuestring) && strlen(at(sent, "signature")->valuestring) == 86);
    cJSON_Delete(sent); free(confirm);
    t = cJSON_PrintUnformatted(at(pair, "confirmed"));
    attempt_t b = a;
    assert(link_done(&b, t) && !strcmp(b.trust.panel_id, "panel:example")); free(t);

    /* the wrong Hub, or a changed answer */
    uint8_t other[32]; memcpy(other, seen, 32); other[0] ^= 1;
    assert(answer(good, seen) && !answer(good, other));
    const char *next = at(good, "pins.next.pin")->valuestring;
    char proof[44]; strcpy(proof, at(good, "hubProof")->valuestring); proof[0] = proof[0] == 'A' ? 'B' : 'A';
    refuse(good, "hubProof", cJSON_CreateString(proof));
    refuse(good, "hubProof", cJSON_CreateString("short"));
    refuse(good, "pairingId", cJSON_CreateString("pairing:other"));
    refuse(good, "pairingId", cJSON_CreateString("../session"));
    refuse(good, "hubNonce", cJSON_CreateString(at(good, "scopeHash")->valuestring));
    refuse(good, "scopeHash", cJSON_CreateString(at(good, "hubNonce")->valuestring));
    refuse(good, "binding.hubId", cJSON_CreateString("other"));
    refuse(good, "binding.homeId", cJSON_CreateString("other"));
    refuse(good, "binding.installationId", cJSON_CreateString(""));
    refuse(good, "binding.identityGeneration", cJSON_CreateNumber(2));
    refuse(good, "binding.identityGeneration", cJSON_CreateNumber(1.5));
    refuse(good, "pins.current.pin", cJSON_CreateString(next));
    refuse(good, "pins.current.generation", cJSON_CreateNumber(2));
    refuse(good, "pins.next", cJSON_CreateNull());
    refuse(good, "pins.next.generation", cJSON_CreateNumber(1));
    refuse(good, "binding", cJSON_CreateNull());
    a = start; assert(!link_answer(&a, "{", seen) && !link_answer(&a, "null", seen) && !link_answer(&a, NULL, seen));

    /* a false final answer never becomes trust */
    a = start; t = cJSON_PrintUnformatted(good); assert(link_answer(&a, t, seen)); free(t);
    const char *swaps[][2] = { { "panelId", "panel:other" }, { "done", proof } };
    for (int i = 0; i < 3; i++) {
        cJSON *c = cJSON_Duplicate(at(pair, "confirmed"), true);
        cJSON_ReplaceItemInObjectCaseSensitive(c, i < 2 ? swaps[i][0] : "viewRevision", i < 2 ? cJSON_CreateString(swaps[i][1]) : cJSON_CreateNumber(4));
        t = cJSON_PrintUnformatted(c);
        assert(!link_done(&a, t) && !a.trust.panel_id[0]);
        free(t); cJSON_Delete(c);
    }

    /* sign-in: the exact bytes the Hub will check */
    cJSON *session = load("session");
    trust_t trust = b.trust;
    uint8_t message[1400]; char id[ID_SIZE];
    t = cJSON_PrintUnformatted(at(session, "challenge"));
    size_t length = link_session_message(&trust, t, id, message); free(t);
    const char *parts[] = { "dinodia-panel-session-v1", trust.hub_id, trust.installation_id, trust.home_id, "1", "panel:example", "challenge:example" };
    size_t o = 0;
    for (int i = 0; i < 7; i++) { size_t k = strlen(parts[i]); assert(message[o + 3] == k && !memcmp(message + o + 4, parts[i], k)); o += 4 + k; }
    assert(length == o + 36 && !link_session_message(&trust, "{}", id, message));

    /* certificates: a saved one only, the next takes over once, conflicts change nothing */
    char pins[400], pin3[52]; strcpy(pin3, next); pin3[7] = pin3[7] == 'A' ? 'B' : 'A';
    const char *form = "{\"pins\":{\"current\":{\"pin\":\"%s\",\"generation\":%d},\"next\":{\"pin\":\"%s\",\"generation\":%d}}}";
    uint8_t next_hash[32]; raw(next + 7, next_hash);
    assert(link_seen(&trust, seen) && !link_seen(&trust, other) && trust.next.generation == 2);
    trust_t before = trust;
    snprintf(pins, sizeof pins, form, trust.current.pin, 1, pin3, 2); assert(!link_new_pins(&trust, pins));
    snprintf(pins, sizeof pins, form, pin3, 1, next, 2); assert(!link_new_pins(&trust, pins));
    assert(!memcmp(&before, &trust, sizeof trust));
    snprintf(pins, sizeof pins, form, trust.current.pin, 1, next, 2); assert(link_new_pins(&trust, pins));
    assert(link_seen(&trust, next_hash) && trust.current.generation == 2 && !trust.next.pin[0] && !link_seen(&trust, seen));
    snprintf(pins, sizeof pins, form, trust.current.pin, 2, pin3, 3); assert(link_new_pins(&trust, pins) && trust.next.generation == 3);
    snprintf(pins, sizeof pins, form, trust.current.pin, 2, "sha256/bad", 4); assert(!link_new_pins(&trust, pins) && trust.next.generation == 3);

    port_key_free(key); cJSON_Delete(pair); cJSON_Delete(session);
    puts("link tests passed");
    return 0;
}
