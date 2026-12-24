#include <assert.h>
#include <stdio.h>
#include "model.h"

int main(void) {
    home_t *home = sample_home();
    floor_t *ground = &home->floors[0], *first = &home->floors[1];
    room_t *living = &ground->rooms[0];

    assert(room_at(ground, 100, 200) == 0);     /* living room */
    assert(room_at(ground, 700, 250) == 4);     /* bedroom */
    assert(room_at(ground, -5, -5) == -1);

    /* a room not chosen for this panel cannot be tapped or controlled */
    room_t *private_room = &first->rooms[3];
    assert(!private_room->shown);
    assert(room_at(first, 600, 200) == -1);
    assert(!toggle_device(home, private_room, 0));
    assert(!change_target(home, private_room, 1));

    bool before = living->devices[0].on;
    assert(toggle_device(home, living, 0) && living->devices[0].on != before);
    assert(!toggle_device(home, living, 9));

    living->target = TARGET_MAX;
    assert(!change_target(home, living, 1));
    living->target = TARGET_MIN;
    assert(!change_target(home, living, -1));
    assert(change_target(home, living, 1) && living->target == TARGET_MIN + 1);

    home->hub_connected = false;                /* no changes while offline */
    before = living->devices[0].on;
    assert(!toggle_device(home, living, 0) && living->devices[0].on == before);
    assert(!change_target(home, living, 1));

    puts("model tests passed");
    return 0;
}
