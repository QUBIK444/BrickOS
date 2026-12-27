#ifndef STUDIO_GDT_H
#define STUDIO_GDT_H

#include "types.h"

/* Global Descriptor Table: tabella che il CPU usa per tradurre i selettori
 * di segmento (CS, DS, SS...) in base+limite+permessi.
 *
 * Nel nostro modello "piatto" i tre descrittori coprono tutti 4 GiB e si
 * sovrappongono: la protezione tra codice e dati rimane (non si può scrivere
 * su un segmento codice), ma non c'è isolamento di memoria tra task.
 * L'isolamento vero arriverà con il paging. */
void gdt_init(void);

#endif
