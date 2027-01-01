#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "hub.h"
#include "model.h"

static home_t *home;
static void pass(int ms) { for (int t = 0; t < ms; t += 50) { hub_tick(50); home_tick(home, 50); } }

static int find(const room_t *r, const char *name) {
    for (int i = 0; i < r->device_count; i++) if (!strcmp(r->devices[i].name, name)) return i;
    assert(!"no such device");
    return -1;
}
/* the slot of a device's control with this label */
static int slot(const device_t *d, const char *label) {
    const stored_device_t *s = device_data(home, d);
    for (int i = 0; i < SLOTS; i++) if (s->control[i].present && !strcmp(s->control[i].label, label)) return i;
    assert(!"no such control");
    return -1;
}

static char *example(const char *name) {
    static char text[100000];
    char path[600];
    snprintf(path, sizeof path, "%s/%s.json", CONTRACT_DIR, name);
    FILE *f = fopen(path, "rb");
    assert(f);
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    return text;
}

static void plans(void) {
    static home_t h;
    strcpy(h.store.home_id, "home:a"); strcpy(h.store.panel_id, "panel:a"); h.store.view_revision = 3; h.store.loaded = true;
    static const char *const id[] = { "area:a", "area:b", "area:c" };
    for (int i = 0; i < 3; i++) { strcpy(h.store.area[i].id, id[i]); strcpy(h.store.area[i].name, id[i]); }
    h.store.area_count = 3;
#define PLAN(home, panel, view, floors) "{\"schemaVersion\":\"dinodia.v1\",\"homeId\":\"" home "\",\"panelId\":\"" panel "\",\"viewRevision\":" view ",\"revision\":1,\"floors\":[" floors "]}"
#define ROOM(id, x, y, w, h) "{\"areaId\":\"" id "\",\"x\":" x ",\"y\":" y ",\"width\":" w ",\"height\":" h "}"
#define FLOOR(level, rooms) "{\"level\":" level ",\"areas\":[" rooms "]}"
    assert(home_plan(&h, PLAN("home:a", "panel:a", "3", FLOOR("1", ROOM("area:b", "0", "0", "10", "10")) "," FLOOR("0", ROOM("area:a", "5", "5", "20", "10")))));
    assert(h.floor_count == 3 && !strcmp(h.floors[0].name, "Ground floor") && !strcmp(h.floors[1].name, "1st floor") && !strcmp(h.floors[2].name, "Other rooms"));
    assert(!strcmp(h.floors[2].rooms[0].name, "area:c") && h.floors[0].rooms[0].shown && h.floors[0].wall_count == 4);
    const floor_t *g = &h.floors[0];
    assert(room_at(g, g->rooms[0].label.x, g->rooms[0].label.y) == 0);
    uint32_t was = h.plan_id;
    static const char *const bad[] = {
        "", "{}", PLAN("home:b", "panel:a", "3", ""), PLAN("home:a", "panel:b", "3", ""), PLAN("home:a", "panel:a", "2", ""),
        PLAN("home:a", "panel:a", "3", FLOOR("0", ROOM("area:private", "0", "0", "5", "5"))),
        PLAN("home:a", "panel:a", "3", FLOOR("6", ROOM("area:a", "0", "0", "5", "5"))),
        PLAN("home:a", "panel:a", "3", FLOOR("0", ROOM("area:a", "40", "0", "9", "5"))),
        PLAN("home:a", "panel:a", "3", FLOOR("0", ROOM("area:a", "0", "0", "0", "5"))),
        PLAN("home:a", "panel:a", "3", FLOOR("0", ROOM("area:a", "0", "0", "1.5", "5"))),
        PLAN("home:a", "panel:a", "3", FLOOR("0", ROOM("area:a", "0", "0", "5", "5") "," ROOM("area:b", "4", "4", "5", "5"))),
        PLAN("home:a", "panel:a", "3", FLOOR("0", ROOM("area:a", "0", "0", "5", "5")) "," FLOOR("1", ROOM("area:a", "0", "0", "5", "5"))),
        PLAN("home:a", "panel:a", "3", FLOOR("0", "") "," FLOOR("0", "")) };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) assert(!home_plan(&h, bad[i]) && h.plan_id == was && h.floor_count == 3 && h.plan == PLAN_FAILED);
    assert(!home_plan(&h, NULL) && h.plan_id == was);
    assert(home_plan(&h, PLAN("home:a", "panel:a", "3", FLOOR("0", ROOM("area:a", "0", "0", "1", "64") "," ROOM("area:b", "1", "0", "47", "1") "," ROOM("area:c", "1", "1", "1", "1")))) && h.floor_count == 1);
    home_forget(&h);
    assert(!h.floor_count && !h.plan_id);
}

