#ifndef NZEUS_TICK_H
#define NZEUS_TICK_H
#include <stdint.h>

/* Milliseconds since start. LVGL uses it for animations and timers. */
uint32_t nzeus_tick_ms(void);
#ifdef NZ_TESTING
void nzeus_test_set_time_scale(int scale);   /* PC tests: the clock runs SCALE times faster (frames shorter than 16 ms) */
#endif

#endif
