/* One HTTP request on a port_conn_t. The same on the Mac and the board. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "port.h"

/* one line, without its ending; false if it is too long or the connection ends */
static bool read_line(port_conn_t *s, char *out, size_t size) {
    for (size_t n = 0; n < size; n++) {
        if (!port_read(s, out + n, 1)) return false;
        if (out[n] == '\n') { out[n && out[n - 1] == '\r' ? n - 1 : n] = 0; return true; }
    }
    return false;
}
static bool read_size(const char *t, int base, size_t limit, size_t *out) {
    char *end;
    if (!strchr("0123456789abcdefABCDEF", *t) || !*t) return false;
    unsigned long long v = strtoull(t, &end, base);
    if ((*end && *end != ';' && *end != ' ') || v > limit) return false;
    *out = (size_t)v;
    return true;
}
static int ask(port_conn_t *c, const char *method, const char *path, const char *bearer, const char *body, size_t limit, char **reply, size_t *got) {
    char head[1024], line[1024];
    size_t n = 0, total = 0, length = body ? strlen(body) : 0;
    int status, used = snprintf(head, sizeof head, "%s %s HTTP/1.1\r\nHost: %s\r\nX-Dinodia-Panel-Contract: 1\r\n%s%s%s%s%s%s", method, path, port_host(c),
                                *port_version() ? "X-Dinodia-Panel-Version: " : "", port_version(), *port_version() ? "\r\n" : "",
                                bearer ? "Authorization: Bearer " : "", bearer ? bearer : "", bearer ? "\r\n" : "");
    if (body) used += snprintf(head + used, sizeof head - (size_t)used, "Content-Type: application/json\r\nContent-Length: %zu\r\n", length);
    *reply = NULL;
    if ((size_t)used + 3 > sizeof head) return -1;
    strcpy(head + used, "\r\n");
    bool sent = port_write(c, head, (size_t)used + 2) && (!length || port_write(c, body, length));
    port_wipe(head, sizeof head);
    if (!sent || !read_line(c, line, sizeof line) || sscanf(line, "HTTP/1.1 %3d", &status) != 1) return -1;
    bool chunked = false, sized = false;
    int lines = 0;
    for (;;) {
        if (++lines > 60 || !read_line(c, line, sizeof line)) return -1;
        if (!*line) break;
        if (!strncasecmp(line, "Date: ", 6)) port_date(line + 6);
        if (!strncasecmp(line, "Transfer-Encoding: chunked", 26)) chunked = true;
        if (!strncasecmp(line, "Content-Length: ", 16)) { if (!read_size(line + 16, 10, limit, &total)) return -1; sized = true; }
    }
    if (chunked == sized) return -1;
    char *out = calloc(1, limit + 1);
    if (!out) return -1;
    bool ok;
    if (sized) { ok = port_read(c, out, total); n = total; }
    else for (;;) {
        ok = read_line(c, line, sizeof line) && read_size(line, 16, limit - n, &total);
        if (!ok) break;
        if (!total) { while ((ok = read_line(c, line, sizeof line)) && *line) if (++lines > 80) { ok = false; break; } break; }
        ok = port_read(c, out + n, total) && read_line(c, line, sizeof line) && !*line;
        if (!ok) break;
        n += total;
    }
    if (!ok) { free(out); return -1; }
    *reply = out; *got = n;
    return status;
}
int port_request(port_conn_t *c, const char *method, const char *path, const char *bearer, const char *body, size_t limit, char **reply) {
    size_t got;
    return ask(c, method, path, bearer, body, limit, reply, &got);
}
bool port_fetch(port_conn_t *c, const char *path, const char *bearer, void *out, size_t n) {
    char *reply; size_t got = 0;
    bool ok = ask(c, "GET", path, bearer, NULL, n, &reply, &got) == 200 && got == n;
    if (ok) memcpy(out, reply, n);
    free(reply);
    return ok;
}
