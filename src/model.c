#include "model.h"
#define CONFIRM_MS 450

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
bool heat_calling(const heat_t *h) { return !h->offline && h->target > h->temp + 0.2f; }
bool heat_stale(const home_t *home, const heat_t *h) { return !home->hub_connected || h->offline || h->reading_age > STALE_MINUTES; }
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

/* Nothing changes while the Hub is unreachable: no queued or replayed commands. */
static device_t *allowed(home_t *home, room_t *room, int i) {
    if (!home->hub_connected || !room->shown || i < 0 || i >= room->device_count) return 0;
    return room->devices[i].offline ? 0 : &room->devices[i];
}
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

bool set_power(home_t *home, room_t *room, int i, bool on) {
    device_t *d = allowed(home, room, i);
    if (!d) return false;
    d->on = on; d->pending_ms = CONFIRM_MS;
    return true;
}
bool set_level(home_t *home, room_t *room, int i, int level) {
    device_t *d = allowed(home, room, i);
    if (!d || d->level == NONE) return false;
    d->level = clamp(level, LEVEL_MIN, 100); d->on = true;
    d->pending_ms = CONFIRM_MS;
    return true;
}
bool set_warmth(home_t *home, room_t *room, int i, int warmth) {
    device_t *d = allowed(home, room, i);
    if (!d || d->warmth == NONE) return false;
    d->warmth = clamp(warmth, 0, 100); d->on = true; d->pending_ms = CONFIRM_MS;
    return true;
}
/* Manual boiler changes are refused under automatic control: the Hub would undo them. */
bool set_target(home_t *home, room_t *room, int i, float target) {
    if (!home->hub_connected || !room->shown || i < 0 || i >= room->heat_count) return false;
    heat_t *h = &room->heat[i];
    if (h->offline || heat_locked(home, h) || target < TARGET_MIN || target > TARGET_MAX) return false;
    h->target = target; h->pending_ms = CONFIRM_MS;
    return true;
}

static bool confirmed(int *pending, int ms) {
    if (*pending <= 0 || (*pending -= ms) > 0) return false;
    *pending = 0;
    return true;
}
bool model_tick(home_t *home, int ms) {
    bool changed = false, demand = false;
    if (!home->hub_connected) return false;
    for (int f = 0; f < home->floor_count; f++)
        for (int r = 0; r < home->floors[f].room_count; r++) {
            room_t *room = &home->floors[f].rooms[r];
            demand |= room_calling(room);
            for (int i = 0; i < room->device_count; i++) changed |= confirmed(&room->devices[i].pending_ms, ms);
            for (int i = 0; i < room->heat_count; i++) changed |= confirmed(&room->heat[i].pending_ms, ms);
        }
    if (!home->boiler_automatic) return changed;
    for (int f = 0; f < home->floor_count; f++)
        for (int r = 0; r < home->floors[f].room_count; r++)
            for (int i = 0; i < home->floors[f].rooms[r].heat_count; i++) {
                heat_t *h = &home->floors[f].rooms[r].heat[i];
                float want = demand ? BOILER_ON : BOILER_OFF;
                if (h->kind == HEAT_BOILER && !h->offline && h->target != want) { h->target = want; changed = true; }
            }
    return changed;
}
