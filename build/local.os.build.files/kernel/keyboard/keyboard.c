/* ============================================================================
 * keyboard/keyboard.c - driver PS/2 a interrupt e layout delle tastiere
 * ============================================================================
 * La IRQ1 legge lo scancode dalla porta 0x60, applica le tabelle US di base
 * o quelle caricate da un file .kb (kb_load), gestisce Shift e mette il
 * carattere in un ring buffer. kb_getc() si addormenta con HLT finche' non
 * arriva un tasto; kgetline() legge una riga con echo e backspace.
 * Richiede: interrupt/pic.h, video/vga.h, common/port.h, common/string.h.
 * Dichiarazioni: keyboard/keyboard.h. Usata da interrupt/isr.c e shell/shell.c.
 * ============================================================================ */
#include "keyboard.h"
#include "vga.h"
#include "pic.h"
#include "port.h"
#include "string.h"

/* Scancode Set 1 (il default del 8042 e di QEMU). L'indice è lo scancode
 * con il bit 7 (key release) azzerato. Il valore 0 = tasto non mappato.
 * Queste tabelle US sono la BASE: un file .kb può sovrascrivere singole
 * voci, così il layout non è più scritto nel codice ma è un dato. */
static const char us_plain[128] = {
    0,   0,   '1','2','3','4','5','6','7','8','9','0','-','=', '\b','\t',
    'q','w','e','r','t','y','u','i','o','p','[',']','\n', 0,
    'a','s','d','f','g','h','j','k','l',';','\'','`', 0, '\\',
    'z','x','c','v','b','n','m',',','.','/', 0, 0, 0, ' ', 0
};

static const char us_shifted[128] = {
    0,   0,   '!','@','#','$','%','^','&','*','(',')','_','+', '\b','\t',
    'Q','W','E','R','T','Y','U','I','O','P','{','}','\n', 0,
    'A','S','D','F','G','H','J','K','L',':','"','~', 0, '|',
    'Z','X','C','V','B','N','M','<','>','?', 0, 0, 0, ' ', 0
};

/* Copie modificabili: l'IRQ legge da qui, `set kb` riscrive qui. */
static char plain[128];
static char shifted[128];
static char layout_name[32] = "US";

#define BUF_SIZE 256
static volatile char buffer[BUF_SIZE];
static volatile u16 head = 0;
static volatile u16 tail = 0;
static volatile int shift_down = FALSE;

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Legge due cifre esadecimali, per esempio "0D" -> 13. */
static int hex_byte(const char *p)
{
    int hi = hex_nibble(p[0]);
    int lo = hex_nibble(p[1]);
    if (hi < 0 || lo < 0) return -1;
    return hi * 16 + lo;
}

void kb_load(const char *text)
{
    /* Ogni file parte dalla base US: un layout descrive le DIFFERENZE. */
    memcpy(plain, us_plain, sizeof plain);
    memcpy(shifted, us_shifted, sizeof shifted);
    strcpy(layout_name, "US");

    if (!text) return;
    const char *p = text;
    while (*p) {
        while (*p == ' ' || *p == '\n' || *p == '\r') p++;
        if (!*p) break;
        if (*p == '#') { while (*p && *p != '\n') p++; continue; }

        const char *key = p;
        while (*p && *p != '=' && *p != '\n') p++;
        if (*p != '=') { while (*p && *p != '\n') p++; continue; }
        u32 klen = (u32)(p - key);
        p++;

        const char *val = p;
        while (*p && *p != '\n') p++;
        u32 vlen = (u32)(p - val);

        if (klen == 6 && !strncmp(key, "layout", 6)) {
            u32 i = 0;
            while (i < vlen && i < sizeof(layout_name) - 1) {
                layout_name[i] = val[i];
                i++;
            }
            layout_name[i] = 0;
            continue;
        }
        /* Formato: 0D=3D,27  -> scancode, ASCII normale, ASCII con Shift. */
        if (klen != 2 || vlen < 5) continue;
        int code = hex_byte(key);
        int normal = hex_byte(val);
        int with_shift = hex_byte(val + 3);
        if (code < 0 || code >= 128 || normal < 0 || with_shift < 0) continue;
        plain[code] = (char)normal;
        shifted[code] = (char)with_shift;
    }
}

const char *kb_layout_name(void)
{
    return layout_name;
}

void keyboard_init(void)
{
    memcpy(plain, us_plain, sizeof plain);
    memcpy(shifted, us_shifted, sizeof shifted);
    pic_enable(1);           /* IRQ1 = tastiera */
}

void keyboard_irq(void)
{
    u8 raw = inb(0x60);       /* leggere il dato è obbligatorio: sblocca 0x60 */
    int released = raw & 0x80;
    u8 code = raw & 0x7F;

    if (code == 0x2A || code == 0x36) {   /* Shift sinistro / destro */
        shift_down = !released;
        return;
    }
    if (released) return;

    char c = shift_down ? shifted[code] : plain[code];
    if (c) {
        u16 next = (u16)((head + 1) % BUF_SIZE);
        if (next != tail) {          /* se è pieno, buttiamo il tasto invece di */
            buffer[head] = c;        /* sovrascrivere dati non letti */
            head = next;
        }
    }
}

char kb_getc(void)
{
    /* HLT è una "sleep" hardware: la IRQ1 sveglia il processore.
     * È molto diverso dal polling: qui non sprechiamo cicli di CPU. */
    while (head == tail) __asm__ volatile ("hlt");

    char c = buffer[tail];
    tail = (u16)((tail + 1) % BUF_SIZE);
    return c;
}

int kgetline(char *buf, int max)
{
    int n = 0;
    for (;;) {
        char c = kb_getc();
        if (c == '\n' || c == '\r') {
            vga_putc('\n');
            buf[n] = 0;
            return n;
        }
        if (c == '\b') {
            if (n) { n--; vga_putc('\b'); }
            continue;
        }
        if (n < max - 1) {
            buf[n++] = c;
            vga_putc(c);          /* echo: l'utente vede quello che scrive */
        }
    }
}
