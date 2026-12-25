#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "store.h"
#include "cJSON.h"

static const char *const roles[ROLE_COUNT] =
    { "power", "brightness", "color", "target_temperature", "ambient_temperature", "active_heat_demand" };

static const cJSON *get(const cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
static const char *text(const cJSON *o, const char *k) { const cJSON *v = get(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static double number(const cJSON *o, const char *k, double or) { const cJSON *v = get(o, k); return cJSON_IsNumber(v) ? v->valuedouble : or; }
static bool yes(const cJSON *o, const char *k) { return cJSON_IsTrue(get(o, k)); }
static bool same(const char *a, const char *b) { return a && b && !strcmp(a, b); }

/* An ID that does not fit is refused: a shortened one could match the wrong thing. */
static bool copy_id(char *out, const char *in) {
    if (!in || !*in || strlen(in) >= ID_SIZE) return false;
    strcpy(out, in);
    return true;
}
static void copy_name(char *out, const char *in) {
    size_t n = in ? strlen(in) : 0;
    if (n >= NAME_SIZE) { n = NAME_SIZE - 1; while (n && ((unsigned char)in[n] & 0xC0) == 0x80) n--; }
    if (n) memcpy(out, in, n);
    out[n] = 0;
}

/* 2026-12-25T09:30:00.000Z to milliseconds; 0 if absent */
static int64_t when(const char *s) {
    int y, mo, d, h, mi; double sec;
    if (!s || sscanf(s, "%d-%d-%dT%d:%d:%lfZ", &y, &mo, &d, &h, &mi, &sec) != 6) return 0;
    y -= mo <= 2;
    int64_t era = y / 400, yoe = y - era * 400, doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    return ((days * 24 + h) * 60 + mi) * 60000 + (int64_t)llround(sec * 1000);
}
static void stamp(int64_t ms, char out[32]) {
    int64_t days = ms / 86400000, rest = ms % 86400000, z = days + 719468, era = z / 146097, doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp + (mp < 10 ? 3 : -9);
    snprintf(out, 32, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", (int)(yoe + era * 400 + (m <= 2)), (int)m, (int)d,
             (int)(rest / 3600000), (int)(rest / 60000 % 60), (int)(rest / 1000 % 60), (int)(rest % 1000));
}

static bool as_value(const cJSON *v, double *out) {
    if (cJSON_IsBool(v)) { *out = cJSON_IsTrue(v); return true; }
    if (cJSON_IsNumber(v)) { *out = v->valuedouble; return true; }
    if (!cJSON_IsString(v)) return false;
    const char *on[] = { "heat", "heating", "on", "true", "ON" }, *off[] = { "idle", "off", "false", "OFF" };
    for (size_t i = 0; i < sizeof on / sizeof *on; i++) if (same(v->valuestring, on[i])) { *out = 1; return true; }
    for (size_t i = 0; i < sizeof off / sizeof *off; i++) if (same(v->valuestring, off[i])) { *out = 0; return true; }
    return false;
}
static bool close_to(double a, double b) { return fabs(a - b) < 1e-6; }

static stored_device_t *find_device(store_t *s, const char *id) {
    for (int i = 0; i < s->device_count; i++) if (same(s->device[i].id, id)) return &s->device[i];
    return NULL;
}
static control_t *find_control(stored_device_t *d, const char *id) {
    for (int r = 0; r < ROLE_COUNT; r++) if (d->control[r].present && same(d->control[r].id, id)) return &d->control[r];
    return NULL;
}
static bool fresh_now(const store_t *s, const control_t *c) { return c->known && c->valid_until_ms > s->now_ms; }

static bool read_device(const cJSON *j, stored_device_t *d) {
    const cJSON *areas = get(j, "areaIds"), *c;
    const cJSON *first = cJSON_GetArrayItem(areas, 0);
    const char *life = text(j, "lifecycle");
    if (!copy_id(d->id, text(j, "id")) || !cJSON_IsString(first) || !copy_id(d->area_id, first->valuestring)) return false;
    copy_name(d->label, text(j, "customerLabel"));
    copy_name(d->name, d->label);
    d->installed = same(life, "installed");
    d->revision = (int)number(j, "descriptorRevision", 0);
    cJSON_ArrayForEach(c, get(j, "controls")) {
        for (int r = 0; r < ROLE_COUNT; r++) {
            if (!same(text(c, "semanticRole"), roles[r]) || !yes(c, "readable")) continue;
            const char *type = text(c, "valueType");
            bool wants_bool = r == ROLE_POWER, wants_number = r != ROLE_POWER && r != ROLE_DEMAND;
            if ((wants_bool && !same(type, "boolean")) || (wants_number && !same(type, "number"))) continue;
            control_t *k = &d->control[r];
            int sort = (int)number(c, "sortOrder", 0);
            if (k->present && k->sort <= sort) continue;
            memset(k, 0, sizeof *k);
            if (!copy_id(k->id, text(c, "controlId"))) continue;
            const cJSON *limits = get(c, "constraints");
            k->present = true; k->sort = sort;
            k->min = number(limits, "minimum", 0); k->max = number(limits, "maximum", 0);
            k->ranged = cJSON_IsNumber(get(limits, "minimum")) && cJSON_IsNumber(get(limits, "maximum")) && k->min < k->max;
            k->step = number(limits, "step", r == ROLE_TARGET ? 0.5 : 1);
            if (k->step <= 0) k->step = 1;
            k->kelvin = same(text(limits, "unit"), "K");
            k->writable = yes(c, "writable") && same(text(c, "stepUpPolicy"), "none") && !text(c, "unsupportedReason")
                       && !same(text(c, "interactionKind"), "read_only") && (r == ROLE_POWER || k->ranged);
        }
    }
    return true;
}

static bool read_state(store_t *s, const cJSON *j) {
    stored_device_t *d = find_device(s, text(j, "deviceId"));
    if (!d || !same(text(j, "homeId"), s->home_id) || (int)number(j, "descriptorRevision", -1) != d->revision) return false;
    d->offline = same(text(j, "deviceAvailability"), "offline");
    control_t *c = find_control(d, text(j, "controlId"));
    if (!c) return true;                               /* a control this version does not use */
    int64_t revision = (int64_t)number(j, "revision", 0);
    if (c->known && revision < c->revision) return true;
    double v;
    const cJSON *last = get(j, "lastReported");
    if (as_value(get(j, "value"), &v)) {
        c->value = v; c->known = true;
        c->observed_ms = when(text(j, "observedAt"));
        c->valid_until_ms = same(text(j, "quality"), "fresh") ? when(text(j, "validUntil")) : 0;
    } else {                                           /* no current value: keep the last one, marked old */
        if (as_value(get(last, "value"), &v)) { c->value = v; c->known = true; c->observed_ms = when(text(last, "observedAt")); }
        c->valid_until_ms = 0;
    }
    c->revision = revision;
    c->fresh = fresh_now(s, c);
    /* like the app: done when the device itself reports the value after the request */
    if (c->waiting && c->known && close_to(c->value, c->wanted) && (c->applied || revision > c->revision_at_send)) c->waiting = false;
    return true;
}

static cJSON *open_envelope(const char *json, const cJSON **data) {
    cJSON *root = json ? cJSON_Parse(json) : NULL;
    *data = get(root, "data");
    if (same(text(root, "schemaVersion"), "dinodia.v1") && text(root, "homeId") && text(root, "streamId")
        && cJSON_IsNumber(get(root, "sequence")) && when(text(root, "generatedAt")) && cJSON_IsObject(*data)) return root;
    cJSON_Delete(root);
    return NULL;
}

bool store_snapshot(store_t *s, const char *json) {
    const cJSON *data, *j;
    cJSON *root = open_envelope(json, &data);
    if (!root) return false;
    store_t *n = calloc(1, sizeof *n);
    bool ok = n && cJSON_IsArray(get(data, "areas")) && cJSON_IsArray(get(data, "devices")) && cJSON_IsArray(get(data, "states"))
        && copy_id(n->home_id, text(root, "homeId")) && copy_id(n->stream_id, text(root, "streamId"))
        && (!s->home_id[0] || same(s->home_id, n->home_id))        /* one panel, one Home */
        && !(s->loaded && same(s->stream_id, n->stream_id) && number(root, "sequence", 0) < s->sequence);
    if (ok) {
        n->now_ms = when(text(root, "generatedAt"));
        n->sequence = (int64_t)number(root, "sequence", 0);
        cJSON_ArrayForEach(j, get(data, "areas")) {
            if (n->area_count == MAX_AREAS || !same(text(j, "lifecycle"), "active")) continue;
            stored_name_t *a = &n->area[n->area_count];
            if (!copy_id(a->id, text(j, "id"))) continue;
            const char *renamed = text(j, "overrideName");
            copy_name(a->name, renamed ? renamed : text(j, "originalName"));
            n->area_count++;
        }
        cJSON_ArrayForEach(j, get(data, "devices")) {
            if (n->device_count == MAX_DEVICES) break;
            memset(&n->device[n->device_count], 0, sizeof n->device[0]);
            if (read_device(j, &n->device[n->device_count])) n->device_count++;
        }
        cJSON_ArrayForEach(j, get(data, "states")) read_state(n, j);
        for (int i = 0; i < n->device_count; i++) {     /* requests still in flight survive a re-read */
            stored_device_t *was = find_device(s, n->device[i].id);
            for (int r = 0; was && r < ROLE_COUNT; r++) {
                control_t *o = &was->control[r], *c = &n->device[i].control[r];
                if (!o->waiting || !c->present || !same(o->id, c->id)) continue;
                if (c->known && close_to(c->value, o->wanted) && c->revision > o->revision_at_send) continue;
                c->waiting = true; c->applied = o->applied; c->wanted = o->wanted; c->wait_ms = o->wait_ms;
                c->revision_at_send = o->revision_at_send;
                strcpy(c->command_id, o->command_id);
            }
        }
        memcpy(n->area_name, s->area_name, sizeof n->area_name); n->area_name_count = s->area_name_count;
        memcpy(n->device_name, s->device_name, sizeof n->device_name); n->device_name_count = s->device_name_count;
        strcpy(n->membership_id, s->membership_id);
        n->boiler_automatic = s->boiler_automatic;
        n->send = s->send;
        n->loaded = true;
        memcpy(s, n, sizeof *s);
    }
    free(n);
    cJSON_Delete(root);
    return ok;
}

static void read_result(store_t *s, const cJSON *j) {
    const char *id = text(j, "commandId"), *status = text(j, "status");
    for (int i = 0; i < s->device_count; i++)
        for (int r = 0; r < ROLE_COUNT; r++) {
            control_t *c = &s->device[i].control[r];
            if (!c->waiting || !same(c->command_id, id)) continue;
            if (same(status, "applied")) {
                c->applied = true;
                if (c->known && close_to(c->value, c->wanted)) c->waiting = false;
            } else if (!same(status, "accepted")) c->waiting = false;   /* failed: show what the device reports */
        }
}

bool store_event(store_t *s, const char *json) {
    const cJSON *data;
    if (!s->loaded) return false;
    cJSON *root = open_envelope(json, &data);
    if (!root) {                                       /* RESNAPSHOT_REQUIRED, or damaged */
        s->needs_snapshot = true;
        return false;
    }
    bool ok = same(text(root, "homeId"), s->home_id);
    int64_t sequence = (int64_t)number(root, "sequence", 0);
    if (ok && !same(text(root, "streamId"), s->stream_id)) { s->needs_snapshot = true; ok = false; }
    if (ok && sequence <= s->sequence) ok = false;     /* already seen */
    if (ok) {
        s->sequence = sequence;
        int64_t now = when(text(root, "generatedAt"));
        if (now > s->now_ms) s->now_ms = now;
        if (text(data, "commandId")) read_result(s, data);
        else if (text(data, "quality")) { if (!read_state(s, data)) s->needs_snapshot = true; }
        else s->needs_snapshot = true;                 /* devices or controls changed */
    }
    cJSON_Delete(root);
    return ok;
}

bool store_names(store_t *s, const char *json) {
    cJSON *root = json ? cJSON_Parse(json) : NULL;
    const cJSON *j, *membership = get(root, "membership");
    const char *home = text(get(root, "home"), "id");
    bool ok = same(text(root, "schemaVersion"), "dinodia.v1") && home && (!s->home_id[0] || same(home, s->home_id))
        && cJSON_IsArray(get(root, "areaOverrides")) && cJSON_IsArray(get(root, "deviceOverrides"))
        && text(membership, "membershipId") && strlen(text(membership, "membershipId")) < ID_SIZE;
    if (ok) {
        strcpy(s->membership_id, text(membership, "membershipId"));
        s->boiler_automatic = yes(get(root, "panel"), "boilerAutomatic");
        s->area_name_count = s->device_name_count = 0;
        cJSON_ArrayForEach(j, get(root, "areaOverrides")) {
            if (s->area_name_count == MAX_AREAS || !copy_id(s->area_name[s->area_name_count].id, text(j, "areaId"))) continue;
            const char *renamed = text(j, "overrideName");
            copy_name(s->area_name[s->area_name_count++].name, renamed ? renamed : text(j, "originalName"));
        }
        cJSON_ArrayForEach(j, get(root, "deviceOverrides")) {
            int n = s->device_name_count;
            if (n == MAX_DEVICES || !copy_id(s->device_name[n].id, text(j, "osDeviceId"))) continue;
            copy_name(s->device_name[n].name, text(j, "overrideName"));
            copy_name(s->device_name[n].label, text(j, "customerLabel"));
            s->device_name_count++;
        }
    }
    cJSON_Delete(root);
    return ok;
}

double control_value(const control_t *c) { return c->waiting ? c->wanted : c->value; }

static void make_id(char out[40]) {
    uint32_t a = panel_random(), b = panel_random(), c = panel_random(), d = panel_random();
    snprintf(out, 40, "%08x-%04x-4%03x-%04x-%04x%08x", (unsigned)a, (unsigned)(b >> 16), (unsigned)(b & 0xFFF),
             (unsigned)((c >> 16 & 0x3FFF) | 0x8000), (unsigned)(c & 0xFFFF), (unsigned)d);
}

bool store_command(store_t *s, stored_device_t *d, role_t role, double value) {
    control_t *c = &d->control[role];
    if (!s->loaded || !s->membership_id[0] || !d->installed || d->offline || !c->present || !c->writable) return false;
    if (role != ROLE_POWER) {                          /* the Hub refuses values off the control's own grid */
        value = value < c->min ? c->min : value > c->max ? c->max : value;
        value = c->min + round((value - c->min) / c->step) * c->step;
        if (value > c->max + 1e-9) value -= c->step;
        value = round(value * 1e6) / 1e6;
    }
    char id[40], key[40], at[32];
    make_id(id); make_id(key); stamp(s->now_ms, at);
    cJSON *j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "commandId", id);
    cJSON_AddStringToObject(j, "homeId", s->home_id);
    cJSON_AddStringToObject(j, "homeMembershipId", s->membership_id);
    cJSON_AddStringToObject(j, "deviceId", d->id);
    cJSON_AddStringToObject(j, "controlId", c->id);
    cJSON_AddNumberToObject(j, "descriptorRevision", d->revision);
    if (role == ROLE_POWER) cJSON_AddBoolToObject(j, "value", value != 0); else cJSON_AddNumberToObject(j, "value", value);
    cJSON_AddStringToObject(j, "issuedAt", at);
    cJSON_AddStringToObject(j, "idempotencyKey", key);
    char *json = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    c->waiting = true; c->applied = false; c->wanted = value; c->wait_ms = COMMAND_WAIT_MS;
    c->revision_at_send = c->revision;
    strcpy(c->command_id, id);
    bool sent = json && s->send && s->send(json);
    cJSON_free(json);
    if (!sent) c->waiting = false;
    return sent;
}

bool store_tick(store_t *s, int ms) {
    bool changed = (s->now_ms + ms) / 60000 != s->now_ms / 60000;   /* ages move on */
    s->now_ms += ms;
    for (int i = 0; i < s->device_count; i++)
        for (int r = 0; r < ROLE_COUNT; r++) {
            control_t *c = &s->device[i].control[r];
            bool fresh = fresh_now(s, c);
            if (fresh != c->fresh) { c->fresh = fresh; changed = true; }
            if (c->waiting && (c->wait_ms -= ms) <= 0) { c->waiting = false; changed = true; }
        }
    return changed;
}
