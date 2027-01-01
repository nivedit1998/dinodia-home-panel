#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "store.h"
#include "cJSON.h"

static const char *const roles[ROLE_NAMED] =
    { "power", "brightness", "color", "target_temperature", "ambient_temperature", "active_heat_demand", "opening_percentage", "volume", "operating_mode" };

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
static bool as_control_value(const control_t *c, const cJSON *v, double *out) {
    if (c->kind != VAL_OPTION) return as_value(v, out);
    for (int i = 0; cJSON_IsString(v) && i < c->option_count; i++)
        if (same(v->valuestring, c->option[i].value)) {
            const char *on[] = { "heat", "heating" };          /* heat demand reads as 1 or 0 */
            *out = i;
            if (c->option_count == 2 && same(c->option[0].value, "idle")) *out = same(v->valuestring, on[0]) || same(v->valuestring, on[1]);
            return true;
        }
    return false;
}
static bool close_to(double a, double b) { return fabs(a - b) < 1e-6; }

static stored_device_t *find_device(store_t *s, const char *id) {
    for (int i = 0; i < s->device_count; i++) if (same(s->device[i].id, id)) return &s->device[i];
    return NULL;
}
static control_t *find_control(stored_device_t *d, const char *id) {
    for (int r = 0; r < SLOTS; r++) if (d->control[r].present && same(d->control[r].id, id)) return &d->control[r];
    return NULL;
}
static bool fresh_now(const store_t *s, const control_t *c) { return c->known && c->valid_until_ms > s->now_ms; }

static void read_control(const cJSON *c, int slot, control_t *k) {
    memset(k, 0, sizeof *k);
    if (!copy_id(k->id, text(c, "controlId"))) return;
    const char *type = text(c, "valueType"), *role = text(c, "semanticRole");
    const cJSON *limits = get(c, "constraints"), *o;
    k->present = true;
    k->sort = (int)number(c, "sortOrder", 0);
    k->kind = same(type, "boolean") ? VAL_BOOL : same(type, "number") ? VAL_NUMBER : same(type, "option") ? VAL_OPTION : VAL_ACTION;
    snprintf(k->label, sizeof k->label, "%.47s", text(c, "label") ? text(c, "label") : "");
    snprintf(k->unit, sizeof k->unit, "%.7s", text(limits, "unit") ? text(limits, "unit") : "");
    cJSON_ArrayForEach(o, get(limits, "options")) {
        const char *value = text(o, "value"), *label = text(o, "label");
        if (k->option_count == MAX_OPTIONS || !value || strlen(value) >= sizeof k->option[0].value) continue;
        strcpy(k->option[k->option_count].value, value);
        char *shown = k->option[k->option_count++].label;
        snprintf(shown, sizeof k->option[0].label, "%.23s", label ? label : value);
        if (*shown >= 'a' && *shown <= 'z') *shown -= 32;              /* devices say "heat"; people read "Heat" */
    }
    k->min = number(limits, "minimum", 0); k->max = number(limits, "maximum", 0);
    k->ranged = cJSON_IsNumber(get(limits, "minimum")) && cJSON_IsNumber(get(limits, "maximum")) && k->min < k->max;
    k->step = number(limits, "step", slot == ROLE_TARGET ? 0.5 : 1);
    if (k->step <= 0) k->step = 1;
    k->kelvin = same(k->unit, "K");
    k->secure = same(text(c, "stepUpPolicy"), "required") || same(role, "security_lock") || same(role, "lock_state");
    k->writable = yes(c, "writable") && !k->secure && !text(c, "unsupportedReason") && !same(text(c, "interactionKind"), "read_only")
               && (k->kind != VAL_NUMBER || k->ranged) && (k->kind != VAL_OPTION || k->option_count);
}

