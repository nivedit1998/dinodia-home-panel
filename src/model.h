/* What the screens show: the stored Hub data arranged by floor and room. No LVGL here.
 * Every kind of device the tenant app shows has a tile; heating has its own card. */
#ifndef MODEL_H
#define MODEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "store.h"

#define LEVEL_MIN 1
#define OLD_MINUTES 15         /* battery radiators report only every few minutes */
#define NONE (-1)              /* device has no such control */
#define MAX_TILES 16
#define MAX_HEAT 6

#define MAX_FLOORS 8
#define PLAN_W 968                  /* the space a floor is drawn in */
#define PLAN_H 452
typedef struct { int x, y, w, h; } rect_t;
typedef struct { int x, y; } point_t;
typedef struct { int hx, hy, r, from, to; } door_t;   /* hinge, width, arc in degrees clockwise from east */
typedef enum { SHAPE_RECT, SHAPE_ROUND, SHAPE_CIRCLE, SHAPE_LINE } shape_kind_t;
typedef struct { shape_kind_t kind; int a, b, c, d; } shape_t;

/* the app's device pictures (DinodiaDeviceSymbol.swift); heating with a target has its own card */
typedef enum { DEVICE_LIGHT, DEVICE_LAMP, DEVICE_PLUG, DEVICE_FAN, DEVICE_BLIND, DEVICE_SPEAKER, DEVICE_SENSOR, DEVICE_LOCK,
               DEVICE_BOILER, DEVICE_SWITCH, DEVICE_OTHER } device_kind_t;
typedef struct {
    const char *name; device_kind_t kind;
    bool has_power;            /* a tap switches it */
    bool more;                 /* it has controls or readings a tap does not show */
    char info[32];             /* the state in words, when it is not simply on or off */
    bool known;                /* the device has reported on or off */
    bool on;
    int age;                   /* minutes since that report, if it is no longer current; else 0 */
    int level;                 /* brightness; NONE if not adjustable */
    int warmth;                /* 0 cool to 100 warm; NONE if fixed */
    bool offline;              /* the Hub cannot reach the device */
    bool pending;              /* sent, not yet confirmed by the Hub */
    bool failed;               /* the last request did not work; clears by itself */
    bool automatic;            /* a boiler relay the Hub switches from radiator demand */
    int source;                /* index in the store */
} device_t;

typedef enum { HEAT_RADIATOR, HEAT_BOILER } heat_kind_t;
typedef struct {
    const char *name; heat_kind_t kind;
    bool has_temp, has_target;
    float temp, target, min, max, step;
    bool fresh;                /* the temperature reading is current */
    int reading_age;           /* minutes */
    bool automatic;            /* the Hub sets it from radiator demand */
    bool adjustable;           /* this panel may set the target */
    bool has_modes, off;       /* the panel may switch it off, heat or auto; and it is off now */
    int demand;                /* reported by the device: 1 heating, 0 idle; NONE if it does not say */
    bool offline, pending, failed;
    int source;
} heat_t;

typedef struct {
    const char *area_id;       /* the floor plan and the Hub agree on this, not on names */
    rect_t area[2]; int areas;
    point_t outline[8]; int points;
    point_t label;
    /* filled from the store */
    const char *name;
    bool shown;                /* the Hub gives this panel the room */
    device_t devices[MAX_TILES]; int device_count;
    heat_t heat[MAX_HEAT]; int heat_count;
} room_t;

typedef struct {
    const char *name;
    const rect_t *walls; int wall_count;
    const rect_t *windows; int window_count;
    const door_t *doors; int door_count;
    const shape_t *furniture; int furniture_count;
    room_t *rooms; int room_count;
} floor_t;

/* How the panel reaches the Hub. hub_connected is true only when LIVE. */
typedef enum { LINK_LIVE, LINK_JOINING, LINK_NO_WIFI, LINK_NO_HUB, LINK_UNKNOWN } link_t;      /* unknown: the right Hub answers, but no longer has this panel */
typedef enum { PLAN_READY, PLAN_LOADING, PLAN_FAILED } plan_state_t;

typedef struct {
    const char *name, *wifi, *version;
    link_t link;
    bool removed;              /* the Hub no longer knows this panel */
    int update;                /* new software: NONE, or 0 to 100 */
    plan_state_t plan;         /* fetching the floor plan again */
    floor_t *floors; int floor_count;
    uint32_t plan_id;          /* changes when the saved floor plan does; 0 while there is none */
    bool hub_connected;
    bool boiler_automatic;     /* the Hub runs the boiler from radiator demand */
    uint32_t layout;           /* changes when rooms or devices come or go */
    store_t store;
} home_t;

home_t *sample_home(void);
void home_link(home_t *home, link_t link);
int home_lights_on(const home_t *home);
bool home_temperature(const home_t *home, float *average);   /* current radiator readings only */
bool home_empty(const home_t *home);                         /* no room chosen for this panel */

/* What the screens ask of the board (or the simulator). */
typedef enum { ASK_RECONNECT, ASK_FLOOR_PLAN, ASK_SETUP_DONE, ASK_PAIR } ask_t;
void panel_ask(ask_t what);
bool panel_has_wifi(void);                              /* false: already on the network, so setup skips that step */
/* Joining a Hub, after ASK_PAIR. The code is replaced by itself when it runs out; count goes up each time. */
typedef enum { PAIR_FINDING, PAIR_NO_HUB, PAIR_SCAN, PAIR_DONE } pair_state_t;
typedef struct { pair_state_t state; int count; char qr[96]; } pairing_t;
void panel_pairing(pairing_t *out);

/* Messages from the Hub. True if the screens need redrawing. */
bool home_snapshot(home_t *home, const char *json);
bool home_event(home_t *home, const char *json);
void home_result(home_t *home, const char *json);
bool home_names(home_t *home, const char *json);
bool home_tick(home_t *home, int ms);
bool home_plan(home_t *home, const char *json);              /* GET /floorplan; NULL if it could not be read */
void home_furnish(home_t *home);                            /* drawn from the rooms' names */
void home_plan_forget(home_t *home);
void home_arrange(home_t *home);                             /* fill the rooms from the store */
void home_forget(home_t *home);                              /* back to an empty panel */

bool room_light_on(const room_t *room);
int  room_light_level(const room_t *room);           /* 0 to 100, brightest light */
const heat_t *room_heat(const room_t *room);         /* whose reading stands for the room; NULL if none */
bool heat_calling(const heat_t *heat);               /* asking for heat */
bool heat_stale(const home_t *home, const heat_t *heat);
bool heat_locked(const heat_t *heat); /* boiler under automatic control */
bool room_calling(const room_t *room);               /* a radiator is asking for heat */
bool room_boiler_on(const room_t *room);
int  room_at(const floor_t *floor, int x, int y);    /* -1 if none or not shown */

bool set_power(home_t *home, room_t *room, int device, bool on);
bool room_has_light(const room_t *room);              /* one this panel can switch */
bool set_lights(home_t *home, room_t *room, bool on);
bool set_level(home_t *home, room_t *room, int device, int level);
bool set_warmth(home_t *home, room_t *room, int device, int warmth);
bool set_target(home_t *home, room_t *room, int heat, float target);
bool set_mode(home_t *home, room_t *room, int heat, int option);
/* any other control, by its slot in the stored device; an option takes its index */
bool set_control(home_t *home, room_t *room, int device, int slot, double value);
const stored_device_t *device_data(const home_t *home, const device_t *device);
bool device_locked(const device_t *device);   /* a boiler relay under automatic control */
void control_text(const control_t *c, char *out, size_t n);       /* its value in words */

#endif
