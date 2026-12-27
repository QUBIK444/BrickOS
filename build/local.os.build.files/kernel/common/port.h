#ifndef STUDIO_PORT_H
#define STUDIO_PORT_H

#include "types.h"

/* I/O non è memoria: è uno spazio di indirizzi separato, accessibile solo
 * dalle istruzioni IN/OUT (x86). Per questo serve `asm`, non un puntatore.
 *
 * `volatile` è fondamentale: dice al compilatore "non riordinare, non
 * cachingare". Senza di esso, due OUT consecutive potrebbero essere fuse. */
static inline u8 inb(u16 port)
{
    u8 v;
    __asm__ volatile ("inb %%dx, %0" : "=a"(v) : "d"(port));
    return v;
}

static inline void outb(u16 port, u8 value)
{
    __asm__ volatile ("outb %0, %%dx" : : "a"(value), "d"(port));
}

static inline u16 inw(u16 port)
{
    u16 v;
    __asm__ volatile ("inw %%dx, %0" : "=a"(v) : "d"(port));
    return v;
}

static inline void outw(u16 port, u16 value)
{
    __asm__ volatile ("outw %0, %%dx" : : "a"(value), "d"(port));
}

#endif
