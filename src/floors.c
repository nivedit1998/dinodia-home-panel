/* The Home's saved floor plan, as the Hub sends it: rooms on a grid, by floor. Turned into walls here.
 * A room without a saved place still gets one, on a page of its own, so the plan never decides what can be controlled. */
#include <stdio.h>
#include <string.h>
#include "model.h"
#include "cJSON.h"
#define WALL 10
#define COLUMNS 48
#define ROWS 64
#define OTHER 6                 /* after the 5th floor: rooms with no saved place */

typedef struct { int level, x, y, w, h; char id[ID_SIZE]; } place_t;
static place_t place[MAX_AREAS];
static int places;
static room_t rooms[MAX_AREAS];
static rect_t walls[MAX_AREAS * 4];
static floor_t floors[MAX_FLOORS];

static const char *floor_name(int level) {
    static const char *const name[] = { "Basement", "Ground floor", "1st floor", "2nd floor", "3rd floor", "4th floor", "5th floor", "Other rooms" };
    return name[level + 1];
}
static bool whole(const cJSON *o, const char *key, int lo, int hi, int *out) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!cJSON_IsNumber(v) || v->valuedouble != (double)v->valueint || v->valueint < lo || v->valueint > hi) return false;
    *out = v->valueint;
    return true;
}
static bool is(const cJSON *o, const char *key, const char *want) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && !strcmp(v->valuestring, want);
}
static bool in_snapshot(const store_t *s, const char *id) {
    for (int i = 0; i < s->area_count; i++) if (!strcmp(s->area[i].id, id)) return true;
    return false;
}
static bool read_plan(const store_t *s, const cJSON *root) {
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "floors"), *view = cJSON_GetObjectItemCaseSensitive(root, "viewRevision"), *f, *a;
    if (!is(root, "schemaVersion", "dinodia.v1") || !is(root, "homeId", s->home_id) || !is(root, "panelId", s->panel_id)
        || !cJSON_IsNumber(view) || view->valuedouble != (double)s->view_revision || !cJSON_IsArray(list)) return false;
    unsigned levels = 0;
    cJSON_ArrayForEach(f, list) {
        const cJSON *areas = cJSON_GetObjectItemCaseSensitive(f, "areas");
        int level, first = places;
        if (!whole(f, "level", -1, 5, &level) || levels >> (level + 1) & 1 || !cJSON_IsArray(areas)) return false;
        levels |= 1u << (level + 1);
        cJSON_ArrayForEach(a, areas) {
            if (places == MAX_AREAS) return false;
            place_t *p = &place[places];
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(a, "areaId");
            if (!cJSON_IsString(id) || strlen(id->valuestring) >= ID_SIZE || !in_snapshot(s, id->valuestring)) return false;
            if (!whole(a, "x", 0, COLUMNS - 1, &p->x) || !whole(a, "y", 0, ROWS - 1, &p->y)
                || !whole(a, "width", 1, COLUMNS - p->x, &p->w) || !whole(a, "height", 1, ROWS - p->y, &p->h)) return false;
            for (int i = 0; i < places; i++) {
                const place_t *q = &place[i];
                if (!strcmp(q->id, id->valuestring)) return false;
                if (i >= first && p->x < q->x + q->w && q->x < p->x + p->w && p->y < q->y + q->h && q->y < p->y + p->h) return false;
            }
            strcpy(p->id, id->valuestring);
            p->level = level;
            places++;
        }
    }
    return true;
}
/* rooms the plan does not place, side by side */
static void place_others(const store_t *s) {
    int missing[MAX_AREAS], n = 0, columns = 1;
    for (int i = 0; i < s->area_count; i++) {
        bool placed = false;
        for (int k = 0; k < places; k++) placed |= !strcmp(place[k].id, s->area[i].id);
        if (!placed) missing[n++] = i;
    }
    while (columns * columns < n * 2 && columns < n) columns++;
    for (int i = 0; i < n && places < MAX_AREAS; i++) {
        place_t *p = &place[places++];
        *p = (place_t){ .level = OTHER, .x = i % columns * 12, .y = i / columns * 10, .w = 12, .h = 10 };
        strcpy(p->id, s->area[missing[i]].id);
    }
}
static void build_floor(floor_t *f, int level, int *room_n, int *wall_n) {
    int x1 = 10000, y1 = 10000, x2 = 0, y2 = 0;
    *f = (floor_t){ .name = floor_name(level), .walls = walls + *wall_n, .rooms = rooms + *room_n };
    for (int i = 0; i < places; i++) {
        const place_t *p = &place[i];
        if (p->level != level) continue;
        if (p->x < x1) x1 = p->x;
        if (p->y < y1) y1 = p->y;
        if (p->x + p->w > x2) x2 = p->x + p->w;
        if (p->y + p->h > y2) y2 = p->y + p->h;
    }
    /* about one unit to a pixel, so walls are equally thick in every home */
    int u = (PLAN_W - WALL) / (x2 - x1), v = (PLAN_H - WALL) / (y2 - y1);
    if (v < u) u = v;
    for (int i = 0; i < places; i++) {
        const place_t *p = &place[i];
        if (p->level != level) continue;
        int x = (p->x - x1) * u, y = (p->y - y1) * u, w = p->w * u, h = p->h * u, t = WALL / 2;
        room_t *r = &rooms[(*room_n)++];
        *r = (room_t){ .area_id = p->id, .area = { { x + t, y + t, w, h } }, .areas = 1, .points = 4, .label = { x + t + w / 2, y + t + h / 2 }, .name = "",
            .outline = { { x + t, y + t }, { x + t + w, y + t }, { x + t + w, y + t + h }, { x + t, y + t + h } } };
        rect_t *q = &walls[*wall_n];
        q[0] = (rect_t){ x, y, w + WALL, WALL }; q[1] = (rect_t){ x, y + h, w + WALL, WALL };
        q[2] = (rect_t){ x, y, WALL, h + WALL }; q[3] = (rect_t){ x + w, y, WALL, h + WALL };
        *wall_n += 4; f->wall_count += 4; f->room_count++;
    }
}
static uint32_t stir(uint32_t h, int v) { return (h ^ (uint32_t)v) * 16777619u; }

