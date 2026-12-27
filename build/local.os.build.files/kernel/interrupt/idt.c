/* ============================================================================
 * interrupt/idt.c - Interrupt Descriptor Table (256 vettori)
 * ============================================================================
 * Riempie 256 gate da 32 bit con gli indirizzi generati in
 * interrupt/isr_stubs.asm (isr_table[]) e carica la tabella con LIDT.
 * Il flag 0x8E = gate di interrupt presente: il CPU maschera automaticamente
 * ulteriori interrupt fino a IRET, quindi i gestori non devono fare cli/sti.
 * Richiede: interrupt/isr.h, common/types.h. Dichiarazioni: interrupt/idt.h.
 * Chiamata da: boot/kernel.c, prima di abilitare il PIC e lo STI.
 * ============================================================================ */
#include "idt.h"
#include "isr.h"

typedef struct {
    u16 offset_low;
    u16 selector;
    u8  zero;
    u8  type_attr;
    u16 offset_high;
} __attribute__((packed)) idt_entry_t;

typedef struct {
    u16 limit;
    u32 base;
} __attribute__((packed)) idtr_t;

static idt_entry_t idt[256];
static idtr_t idtr;

static void set_gate(int n, u32 handler, u16 selector, u8 flags)
{
    idt[n].offset_low  = (u16)(handler & 0xFFFF);
    idt[n].selector    = selector;
    idt[n].zero        = 0;
    idt[n].type_attr   = flags;
    idt[n].offset_high = (u16)(handler >> 16);
}

void idt_init(void)
{
    for (int i = 0; i < 256; i++) {
        /* 0x8E = presente (bit 7) + interrupt gate 32 bit (0x0E).
         * Un interrupt gate disabilita automaticamente ulteriori IRQ fino a
         * IRET: ci evita di dover mettere cli/sti nei gestori. */
        set_gate(i, isr_table[i], 0x08, 0x8E);
    }
    idtr.limit = (u16)(sizeof(idt) - 1);
    idtr.base  = (u32)&idt;
    __asm__ volatile ("lidt %0" : : "m"(idtr));
}
