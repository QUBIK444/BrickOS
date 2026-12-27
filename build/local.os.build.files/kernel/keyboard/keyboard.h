#ifndef STUDIO_KEYBOARD_H
#define STUDIO_KEYBOARD_H

#include "types.h"

/* Driver PS/2 a interrupt (non a polling): la IRQ1 sveglia il CPU solo
 * quando arriva un tasto. Il CPU può dormire con HLT nel frattempo. */
void keyboard_init(void);
void keyboard_irq(void);

/* Carica un layout da un file .kb ("scancode=plain,shift" in esadecimale).
 * Le righe sovrascrivono le tabelle US di partenza. */
void kb_load(const char *text);
const char *kb_layout_name(void);

/* Blocca finché non arriva un carattere. */
char kb_getc(void);

/* Legge una riga, facendo echo dei caratteri e gestendo backspace.
 * Ritorna la lunghezza (senza il terminatore). */
int  kgetline(char *buf, int max);

#endif