int main(int argc, char **argv) {
    plans();
    home = sample_home();
    floor_t *ground = &home->floors[0], *first = &home->floors[1];
    /* ground: hall, living, kitchen, bathroom. first: four bedrooms, ensuite */
    room_t *hall = &ground->rooms[0], *living = &ground->rooms[1], *kitchen = &ground->rooms[2], *bath = &ground->rooms[3];
    device_t *ceiling = &living->devices[0];
    heat_t *radiator = &living->heat[0];

    /* nothing is shown before the Hub has spoken */
    assert(room_at(ground, 100, 200) == -1);
    assert(!home_snapshot(home, "{\"nonsense\":") && !home_snapshot(home, "{}") && !home->store.loaded);
    assert(hub_start(home, SAMPLE_DIR));
    if (argc > 1) hub_log(argv[1]);          /* for scripts/check_contract.cjs */
    heat_t *boiler = &kitchen->heat[1];

    /* the iOS app's sample flat */
    assert(!strcmp(living->name, "Living Room") && living->device_count == 2 && living->heat_count == 1);
    assert(!strcmp(kitchen->name, "Kitchen") && kitchen->device_count == 4 && kitchen->heat_count == 2);
    assert(ceiling->on && ceiling->level == 80 && ceiling->warmth == 40);
    assert(radiator->temp == 21.4f && radiator->target == 22 && radiator->fresh && heat_calling(radiator));
    assert(boiler->kind == HEAT_BOILER && kitchen->heat[0].kind == HEAT_RADIATOR);
    assert(kitchen->devices[0].kind == DEVICE_LIGHT && kitchen->devices[0].level == NONE && kitchen->devices[find(kitchen, "Floor lamp")].kind == DEVICE_LAMP);
    assert(hall->devices[find(hall, "Motion sensor")].kind == DEVICE_SENSOR && !hall->devices[find(hall, "Motion sensor")].has_power);
    assert(first->rooms[1].heat[0].offline && first->rooms[3].device_count == 0 && !strcmp(bath->heat[0].name, "Towel radiator"));
    assert(room_at(ground, 100, 200) == 1 && room_at(ground, -5, -5) == -1);

    /* a tap shows at once and is confirmed by the device's report */
    assert(set_level(home, living, 0, 30) && ceiling->level == 30 && ceiling->pending);
    pass(100); assert(ceiling->pending);
    pass(500); assert(!ceiling->pending && ceiling->level == 30 && ceiling->on);
    assert(set_power(home, living, 0, false) && !ceiling->on);
    pass(600); assert(!ceiling->on && !ceiling->pending && !room_light_on(living));
    int sent = hub_commands;
    assert(set_warmth(home, living, 0, 250) && ceiling->warmth == 100 && ceiling->on && hub_commands == sent + 2);
    pass(600); assert(ceiling->warmth == 100 && ceiling->on && !ceiling->pending);
    assert(!set_level(home, kitchen, 0, 50) && !set_power(home, living, 9, true));
    assert(!set_power(home, hall, find(hall, "Motion sensor"), true));

    /* a refused command goes back to what the device last said */
    hub_say_no(true);
    assert(set_power(home, living, 0, false) && !ceiling->on);
    pass(600); assert(ceiling->on && !ceiling->pending && ceiling->failed);
    assert(!living->devices[1].failed);                          /* only that device is marked */
    pass(4000); assert(!ceiling->failed);
    hub_say_no(false);
    /* a device that never answers is given up on, and says so */
    hub_slow(60000);
    assert(set_power(home, living, 0, false)); pass(19000); assert(ceiling->pending && !ceiling->failed);
    pass(1500); assert(!ceiling->pending && ceiling->failed && ceiling->on);
    hub_slow(0); pass(4000); assert(!ceiling->failed);
    assert(set_power(home, living, 0, true)); pass(600);

    /* heating limits come from the control */
    assert(set_target(home, living, 0, 30) && !set_target(home, living, 0, 30.5f));
    assert(set_target(home, living, 0, 5) && !set_target(home, living, 0, 4.5f) && !set_target(home, living, 1, 20));
    pass(600); assert(radiator->target == 5 && !room_calling(living));

    /* boiler by hand */
    assert(room_heat(kitchen) == &kitchen->heat[0]);
    assert(set_target(home, kitchen, 1, 12)); pass(600);
    assert(boiler->target == 12 && !room_boiler_on(kitchen));

    /* boiler automatic: the Hub moves it, the panel cannot */
    for (int f = 0; f < 2; f++) for (int r = 0; r < home->floors[f].room_count; r++) set_target(home, &home->floors[f].rooms[r], 0, 5);
    pass(600);
    hub_automatic(true); pass(100);
    assert(home->boiler_automatic && boiler->target == 10 && !room_boiler_on(kitchen));
    assert(set_target(home, living, 0, 25)); pass(600);
    assert(room_calling(living) && boiler->target == 30 && room_boiler_on(kitchen));
    assert(heat_locked(boiler) && !heat_locked(radiator) && !set_target(home, kitchen, 1, 20));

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

    /* a room taken away from this panel cannot be seen, tapped or controlled */
    uint32_t layout = home->layout;
    hub_room("area:living", false);
    assert(!living->shown && !living->device_count && home->layout != layout && room_at(ground, 100, 200) == -1);
    assert(!set_power(home, living, 0, true) && !set_target(home, living, 0, 20));
    hub_room("area:living", true); assert(living->shown && home->layout == layout);

    /* old readings are not shown as current */
    assert(!heat_stale(home, radiator) && heat_stale(home, &first->rooms[1].heat[0]) && first->rooms[1].heat[0].reading_age >= 120);
    for (int i = 0; i < 100; i++) home_tick(home, 5000);         /* silence for over 7 minutes */
    assert(!radiator->fresh && radiator->has_temp && radiator->reading_age >= 7 && ceiling->known && ceiling->age >= 7);

    /* no Hub: nothing changes and nothing is queued */
    hub_connect(false); sent = hub_commands;
    assert(heat_stale(home, radiator));
    bool on = ceiling->on;
    assert(!set_power(home, living, 0, !on) && ceiling->on == on && !set_target(home, living, 0, 20) && !set_level(home, living, 0, 50));
    assert(hub_commands == sent);
    hub_connect(true); pass(50); assert(hub_commands == sent);

    /* the whole-screen states come from the same data */
    float inside;
    assert(home_lights_on(home) > 0 && home_temperature(home, &inside) && inside > 15 && !home_empty(home));
    hub_connect(false); assert(home->link == LINK_JOINING && !home->hub_connected && !home_temperature(home, &inside));
    pass(6100); assert(home->link == LINK_NO_HUB);
    hub_ask(ASK_RECONNECT); assert(home->link == LINK_JOINING);
    pass(2300); assert(home->link == LINK_LIVE && home->hub_connected);
    hub_wifi(false); pass(1600); assert(home->link == LINK_NO_WIFI);
    hub_wifi(true); assert(home->link == LINK_LIVE);
    hub_all_rooms(false); assert(home_empty(home)); hub_all_rooms(true); assert(!home_empty(home));
    hub_update(); pass(3500); assert(home->update >= 45 && home->update <= 55); pass(6000); assert(home->update == NONE);
    hub_ask(ASK_FLOOR_PLAN); assert(home->plan == PLAN_LOADING); pass(1700); assert(home->plan == PLAN_READY);
    hub_remove(); assert(home->removed && !home->store.loaded && home_empty(home) && !set_power(home, living, 0, true));
    hub_start_up(1000); assert(!home->removed && home->link == LINK_JOINING); pass(1100); assert(home->store.loaded && home->hub_connected);

    /* every other kind of device (not in the app's sample) */
    home->store = (store_t){0};
    hub_automatic(false);
    assert(hub_start(home, SAMPLE_DIR "/all-types"));
    if (argc > 1) hub_log(argv[1]);
    room_t *bed4 = &first->rooms[3], *ensuite = &first->rooms[4];
    int plug = find(living, "Kettle plug"), blind = find(living, "Window blind"), speaker = find(living, "Speaker");
    int fan = find(bed4, "Fan"), lock = find(bed4, "Front door"), climate = find(bed4, "Room sensor"), extractor = find(ensuite, "Extractor");
    assert(living->devices[plug].kind == DEVICE_PLUG && living->devices[blind].kind == DEVICE_BLIND && living->devices[speaker].kind == DEVICE_SPEAKER);
    assert(bed4->devices[fan].kind == DEVICE_FAN && bed4->devices[lock].kind == DEVICE_LOCK && bed4->devices[climate].kind == DEVICE_SENSOR);
    assert(!strcmp(living->devices[blind].info, "Open") && !strcmp(bed4->devices[lock].info, "Locked"));
    assert(set_power(home, living, plug, true)); pass(600); assert(living->devices[plug].on);
    assert(set_control(home, living, blind, ROLE_POSITION, 40)); pass(600); assert(!strcmp(living->devices[blind].info, "40% open"));
    assert(set_control(home, living, speaker, ROLE_VOLUME, 55)); pass(600);
    assert(control_value(&device_data(home, &living->devices[speaker])->control[ROLE_VOLUME]) == 55);
    int speed = slot(&bed4->devices[fan], "Speed");
    assert(set_control(home, bed4, fan, speed, 2) && !set_control(home, bed4, fan, speed, 3)); pass(600);
    assert(control_value(&device_data(home, &bed4->devices[fan])->control[speed]) == 2);
    /* a shared wall panel never unlocks a door */
    sent = hub_commands;
    assert(!bed4->devices[lock].has_power && !set_control(home, bed4, lock, slot(&bed4->devices[lock], "Lock"), 0) && hub_commands == sent);
    int boost = slot(&ensuite->devices[extractor], "Boost");
    assert(set_control(home, ensuite, extractor, boost, 0) && hub_commands == sent + 1); pass(600);
    assert(!ensuite->devices[extractor].pending);

    /* the agreed Hub messages, with a kind of device and control this panel does not know */
    static store_t c;
    c = (store_t){0};
    assert(store_snapshot(&c, example("snapshot")) && c.area_count == 2 && c.device_count == 5 && !strcmp(c.area[0].name, "Entrance"));
    assert(!c.device[2].control[ROLE_TARGET].writable && c.device[2].control[ROLE_TARGET].known);      /* automatic boiler */
    assert(c.device[2].automatic && !c.device[1].automatic);
    stored_device_t *later = &c.device[4];
    assert(later->control[ROLE_POWER].writable && !later->control[ROLE_NAMED].present);      /* a technical reading is left to the app */
    assert(store_event(&c, example("event-command-applied")) && store_event(&c, example("event-state")) && !c.needs_snapshot);
    assert(c.device[1].control[ROLE_TARGET].value == 21.5);
    assert(!strcmp(c.device[0].name, "Hall light") && !strcmp(c.device[4].name, "New kind of device"));
    int64_t was = c.sequence;                                   /* only this Home and this panel */
    store_expect(&c, "home:example", "panel:other"); assert(!store_snapshot(&c, example("snapshot")) && c.sequence == was);
    store_expect(&c, "home:other", "panel:example"); assert(!store_snapshot(&c, example("snapshot")));
    store_expect(&c, "home:example", "panel:example"); c.sequence = 0; assert(store_snapshot(&c, example("snapshot")) && c.panel_id[0]);
    store_event(&c, example("event-catalog")); assert(c.needs_snapshot);
    char *odd = example("snapshot"), *at = strstr(strstr(odd, "\"id\": \"device:future\""), "\"boolean\"");
    memcpy(at, "\"vectors\"", 9);
    c = (store_t){0};
    assert(store_snapshot(&c, odd) && !c.device[4].control[ROLE_POWER].present && c.device[4].control[ROLE_NAMED].present);

    puts("model tests passed");
    return 0;
}
