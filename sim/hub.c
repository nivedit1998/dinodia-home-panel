#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hub.h"
#include "cJSON.h"
#define ACCEPT_MS 60
#define APPLY_MS 450
#define REPORT_MS 120000

static home_t *home;
static cJSON *snapshot, *names, *hidden;
static struct { cJSON *command; int age; bool accepted; } queue[32];
static int queued, since_report, stream;
static long long clock_ms;
static bool refuse;
static FILE *log_file;
int hub_commands;

static cJSON *get(cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
static const char *str(cJSON *o, const char *k) { cJSON *v = get(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static void set(cJSON *o, const char *k, cJSON *v) { if (get(o, k)) cJSON_ReplaceItemInObjectCaseSensitive(o, k, v); else cJSON_AddItemToObject(o, k, v); }
static cJSON *stamp(long long ms) {          /* the sample day starts at 09:41 */
    char t[40];
    long long s = ms / 1000 + 9 * 3600 + 41 * 60;
    snprintf(t, sizeof t, "2026-12-%02lldT%02lld:%02lld:%02lld.%03lldZ", 25 + s / 86400 % 7, s / 3600 % 24, s / 60 % 60, s % 60, ms % 1000);
    return cJSON_CreateString(t);
}
static cJSON *read_file(const char *folder, const char *name) {
    char path[600];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    static char text[400000];
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    return cJSON_Parse(text);
}
static void note(const char *kind, const char *json) { if (log_file) { fprintf(log_file, "{\"%s\":%s}\n", kind, json); fflush(log_file); } }

static void send_snapshot(void) {
    set(snapshot, "generatedAt", stamp(clock_ms));
    char *json = cJSON_PrintUnformatted(snapshot);
    note("snapshot", json);
    home_snapshot(home, json);
    cJSON_free(json);
}
static void send_names(void) {
    char *json = cJSON_PrintUnformatted(names);
    note("names", json);
    home_names(home, json);
    cJSON_free(json);
}
static void send_event(cJSON *data, int revision) {
    double sequence = get(snapshot, "sequence")->valuedouble + 1;
    cJSON_SetNumberValue(get(snapshot, "sequence"), sequence);
    if (home->hub_connected) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "schemaVersion", "dinodia.v1");
        cJSON_AddStringToObject(e, "homeId", str(snapshot, "homeId"));
        cJSON_AddStringToObject(e, "streamId", str(snapshot, "streamId"));
        cJSON_AddNumberToObject(e, "sequence", sequence);
        cJSON_AddItemToObject(e, "generatedAt", stamp(clock_ms));
        cJSON_AddNumberToObject(e, "revision", revision);
        cJSON_AddItemToObject(e, "data", cJSON_Duplicate(data, true));
        char *json = cJSON_PrintUnformatted(e);
        note("event", json);
        home_event(home, json);
        cJSON_free(json);
        cJSON_Delete(e);
    }
}
static cJSON *find_state(const char *device, const char *control) {
    cJSON *s;
    cJSON_ArrayForEach(s, get(get(snapshot, "data"), "states"))
        if (!strcmp(str(s, "deviceId"), device) && !strcmp(str(s, "controlId"), control)) return s;
    return NULL;
}
/* the device reports a value; NULL repeats the one it has */
static void report(cJSON *s, cJSON *value) {
    cJSON *last = get(s, "lastReported");
    if (!value) value = cJSON_Duplicate(get(last, "value"), true);
    set(last, "value", cJSON_Duplicate(value, true));
    set(last, "observedAt", stamp(clock_ms)); set(last, "receivedAt", stamp(clock_ms));
    if (!strcmp(str(s, "controlId"), "control:power")) set(s, "analyticsActivity", cJSON_CreateString(cJSON_IsTrue(value) ? "on" : "off"));
    set(s, "value", value);
    set(s, "observedAt", stamp(clock_ms)); set(s, "receivedAt", stamp(clock_ms)); set(s, "validUntil", stamp(clock_ms + 420000));
    set(s, "quality", cJSON_CreateString("fresh"));
    cJSON *evidence = get(s, "evidence");
    set(evidence, "status", cJSON_CreateString("verified")); set(evidence, "guaranteeId", cJSON_CreateString("guarantee:sample"));
    int revision = get(s, "revision")->valueint + 1;
    set(s, "revision", cJSON_CreateNumber(revision));
    send_event(s, get(s, "descriptorRevision")->valueint);
}
static double last_number(cJSON *s) { return get(get(s, "lastReported"), "value")->valuedouble; }

/* radiators ask for heat below target; an automatic boiler follows them */
static void heating(void) {
    cJSON *s;
    bool wanted = false;
    cJSON_ArrayForEach(s, get(get(snapshot, "data"), "states")) {
        if (strcmp(str(s, "controlId"), "control:demand") || !strcmp(str(s, "deviceAvailability"), "offline")) continue;   /* an unreachable radiator does not call */
        cJSON *target = find_state(str(s, "deviceId"), "control:target"), *room = find_state(str(s, "deviceId"), "control:room");
        bool heat = last_number(target) > last_number(room) + 0.2;
        if (strcmp(str(get(s, "lastReported"), "value"), heat ? "heat" : "idle")) report(s, cJSON_CreateString(heat ? "heat" : "idle"));
        wanted |= heat;
    }
    if (!cJSON_IsTrue(get(get(names, "panel"), "boilerAutomatic"))) return;
    cJSON *boiler = find_state("device:kitchen-k2", "control:target");
    if (boiler && last_number(boiler) != (wanted ? 30 : 10)) report(boiler, cJSON_CreateNumber(wanted ? 30 : 10));
}
static void send_result(cJSON *command, const char *status) {
    bool open = !strcmp(status, "accepted");
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "commandId", str(command, "commandId"));
    cJSON_AddStringToObject(r, "homeId", str(command, "homeId"));
    cJSON_AddStringToObject(r, "status", status);
    cJSON_AddItemToObject(r, "acceptedAt", stamp(clock_ms));
    cJSON_AddItemToObject(r, "completedAt", open ? cJSON_CreateNull() : stamp(clock_ms));
    cJSON_AddItemToObject(r, "errorCode", strcmp(status, "failed") ? cJSON_CreateNull() : cJSON_CreateString("DEVICE_REJECTED"));
    send_event(r, 0);
    cJSON_Delete(r);
}
static bool receive(const char *json) {
    if (!home->hub_connected || queued == 32) return false;
    note("command", json);
    queue[queued].command = cJSON_Parse(json); queue[queued].age = 0; queue[queued].accepted = false;
    queued++; hub_commands++;
    return true;
}

