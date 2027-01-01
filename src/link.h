/* Pairing with a real Hub, and the connection to it, as in contract/README.md.
 * link_start runs it on its own thread; the screens only ever call the functions below. No LVGL here. */
#ifndef LINK_H
#define LINK_H
#include "model.h"
#include "port.h"

bool link_start(void);                         /* picks up a saved pairing first */
bool link_paired(void);                        /* ask only right after link_start */
bool link_poll(home_t *home);                  /* hand over what arrived; true if the screens need redrawing */
void link_ask(ask_t what);
void link_quiet(bool quiet);                    /* nobody has touched the panel for a while: new software may be installed */
void link_pairing(pairing_t *out);

/* ---- the message rules, shared with the tests ---- */
typedef struct { char pin[52]; int64_t generation; } pin_t;             /* pin "" means none */
typedef struct {
    char hub_id[ID_SIZE], installation_id[ID_SIZE], home_id[ID_SIZE], panel_id[ID_SIZE];
    int64_t identity_generation;
    pin_t current, next;
} trust_t;
typedef struct {
    uint8_t secret[16], public_key[PUBLIC_KEY], nonce[32], transcript[32];
    char pairing_id[ID_SIZE];
    trust_t trust;                             /* not trusted until link_done says so */
} attempt_t;

void link_qr(const attempt_t *a, char out[96]);
char *link_request(const attempt_t *a);                                  /* free */
bool link_answer(attempt_t *a, const char *json, const uint8_t seen[32]); /* the Hub proved the secret and this certificate */
char *link_confirm(const attempt_t *a, port_key_t *key);                 /* free */
bool link_done(attempt_t *a, const char *json);
size_t link_session_message(const trust_t *t, const char *challenge_json, char challenge_id[ID_SIZE], uint8_t out[1400]);   /* 0 if refused */
bool link_seen(trust_t *t, const uint8_t seen[32]);                      /* a saved pin; the next one then takes over */
bool link_new_pins(trust_t *t, const char *session_json);                /* false: conflicting, nothing changed */
#endif
