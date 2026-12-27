#ifndef STUDIO_ISR_H
#define STUDIO_ISR_H

#include "types.h"

/* Struct costruita da isr_common in isr_stubs.asm. L'ordine dei campi è vincolato
 * dall'ordine dei PUSH: cambiarlo significa leggere registri sbagliati. */
typedef struct {
    u32 edi, esi, ebp, esp, ebx, edx, ecx, eax;
    u32 ds, es, fs, gs;
    u32 int_no, err_code;
    u32 eip, cs, eflags, useresp, ss;
} registers_t;

/* Tabella generata da tools/gen_isr.py: 256 indirizzi di stub. */
extern u32 isr_table[256];

void isr_handler(registers_t *r);

#endif
