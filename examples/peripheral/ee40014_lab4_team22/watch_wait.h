#ifndef WATCH_WAIT_H
#define WATCH_WAIT_H
#include <stdint.h>
/* Main-context only. Initialize after app_timer_init, before sensor startup. */
void watch_wait_init(void);
void watch_wait_ms(uint32_t ms);
#endif
