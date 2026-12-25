#include <assert.h>
#include <stdio.h>
#include "model.h"

int main(void) {
    home_t *home = sample_home();
    floor_t *ground = &home->floors[0], *first = &home->floors[1];
    room_t *living = &ground->rooms[0], *bedroom = &ground->rooms[4];
    device_t *ceiling = &living->devices[0], *blinds = &living->devices[3];

    assert(room_at(ground, 100, 200) == 0);
    assert(room_at(ground, 700, 250) == 4);
    assert(room_at(ground, -5, -5) == -1);

    /* a room not chosen for this panel cannot be tapped or controlled */
    room_t *private_room = &first->rooms[3];
    assert(!private_room->shown && room_at(first, 600, 200) == -1);
    assert(!set_power(home, private_room, 0, false) && !set_target(home, private_room, 21));

    /* lights */
    assert(set_level(home, living, 0, 30) && ceiling->level == 30 && ceiling->on && ceiling->pending_ms);
    assert(set_power(home, living, 0, false) && !ceiling->on && ceiling->level == 30);
    assert(!room_light_on(living));
    assert(set_warmth(home, living, 0, 250) && ceiling->warmth == 100 && ceiling->on);
    assert(!set_level(home, living, 2, 50));              /* a plug has no level */
    assert(!set_power(home, living, 9, true));
    assert(!set_power(home, bedroom, 3, true));           /* device not responding */

    /* commands are confirmed later */
    assert(model_tick(home, 500) && !ceiling->pending_ms);

    /* blinds travel, and stop where they are */
    assert(!set_power(home, living, 3, true));
    assert(set_level(home, living, 3, 100) && blinds->moving && blinds->level == 60);
    model_tick(home, 600);
    int part = blinds->level;
    assert(part > 60 && part < 100);
    assert(stop_blind(home, living, 3) && !blinds->moving);
    model_tick(home, 600);
    assert(blinds->level == part);
    assert(set_level(home, living, 3, 0));
    for (int i = 0; i < 200; i++) model_tick(home, 50);
    assert(blinds->level == 0 && !blinds->moving);

    /* heating limits */
    assert(set_target(home, living, TARGET_MAX) && !set_target(home, living, TARGET_MAX + TARGET_STEP));
    assert(set_target(home, living, TARGET_MIN) && !set_target(home, living, TARGET_MIN - TARGET_STEP));
    assert(!room_calling(living));
    assert(set_target(home, living, 25) && room_calling(living));

    /* old readings are not shown as current */
    assert(!room_stale(home, living) && room_stale(home, &first->rooms[1]));

    home->hub_connected = false;                          /* no changes while offline */
    assert(room_stale(home, living));
    assert(!set_power(home, living, 0, false) && ceiling->on);
    assert(!set_target(home, living, 20) && !set_level(home, living, 3, 50));

    puts("model tests passed");
    return 0;
}
