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
/* Furniture from the room's name, so a saved plan reads as a home. Decoration only: kept clear of the
 * name in the middle, and left out where it does not fit. Doors and windows are never guessed. */
#define MAX_SHAPES (MAX_AREAS * 14)
static shape_t shapes[MAX_SHAPES];
static int shape_n;
static void put(shape_kind_t kind, int a, int b, int c, int d) { if (shape_n < MAX_SHAPES) shapes[shape_n++] = (shape_t){ kind, a, b, c, d }; }
static bool says(const char *name, const char *words) {           /* any of the words, split by | */
    char low[NAME_SIZE], list[120];
    size_t n = 0;
    for (; name[n] && n < sizeof low - 1; n++) low[n] = name[n] >= 'A' && name[n] <= 'Z' ? (char)(name[n] + 32) : name[n];
    low[n] = 0;
    snprintf(list, sizeof list, "%s", words);
    for (char *w = list; w;) {
        char *end = strchr(w, '|');
        if (end) *end++ = 0;
        if (strstr(low, w)) return true;
        w = end;
    }
    return false;
}
static int least(int a, int b) { return a < b ? a : b; }
static void table(int cx, int cy, int w, int h) {
    put(SHAPE_ROUND, cx - w / 2, cy - h / 2, w, h);
    for (int k = -1; k <= 1; k += 2) {
        put(SHAPE_ROUND, cx + k * w / 4 - 12, cy - h / 2 - 15, 24, 15);
        put(SHAPE_ROUND, cx + k * w / 4 - 12, cy + h / 2, 24, 15);
    }
}
static void furnish(const room_t *r) {
    rect_t q = r->area[0];
    int x = q.x + 12, y = q.y + 12, w = q.w - 24, h = q.h - 24, right = x + w, low = y + h;
    int band = h / 2 - 38, side = w / 2 - 12 - 5 * least((int)strlen(r->name), 14);           /* free above and below the name, and beside it */
    const char *n = r->name;
    if (w < 60 || h < 40) return;
    if (says(n, "bath|toilet|shower|wc|ensuite|en-suite|cloak")) {
        bool above = band >= 50;
        if (!above && side < 26) return;
        put(SHAPE_RECT, x, y, 28, 9); put(SHAPE_ROUND, x + 2, y + 9, 24, 28);
        if (w >= 150) {
            int s = above ? least(band, 64) : least(least(h, side), 64);
            put(SHAPE_RECT, right - s, y, s, s); put(SHAPE_CIRCLE, right - s / 2, y + s / 2, 5, 0);
            put(SHAPE_LINE, right - s, y, right - s / 2 - 4, y + s / 2 - 4); put(SHAPE_LINE, right, y + s, right - s / 2 + 4, y + s / 2 + 4);
        }
        if (band >= 48) { put(SHAPE_ROUND, x, low - 44, least(w, 104), 44); put(SHAPE_ROUND, x + 6, low - 38, least(w, 104) - 12, 32); }
    } else if (says(n, "kitchen")) {
        if (band >= 32) {
            int c = least(w, 250), at = x + (w - c) / 2;
            put(SHAPE_RECT, at, y, c, 32); put(SHAPE_RECT, at + 8, y + 6, 42, 20); put(SHAPE_LINE, at + 29, y + 2, at + 29, y + 12);
            for (int k = 0; k < 4; k++) put(SHAPE_CIRCLE, at + c - 30 + k % 2 * 18, y + 8 + k / 2 * 16, 5, 0);
            put(SHAPE_LINE, at + c - 42, y, at + c - 42, y + 32);
        }
        if (band >= 78 && w >= 90) table(x + w / 2, low - 36, least(w - 20, 90), 38);
    } else if (says(n, "dining")) {
        if (band >= 76) table(x + w / 2, y + 36, least(w - 20, 110), 40);
        else if (side >= 70 && h >= 64) table(x + 46, y + h / 2, 84, least(h - 32, 44));
        else if (side >= 64 && h >= 40) {
            put(SHAPE_ROUND, x + 14, y + h / 2 - 17, 42, 34); put(SHAPE_ROUND, x, y + h / 2 - 11, 14, 22); put(SHAPE_ROUND, x + 56, y + h / 2 - 11, 14, 22);
        }
    } else if (says(n, "living|lounge|sitting|reception|snug|family|tv")) {
        if (band >= 78) {
            int tall = least(band, 112), wide = least(w - 50, 120);
            put(SHAPE_ROUND, x, low - tall, 40, tall); put(SHAPE_ROUND, x + 40, low - 40, wide - 40, 40);
            put(SHAPE_LINE, x, low - tall / 2, x + 40, low - tall / 2); put(SHAPE_LINE, x + 40 + (wide - 40) / 2, low - 40, x + 40 + (wide - 40) / 2, low);
            if (tall >= 92) put(SHAPE_RECT, x + 62, low - tall + 8, 54, 32);
            if (w >= 190) put(SHAPE_RECT, right - 12, low - tall, 12, tall - 6);
            if (band >= 104 && w >= 130) table(x + w / 2, y + 40, 100, 42);
        } else if (side >= 52) { put(SHAPE_ROUND, x, y, 40, least(h, 130)); put(SHAPE_LINE, x, y + least(h, 130) / 2, x + 40, y + least(h, 130) / 2); put(SHAPE_RECT, right - 12, y + h / 4, 12, h / 2); }
    } else if (says(n, "office|study|work")) {
        if (band >= 56) { put(SHAPE_RECT, x + w / 2 - 50, low - 34, 100, 34); put(SHAPE_RECT, x + w / 2 - 22, low - 12, 44, 5); put(SHAPE_CIRCLE, x + w / 2, low - 46, 10, 0); }
        else if (side >= 50) { put(SHAPE_RECT, x, y, 32, least(h, 90)); put(SHAPE_CIRCLE, x + 44, y + least(h, 90) / 2, 10, 0); }
    } else if (says(n, "utility|laundry|boiler|plant room")) {
        if (band >= 42 || side >= 46)
            for (int k = 0; k < 2 && (k + 1) * 46 <= w; k++) { put(SHAPE_RECT, x + k * 46, y, 42, 42); put(SHAPE_CIRCLE, x + k * 46 + 21, y + 23, 13, 0); }
    } else if (says(n, "hall|landing|entrance|porch|corridor")) {
        if (band >= 60) { put(SHAPE_RECT, x, low - 58, 18, 58); put(SHAPE_CIRCLE, x + 9, low - 44, 5, 0); }
    } else if (says(n, "bed|room |master|guest|nursery")) {         /* "Room 3": a let room */
        if (band >= 64 && w >= 84) {
            int bw = least(w - 8, 108), bh = least(band, 96), bx = x + (w - bw) / 2, by = low - bh;
            put(SHAPE_ROUND, bx, by, bw, bh); put(SHAPE_LINE, bx, low - 28, bx + bw, low - 28);
            put(SHAPE_ROUND, bx + 6, low - 24, bw / 2 - 9, 20); put(SHAPE_ROUND, bx + bw / 2 + 3, low - 24, bw / 2 - 9, 20);
            if (w >= bw + 64) { put(SHAPE_RECT, bx - 28, low - 24, 24, 24); put(SHAPE_RECT, bx + bw + 4, low - 24, 24, 24); }
            if (band >= 30) { int c = least(w, 150); put(SHAPE_RECT, right - c, y, c, 26); put(SHAPE_LINE, right - c / 3, y, right - c / 3, y + 26); put(SHAPE_LINE, right - c * 2 / 3, y, right - c * 2 / 3, y + 26); }
        } else if (side >= 64 && h >= 60) {
            int bw = least(side, 104), bh = least(h, 92), by = y + (h - bh) / 2;
            put(SHAPE_ROUND, x, by, bw, bh); put(SHAPE_LINE, x + 28, by, x + 28, by + bh);
            put(SHAPE_ROUND, x + 4, by + 6, 20, bh / 2 - 9); put(SHAPE_ROUND, x + 4, by + bh / 2 + 3, 20, bh / 2 - 9);
            put(SHAPE_RECT, right - 26, y, 26, h); put(SHAPE_LINE, right - 26, y + h / 2, right, y + h / 2);
        } else if (band >= 34 && w >= 100) {                         /* a single bed along the wall */
            int bh = least(band, 42);
            put(SHAPE_ROUND, x, low - bh, 96, bh); put(SHAPE_LINE, x + 28, low - bh, x + 28, low); put(SHAPE_ROUND, x + 5, low - bh + 5, 18, bh - 10);
            if (w >= 130) put(SHAPE_RECT, x + 100, low - 24, 22, 24);
        } else if (side >= 38 && h >= 84) {
            put(SHAPE_ROUND, x, low - least(h, 96), 42, least(h, 96)); put(SHAPE_LINE, x, low - least(h, 96) + 28, x + 42, low - least(h, 96) + 28); put(SHAPE_ROUND, x + 5, low - least(h, 96) + 5, 32, 18);
            put(SHAPE_RECT, right - 24, y, 24, h); put(SHAPE_LINE, right - 24, y + h / 2, right, y + h / 2);
        }
    }
}
/* Names can change at any time. */
void home_furnish(home_t *home) {
    if (home->floors != floors) return;                 /* the sample home keeps its own */
    shape_n = 0;
    for (int f = 0; f < home->floor_count; f++) {
        floors[f].furniture = shapes + shape_n;
        int first = shape_n;
        for (int i = 0; i < floors[f].room_count; i++) if (floors[f].rooms[i].shown) furnish(&floors[f].rooms[i]);
        floors[f].furniture_count = shape_n - first;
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
