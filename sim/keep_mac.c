/* Where the simulator keeps what it learned at pairing: the Mac's Keychain, or a file for tests. One write replaces all of it. */
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <openssl/x509.h>
#include "port_mac.h"

static enum { NOWHERE, KEYCHAIN, IN_FILE } place;
static char where[1024];                /* the file, or the Keychain item's name */
void port_keep_in(const char *file, const char *item) {
    place = file ? IN_FILE : item ? KEYCHAIN : NOWHERE;
    snprintf(where, sizeof where, "%s", file ? file : item ? item : "");
}
static CFMutableDictionaryRef item(void) {
    CFMutableDictionaryRef q = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFStringRef s = CFStringCreateWithCString(NULL, where, kCFStringEncodingUTF8);
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(q, kSecAttrService, s);
    CFDictionarySetValue(q, kSecAttrAccount, CFSTR("paired Hub"));
    CFRelease(s);
    return q;
}
static bool put(const uint8_t *d, size_t n) {
    if (place == IN_FILE) {
        char temp[1100]; snprintf(temp, sizeof temp, "%s.new", where);
        int f = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        bool ok = f >= 0 && write(f, d, n) == (ssize_t)n && !fsync(f);
        if (f >= 0) close(f);
        return ok && !rename(temp, where);
    }
    CFMutableDictionaryRef q = item(), v = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDataRef data = CFDataCreate(NULL, d, (CFIndex)n);
    CFDictionarySetValue(v, kSecValueData, data);
    OSStatus s = SecItemUpdate(q, v);
    if (s == errSecItemNotFound) { CFDictionarySetValue(q, kSecValueData, data); s = SecItemAdd(q, NULL); }
    CFRelease(data); CFRelease(v); CFRelease(q);
    if (s) fprintf(stderr, "The Mac's Keychain refused to save the Hub (%d).\n", (int)s);
    return !s;
}
static size_t take(uint8_t *d, size_t max) {
    if (place == IN_FILE) {
        int f = open(where, O_RDONLY);
        ssize_t n = f >= 0 ? read(f, d, max) : 0;
        if (f >= 0) close(f);
        return n > 0 ? (size_t)n : 0;
    }
    CFMutableDictionaryRef q = item();
    CFTypeRef data = NULL;
    CFDictionarySetValue(q, kSecReturnData, kCFBooleanTrue);
    OSStatus s = SecItemCopyMatching(q, &data);
    size_t n = !s && data ? (size_t)CFDataGetLength(data) : 0;
    if (n && n <= max) memcpy(d, CFDataGetBytePtr(data), n); else n = 0;
    if (data) CFRelease(data);
    CFRelease(q);
    if (s && s != errSecItemNotFound) fprintf(stderr, "The Mac's Keychain did not give the saved Hub back (%d).\n", (int)s);
    return n;
}
bool port_save(const void *record, size_t n, port_key_t *key) {
    if (place == NOWHERE) return true;
    uint8_t all[4096], *p = all + n;
    int k = i2d_PrivateKey((EVP_PKEY *)key, NULL);
    if (k <= 0 || n + (size_t)k > sizeof all) return false;
    memcpy(all, record, n);
    i2d_PrivateKey((EVP_PKEY *)key, &p);
    bool ok = put(all, n + (size_t)k);
    port_wipe(all, sizeof all);
    return ok;
}
port_key_t *port_load(void *record, size_t n) {
    uint8_t all[4096]; const uint8_t *p = all + n;
    size_t got = place == NOWHERE ? 0 : take(all, sizeof all);
    EVP_PKEY *k = got > n ? d2i_AutoPrivateKey(NULL, &p, (long)(got - n)) : NULL;
    if (k && (p != all + got || EVP_PKEY_get_bits(k) != 256)) { EVP_PKEY_free(k); k = NULL; }
    if (k) memcpy(record, all, n);
    port_wipe(all, sizeof all);
    return (port_key_t *)k;
}
bool port_forget(void) {
    if (place == NOWHERE) return true;
    if (place == IN_FILE) return !unlink(where);
    CFMutableDictionaryRef q = item();
    OSStatus s = SecItemDelete(q);
    CFRelease(q);
    return !s || s == errSecItemNotFound;
}