static bool read_device(const cJSON *j, stored_device_t *d) {
    const cJSON *areas = get(j, "areaIds"), *c;
    const cJSON *first = cJSON_GetArrayItem(areas, 0);
    const char *life = text(j, "lifecycle");
    if (!copy_id(d->id, text(j, "id")) || !cJSON_IsString(first) || !copy_id(d->area_id, first->valuestring)) return false;
    copy_name(d->label, text(j, "customerLabel"));
    copy_name(d->name, d->label);
    d->installed = same(life, "installed");
    d->revision = (int)number(j, "descriptorRevision", 0);
    bool everyday = false;                             /* has a switch or a target: its technical readings are left to the app */
    cJSON_ArrayForEach(c, get(j, "controls")) {
        const char *role = text(c, "semanticRole"), *type = text(c, "valueType");
        everyday |= (same(role, "power") && same(type, "boolean")) || (same(type, "number") && (same(role, "target_temperature") || same(role, "opening_percentage") || same(role, "position")));
    }
    int extras = 0;
    cJSON_ArrayForEach(c, get(j, "controls")) {
        const char *type = text(c, "valueType"), *role = text(c, "semanticRole");
        if (!yes(c, "readable")) continue;
        /* free text is left to the phone; a type this panel does not know is left out */
        if (!same(type, "boolean") && !same(type, "number") && !same(type, "option") && !same(type, "invoke")) continue;
        if (same(role, "active_heat_production")) d->produces_heat = true;
        if (same(text(c, "unsupportedReason"), "automatic_heating")) d->automatic = true;
        const char *unit = text(get(c, "constraints"), "unit");
        if (everyday && same(role, "unknown") && !same(unit, "W") && !same(unit, "kWh") && (!yes(c, "writable") || text(c, "unsupportedReason"))) continue;
        int slot = SLOTS;
        for (int r = 0; r < ROLE_NAMED; r++) {
            bool wants_bool = r == ROLE_POWER, wants_option = r == ROLE_MODE, wants_number = !wants_bool && !wants_option && r != ROLE_DEMAND;
            if ((same(role, roles[r]) || (r == ROLE_POSITION && same(role, "position")))
                && !(wants_bool && !same(type, "boolean")) && !(wants_number && !same(type, "number")) && !(wants_option && !same(type, "option")) && !d->control[r].present) slot = r;
        }
        if (slot == SLOTS) { if (extras == MAX_EXTRA) continue; slot = ROLE_NAMED + extras; }
        read_control(c, slot, &d->control[slot]);
        if (slot >= ROLE_NAMED && d->control[slot].present) extras++;
    }
    return true;
}

