#ifndef STUDIO_VGA_H
#define STUDIO_VGA_H

#include "types.h"

/* Il video in modalità testo è solo un array di 80*25 word a 0xB8000.
 * Ogni word = (attributo << 8) | carattere. Non esiste un "driver" magico. */
void vga_init(void);
void vga_clear(void);
void vga_putc(char c);
void vga_print(const char *s);
void vga_setcolor(u8 fg, u8 bg);

/* printf scritto a mano: serve per stampare numeri senza libc.
 * Supporta: %% %s %c %d %u %x %X e zero-padding (%08x). */
void kprintf(const char *fmt, ...);

#endif
