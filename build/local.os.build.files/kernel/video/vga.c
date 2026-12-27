/* ============================================================================
 * video/vga.c - schermo testuale 80x25 e printf del kernel (kprintf)
 * ============================================================================
 * Scrive direttamente nella memoria video a 0xB8000: ogni cella e' un word
 * (attributo << 8 | carattere). Gestisce cursore via porte CRTC 0x3D4/0x3D5,
 * backspace, a capo, scroll e cambio colore. Contiene anche kprintf(), il
 * nostro printf senza libc, usato da tutti i sottosistemi per stampare numeri
 * e messaggi.
 * Richiede: common/port.h (inb/outb), common/types.h.
 * Dichiarazioni: video/vga.h. Chiamata da boot/kernel.c, interrupt/isr.c,
 * filesystem/fs.c, keyboard/keyboard.c, shell/shell.c.
 * ============================================================================ */
#include "vga.h"
#include "port.h"
#include <stdarg.h>

#define VIDEO ((volatile u16 *)0xB8000)
#define COLS 80
#define ROWS 25

static int cx = 0;
static int cy = 0;
static u8 attribute = 0x07;   /* bit 0-3 = foreground, 4-6 = background */

/* Il cursore non è un array: è un registro del controller CRTC, scritto
 * tramite due porte indicizzate (0x3D4 = indice, 0x3D5 = dato). */
static void set_cursor(unsigned pos)
{
    outb(0x3D4, 14); outb(0x3D5, (u8)(pos >> 8));
    outb(0x3D4, 15); outb(0x3D5, (u8)pos);
}

/* Scroll di una riga: copiamo 24 righe sopra, poi puliamo l'ultima.
 * È un memcpy di 1920 word, fatto a mano. */
static void scroll(void)
{
    for (int i = 0; i < (ROWS - 1) * COLS; i++)
        VIDEO[i] = VIDEO[i + COLS];
    for (int i = (ROWS - 1) * COLS; i < ROWS * COLS; i++)
        VIDEO[i] = (u16)((attribute << 8) | ' ');
}

void vga_setcolor(u8 fg, u8 bg)
{
    attribute = (u8)((bg << 4) | (fg & 0x0F));
}

void vga_clear(void)
{
    for (int i = 0; i < ROWS * COLS; i++)
        VIDEO[i] = (u16)((attribute << 8) | ' ');
    cx = cy = 0;
    set_cursor(0);
}

void vga_init(void)
{
    vga_clear();
}

void vga_putc(char ch)
{
    if (ch == '\n') {
        cx = 0;
        if (++cy == ROWS) {
            scroll();
            cy = ROWS - 1;
        }
    } else if (ch == '\b') {
        /* Cancella davvero il carattere a schermo, non solo il cursore:
         * senza questa riga, dopo backspace restano lettere "fantasma". */
        if (cx == 0 && cy > 0) { cy--; cx = COLS - 1; }
        else if (cx > 0) cx--;
        VIDEO[cy * COLS + cx] = (u16)((attribute << 8) | ' ');
    } else {
        VIDEO[cy * COLS + cx] = (u16)((attribute << 8) | (u8)ch);
        if (++cx == COLS) vga_putc('\n');   /* wrap a capo */
    }
    set_cursor((unsigned)(cy * COLS + cx));
}

void vga_print(const char *s)
{
    while (*s) vga_putc(*s++);
}

/* --- kprintf --------------------------------------------------------------- */
static void print_number(u32 v, u32 base, int upper, int pad, char fill)
{
    char buf[16];
    int n = 0;
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";

    if (v == 0) buf[n++] = '0';
    while (v) {
        buf[n++] = digits[v % base];
        v /= base;
    }
    if (pad > 16) pad = 16;
    while (n < pad) buf[n++] = fill;
    while (n > 0) vga_putc(buf[--n]);
}

void kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int pad = 0;
    char fill = ' ';

    for (const char *p = fmt; *p; p++) {
        if (*p != '%') { vga_putc(*p); continue; }

        p++;
        if (!*p) break;
        if (*p == '%') { vga_putc('%'); continue; }

        pad = 0;
        fill = ' ';
        if (*p == '0') { fill = '0'; p++; }
        while (*p >= '0' && *p <= '9') { pad = pad * 10 + (*p - '0'); p++; }

        switch (*p) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            while (*s) vga_putc(*s++);
            break;
        }
        case 'c':
            vga_putc((char)va_arg(ap, int));
            break;
        case 'd': {
            int v = va_arg(ap, int);
            if (v < 0) {
                vga_putc('-');
                print_number((u32)(-(v + 1)) + 1, 10, 0, pad, fill);
            } else {
                print_number((u32)v, 10, 0, pad, fill);
            }
            break;
        }
        case 'u':
            print_number(va_arg(ap, unsigned int), 10, 0, pad, fill);
            break;
        case 'x':
            print_number(va_arg(ap, unsigned int), 16, 0, pad, fill);
            break;
        case 'X':
            print_number(va_arg(ap, unsigned int), 16, 1, pad, fill);
            break;
        default:
            vga_putc('%');
            vga_putc(*p);
            break;
        }
    }
    va_end(ap);
}
