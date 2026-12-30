# 12 - La mappa del kernel, cartella per cartella e file per file

Il kernel non è un file unico: è diviso in nove cartelle, una per area, con
nomi inglesi brevi. Questa pagina dice **cosa c'è dentro ogni file**, **perché
è in quest'ordine** e **come si legge un file `.c`** anche se non hai mai
programmato. Le parole sconosciute sono spiegate in `00-parole-semplici.md`.

**Cosa cambia rispetto alle versioni precedenti:** le cartelle si chiamano
`boot`, `common`, `video`, `memory`, `interrupt`, `keyboard`, `disk`,
`filesystem`, `shell` e ogni file di codice porta in testa un commento con
ruolo, interfaccia, dipendenze e limiti.

**Cosa richiede:** se apri un sorgente o una vecchia guida, usa i nomi nuovi;
gli `#include` dentro i `.c` restano senza prefisso di cartella, perché ogni
area è un percorso di include (`-I`).

## 1. L'albero

```
kernel\
├── boot\          start.asm, kernel.c
├── common\        types.h, port.h, string.c, string.h
├── video\         vga.c, vga.h
├── memory\        gdt.c, gdt.h
├── interrupt\     idt.c/.h, isr.c/.h, isr_stubs.asm, pic.c/.h, timer.c/.h
├── keyboard\      keyboard.c, keyboard.h
├── disk\          ata.c, ata.h
├── filesystem\    fs.c, fs.h
├── shell\         shell.c, shell.h
├── link.ld        dice al linker che il kernel parte da 0x20000
└── kernel.bin     prodotto: i byte che finiscono nel disco
```

Dentro l'OS la stessa cartella si vede come `/kernel/...`: puoi leggerla con
`ls /kernel` e `cat /kernel/video/vga.c`.

## 2. Ogni file, uno per uno

