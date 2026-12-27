#ifndef STUDIO_IDT_H
#define STUDIO_IDT_H

#include "types.h"

/* Interrupt Descriptor Table: 256 "gate" che dicono al CPU dove saltare
 * quando arriva un interrupt (0..31 eccezioni, 32..47 IRQ hardware). */
void idt_init(void);

#endif