static bool read_state(store_t *s, const cJSON *j) {
    stored_device_t *d = find_device(s, text(j, "deviceId"));
    if (!d || !same(text(j, "homeId"), s->home_id) || (int)number(j, "descriptorRevision", -1) != d->revision) return false;
    d->offline = same(text(j, "deviceAvailability"), "offline");
    control_t *c = find_control(d, text(j, "controlId"));
    if (!c) return true;                               /* a control the panel does not show */
    int64_t revision = (int64_t)number(j, "revision", 0);
    if (c->known && revision < c->revision) return true;
    double v;
    const cJSON *last = get(j, "lastReported");
    if (as_control_value(c, get(j, "value"), &v)) {
        c->value = v; c->known = true;
        c->observed_ms = when(text(j, "observedAt"));
        c->valid_until_ms = same(text(j, "quality"), "fresh") ? when(text(j, "validUntil")) : 0;
    } else {                                           /* no current value: keep the last one, marked old */
        if (as_control_value(c, get(last, "value"), &v)) { c->value = v; c->known = true; c->observed_ms = when(text(last, "observedAt")); }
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

void store_expect(store_t *s, const char *home_id, const char *panel_id) {
    copy_id(s->home_id, home_id);
    copy_id(s->panel_id, panel_id);
}

bool store_snapshot(store_t *s, const char *json) {
    const cJSON *data, *j;
    cJSON *root = open_envelope(json, &data);
    if (!root) return false;
    const cJSON *panel = get(data, "panel"), *names = get(panel, "deviceNames");
    store_t *n = calloc(1, sizeof *n);
    bool ok = n && cJSON_IsArray(get(data, "areas")) && cJSON_IsArray(get(data, "devices")) && cJSON_IsArray(get(data, "states"))
        && copy_id(n->home_id, text(root, "homeId")) && copy_id(n->stream_id, text(root, "streamId"))
        && (!s->home_id[0] || same(s->home_id, n->home_id))        /* one panel, one Home */
        && (!s->panel_id[0] || same(s->panel_id, text(panel, "panelId")))
        && (!s->panel_id[0] || number(panel, "viewRevision", 0) >= 1)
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
            stored_device_t *d = &n->device[n->device_count];
            if (!read_device(j, d)) continue;
            if (text(names, d->id)) copy_name(d->name, text(names, d->id));
            n->device_count++;
        }
        cJSON_ArrayForEach(j, get(data, "states")) read_state(n, j);
        for (int i = 0; i < n->device_count; i++) {     /* requests still in flight survive a re-read */
            stored_device_t *was = find_device(s, n->device[i].id);
            for (int r = 0; was && r < SLOTS; r++) {
                control_t *o = &was->control[r], *c = &n->device[i].control[r];
                if (!c->present || !same(o->id, c->id)) continue;
                c->failed_ms = o->failed_ms;
                if (!o->waiting) continue;
                if (c->known && close_to(c->value, o->wanted) && c->revision > o->revision_at_send) continue;
                c->waiting = true; c->applied = o->applied; c->wanted = o->wanted; c->wait_ms = o->wait_ms;
                c->revision_at_send = o->revision_at_send;
                strcpy(c->command_id, o->command_id);
            }
        }
        memcpy(n->area_name, s->area_name, sizeof n->area_name); n->area_name_count = s->area_name_count;
        memcpy(n->device_name, s->device_name, sizeof n->device_name); n->device_name_count = s->device_name_count;
        strcpy(n->membership_id, s->membership_id);
        strcpy(n->panel_id, s->panel_id);
        n->view_revision = (int64_t)number(panel, "viewRevision", 0);
        n->boiler_automatic = panel ? false : s->boiler_automatic;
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
    if (same(text(j, "errorCode"), "VIEW_CHANGED")) s->needs_snapshot = true;
    for (int i = 0; i < s->device_count; i++)
        for (int r = 0; r < SLOTS; r++) {
            control_t *c = &s->device[i].control[r];
            if (!c->waiting || !same(c->command_id, id)) continue;
            if (same(status, "applied")) {
                c->applied = true;
                if (c->kind == VAL_ACTION) c->waiting = false;
                else if (c->known && close_to(c->value, c->wanted)) c->waiting = false;
            } else if (!same(status, "accepted")) { c->waiting = false; c->failed_ms = FAILED_MS; }   /* show what the device reports */
        }
}

void store_result(store_t *s, const char *json) {
    cJSON *j = json ? cJSON_Parse(json) : NULL;
    if (j) read_result(s, j);
    cJSON_Delete(j);
}
int store_waiting(const store_t *s, char id[8][40]) {
    int n = 0;
    for (int i = 0; i < s->device_count; i++)
        for (int r = 0; r < SLOTS && n < 8; r++)
            if (s->device[i].control[r].waiting && !s->device[i].control[r].applied) strcpy(id[n++], s->device[i].control[r].command_id);
    return n;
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
    if (ok && s->panel_id[0] && sequence != s->sequence + 1) { s->needs_snapshot = true; ok = false; }     /* a panel's own numbers have no gaps */
    if (ok) {
        s->sequence = sequence;
        int64_t now = when(text(root, "generatedAt"));
        if (now > s->now_ms) s->now_ms = now;
        if (text(data, "commandId")) read_result(s, data);
        else if (same(text(data, "changed"), "floorplan")) s->needs_plan = true;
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

bool store_command(store_t *s, stored_device_t *d, int slot, double value) {
    control_t *c = &d->control[slot];
    if (!s->loaded || s->needs_snapshot || !(s->panel_id[0] || s->membership_id[0]) || !d->installed || d->offline || !c->present || !c->writable) return false;
    if (c->kind == VAL_NUMBER) {                       /* the Hub refuses values off the control's own grid */
        value = value < c->min ? c->min : value > c->max ? c->max : value;
        value = c->min + round((value - c->min) / c->step) * c->step;
        if (value > c->max + 1e-9) value -= c->step;
        value = round(value * 1e6) / 1e6;
    }
    if (c->kind == VAL_OPTION && (value < 0 || value >= c->option_count)) return false;
    char id[40], key[40], at[32];
    make_id(id); make_id(key); stamp(s->now_ms, at);
    cJSON *j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "commandId", id);
    cJSON_AddStringToObject(j, "homeId", s->home_id);
    if (s->panel_id[0]) {
        cJSON_AddStringToObject(j, "panelId", s->panel_id);
        cJSON_AddNumberToObject(j, "viewRevision", (double)s->view_revision);
    } else cJSON_AddStringToObject(j, "homeMembershipId", s->membership_id);
    cJSON_AddStringToObject(j, "deviceId", d->id);
    cJSON_AddStringToObject(j, "controlId", c->id);
    cJSON_AddNumberToObject(j, "descriptorRevision", d->revision);
    if (c->kind == VAL_BOOL) cJSON_AddBoolToObject(j, "value", value != 0);
    else if (c->kind == VAL_OPTION) cJSON_AddStringToObject(j, "value", c->option[(int)value].value);
    else if (c->kind == VAL_ACTION) cJSON_AddNullToObject(j, "value");
    else cJSON_AddNumberToObject(j, "value", value);
    cJSON_AddStringToObject(j, "issuedAt", at);
    cJSON_AddStringToObject(j, "idempotencyKey", key);
    char *json = cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    c->waiting = true; c->applied = false; c->failed_ms = 0; c->wanted = value; c->wait_ms = c->kind == VAL_ACTION ? 1500 : COMMAND_WAIT_MS;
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
        for (int r = 0; r < SLOTS; r++) {
            control_t *c = &s->device[i].control[r];
            bool fresh = fresh_now(s, c);
            if (fresh != c->fresh) { c->fresh = fresh; changed = true; }
            if (c->failed_ms > 0 && (c->failed_ms -= ms) <= 0) { c->failed_ms = 0; changed = true; }
            if (c->waiting && (c->wait_ms -= ms) <= 0) {
                c->waiting = false; changed = true;
                if (c->kind != VAL_ACTION) c->failed_ms = FAILED_MS;
            }
        }
    return changed;
}
