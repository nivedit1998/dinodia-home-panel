#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "model.h"

bool room_light_on(const room_t *room) { return room_light_level(room) > 0; }

int room_light_level(const room_t *room) {
    int best = 0;
    for (int i = 0; i < room->device_count; i++) {
        const device_t *d = &room->devices[i];
        if (!d->on || d->offline || d->kind > DEVICE_LAMP) continue;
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
    if (h->offline || h->off) return false;
    if (h->demand != NONE && !h->pending) return h->demand;
    return h->has_temp && h->has_target && h->target > h->temp + 0.2f;
}
bool heat_stale(const home_t *home, const heat_t *h) { return !home->hub_connected || h->offline || (!h->fresh && h->reading_age >= OLD_MINUTES); }   /* some makes never say when */
bool heat_locked(const heat_t *h) { return h->automatic; }
static bool any_calling(const room_t *room, heat_kind_t kind) {
    for (int i = 0; i < room->heat_count; i++) if (room->heat[i].kind == kind && heat_calling(&room->heat[i])) return true;
    return false;
}
bool room_calling(const room_t *room) { return any_calling(room, HEAT_RADIATOR); }
bool room_boiler_on(const room_t *room) {
    for (int i = 0; i < room->device_count; i++) if (room->devices[i].kind == DEVICE_BOILER && room->devices[i].on) return true;
    return any_calling(room, HEAT_BOILER);
}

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

void home_link(home_t *home, link_t link) { home->link = link; home->hub_connected = link == LINK_LIVE; }
int home_lights_on(const home_t *home) {
    int n = 0;
    for (int f = 0; f < home->floor_count; f++)
        for (int r = 0; r < home->floors[f].room_count; r++)
            for (int i = 0; i < home->floors[f].rooms[r].device_count; i++) {
                const device_t *d = &home->floors[f].rooms[r].devices[i];
                n += d->kind <= DEVICE_LAMP && d->on && !d->offline;
            }
    return n;
}
bool home_temperature(const home_t *home, float *average) {
    float sum = 0; int n = 0;
    for (int f = 0; f < home->floor_count; f++)
        for (int r = 0; r < home->floors[f].room_count; r++) {
            const heat_t *h = room_heat(&home->floors[f].rooms[r]);
            if (h && h->kind == HEAT_RADIATOR && h->has_temp && !heat_stale(home, h)) { sum += h->temp; n++; }
        }
    if (n) *average = sum / (float)n;
    return n > 0;
}
bool home_empty(const home_t *home) {
    return !home->store.area_count;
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
    *h = (heat_t){ .name = d->name, .source = source, .offline = d->offline || !d->installed, .pending = target->waiting, .failed = target->failed_ms > 0,
        .kind = d->automatic || mentions(d->label, "boiler") || mentions(d->name, "boiler") ? HEAT_BOILER : HEAT_RADIATOR,
        .has_temp = ambient->known, .temp = (float)ambient->value, .fresh = ambient->fresh,
        .has_target = target->known || target->waiting, .target = (float)control_value(target),
        .min = (float)target->min, .max = (float)target->max, .step = (float)target->step,
        .demand = demand->known ? demand->value != 0 : NONE };
    h->automatic = d->automatic || (home->boiler_automatic && h->kind == HEAT_BOILER);
    h->adjustable = target->writable && !h->automatic;
    const control_t *mode = &d->control[ROLE_MODE];
    int now = mode->known || mode->waiting ? (int)control_value(mode) : NONE;
    h->has_modes = mode->writable && !h->automatic;
    h->off = !h->automatic && now >= 0 && now < mode->option_count && !strcmp(mode->option[now].value, "off");
    h->pending |= mode->waiting; h->failed |= mode->failed_ms > 0;
    h->reading_age = age_of(&home->store, ambient);
}
void control_text(const control_t *c, char *out, size_t n) {
    double v = control_value(c);
    if (c->kind == VAL_ACTION) snprintf(out, n, c->waiting ? "Running" : "Run");
    else if (!c->known && !c->waiting) snprintf(out, n, "Unknown");
    else if (c->secure && c->kind == VAL_BOOL) snprintf(out, n, v ? "Locked" : "Unlocked");
    else if (c->kind == VAL_BOOL) snprintf(out, n, v ? "On" : "Off");
    else if (c->kind == VAL_OPTION) snprintf(out, n, "%s", v >= 0 && v < c->option_count ? c->option[(int)v].label : "Unknown");
    else snprintf(out, n, "%.*f%s%s", fabs(v - round(v)) < 1e-9 ? 0 : 1, v, !c->unit[0] || !strcmp(c->unit, "%") || !strncmp(c->unit, "\u00b0", 2) ? "" : " ", c->unit);
}
static device_kind_t kind_of(const stored_device_t *d) {
    const control_t *c = d->control;
    bool secure = false;
    for (int i = 0; i < SLOTS; i++) secure |= c[i].present && c[i].secure;
    bool boiler = mentions(d->label, "boiler") || mentions(d->name, "boiler");
    if (d->produces_heat) return DEVICE_BOILER;
    if (c[ROLE_BRIGHTNESS].present || c[ROLE_COLOR].present)
        return mentions(d->name, "lamp") || mentions(d->name, "bedside") ? DEVICE_LAMP : DEVICE_LIGHT;
    if (secure) return DEVICE_LOCK;
    if (c[ROLE_POSITION].present) return DEVICE_BLIND;
    if (c[ROLE_VOLUME].present) return DEVICE_SPEAKER;
    if (c[ROLE_AMBIENT].present) return DEVICE_SENSOR;
    if (c[ROLE_POWER].present) {            /* a plain on/off device: its name says what it switches */
        if (mentions(d->name, "lamp")) return DEVICE_LAMP;
        if (mentions(d->name, "light") || mentions(d->label, "light") || mentions(d->name, "bulb")) return DEVICE_LIGHT;
        if (mentions(d->name, "plug") || mentions(d->name, "socket") || mentions(d->name, "outlet")) return DEVICE_PLUG;
        if (mentions(d->name, "fan") || mentions(d->name, "extractor")) return DEVICE_FAN;
        if (boiler || mentions(d->name, "heater") || mentions(d->name, "heating")) return DEVICE_BOILER;
        return DEVICE_SWITCH;
    }
    for (int i = ROLE_NAMED; i < SLOTS; i++) if (c[i].present) return c[i].writable ? DEVICE_OTHER : DEVICE_SENSOR;
    return DEVICE_OTHER;
}
static void add_device(home_t *home, room_t *room, int source) {
    if (room->device_count == MAX_TILES) return;
    const stored_device_t *d = &home->store.device[source];
    const control_t *power = &d->control[ROLE_POWER], *level = &d->control[ROLE_BRIGHTNESS], *color = &d->control[ROLE_COLOR];
    const control_t *shown = NULL;                     /* what stands for a device with no power switch */
    int controls = 0;
    bool waiting = false, failed = false;
    for (int i = 0; i < SLOTS; i++) {
        const control_t *c = &d->control[i];
        if (!c->present) continue;
        controls++;
        waiting |= c->waiting; failed |= c->failed_ms > 0;
        if (!shown && c->kind != VAL_ACTION) shown = c;
    }
    if (d->control[ROLE_POSITION].present) shown = &d->control[ROLE_POSITION];
    device_t *l = &room->devices[room->device_count++];
    *l = (device_t){ .name = d->name, .source = source, .offline = d->offline || !d->installed, .kind = kind_of(d),
        .has_power = power->present && power->writable, .level = NONE, .warmth = NONE, .pending = waiting, .failed = failed && !waiting };
    l->automatic = d->automatic || (home->boiler_automatic && l->kind == DEVICE_BOILER);
    const control_t *main = power->present ? power : shown;
    if (main) {
        l->known = main->known || main->waiting;
        l->on = power->present && l->known && control_value(power) != 0;
        l->age = main->fresh || main->waiting ? 0 : age_of(&home->store, main);
    }
    l->more = controls > (power->present ? 1 : 0);
    if (!l->has_power && main) {                       /* a reading, or a switch this panel may not use */
        control_text(main, l->info, sizeof l->info);
        if (l->kind == DEVICE_BLIND && l->known) {
            int open = (int)lround(control_value(main));
            if (open <= 0) snprintf(l->info, sizeof l->info, "Closed");
            else if (open >= 100) snprintf(l->info, sizeof l->info, "Open");
            else snprintf(l->info, sizeof l->info, "%d%% open", open);
        }
    }
    if (level->writable) {
        l->level = percent(level, control_value(level));
        if (l->level < LEVEL_MIN) l->level = LEVEL_MIN;
    }
    if (color->writable) {                             /* mireds rise as light gets warmer; kelvin falls */
        l->warmth = color->known || color->waiting ? percent(color, control_value(color)) : 50;
        if (color->kelvin) l->warmth = 100 - l->warmth;
    }
}

void home_arrange(home_t *home) {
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
                if (c[ROLE_TARGET].present && c[ROLE_TARGET].ranged) add_heat(home, room, i);
                else add_device(home, room, i);
                layout = mix_in(layout, d->id);
                for (int k = 0; k < SLOTS; k++) layout = (layout ^ (uint32_t)(c[k].present * 2 + c[k].writable)) * 16777619u;
                layout = mix_in(layout, d->label);
                layout = (layout ^ (uint32_t)(d->automatic + 2 * s->boiler_automatic)) * 16777619u;
            }
        }
    home->layout = layout;
    home_furnish(home);
}