| Cartella | File | Ruolo, interfaccia, dipendenze, limiti |
|---|---|---|
| `boot\` | `start.asm` | primo codice a 32 bit (NASM): stack a `0x130000`, azzera il BSS `_sbss.._ebss`, chiama `kmain`. Nessuna dipendenza. |
| | `kernel.c` | `kmain()`: accende i sottosistemi in ordine e chiama `shell_run()`. Include tutti gli header delle aree; dopo `sti` non torna più indietro. |
| `common\` | `types.h` | nomi brevi per i numeri (`u8`, `u16`, `u32`, `u64`) e `NULL`. Solo typedef, nessuna funzione. |
| | `port.h` | `inb`/`outb` inline assembly per le porte I/O (`0x00..0xFFFF`). Base di VGA, PIC, PIT, ATA e tastiera. |
| | `string.c`, `string.h` | `memcpy`, `memset`, `memcmp`, `strlen`, `strcmp`, `strncmp`, `strcpy`. Nessuna libc (`-ffreestanding`), nessuna allocazione. |
| `video\` | `vga.c`, `vga.h` | schermo testuale 80×25 a `0xB8000`, cursore via CRTC `0x3D4/0x3D5`, `vga_init`, `vga_putc`, `vga_setcolor`, `kprintf` (printf senza libc). Dipende da `port.h`, `types.h`. |
| `memory\` | `gdt.c`, `gdt.h` | `gdt_init()`: tre descrittori (nulla, codice, dati) a 4 GiB e `LGDT`. Lo stage2 ha già caricato i selettori `0x08`/`0x10`. Nessun paging. |
| `interrupt\` | `idt.c`, `idt.h` | `idt_init()`: 256 gate a 32 bit con `0x8E` (presente + interrupt gate) e `LIDT`. Dipende da `isr.h` (`isr_table[]`). |
| | `isr.c`, `isr.h` | `isr_handler()` e `registers_t`: IRQ 0/1 a `timer_tick()`/`keyboard_irq()` con EOI al PIC; eccezioni stampate con EIP/CS/EFLAGS e `hlt`; interrupt software ignorate. |
| | `isr_stubs.asm` | **generato** da `gen_isr.py`: 256 trampolini che salvano i registri e saltano a `isr_handler`; 7 eccezioni hanno error code. Non modificarlo a mano. |
| | `pic.c`, `pic.h` | `pic_init()` rimappa IRQ→32..47, `pic_enable(mask)`, `pic_disable()`, `pic_eoi(irq)`. Porte `0x20/0x21` e `0xA0/0xA1`. |
| | `timer.c`, `timer.h` | PIT 8253/8254 a 100 Hz (divisore `1193180/100`), `timer_tick()`, `timer_ticks()`, `timer_uptime_ms()`. Un contatore `volatile`, solo IRQ0 scrive. |
| `keyboard\` | `keyboard.c`, `keyboard.h` | IRQ1 da porta `0x60`, tabelle US (caricabili da `.kb`), Shift, ring buffer; `kb_getc()`, `kgetline()` con echo/backspace, `kb_load()`. Deposita `active_kb_file`. |
| `disk\` | `ata.c`, `ata.h` | ATA PIO LBA28 sulle porte `0x1F0..0x1F7`, `ata_init()`, `ata_read_sector(lba, buf)`, `ata_write_sector(lba, buf)`: 512 byte per chiamata, polling con timeout, niente DMA/IRQ14. |
| `filesystem\` | `fs.c`, `fs.h` | VFS in RAM: `MAX_NODES=160`, arena `FS_ARENA_SIZE=393216`, `FS_FILE_MAX=65536`, `FS_NAME_MAX=32`. `fs_load_image()` e `fs_dump_image()` gestiscono `OSIMAGE1` da LBA 136; `fs_minimal_tree()` è l'albero di emergenza. Le modifiche restano in RAM fino a `dump`. |
| `shell\` | `shell.c`, `shell.h` | REPL ad **albero di comandi** letto da `/config/shellcmd`: parte dalla radice delle sottoshell, `help` le elenca, `set default subshell` e `set language` salvano le preferenze in `/config` e nell'immagine; sottoshell (`files>`, `system>`, ...), alias, `system memory read`, interprete `INSTALLSCRIPT` (`run <file>`). Righe da 256 byte, 8 token, nessun heap né processi; buffer di configurazione in BSS (`SHELL_CFG_MAX=8192`). |

## 3. Perché l'ordine di avvio è quello

`kernel.c` chiama le inizializzazioni in quest'ordine:

```
vga -> gdt -> idt -> pic -> timer -> keyboard -> ata -> fs -> shell
```

Non è casuale:

1. **vga** serve subito, per stampare anche gli errori degli altri;
2. **gdt** rende il kernel padrone dei propri segmenti;
3. **idt** deve esistere prima di abilitare qualsiasi interrupt;
4. **pic** configura chi può interrompere;
5. **timer** e **keyboard** sbloccano le due IRQ che servono (0 e 1);
6. **ata** trova il disco;
7. **fs** legge l'immagine e costruisce l'albero in RAM;
8. **shell** è il loop finale: da qui in poi comandi tu.

Alla fine `kmain` esegue `sti`, cioè "accetta le interrupt". Senza `sti` il
campanello suona ma nessuno apre la porta.

## 4. Dal sorgente al disco

```
kernel\video\vga.c  --gcc-->  vga.o
start.asm             --nasm->  start.o
                      --ld---->  kernel.elf   (tutti gli .o insieme)
                      --objcopy> kernel.bin  (solo i byte, senza simboli)
