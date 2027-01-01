/* The panel's copy of the Home, in the same shape the tenant app uses:
 * areas, devices, controls and control states, joined by ID. Filled from the Hub's
 * own "dinodia.v1" messages. No LVGL here. */
#ifndef STORE_H
#define STORE_H
#include <stdbool.h>
#include <stdint.h>

#define MAX_AREAS 64
#define MAX_DEVICES 96
#define ID_SIZE 161                /* the contract allows 160 */
#define NAME_SIZE 164
#define COMMAND_WAIT_MS 20000      /* then fall back to the last reported value */
#define FAILED_MS 3500             /* how long a refused or unanswered request stays marked */

/* Controls with a place of their own, found by semanticRole, never by brand or model.
 * Every other control a device has goes in one of the extra slots after them. */
typedef enum { ROLE_POWER, ROLE_BRIGHTNESS, ROLE_COLOR, ROLE_TARGET, ROLE_AMBIENT, ROLE_DEMAND, ROLE_POSITION, ROLE_VOLUME, ROLE_MODE, ROLE_NAMED } role_t;
#define MAX_EXTRA 4
#define SLOTS (ROLE_NAMED + MAX_EXTRA)
#define MAX_OPTIONS 6
typedef enum { VAL_BOOL, VAL_NUMBER, VAL_OPTION, VAL_ACTION } value_kind_t;

typedef struct {
    bool present, writable, ranged, kelvin, secure;   /* secure: a lock, which needs a signed-in person */
    value_kind_t kind;
    char label[48], unit[8];
    int option_count;
    struct { char value[24], label[24]; } option[MAX_OPTIONS];
    char id[ID_SIZE];
    int sort;
    double min, max, step;
    /* last state from the Hub; true/false and heat/idle are 1 and 0, an option is its index */
    bool known, fresh;
    double value;
    int64_t revision, observed_ms, valid_until_ms;
    /* what was asked for and is not confirmed yet */
    bool waiting, applied;
    double wanted;
    int wait_ms;
    int failed_ms;                 /* above 0: the last request did not work */
    int64_t revision_at_send;
    char command_id[40];
} control_t;

typedef struct {
    char id[ID_SIZE], area_id[ID_SIZE];
    char name[NAME_SIZE], label[NAME_SIZE];
    bool installed, offline;
    int revision;                  /* descriptorRevision */
    bool produces_heat;
    bool automatic;                /* the Hub runs this boiler from radiator demand */
    control_t control[SLOTS];
} stored_device_t;

typedef struct { char id[ID_SIZE], name[NAME_SIZE]; } stored_name_t;

typedef struct {
    char home_id[ID_SIZE], stream_id[ID_SIZE], membership_id[ID_SIZE], panel_id[ID_SIZE];
    int64_t view_revision;         /* a real Hub: what this panel may see and do */
    int64_t sequence, now_ms;      /* the Hub's clock, carried on between messages */
    bool loaded, needs_snapshot, needs_plan;
    bool boiler_automatic;         /* the app's way of saying so: every boiler */
    int area_count, device_count, area_name_count, device_name_count;
    stored_name_t area[MAX_AREAS], area_name[MAX_AREAS];
    stored_device_t device[MAX_DEVICES];
    struct { char id[ID_SIZE], name[NAME_SIZE], label[NAME_SIZE]; } device_name[MAX_DEVICES];
    bool (*send)(const char *json);
} store_t;

/* Give each message to the matching call. False means refused, with nothing changed. */
void store_expect(store_t *s, const char *home_id, const char *panel_id);   /* accept only this Home and panel */
bool store_snapshot(store_t *s, const char *json);   /* GET /api/dinodia/v1/snapshot */
bool store_event(store_t *s, const char *json);      /* /api/dinodia/v1/events */
void store_result(store_t *s, const char *json);      /* the answer to a command */
int store_waiting(const store_t *s, char id[8][40]); /* commands without an outcome yet */
bool store_names(store_t *s, const char *json);      /* tenant-device-context, for the sample home; a real Hub puts names in the snapshot's data.panel */

bool store_command(store_t *s, stored_device_t *d, int slot, double value);   /* option: its index */
double control_value(const control_t *c);            /* the request while waiting, else the state */
bool store_tick(store_t *s, int ms);                 /* true if something expired or a minute passed */

uint32_t panel_random(void);                         /* supplied by the platform */
#endif
