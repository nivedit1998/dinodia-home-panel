/* Made-up sample home, traced from the approved design picture. */
#include "model.h"
#define N(a) (int)(sizeof(a) / sizeof((a)[0]))

static const rect_t g_walls[] = {
    {0,0,769,12},{0,0,12,332},{0,320,894,12},{757,0,12,139},{757,127,137,12},{882,127,12,205},
    {240,12,9,128},{240,131,33,9},{264,140,9,180},{543,12,9,128},{249,131,520,9},
    {611,140,9,62},{570,193,50,9},{570,193,9,127},
};
static const rect_t g_windows[] = {
    {107,0,103,12},{373,0,74,12},{628,0,102,12},{103,320,103,12},{296,320,42,12},
    {497,320,46,12},{677,320,106,12},{240,64,9,38},
};
static const door_t g_doors[] = {
    {264,242,45,180,270},{278,135,44,270,360},{561,135,44,270,360},{574,211,44,0,90},{383,322,47,270,360},
};
static const shape_t g_furniture[] = {
    /* dining */
    {SHAPE_ROUND,80,50,90,42},{SHAPE_ROUND,91,30,24,18},{SHAPE_ROUND,132,30,24,18},{SHAPE_ROUND,91,94,24,18},
    {SHAPE_ROUND,132,94,24,18},{SHAPE_ROUND,68,58,11,26},{SHAPE_ROUND,171,58,11,26},
    /* television, sofa, coffee table, chair, plant */
    {SHAPE_RECT,22,122,14,82},
    {SHAPE_ROUND,56,198,44,114},{SHAPE_ROUND,56,277,95,35},{SHAPE_LINE,56,236,100,236},{SHAPE_LINE,100,277,100,312},
    {SHAPE_RECT,123,225,50,28},
    {SHAPE_LINE,196,282,215,253},{SHAPE_LINE,215,253,248,275},{SHAPE_LINE,248,275,230,305},{SHAPE_LINE,230,305,196,282},
    {SHAPE_CIRCLE,33,286,9,0},{SHAPE_RECT,25,296,16,14},
    /* kitchen */
    {SHAPE_RECT,303,14,197,34},{SHAPE_RECT,308,19,55,24},{SHAPE_LINE,335,10,335,26},
    {SHAPE_CIRCLE,466,23,6,0},{SHAPE_CIRCLE,485,23,6,0},{SHAPE_CIRCLE,466,39,6,0},{SHAPE_CIRCLE,485,39,6,0},
    /* bathroom */
    {SHAPE_RECT,578,20,30,8},{SHAPE_ROUND,581,30,24,34},{SHAPE_RECT,694,16,56,62},
    {SHAPE_CIRCLE,722,30,4,0},{SHAPE_LINE,718,36,708,52},{SHAPE_LINE,722,38,722,54},{SHAPE_LINE,726,36,736,52},
    /* bedroom */
    {SHAPE_ROUND,678,234,104,80},{SHAPE_RECT,682,286,47,24},{SHAPE_RECT,731,286,47,24},
    {SHAPE_RECT,650,290,24,24},{SHAPE_RECT,785,290,24,24},
    {SHAPE_RECT,843,140,37,180},{SHAPE_LINE,843,205,880,205},{SHAPE_LINE,843,267,880,267},
};
static room_t g_rooms[] = {
    {"Living room",true,{{12,12,228,128},{12,140,252,180}},2,
     {{12,12},{240,12},{240,140},{264,140},{264,320},{12,320}},6,{134,172},
     {{"Ceiling",DEVICE_LIGHT,true,80,40,false,0,false,0},{"Floor lamp",DEVICE_LAMP,false,45,80,false,0,false,0},{"TV",DEVICE_PLUG,true,NONE,NONE,false,0,false,0},{"Blinds",DEVICE_BLIND,false,60,NONE,false,60,false,0}},4,true,20.5f,21.5f,2,0},
    {"Kitchen",true,{{249,12,294,119}},1,{{249,12},{543,12},{543,131},{249,131}},4,{413,82},
     {{"Ceiling",DEVICE_LIGHT,true,100,20,false,0,false,0},{"Worktop",DEVICE_LIGHT,false,60,NONE,false,0,false,0},{"Coffee",DEVICE_PLUG,false,NONE,NONE,false,0,false,0}},3,true,20.5f,20.0f,2,0},
    {"Bathroom",true,{{552,12,205,119}},1,{{552,12},{757,12},{757,131},{552,131}},4,{650,84},
     {{"Ceiling",DEVICE_LIGHT,false,NONE,NONE,false,0,false,0}},1,true,21.0f,21.0f,2,0},
    {"Hallway",true,{{273,140,297,180},{570,140,41,53}},2,
     {{273,140},{611,140},{611,193},{570,193},{570,320},{273,320}},6,{434,200},
     {{"Ceiling",DEVICE_LIGHT,true,35,70,false,0,false,0}},1,true,19.0f,18.0f,2,0},
    {"Bedroom",true,{{620,139,262,181},{579,202,41,118}},2,
     {{620,139},{882,139},{882,320},{579,320},{579,202},{620,202}},6,{746,184},
     {{"Ceiling",DEVICE_LIGHT,false,70,60,false,0,false,0},{"Bedside",DEVICE_LAMP,true,20,100,false,0,false,0},{"Blinds",DEVICE_BLIND,false,0,NONE,false,0,false,0},{"Fan",DEVICE_PLUG,false,NONE,NONE,true,0,false,0}},4,true,18.5f,19.0f,2,0},
};

