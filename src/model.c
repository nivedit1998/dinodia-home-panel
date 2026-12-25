#include "model.h"
#define CONFIRM_MS 450
#define BLIND_MS_PER_PERCENT 60

bool room_light_on(const room_t *room) { return room_light_level(room) > 0; }

int room_light_level(const room_t *room) {
    int best = 0;
    for (int i = 0; i < room->device_count; i++) {
        const device_t *d = &room->devices[i];
        if (d->kind > DEVICE_LAMP || !d->on || d->offline) continue;
        int level = d->level == NONE ? 100 : d->level;
        if (level > best) best = level;
    }
    return best;
}

bool room_calling(const room_t *room) { return room->heating && room->target > room->temp + 0.2f; }
bool room_stale(const home_t *home, const room_t *room) { return !home->hub_connected || room->reading_age > STALE_MINUTES; }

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
    if (!d || d->kind == DEVICE_BLIND) return false;
    d->on = on; d->pending_ms = CONFIRM_MS;
    return true;
}
bool set_level(home_t *home, room_t *room, int i, int level) {
    device_t *d = allowed(home, room, i);
    if (!d || d->level == NONE) return false;
    if (d->kind == DEVICE_BLIND) { d->goal = clamp(level, 0, 100); d->moving = d->goal != d->level; }
    else { d->level = clamp(level, LEVEL_MIN, 100); d->on = true; }
    d->pending_ms = CONFIRM_MS;
    return true;
}
bool set_warmth(home_t *home, room_t *room, int i, int warmth) {
    device_t *d = allowed(home, room, i);
    if (!d || d->warmth == NONE) return false;
    d->warmth = clamp(warmth, 0, 100); d->on = true; d->pending_ms = CONFIRM_MS;
    return true;
}
bool stop_blind(home_t *home, room_t *room, int i) {
    device_t *d = allowed(home, room, i);
    if (!d || d->kind != DEVICE_BLIND) return false;
    d->goal = d->level; d->moving = false; d->pending_ms = CONFIRM_MS;
    return true;
}
bool set_target(home_t *home, room_t *room, float target) {
    if (!home->hub_connected || !room->shown || !room->heating) return false;
    if (target < TARGET_MIN || target > TARGET_MAX) return false;
    room->target = target; room->pending_ms = CONFIRM_MS;
    return true;
}

bool model_tick(home_t *home, int ms) {
    static int travel;
    bool changed = false;
    if (!home->hub_connected) return false;
    travel += ms;
    int steps = travel / BLIND_MS_PER_PERCENT;
    travel %= BLIND_MS_PER_PERCENT;
    for (int f = 0; f < home->floor_count; f++)
        for (int r = 0; r < home->floors[f].room_count; r++) {
            room_t *room = &home->floors[f].rooms[r];
            if (room->pending_ms > 0 && (room->pending_ms -= ms) <= 0) { room->pending_ms = 0; changed = true; }
            for (int i = 0; i < room->device_count; i++) {
                device_t *d = &room->devices[i];
                if (d->pending_ms > 0 && (d->pending_ms -= ms) <= 0) { d->pending_ms = 0; changed = true; }
                if (!d->moving || !steps) continue;
                int left = d->goal - d->level;
                d->level += clamp(left, -steps, steps);
                d->moving = d->level != d->goal;
                changed = true;
            }
        }
    return changed;
}
