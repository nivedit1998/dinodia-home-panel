#pragma once
#include "lvgl.h"
#include "sdkconfig.h"
/* Commands over the cable, one per line: tap X Y, drag X1 Y1 X2 Y2, stats, shot. Only in test builds. */
#ifdef CONFIG_PANEL_BENCH
void bench_start(lv_display_t *d);
#else
static inline void bench_start(lv_display_t *d) { (void)d; }
#endif
