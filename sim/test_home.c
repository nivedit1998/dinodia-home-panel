/* A plan for the two rooms of the disposable test Hub, until plans come from the Hub. Names, devices and
 * states all come from that Hub; a room it does not give this panel stays empty. */
#include "model.h"
#define N(a) (int)(sizeof(a) / sizeof((a)[0]))
static const rect_t walls[] = { {0,0,10,442},{300,0,10,442},{724,0,10,442},{0,0,734,10},{0,432,734,10} };
static const rect_t windows[] = { {110,0,90,10},{380,0,90,10},{560,0,90,10},{724,180,10,80} };
static const door_t doors[] = { {305,167,50,180,270},{120,437,60,270,360} };
static const shape_t furniture[] = {
    {SHAPE_RECT,16,60,24,110},{SHAPE_ROUND,20,330,60,34},{SHAPE_RECT,268,300,28,90},
    {SHAPE_RECT,470,300,180,56},{SHAPE_ROUND,534,366,50,40},{SHAPE_RECT,316,250,26,150},{SHAPE_ROUND,640,40,56,90},
};
static room_t rooms[] = {
    {"area:hall",{{5,5,300,432}},1,{{5,5},{305,5},{305,437},{5,437}},4,{155,221}},
    {"area:study",{{305,5,424,432}},1,{{305,5},{729,5},{729,437},{305,437}},4,{517,191}},
};
static floor_t floors[] = { {"Test home",walls,N(walls),windows,N(windows),doors,N(doors),furniture,N(furniture),rooms,N(rooms)} };
static home_t home = { .name = "Test home", .wifi = "Home Wi-Fi", .version = "Simulator", .update = NONE, .floors = floors, .floor_count = 1, .link = LINK_JOINING };
home_t *test_home(void) { return &home; }