bool hub_tick(int ms) {
    double before = get(snapshot, "sequence")->valuedouble;
    clock_ms += ms;
    for (int i = 0; i < queued; i++) {
        queue[i].age += ms;
        if (!queue[i].accepted && queue[i].age >= ACCEPT_MS) { queue[i].accepted = true; send_result(queue[i].command, "accepted"); }
    }
    while (queued && queue[0].age >= APPLY_MS) {
        cJSON *c = queue[0].command, *s = find_state(str(c, "deviceId"), str(c, "controlId"));
        memmove(queue, queue + 1, sizeof queue[0] * (size_t)--queued);
        if (!refuse && cJSON_IsNull(get(c, "value"))) send_result(c, "applied");      /* a button: no state to report */
        else if (refuse || !s) send_result(c, "failed");
        else {
            report(s, cJSON_Duplicate(get(c, "value"), true));
            send_result(c, "applied");
            heating();
        }
        cJSON_Delete(c);
    }
    if ((since_report += ms) >= REPORT_MS) {
        since_report = 0;
        cJSON *s;
        cJSON_ArrayForEach(s, get(get(snapshot, "data"), "states"))
            if (!strcmp(str(s, "quality"), "fresh")) report(s, NULL);
    }
    if (home->store.needs_snapshot && home->hub_connected) { send_snapshot(); return true; }
    return get(snapshot, "sequence")->valuedouble != before;
}
void hub_connect(bool on) {
    if (home->hub_connected == on) return;
    home->hub_connected = on;
    if (on) { send_snapshot(); send_names(); }
}
void hub_automatic(bool on) {
    set(get(names, "panel"), "boilerAutomatic", cJSON_CreateBool(on));
    if (home->hub_connected) send_names();
    heating();
}
static void override(const char *list, const char *key, const char *id, const char *name) {
    cJSON *o;
    cJSON_ArrayForEach(o, get(names, list)) if (!strcmp(str(o, key), id)) set(o, "overrideName", cJSON_CreateString(name));
}
void hub_rename(void) {
    static bool renamed;
    renamed = !renamed;
    override("areaOverrides", "areaId", "area:living", renamed ? "Family and games room" : "Living Room");
    override("deviceOverrides", "osDeviceId", "device:living-l1", renamed ? "Big light over the dining table" : "Ceiling light");
    if (home->hub_connected) send_names();
}
void hub_room(const char *id, bool chosen) {
    cJSON *from = chosen ? hidden : get(get(snapshot, "data"), "areas"), *to = chosen ? get(get(snapshot, "data"), "areas") : hidden;
    for (int i = 0; i < cJSON_GetArraySize(from); i++)
        if (!strcmp(str(cJSON_GetArrayItem(from, i), "id"), id)) { cJSON_AddItemToArray(to, cJSON_DetachItemFromArray(from, i)); break; }
    cJSON_SetNumberValue(get(snapshot, "sequence"), get(snapshot, "sequence")->valuedouble + 1);
    if (home->hub_connected) send_snapshot();
}
void hub_say_no(bool on) { refuse = on; }
void hub_lose_events(int count) {
    char id[40];
    bool was = home->hub_connected;
    home->hub_connected = false;
    while (count--) report(find_state("device:living-l1", "control:brightness"), cJSON_CreateNumber(10 + count));
    home->hub_connected = was;
    snprintf(id, sizeof id, "stream:sample-%d", ++stream);
    set(snapshot, "streamId", cJSON_CreateString(id));
    report(find_state("device:living-l1", "control:power"), NULL);
}
void hub_log(const char *path) { if (!log_file) log_file = fopen(path, "w"); send_snapshot(); send_names(); }
uint32_t panel_random(void) { return arc4random(); }

bool hub_start(home_t *h, const char *folder) {
    home = h;
    snapshot = read_file(folder, "snapshot.json"); names = read_file(folder, "names.json");
    hidden = cJSON_CreateArray();
    if (!snapshot || !names) return false;
    home->store.send = receive;
    send_snapshot(); send_names();
    return home->store.loaded;
}
