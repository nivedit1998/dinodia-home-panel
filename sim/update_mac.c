/* The Mac has nothing to update. Tests set PANEL_UPDATE_TEST to "version,public key in hex,folder" and look at what would be installed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <openssl/evp.h>
#include "port.h"
static char version[16], key_hex[65], folder[400];
static bool ready(void) {
    static bool done;
    const char *t = getenv("PANEL_UPDATE_TEST");
    if (!done && t) sscanf(t, "%15[^,],%64[^,],%399s", version, key_hex, folder);
    done = true;
    return *version;
}
const char *port_board(void) { return "waveshare-p4-7b"; }
const char *port_version(void) { ready(); return version; }
bool port_release_signed(const void *in, size_t n, const uint8_t sig[64]) {
    uint8_t raw[32]; unsigned b;
    if (!ready()) return false;
    for (int i = 0; i < 32; i++) { if (sscanf(key_hex + i * 2, "%2x", &b) != 1) return false; raw[i] = (uint8_t)b; }
    EVP_PKEY *k = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL, raw, 32);
    EVP_MD_CTX *m = EVP_MD_CTX_new();
    bool ok = k && m && EVP_DigestVerifyInit(m, NULL, NULL, NULL, k) == 1 && EVP_DigestVerify(m, sig, 64, in, n) == 1;
    EVP_MD_CTX_free(m); EVP_PKEY_free(k);
    return ok;
}
bool port_update_try(const char *v) { (void)v; return true; }
bool port_update_write(const uint8_t *image, size_t n, const char *v, void (*say)(int)) {
    char path[500];
    (void)v; say(50);
    snprintf(path, sizeof path, "%s/installed.bin", folder);
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(image, 1, n, f) == n;
    return f && !fclose(f) && ok;
}
void port_restart(void) { }
void port_update_good(void) { }
