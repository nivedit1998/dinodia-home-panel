/* What the pairing and Hub connection need from the machine they run on.
 * sim/port_mac.c uses OpenSSL; the board will use mbedTLS and its secure storage. */
#ifndef PORT_H
#define PORT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define PUBLIC_KEY 91              /* P-256 as SPKI DER */

void port_random(void *out, size_t n);
void port_sha256(const void *in, size_t n, uint8_t out[32]);
void port_sha1(const void *in, size_t n, uint8_t out[20]);          /* only for the WebSocket greeting */
void port_hmac(const void *key, size_t key_n, const void *in, size_t n, uint8_t out[32]);
bool port_same(const void *a, const void *b, size_t n);        /* takes the same time whatever differs */
void port_wipe(void *p, size_t n);

typedef struct port_key port_key_t;
port_key_t *port_key_new(uint8_t public_key[PUBLIC_KEY]);
bool port_sign(port_key_t *key, const void *in, size_t n, uint8_t signature[64]);   /* ECDSA over SHA-256, r then s */
void port_key_free(port_key_t *key);

/* Keeps one record together with the key, replaced in one write. False: nothing was saved and the old one still stands. */
bool port_save(const void *record, size_t n, port_key_t *key);
port_key_t *port_load(void *record, size_t n);              /* NULL: nothing usable is saved */
bool port_forget(void);

/* Hubs announced on the home network. Only a hint about where to ask. Takes a few seconds. */
typedef struct { char name[64], host[64]; uint32_t ip; uint16_t port; } port_hub_t;      /* host: learnt by port_connect */
int port_find(port_hub_t *out, int max);

/* One TLS 1.2 or 1.3 connection. `seen` is the SHA-256 of the SPKI the handshake proved. The certificate's
 * name, date and issuer are not judged: the caller must compare `seen` before it sends anything. */
typedef struct port_conn port_conn_t;
port_conn_t *port_connect(port_hub_t *at, uint8_t seen[32]);
/* HTTP status, or -1 if there was no complete answer of at most `limit` bytes. No redirect is followed. Free *reply. */
int port_request(port_conn_t *c, const char *method, const char *path, const char *bearer, const char *body, size_t limit, char **reply);
bool port_fetch(port_conn_t *c, const char *path, const char *bearer, void *out, size_t n);      /* GET, and exactly n bytes */
void port_close(port_conn_t *c);
/* the same connection, byte by byte, for the live feed */
const char *port_host(const port_conn_t *c);                         /* the Host header: the Hub's own name from its certificate */
bool port_ready(port_conn_t *c, int wait_ms);                        /* something to read, or it ended */
bool port_read(port_conn_t *c, void *out, size_t n);                 /* all n bytes */
bool port_write(port_conn_t *c, const void *in, size_t n);
void port_date(const char *http_date);                                /* from every Hub answer; the board sets its wall clock by it */

/* ---- this panel's own software ---- */
const char *port_board(void);
const char *port_version(void);                                      /* "1.2.3"; "": it cannot be updated here */
bool port_release_signed(const void *in, size_t n, const uint8_t signature[64]);      /* Ed25519, the owner's release key */
bool port_update_try(const char *version);                           /* counts; false once it has failed too often */
bool port_update_write(const uint8_t *image, size_t n, const char *version, void (*say)(int));    /* to the spare slot, to run next */
void port_restart(void);
void port_update_good(void);                                         /* this version reached the Hub: keep it */
#endif
