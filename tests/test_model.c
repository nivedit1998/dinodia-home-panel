#include <assert.h>
#include <stdio.h>
#include "model.h"

int main(void) {
    home_t *home = sample_home();
    floor_t *ground = &home->floors[0], *first = &home->floors[1];
    room_t *living = &ground->rooms[0], *bedroom = &ground->rooms[4];
    device_t *ceiling = &living->devices[0];
    room_t *kitchen = &ground->rooms[1];
    heat_t *radiator = &living->heat[0], *boiler = &kitchen->heat[1];

    assert(room_at(ground, 100, 200) == 0);
    assert(room_at(ground, 700, 250) == 4);
    assert(room_at(ground, -5, -5) == -1);

    /* a room not chosen for this panel cannot be tapped or controlled */
    room_t *private_room = &first->rooms[3];
    assert(!private_room->shown && room_at(first, 600, 200) == -1);
    assert(!set_power(home, private_room, 0, false) && !set_target(home, private_room, 0, 21));

    /* lights */
    assert(set_level(home, living, 0, 30) && ceiling->level == 30 && ceiling->on && ceiling->pending_ms);
    assert(set_power(home, living, 0, false) && !ceiling->on && ceiling->level == 30);
    assert(!room_light_on(living));
    assert(set_warmth(home, living, 0, 250) && ceiling->warmth == 100 && ceiling->on);
    assert(!set_level(home, &ground->rooms[2], 0, 50));   /* not dimmable */
    assert(!set_power(home, living, 9, true));
    assert(!set_power(home, bedroom, 2, true));           /* device not responding */

    /* commands are confirmed later */
    assert(model_tick(home, 500) && !ceiling->pending_ms);

    /* heating limits */
    assert(set_target(home, living, 0, TARGET_MAX) && !set_target(home, living, 0, TARGET_MAX + TARGET_STEP));
    assert(set_target(home, living, 0, TARGET_MIN) && !set_target(home, living, 0, TARGET_MIN - TARGET_STEP));
    assert(!set_target(home, living, 1, 20));             /* no second radiator here */
    assert(!room_calling(living));

    /* boiler by hand: independent of the radiators, and the room shows the radiator's reading */
    assert(room_heat(kitchen) == &kitchen->heat[0]);
    assert(set_target(home, kitchen, 1, 12) && !room_boiler_on(kitchen));
    model_tick(home, 500);
    assert(boiler->target == 12);

    /* boiler automatic: follows demand and cannot be changed by hand */
    home->boiler_automatic = true;
    for (int r = 0; r < ground->room_count; r++) set_target(home, &ground->rooms[r], 0, 10);
    for (int r = 0; r < 2; r++) set_target(home, &first->rooms[r], 0, 10);
    model_tick(home, 50);
    assert(boiler->target == BOILER_OFF && !room_boiler_on(kitchen));
    assert(set_target(home, living, 0, 25) && room_calling(living));
    model_tick(home, 50);
    assert(boiler->target == BOILER_ON && room_boiler_on(kitchen));
    assert(heat_locked(home, boiler) && !heat_locked(home, radiator) && !set_target(home, kitchen, 1, 20));

    /* old readings are not shown as current */
    assert(!heat_stale(home, radiator) && heat_stale(home, &first->rooms[1].heat[0]));

    home->hub_connected = false;                          /* no changes while offline */
    assert(heat_stale(home, radiator));
    assert(!set_power(home, living, 0, false) && ceiling->on);
    assert(!set_target(home, living, 0, 20) && !set_level(home, living, 0, 50));

    puts("model tests passed");
    return 0;
}
