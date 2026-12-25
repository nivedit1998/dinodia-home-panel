/* Home data and rules. No LVGL here, so it can be tested on its own.
 * Everything maps to something the Hub already exposes: on/off, brightness,
 * colour temperature, cover position, current and target temperature. */
#ifndef MODEL_H
#define MODEL_H
#include <stdbool.h>
#include <stdint.h>

#define TARGET_MIN 5.0f
#define TARGET_MAX 30.0f
#define TARGET_STEP 0.5f
#define LEVEL_MIN 1
#define NONE (-1)              /* device has no such control */
#define STALE_MINUTES 30       /* older readings are shown as "last" */

typedef struct { int x, y, w, h; } rect_t;
typedef struct { int x, y; } point_t;
typedef struct { int hx, hy, r, from, to; } door_t;   /* hinge, width, arc in degrees clockwise from east */
typedef enum { SHAPE_RECT, SHAPE_ROUND, SHAPE_CIRCLE, SHAPE_LINE } shape_kind_t;
typedef struct { shape_kind_t kind; int a, b, c, d; } shape_t;

typedef enum { DEVICE_LIGHT, DEVICE_LAMP, DEVICE_PLUG, DEVICE_BLIND } device_kind_t;
typedef struct {
    const char *name; device_kind_t kind;
    bool on;
    int level;                 /* brightness, or blind % open; NONE if not adjustable */
    int warmth;                /* 0 cool to 100 warm; NONE if fixed */
    bool offline;              /* the Hub cannot reach the device */
    int goal;                  /* blind destination */
    bool moving;
    int pending_ms;            /* sent, not yet confirmed by the Hub */
} device_t;

typedef struct {
    const char *name;
    bool shown;                /* chosen for this panel in Hub OS */
    rect_t area[2]; int areas;
    point_t outline[8]; int points;
    point_t label;
    device_t devices[4]; int device_count;
    bool heating;              /* has a radiator */
    float temp, target;
    int reading_age;           /* minutes */
    int pending_ms;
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
    const char *name, *wifi;
    floor_t *floors; int floor_count;
    bool hub_connected;
} home_t;

home_t *sample_home(void);

bool room_light_on(const room_t *room);
int  room_light_level(const room_t *room);           /* 0 to 100, brightest light */
bool room_calling(const room_t *room);               /* radiator asking for heat */
bool room_stale(const home_t *home, const room_t *room);
int  room_at(const floor_t *floor, int x, int y);    /* -1 if none or not shown */

bool set_power(home_t *home, room_t *room, int device, bool on);
bool set_level(home_t *home, room_t *room, int device, int level);
bool set_warmth(home_t *home, room_t *room, int device, int warmth);
bool stop_blind(home_t *home, room_t *room, int device);
bool set_target(home_t *home, room_t *room, float target);

/* Stand-in for the Hub: confirms commands and moves blinds. True if anything changed. */
bool model_tick(home_t *home, int ms);
#endif
