/* Home data shown by the panel. No LVGL here, so it can be tested on its own. */
#ifndef MODEL_H
#define MODEL_H
#include <stdbool.h>

#define TARGET_MIN 5
#define TARGET_MAX 30

/* Plan coordinates: the ground floor sample is 894 x 332 units. */
typedef struct { int x, y, w, h; } rect_t;
typedef struct { int x, y; } point_t;
typedef struct { int hx, hy, r, from, to; } door_t;   /* hinge, width, arc in degrees clockwise from east */
typedef enum { SHAPE_RECT, SHAPE_ROUND, SHAPE_CIRCLE, SHAPE_LINE } shape_kind_t;
typedef struct { shape_kind_t kind; int a, b, c, d; } shape_t;
typedef enum { DEVICE_LIGHT, DEVICE_LAMP } device_kind_t;
typedef struct { const char *name; device_kind_t kind; bool on; } device_t;

typedef struct {
    const char *name;
    bool shown;                       /* chosen for this panel in Hub OS */
    rect_t area[2]; int areas;        /* tap and fill area */
    point_t outline[8]; int points;   /* highlight border */
    point_t label;
    device_t devices[3]; int device_count;
    bool heating; float temp; int target;
} room_t;

typedef struct {
    const char *name;
    const rect_t *walls; int wall_count;
    const rect_t *windows; int window_count;
    const door_t *doors; int door_count;
    const shape_t *furniture; int furniture_count;
    room_t *rooms; int room_count;
} floor_t;

typedef struct {
    floor_t *floors; int floor_count;
    bool hub_connected;
} home_t;

home_t *sample_home(void);

bool room_light_on(const room_t *room);
int  room_at(const floor_t *floor, int x, int y);   /* -1 if none or not shown */
bool toggle_device(home_t *home, room_t *room, int index);
bool change_target(home_t *home, room_t *room, int delta);
#endif