bool home_snapshot(home_t *home, const char *json) {
    if (!store_snapshot(&home->store, json)) return false;
    home_arrange(home);
    return true;
}
bool home_event(home_t *home, const char *json) {
    if (!store_event(&home->store, json)) return false;
    home_arrange(home);
    return true;
}
void home_result(home_t *home, const char *json) { store_result(&home->store, json); home_arrange(home); }
bool home_names(home_t *home, const char *json) {
    if (!store_names(&home->store, json)) return false;
    home_arrange(home);
    return true;
}
void home_forget(home_t *home) {
    bool (*send)(const char *) = home->store.send;
    memset(&home->store, 0, sizeof home->store);
    home->store.send = send;
    home_plan_forget(home);
    home_arrange(home);
}
bool home_tick(home_t *home, int ms) {
    if (!store_tick(&home->store, ms)) return false;
    home_arrange(home);
    return true;
}

/* ---- from a tap to a command ----
 * Nothing changes while the Hub is unreachable: no queued or replayed commands. */
static device_t *allowed(home_t *home, room_t *room, int i) {
    if (!home->hub_connected || !room->shown || i < 0 || i >= room->device_count) return 0;
    return room->devices[i].offline ? 0 : &room->devices[i];
}
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
const stored_device_t *device_data(const home_t *home, const device_t *d) { return &home->store.device[d->source]; }
bool device_locked(const device_t *d) { return d->automatic; }
static bool send(home_t *home, int source, int slot, double value) {
    bool ok = store_command(&home->store, &home->store.device[source], slot, value);
    home_arrange(home);
    return ok;
}

