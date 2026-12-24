#include "model.h"

bool room_light_on(const room_t *room) {
    for (int i = 0; i < room->device_count; i++)
        if (room->devices[i].on) return true;
    return false;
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

/* Nothing changes while the Hub is unreachable: no queued or replayed commands. */
bool toggle_device(home_t *home, room_t *room, int index) {
    if (!home->hub_connected || !room->shown || index < 0 || index >= room->device_count) return false;
    room->devices[index].on = !room->devices[index].on;
    return true;
}

bool change_target(home_t *home, room_t *room, int delta) {
    if (!home->hub_connected || !room->shown || !room->heating) return false;
    int next = room->target + delta;
    if (next < TARGET_MIN || next > TARGET_MAX) return false;
    room->target = next;
    return true;
}
