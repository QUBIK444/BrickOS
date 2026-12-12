#ifndef STUDIO_PIC_H
#define STUDIO_PIC_H

#include "types.h"

/* 8259A Programmable Interrupt Controller. Due chip in cascata:
 * master IRQ 0..7, slave IRQ 8..15 collegata alla IRQ2 del master. */
void pic_init(void);
void pic_enable(u8 irq);
void pic_disable(u8 irq);
void pic_eoi(u8 irq);

#endif
