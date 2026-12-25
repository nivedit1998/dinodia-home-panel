#include <ctype.h>
#include <math.h>
#include <string.h>
#include "model.h"

bool room_light_on(const room_t *room) { return room_light_level(room) > 0; }

int room_light_level(const room_t *room) {
    int best = 0;
    for (int i = 0; i < room->device_count; i++) {
        const device_t *d = &room->devices[i];
        if (!d->on || d->offline) continue;
        int level = d->level == NONE ? 100 : d->level;
        if (level > best) best = level;
    }
    return best;
}

const heat_t *room_heat(const room_t *room) {
    for (int i = 0; i < room->heat_count; i++) if (room->heat[i].kind == HEAT_RADIATOR) return &room->heat[i];
    return room->heat_count ? &room->heat[0] : 0;
}
bool heat_calling(const heat_t *h) {
    if (h->offline) return false;
    if (h->demand != NONE && !h->pending) return h->demand;
    return h->has_temp && h->has_target && h->target > h->temp + 0.2f;
}
bool heat_stale(const home_t *home, const heat_t *h) { return !home->hub_connected || h->offline || !h->fresh; }
bool heat_locked(const home_t *home, const heat_t *h) { return h->kind == HEAT_BOILER && home->boiler_automatic; }
static bool any_calling(const room_t *room, heat_kind_t kind) {
    for (int i = 0; i < room->heat_count; i++) if (room->heat[i].kind == kind && heat_calling(&room->heat[i])) return true;
    return false;
}
bool room_calling(const room_t *room) { return any_calling(room, HEAT_RADIATOR); }
bool room_boiler_on(const room_t *room) { return any_calling(room, HEAT_BOILER); }

int room_at(const floor_t *floor, int x, int y) {
    for (int i = 0; i < floor->room_count; i++) {
        const room_t *r = &floor->rooms[i];
        if (!r->shown) continue;
        for (int a = 0; a < r->areas; a++) {
            const rect_t *q = &r->area[a];
            if (x >= q->x && x < q->x + q->w && y >= q->y && y < q->y + q->h) return i;
        }
    }
    return -1;
}

/* ---- from the store to the rooms ---- */
static bool mentions(const char *s, const char *word) {
    size_t n = strlen(word);
    for (; *s; s++) {
        size_t i = 0;
        while (i < n && s[i] && tolower((unsigned char)s[i]) == word[i]) i++;
        if (i == n) return true;
    }
    return false;
}
static int percent(const control_t *c, double v) { return (int)lround((v - c->min) / (c->max - c->min) * 100); }
static double from_percent(const control_t *c, int p) { return c->min + (c->max - c->min) * p / 100; }
static uint32_t mix_in(uint32_t h, const char *s) { while (*s) h = (h ^ (unsigned char)*s++) * 16777619u; return h; }

static int age_of(const store_t *s, const control_t *c) {
    return c->known && c->observed_ms ? (int)((s->now_ms - c->observed_ms) / 60000) : 0;
}
static void add_heat(home_t *home, room_t *room, int source) {
    if (room->heat_count == MAX_HEAT) return;
    const stored_device_t *d = &home->store.device[source];
    const control_t *target = &d->control[ROLE_TARGET], *ambient = &d->control[ROLE_AMBIENT], *demand = &d->control[ROLE_DEMAND];
    heat_t *h = &room->heat[room->heat_count++];
    *h = (heat_t){ .name = d->name, .source = source, .offline = d->offline || !d->installed, .pending = target->waiting,
        .kind = mentions(d->label, "boiler") || mentions(d->name, "boiler") ? HEAT_BOILER : HEAT_RADIATOR,
        .has_temp = ambient->known, .temp = (float)ambient->value, .fresh = ambient->fresh,
        .has_target = target->known || target->waiting, .target = (float)control_value(target),
        .min = (float)target->min, .max = (float)target->max, .step = (float)target->step,
        .demand = demand->known ? demand->value != 0 : NONE };
    h->reading_age = age_of(&home->store, ambient);
}
static void add_light(home_t *home, room_t *room, int source) {
    if (room->device_count == MAX_TILES) return;
    const stored_device_t *d = &home->store.device[source];
    const control_t *power = &d->control[ROLE_POWER], *level = &d->control[ROLE_BRIGHTNESS], *color = &d->control[ROLE_COLOR];
    device_t *l = &room->devices[room->device_count++];
    *l = (device_t){ .name = d->name, .source = source, .offline = d->offline || !d->installed,
        .kind = mentions(d->name, "lamp") || mentions(d->name, "bedside") ? DEVICE_LAMP : DEVICE_LIGHT,
        .known = power->known || power->waiting, .on = (power->known || power->waiting) && control_value(power) != 0,
        .age = power->fresh || power->waiting ? 0 : age_of(&home->store, power),
        .level = NONE, .warmth = NONE, .pending = power->waiting || level->waiting || color->waiting };
    if (level->writable) {
        l->level = percent(level, control_value(level));
        if (l->level < LEVEL_MIN) l->level = LEVEL_MIN;
    }
    if (color->writable) {                             /* mireds rise as light gets warmer; kelvin falls */
        l->warmth = color->known || color->waiting ? percent(color, control_value(color)) : 50;
        if (color->kelvin) l->warmth = 100 - l->warmth;
    }
}

