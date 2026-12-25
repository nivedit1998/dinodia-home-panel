#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "hub.h"
#include "model.h"

static home_t *home;
static void pass(int ms) { for (int t = 0; t < ms; t += 50) { hub_tick(50); home_tick(home, 50); } }

int main(int argc, char **argv) {
    home = sample_home();
    floor_t *ground = &home->floors[0], *first = &home->floors[1];
    room_t *living = &ground->rooms[0], *kitchen = &ground->rooms[1], *bedroom = &ground->rooms[4], *study = &first->rooms[1];
    device_t *ceiling = &living->devices[0];
    heat_t *radiator = &living->heat[0], *boiler = &kitchen->heat[1];

    /* nothing is shown before the Hub has spoken */
    assert(room_at(ground, 100, 200) == -1);
    assert(!home_snapshot(home, "{\"nonsense\":") && !home_snapshot(home, "{}") && !home->store.loaded);
    assert(hub_start(home, SAMPLE_DIR));
    if (argc > 1) hub_log(argv[1]);          /* for scripts/check_contract.cjs */

    assert(!strcmp(living->name, "Living room") && living->device_count == 2 && living->heat_count == 1);
    assert(ceiling->on && ceiling->level == 80 && ceiling->warmth == 40);
    assert(radiator->temp == 20.5f && radiator->target == 21.5f && radiator->fresh && heat_calling(radiator));
    assert(kitchen->heat_count == 2 && boiler->kind == HEAT_BOILER && kitchen->heat[0].kind == HEAT_RADIATOR);
    assert(kitchen->devices[1].warmth == NONE && ground->rooms[2].devices[0].level == NONE);
    assert(room_at(ground, 100, 200) == 0 && room_at(ground, 700, 250) == 4 && room_at(ground, -5, -5) == -1);

    /* a room the Hub did not send cannot be seen, tapped or controlled */
    room_t *lodger = &first->rooms[3];
    assert(!lodger->shown && !lodger->device_count && room_at(first, 600, 200) == -1);
    assert(!set_power(home, lodger, 0, false) && !set_target(home, lodger, 0, 21));

    /* a tap shows at once and is confirmed by the device's report */
    assert(set_level(home, living, 0, 30) && ceiling->level == 30 && ceiling->pending);
    pass(100); assert(ceiling->pending);
    pass(500); assert(!ceiling->pending && ceiling->level == 30 && ceiling->on);
    assert(set_power(home, living, 0, false) && !ceiling->on);
    pass(600); assert(!ceiling->on && !ceiling->pending && !room_light_on(living));
    int sent = hub_commands;
    assert(set_warmth(home, living, 0, 250) && ceiling->warmth == 100 && ceiling->on && hub_commands == sent + 2);
    pass(600); assert(ceiling->warmth == 100 && ceiling->on && !ceiling->pending);
    assert(!set_level(home, &ground->rooms[2], 0, 50) && !set_power(home, living, 9, true));
    assert(bedroom->devices[2].offline && !set_power(home, bedroom, 2, true));

    /* a refused command goes back to what the device last said */
    hub_say_no(true);
    assert(set_power(home, living, 0, false) && !ceiling->on);
    pass(600); assert(ceiling->on && !ceiling->pending);
    hub_say_no(false);

    /* heating limits come from the control */
    assert(set_target(home, living, 0, 30) && !set_target(home, living, 0, 30.5f));
    assert(set_target(home, living, 0, 5) && !set_target(home, living, 0, 4.5f) && !set_target(home, living, 1, 20));
    pass(600); assert(radiator->target == 5 && !room_calling(living));

    /* boiler by hand */
    assert(room_heat(kitchen) == &kitchen->heat[0]);
    assert(set_target(home, kitchen, 1, 12)); pass(600);
    assert(boiler->target == 12 && !room_boiler_on(kitchen));

    /* boiler automatic: the Hub moves it, the panel cannot */
    for (int r = 0; r < ground->room_count; r++) set_target(home, &ground->rooms[r], 0, 10);
    for (int r = 0; r < 2; r++) set_target(home, &first->rooms[r], 0, 10);
    pass(600);
    hub_automatic(true); pass(100);
    assert(home->boiler_automatic && boiler->target == 10 && !room_boiler_on(kitchen));
    assert(set_target(home, living, 0, 25)); pass(600);
    assert(room_calling(living) && boiler->target == 30 && room_boiler_on(kitchen));
    assert(heat_locked(home, boiler) && !heat_locked(home, radiator) && !set_target(home, kitchen, 1, 20));

    /* names changed in the app */
    hub_rename();
    assert(!strcmp(living->name, "Family and games room") && !strcmp(ceiling->name, "Big light over the dining table"));
    home->store.needs_snapshot = true; pass(50);
    assert(!strcmp(living->name, "Family and games room"));     /* and kept after a re-read */

    /* missed messages: the panel re-reads everything */
    hub_lose_events(3); assert(home->store.needs_snapshot); pass(50);
    assert(!home->store.needs_snapshot && ceiling->level == 10);

    /* old, repeated or foreign messages change nothing */
    char m[600];
    const char *event = "{\"schemaVersion\":\"dinodia.v1\",\"homeId\":\"%s\",\"streamId\":\"%s\",\"sequence\":%lld,\"generatedAt\":\"2026-12-25T10:00:00.000Z\",\"revision\":0,\"data\":{}}";
    snprintf(m, sizeof m, event, home->store.home_id, home->store.stream_id, (long long)home->store.sequence);
    assert(!home_event(home, m) && !home->store.needs_snapshot);
    snprintf(m, sizeof m, event, "home:other", home->store.stream_id, (long long)home->store.sequence + 1);
    assert(!home_event(home, m) && !home->store.needs_snapshot);
    assert(!home_event(home, "{\"code\":\"RESNAPSHOT_REQUIRED\"}") && home->store.needs_snapshot);
    pass(50); assert(!home->store.needs_snapshot);

    /* a room taken away from this panel */
    uint32_t layout = home->layout;
    hub_room("area:living", false);
    assert(!living->shown && home->layout != layout && !set_power(home, living, 0, true));
    hub_room("area:living", true); assert(living->shown && home->layout == layout);

    /* old readings are not shown as current */
    assert(!heat_stale(home, radiator) && heat_stale(home, &study->heat[0]) && study->heat[0].reading_age >= 75);
    for (int i = 0; i < 100; i++) home_tick(home, 5000);         /* silence for over 7 minutes */
    assert(!radiator->fresh && radiator->has_temp && radiator->reading_age >= 7 && ceiling->known && ceiling->age >= 7);

    /* no Hub: nothing changes and nothing is queued */
    hub_connect(false); sent = hub_commands;
    assert(heat_stale(home, radiator));
    bool on = ceiling->on;
    assert(!set_power(home, living, 0, !on) && ceiling->on == on && !set_target(home, living, 0, 20) && !set_level(home, living, 0, 50));
    assert(hub_commands == sent);
    hub_connect(true); pass(50); assert(hub_commands == sent);

    puts("model tests passed");
    return 0;
}
