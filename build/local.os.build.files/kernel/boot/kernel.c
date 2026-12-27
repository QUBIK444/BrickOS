/* ============================================================================
 * kernel.c — il cuore: inizializza i sottosistemi in ordine di dipendenza
 * ============================================================================
 * L'ordine NON è arbitrario:
 *   VGA      → serve per stampare gli errori di tutto il resto
 *   GDT      → il bootloader l'ha già installata, la reinstalliamo in modo
 *              che il kernel sia padrone delle proprie strutture
 *   IDT      → deve esserci prima di abilitare qualsiasi interrupt
 *   PIC      → inizializza e maschera tutto
 *   timer    → sblocca IRQ0
 *   tastiera → sblocca IRQ1
 *   ata      → driver PIO: legge/scrive i settori del disco
 *   fs       → carica l'albero dall'immagine in RAM
 *   shell    → loop principale
 *
 * Da qui in poi il CPU "è" il kernel: non esiste un processo utente, un
 * scheduler o una system call. Aggiungeremo quei livelli quando avremo il
 * paging (fase successiva).
 * ============================================================================ */

#include "types.h"
#include "vga.h"
#include "gdt.h"
#include "idt.h"
#include "pic.h"
#include "timer.h"
#include "keyboard.h"
#include "ata.h"
#include "fs.h"
#include "shell.h"

void kmain(void)
{
    vga_init();
    gdt_init();
    idt_init();
    pic_init();
    timer_init();
    keyboard_init();
    if (!ata_init()) kprintf("ATTENZIONE: disco ATA non pronto\n");
    fs_init();

    /* Abilita globalmente le interrupt: senza STI il flag IF resta 0 (il
     * bootloader lo ha azzerato con CLI) e il PIC non può mai consegnare
     * IRQ0/IRQ1, anche se la maschera è corretta. */
    __asm__ volatile ("sti");

    kprintf("BrickOS 0.1 | kernel a 0x%x | tick a 100 Hz | IRQ attive: 0,1\n",
            (u32)0x20000);

    shell_run();

    /* La shell non ritorna mai. Se un giorno lo facesse, fermiamo il CPU
     * invece di eseguire byte a caso oltre la fine del codice. */
    for (;;) __asm__ volatile ("hlt");
}