/* NULL: there is no plan to be had for now. False if this one was refused; what is on screen stays. */
bool home_plan(home_t *home, const char *json) {
    static place_t old[MAX_AREAS];
    int had = places;
    memcpy(old, place, sizeof old);
    cJSON *root = json ? cJSON_Parse(json) : NULL;
    places = 0;
    bool ok = root && read_plan(&home->store, root);
    cJSON_Delete(root);
    home->plan = ok ? PLAN_READY : PLAN_FAILED;
    if (!ok) {
        if (had) { memcpy(place, old, sizeof old); places = had; return false; }
        places = 0;
    }
    place_others(&home->store);
    uint32_t id = 2166136261u;
    for (int i = 0; i < places; i++) {
        const place_t *p = &place[i];
        id = stir(stir(stir(stir(stir(id, p->level), p->x), p->y), p->w), p->h);
        for (const char *c = p->id; *c; c++) id = stir(id, *c);
    }
    if (!places) id = 0;
    if (id == home->plan_id) return ok;
    int room_n = 0, wall_n = 0;
    home->floors = floors; home->floor_count = 0; home->plan_id = id;
    for (int level = -1; level <= OTHER; level++)
        for (int i = 0; i < places; i++)
            if (place[i].level == level) { build_floor(&floors[home->floor_count++], level, &room_n, &wall_n); break; }
    home_arrange(home);
    return ok;
}
void home_plan_forget(home_t *home) {
    if (home->floors != floors) return;                 /* the sample home keeps its own */
    memset(place, 0, sizeof place);
    for (int i = 0; i < MAX_AREAS; i++) rooms[i] = (room_t){ .area_id = "", .name = "" };
    places = home->floor_count = 0;
    home->plan_id = 0; home->plan = PLAN_LOADING;
}
