/* ============================================================================
 * interrupt/timer.c - PIT 8253/8254 a 100 Hz (clock di sistema)
 * ============================================================================
 * Programma il canale 0 del PIT con divisore 1193180/100 per avere un tick
 * ogni 10 ms e sblocca IRQ0. timer_tick() incrementa un contatore volatile
 * chiamato solo dall'handler; timer_ticks() e timer_uptime_ms() lo leggono
 * dalla shell (comando `uptime` / `system uptime`).
 * Richiede: interrupt/pic.h, common/port.h. Dichiarazioni: interrupt/timer.h.
 * ============================================================================ */
#include "timer.h"
#include "pic.h"
#include "port.h"

#define PIT_FREQ 1193180UL   /* Hz del cristallo del 8253 */
#define HZ       100

static volatile u32 ticks = 0;

void timer_init(void)
{
    u32 divisor = PIT_FREQ / HZ;

    /* 0x36 = canale 0, modalità 3 (square wave), byte low poi high.
     * Il canale 0 è collegato alla IRQ0 del PIC. */
    outb(0x43, 0x36);
    outb(0x40, (u8)(divisor & 0xFF));
    outb(0x40, (u8)(divisor >> 8));

    pic_enable(0);           /* sblocca IRQ0 */
}

void timer_tick(void)
{
    ticks++;                 /* chiamata SOLO dall'handler IRQ: è volatile */
}

u32 timer_ticks(void)
{
    return ticks;
}

u32 timer_uptime_ms(void)
{
    return ticks * (1000 / HZ);
}
