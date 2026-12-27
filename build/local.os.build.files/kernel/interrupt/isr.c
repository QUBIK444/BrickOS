/* ============================================================================
 * interrupt/isr.c - gestore comune di eccezioni e IRQ
 * ============================================================================
 * isr_handler() riceve la struct registers_t costruita dagli stub assembly.
 *   - vettori 32..47: IRQ hardware. Manda EOI al PIC e smista a timer_tick()
 *     (IRQ0) o keyboard_irq() (IRQ1).
 *   - vettori 0..31: eccezioni della CPU (errori). Stampa nome, error code,
 *     EIP, CS, EFLAGS e ferma la CPU: non c'e' nessun processo a cui tornare.
 *   - vettori >=48: interrupt software, ignorati (verranno usati per syscall).
 * Richiede: interrupt/pic.h, interrupt/timer.h, keyboard/keyboard.h,
 * video/vga.h. Dichiarazioni: interrupt/isr.h.
 * ============================================================================ */
#include "isr.h"
#include "pic.h"
#include "timer.h"
#include "keyboard.h"
#include "vga.h"

/* Le prime 32 entry sono riservate dal CPU: sono eccezioni (errori), non
 * interrupt hardware. Conoscerle è la base del debug di un kernel. */
static const char *exceptions[32] = {
    "Divide by zero", "Debug", "NMI", "Breakpoint",
    "Overflow", "Bound range", "Invalid opcode", "FPU missing",
    "Double fault", "Coprocessor segment overrun", "Invalid TSS",
    "Segment not present", "Stack fault", "General protection",
    "Page fault", "Reserved", "Alignment check", "Machine check",
    "SIMD", "Reserved", "Reserved", "Reserved", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved"
};

void isr_handler(registers_t *r)
{
    /* 32..47 sono IRQ hardware: 32+0 = timer, 32+1 = tastiera, ...
     * 48+ sono interrupt software (più avanti useremo 0x80 per le syscall):
     * non devono assolutamente ricevere EOI dal PIC. */
    if (r->int_no >= 32 && r->int_no < 48) {
        pic_eoi((u8)(r->int_no - 32));
        if (r->int_no == 32) timer_tick();
        else if (r->int_no == 33) keyboard_irq();
        return;
    }
    if (r->int_no >= 48) return;

    vga_setcolor(0x0F, 0x04);
    kprintf("\n*** ECCEZIONE %d: %s ***\n", r->int_no, exceptions[r->int_no]);
    kprintf("err_code=0x%x  EIP=0x%x  CS=0x%x  EFLAGS=0x%x\n",
            r->err_code, r->eip, r->cs, r->eflags);
    kprintf("La CPU e' fermata. Riavvia QEMU.\n");

    /* Non c'è nessuno a cui "ritornare": un'eccezione non recuperata
     * in ring 0 è un errore fatale. Fermiamo qui. */
    for (;;) __asm__ volatile ("hlt");
}
