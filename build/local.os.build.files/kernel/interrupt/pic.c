/* ============================================================================
 * interrupt/pic.c - controller interrupt 8259A (master + slave)
 * ============================================================================
 * Rimappa le IRQ hardware sui vettori 32..47 (0..31 sono riservati alle
 * eccezioni del CPU), collega la slave alla IRQ2 del master e maschera tutto
 * con OCW1. Poi espone pic_enable(), pic_disable() e pic_eoi() (il segnale
 * "fine interrupt" senza il quale il PIC smette di inviare IRQ).
 * Tutto passa da inb/outb sulle porte 0x20/0x21 e 0xA0/0xA1.
 * Richiede: common/port.h. Dichiarazioni: interrupt/pic.h.
 * Chiamata da: boot/kernel.c, interrupt/isr.c, interrupt/timer.c,
 * keyboard/keyboard.c.
 * ============================================================================ */
#include "pic.h"
#include "port.h"

void pic_init(void)
{
    /* ICW1: inizializzazione, mode 8086 (niente mode 8080). */
    outb(0x20, 0x11);
    outb(0xA0, 0x11);

    /* ICW2: offset dei vettori. Di default la IRQ0 del master è il vettore 8,
     * ma 0..31 sono riservati alle eccezioni del CPU: dobbiamo spostare.
     * Master → 0x20 (32), Slave → 0x28 (40). */
    outb(0x21, 0x20);
    outb(0xA1, 0x28);

    /* ICW3: chi è collegato a chi. Il master ha la slave sulla IRQ2 (bit 2),
     * la slave si dichiara come "cascata 2". */
    outb(0x21, 0x04);
    outb(0xA1, 0x02);

    /* ICW4: 8086 mode, normale EOI. */
    outb(0x21, 0x01);
    outb(0xA1, 0x01);

    /* OCW1: maschera TUTTO. Abiliteremo solo timer (IRQ0) e tastiera (IRQ1). */
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);
}

/* La maschera è attiva-basso: bit=1 significa "questa IRQ è bloccata". */
void pic_enable(u8 irq)
{
    if (irq < 8)
        outb(0x21, inb(0x21) & ~(1 << irq));
    else
        outb(0xA1, inb(0xA1) & ~(1 << (irq - 8)));
}

void pic_disable(u8 irq)
{
    if (irq < 8)
        outb(0x21, inb(0x21) | (1 << irq));
    else
        outb(0xA1, inb(0xA1) | (1 << (irq - 8)));
}

/* EOI = End Of Interrupt. Senza questo, il PIC non invia più nulla.
 * Attenzione: se l'IRQ viene dalla slave, va dato EOI a ENTRAMBI. */
void pic_eoi(u8 irq)
{
    if (irq >= 8) outb(0xA0, 0x20);
    outb(0x20, 0x20);
}