bool set_power(home_t *home, room_t *room, int i, bool on) {
    device_t *d = allowed(home, room, i);
    return d && d->has_power && !device_locked(d) && send(home, d->source, ROLE_POWER, on);
}
bool room_has_light(const room_t *room) {
    for (int i = 0; i < room->device_count; i++) if (room->devices[i].kind <= DEVICE_LAMP && room->devices[i].has_power && !room->devices[i].offline) return true;
    return false;
}
/* only those that are not already so */
bool set_lights(home_t *home, room_t *room, bool on) {
    bool any = false;
    for (int i = 0; i < room->device_count; i++)
        if (room->devices[i].kind <= DEVICE_LAMP && room->devices[i].has_power && room->devices[i].on != on) any |= set_power(home, room, i, on);
    return any;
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
    if (h->offline || !h->adjustable || target < h->min || target > h->max) return false;
    return send(home, h->source, ROLE_TARGET, target);
}
bool set_mode(home_t *home, room_t *room, int i, int option) {
    if (!home->hub_connected || !room->shown || i < 0 || i >= room->heat_count) return false;
    heat_t *h = &room->heat[i];
    return !h->offline && h->has_modes && send(home, h->source, ROLE_MODE, option);
}
bool set_control(home_t *home, room_t *room, int i, int slot, double value) {
    device_t *d = allowed(home, room, i);
    if (!d || slot < 0 || slot >= SLOTS || device_locked(d)) return false;
    return send(home, d->source, slot, value);
}
