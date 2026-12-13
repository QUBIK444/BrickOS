#ifndef STUDIO_TIMER_H
#define STUDIO_TIMER_H

#include "types.h"

/* PIT 8253/8254 a 100 Hz: un tick ogni 10 ms.
 * 100 Hz è un compromesso: più alto = timer più preciso ma più IRQ. */
void  timer_init(void);
void  timer_tick(void);
u32   timer_ticks(void);
u32   timer_uptime_ms(void);

#endif
