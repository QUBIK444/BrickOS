/* link.ld — disposizione del kernel in memoria
 *
 * Il kernel è un flat binary: objcopy butta via l'ELF e lascia solo i byte.
 * Per questo l'indirizzo di link deve essere uguale a quello in cui stage2
 * ha caricato il file (0x20000). Se sbagli, il primo salto finisce nel vuoto.
 *
 * L'ordine delle sezioni è quello classico: codice, dati costanti, dati
 * inizializzati, BSS (zero all'avvio). Non serve un heap all'inizio.
 */
ENTRY(_start)

SECTIONS
{
    . = 0x20000;

    .text :   { *(.text*)   }
    .rodata : { *(.rodata*) }
    .data :   { *(.data*)   }
    .bss :    { _sbss = .; *(.bss*) *(COMMON); _ebss = .; }

    /DISCARD/ : { *(.comment) *(.note*) }
}

/* Oltre 0xA0000 la memoria non e' RAM: e' VGA/BIOS ROM. Un BSS che ci
 * arriva sembra funzionare ma perde silenziosamente le scritture. */
ASSERT(_ebss < 0xA0000, "BSS oltre la memoria convenzionale: riduci i nodi o sposta il kernel")