static void arrange(home_t *home) {
    store_t *s = &home->store;
    uint32_t layout = 2166136261u;
    home->boiler_automatic = s->boiler_automatic;
    for (int i = 0; i < s->device_count; i++)
        for (int k = 0; k < s->device_name_count; k++)
            if (!strcmp(s->device[i].id, s->device_name[k].id)) {
                strcpy(s->device[i].name, s->device_name[k].name[0] ? s->device_name[k].name : s->device[i].label);
                strcpy(s->device[i].label, s->device_name[k].label);
            }
    for (int f = 0; f < home->floor_count; f++)
        for (int r = 0; r < home->floors[f].room_count; r++) {
            room_t *room = &home->floors[f].rooms[r];
            room->shown = false; room->name = ""; room->device_count = room->heat_count = 0;
            for (int a = 0; a < s->area_count; a++)
                if (!strcmp(s->area[a].id, room->area_id)) { room->shown = true; room->name = s->area[a].name; }
            if (!room->shown) continue;
            for (int a = 0; a < s->area_name_count; a++)
                if (!strcmp(s->area_name[a].id, room->area_id) && s->area_name[a].name[0]) room->name = s->area_name[a].name;
            layout = mix_in(layout, room->area_id);
            for (int i = 0; i < s->device_count; i++) {
                const stored_device_t *d = &s->device[i];
                if (strcmp(d->area_id, room->area_id)) continue;
                const control_t *c = d->control;
                bool light = c[ROLE_POWER].present && (c[ROLE_BRIGHTNESS].present || c[ROLE_COLOR].present
                    || mentions(d->label, "light") || mentions(d->name, "light") || mentions(d->name, "lamp"));
                if (c[ROLE_TARGET].present && c[ROLE_TARGET].ranged) add_heat(home, room, i);
                else if (light) add_light(home, room, i);
                else continue;
                layout = mix_in(layout, d->id);
                layout = (layout ^ (uint32_t)(c[ROLE_BRIGHTNESS].writable * 2 + c[ROLE_COLOR].writable)) * 16777619u;
                layout = mix_in(layout, d->label);
            }
        }
    home->layout = layout;
}

bool home_snapshot(home_t *home, const char *json) {
    if (!store_snapshot(&home->store, json)) return false;
    arrange(home);
    return true;
}
bool home_event(home_t *home, const char *json) {
    if (!store_event(&home->store, json)) return false;
    arrange(home);
    return true;
}
bool home_names(home_t *home, const char *json) {
    if (!store_names(&home->store, json)) return false;
    arrange(home);
    return true;
}
bool home_tick(home_t *home, int ms) {
    if (!store_tick(&home->store, ms)) return false;
    arrange(home);
    return true;
}

/* ---- from a tap to a command ----
 * Nothing changes while the Hub is unreachable: no queued or replayed commands. */
static device_t *allowed(home_t *home, room_t *room, int i) {
    if (!home->hub_connected || !room->shown || i < 0 || i >= room->device_count) return 0;
    return room->devices[i].offline ? 0 : &room->devices[i];
}
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static bool send(home_t *home, int source, role_t role, double value) {
    bool ok = store_command(&home->store, &home->store.device[source], role, value);
    arrange(home);
    return ok;
}

bool set_power(home_t *home, room_t *room, int i, bool on) {
    device_t *d = allowed(home, room, i);
    return d && send(home, d->source, ROLE_POWER, on);
}
bool set_level(home_t *home, room_t *room, int i, int level) {
    device_t *d = allowed(home, room, i);
    if (!d || d->level == NONE) return false;
    int source = d->source;
    if (!d->on && !send(home, source, ROLE_POWER, 1)) return false;
    const control_t *c = &home->store.device[source].control[ROLE_BRIGHTNESS];
    double v = from_percent(c, clamp(level, LEVEL_MIN, 100));
    return send(home, source, ROLE_BRIGHTNESS, v < c->min + c->step ? c->min + c->step : v);
}
bool set_warmth(home_t *home, room_t *room, int i, int warmth) {
    device_t *d = allowed(home, room, i);
    if (!d || d->warmth == NONE) return false;
    int source = d->source;
    if (!d->on && !send(home, source, ROLE_POWER, 1)) return false;
    const control_t *c = &home->store.device[source].control[ROLE_COLOR];
    warmth = clamp(warmth, 0, 100);
    return send(home, source, ROLE_COLOR, from_percent(c, c->kelvin ? 100 - warmth : warmth));
}
/* Manual boiler changes are refused under automatic control: the Hub would undo them. */
bool set_target(home_t *home, room_t *room, int i, float target) {
    if (!home->hub_connected || !room->shown || i < 0 || i >= room->heat_count) return false;
    heat_t *h = &room->heat[i];
    if (h->offline || heat_locked(home, h) || target < h->min || target > h->max) return false;
    return send(home, h->source, ROLE_TARGET, target);
}