kernel.bin            --mkimage>  LBA 8-135 di disk.img
```

`link.ld` fissa l'indirizzo `0x20000`: ogni salto e ogni variabile vengono
scritti per quella posizione, e verifica `ASSERT(_ebss < 0xA0000)`. Se cambi
quell'indirizzo devi cambiare anche lo stage2 che carica il kernel.

Gli script dell'host, documentati anch'essi in testa al file:

| File (in `build/local.os.build.tools`) | Ruolo |
|---|---|
| `build.ps1` | compila stage1/stage2, genera `isr_stubs.asm`, compila le 12 unità C, fa link e objcopy, chiama `mkimage.py` |
| `toolpaths.ps1` | trova nasm, toolchain i686-elf, QEMU e Python (anche nel PATH e in ricorsivo) |
| `gen_isr.py` | genera `kernel/interrupt/isr_stubs.asm` (256 stub) |
| `mkimage.py` | costruisce `disk.img`: MBR, stage2, kernel, `OSIMAGE1`; ricopia i limiti VFS |
| `diskfiles.py` | `list`, `diff`, `export` di `/files` dentro `disk.img`, senza avviare QEMU |
| `Makefile` | variante Linux/WSL degli stessi passi |

I sorgenti del bootloader (`tools/boot-tools/stage1.asm` e `stage2.asm`) hanno
intestazioni con ruolo, porte BIOS usate e limiti di spazio (512 byte per
stage1, 8 settori per stage2).

## 5. Come si legge un file `.c` (senza sapere C)

Prendi `video/vga.h`, è corto:

```c
void vga_init(void);
void vga_print(const char *s);
```

- `void` = "non restituisce niente";
- `vga_init` = il nome della funzione;
- `(void)` = "non riceve argomenti";
- `const char *s` = "riceve un testo"; `*` significa "punta a", cioè "la
  posizione in memoria di";
- il `;` chiude la dichiarazione.

Un `.h` (header) è la **lista delle cose disponibili**: chi vuole usare
`vga_print` include `vga.h`. Un `.c` contiene il **corpo** delle funzioni e
spesso parte con un'intestazione come:

```c
/* ============================================================================
 * video/vga.c - schermo testuale 80x25 e printf del kernel (kprintf)
 * ... ruolo, interfaccia, dipendenze, limiti ...
 * ============================================================================ */
#include "vga.h"
#include "types.h"
```

Le cartelle del kernel sono anche percorsi di include: per questo basta
`"vga.h"` e non serve scrivere `"video/vga.h"`.

Nel corpo trovi:

| Forma | Significato |
|---|---|
| `static` | visibile solo dentro quel file |
| `if (...) { ... }` | se la condizione è vera, esegui il blocco |
| `for (...) { ... }` | ripeti il blocco |
| `while (...) { ... }` | ripeti finché la condizione è vera |
| `return x;` | restituisci `x` a chi ha chiamato |
| `/* ... */` o `//` | commento: spiegazione, non codice |
| `u32 x = 0;` | una variabile di 32 bit chiamata `x`, che parte da 0 |

Non ci sono `malloc`, `printf` di sistema, thread o processi: tutto è scritto
a mano e gira nello stesso spazio di memoria.

## 6. Dove guardare per capire una cosa

| Domanda | File da aprire | Documento |
|---|---|---|
| come parte il PC? | `boot/start.asm`, `tools/boot-tools/stage1.asm` | `02`, `03` |
| come parla la CPU con l'hardware? | `common/port.h`, `disk/ata.c` | `03`, `07` |
| cosa succede quando premi un tasto? | `keyboard/keyboard.c`, `interrupt/isr.c` | `04`, `05` |
| come viene disegnato un carattere? | `video/vga.c` | `05` |
| come sono salvati i file? | `filesystem/fs.c` | `07`, `09` |
| come funziona un comando? | `shell/shell.c`, `/config/shellcmd` | `06` |
| come funziona un `INSTALL`? | `shell/shell.c`, `/packages/esempio/INSTALL` | `13` |
| cosa finisce nel disco? | `include.txt`, `mkimage.py` | `10`, `11` |

## 7. Aggiungere un file al kernel

1. scegli l'area giusta (per esempio `video/`);
2. crea `nome.c` e, se serve, `nome.h`, con l'intestazione documentale;
3. aggiungi `nome` alla lista `$sources` in `build.ps1` e alla lista
   `C_SRCS` nel `Makefile`;
4. se il file sta in una cartella nuova, aggiungila anche a `$dirs` /
   `KERNEL_DIRS` (diventa un percorso di include);
5. Build: il resto lo fanno `gen_isr.py`, `ld` e `mkimage.py`.

Non serve modificare `include.txt`: la cartella `kernel` viene copiata
ricorsivamente, quindi i nuovi file entrano nell'OS da soli.

## 8. Cosa non troverai (ed è voluto)

| Non c'è | Perché |
|---|---|
| processi e scheduler | il kernel e la shell sono un programma solo |
| system call | senza programmi utente non servono |
| memoria virtuale / paging | gli indirizzi sono fisici |
| `malloc` / `free` | l'arena dei file è fissa e dichiarata |
| rete | servirebbe un driver e uno stack TCP/IP |
| più anelli (ring 1-3) | tutto gira in ring 0, come spiegato in `00` |

Questi tagli sono la ragione per cui il kernel sta in poche migliaia di righe
e si può leggere tutto.