static const rect_t f_walls[] = {
    {0,0,769,12},{0,0,12,332},{0,320,769,12},{757,0,12,332},{330,12,9,308},{339,140,418,9},{540,149,9,171},
};
static const rect_t f_windows[] = {
    {107,0,103,12},{480,0,102,12},{103,320,103,12},{410,320,60,12},{620,320,80,12},
};
static const door_t f_doors[] = { {334,230,45,180,270},{420,144,44,270,360},{545,230,44,0,90} };
static const shape_t f_furniture[] = {
    {SHAPE_ROUND,30,30,110,80},{SHAPE_RECT,36,36,46,26},{SHAPE_RECT,90,36,46,26},{SHAPE_RECT,20,286,130,26},
    {SHAPE_RECT,660,30,80,40},{SHAPE_CIRCLE,700,92,14,0},
    {SHAPE_ROUND,640,230,100,70},{SHAPE_RECT,715,236,20,58},
};
static room_t f_rooms[] = {
    {"Main bedroom",true,{{12,12,318,308}},1,{{12,12},{330,12},{330,320},{12,320}},4,{170,200},
     {{"Ceiling",DEVICE_LIGHT,false,70,50,false,0,false,0},{"Bedside",DEVICE_LAMP,false,30,90,false,0,false,0},{"Blinds",DEVICE_BLIND,false,100,NONE,false,100,false,0}},3,true,19.5f,18.0f,2,0},
    {"Study",true,{{339,12,418,128}},1,{{339,12},{757,12},{757,140},{339,140}},4,{548,80},
     {{"Desk lamp",DEVICE_LAMP,true,90,10,false,0,false,0}},1,true,19.0f,18.0f,75,0},
    {"Landing",true,{{339,149,201,171}},1,{{339,149},{540,149},{540,320},{339,320}},4,{440,225},
     {{"Ceiling",DEVICE_LIGHT,true,NONE,NONE,false,0,false,0}},1,false,0,0,0,0},
    /* not chosen for this panel: drawn as walls only */
    {"Lodger room",false,{{549,149,208,171}},1,{{549,149},{757,149},{757,320},{549,320}},4,{653,225},
     {{"Ceiling",DEVICE_LIGHT,true,NONE,NONE,false,0,false,0}},1,true,20.0f,20.0f,2,0},
};

static floor_t floors[] = {
    {"Ground floor",g_walls,N(g_walls),g_windows,N(g_windows),g_doors,N(g_doors),g_furniture,N(g_furniture),g_rooms,N(g_rooms)},
    {"First floor",f_walls,N(f_walls),f_windows,N(f_windows),f_doors,N(f_doors),f_furniture,N(f_furniture),f_rooms,N(f_rooms)},
};
static home_t home = { "Sample home", "Home Wi-Fi", floors, 2, true };
home_t *sample_home(void) { return &home; }
