# 12 - La mappa del kernel, cartella per cartella

Il kernel non è un file unico: è diviso in cartelle, una per area, come
l'albero dell'OS. Questa pagina dice **cosa c'è dentro**, **perché è in
quest'ordine** e **come si legge un file `.c`** anche se non hai mai
programmato. Le parole sconosciute sono spiegate in `00-parole-semplici.md`.

## 1. L'albero

```
kernel\
├── avvio\        start.asm, kernel.c
├── comune\       types.h, port.h, string.c, string.h
├── schermo\      vga.c, vga.h
├── memoria\      gdt.c, gdt.h
├── interrupt\    idt.c/.h, isr.c/.h, isr_stubs.asm, pic.c/.h, timer.c/.h
├── tastiera\     keyboard.c, keyboard.h
├── disco\        ata.c, ata.h
├── file\         fs.c, fs.h
├── shell\        shell.c, shell.h
├── link.ld       dice al linker che il kernel parte da 0x20000
└── kernel.bin    prodotto: i byte che finiscono nel disco
```

Dentro l'OS la stessa cartella si vede come `/kernel/...`: puoi leggerla con
`ls /kernel` e `cat /kernel/schermo/vga.c`.

### Cosa fa ogni area

| Cartella | File | In parole povere |
|---|---|---|
| `avvio\` | `start.asm` | il primo codice a 32 bit: prepara lo stack, azzera la memoria, chiama `kmain` |
| | `kernel.c` | accende i sottosistemi nell'ordine giusto e lancia la shell |
| `comune\` | `types.h` | nomi brevi per i numeri: `u8`, `u16`, `u32`, `u64` |
| | `port.h` | le due istruzioni per parlare con le porte I/O (`in`, `out`) |
| | `string.c/.h` | `strlen`, `strcmp`, `strcpy`... scritte a mano, senza libreria |
| `schermo\` | `vga.c/.h` | scrive caratteri e colori nella memoria video a `0xB8000`; contiene anche `kprintf` |
| `memoria\` | `gdt.c/.h` | descrittori di memoria (segmenti) per la protected mode |
| `interrupt\` | `idt.c/.h` | tabella dei 256 interrupt |
| | `isr.c/.h` | gestore comune: eccezioni della CPU e IRQ |
| | `isr_stubs.asm` | 256 piccoli trampolini, **generati** da `gen_isr.py` |
| | `pic.c/.h` | rimappa gli interrupt hardware |
| | `timer.c/.h` | clock a 100 Hz, usato da `uptime` |
| `tastiera\` | `keyboard.c/.h` | traduce i tasti in caratteri, gestisce il layout |
| `disco\` | `ata.c/.h` | legge e scrive settori con il metodo PIO |
| `file\` | `fs.c/.h` | albero dei file in RAM, caricamento e `dump` dell'immagine |
| `shell\` | `shell.c/.h` | prompt, parsing, tutti i comandi |

## 2. Perché l'ordine di avvio è quello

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

## 3. Dal sorgente al disco

```
kernel\schermo\vga.c  --gcc-->  vga.o
start.asm             --nasm->  start.o
                      --ld---->  kernel.elf   (tutti gli .o insieme)
                      --objcopy> kernel.bin  (solo i byte, senza simboli)
kernel.bin            --mkimage>  LBA 8-135 di disk.img
```

`link.ld` fissa l'indirizzo `0x20000`: ogni salto e ogni variabile vengono
scritti per quella posizione. Se cambi quell'indirizzo devi cambiare anche lo
stage2 che carica il kernel.

`isr_stubs.asm` non si modifica a mano: lo riscrive `gen_isr.py` a ogni build,
perché 256 trampolini scritti a mano sarebbero una fonte di errori.

## 4. Come si legge un file `.c` (senza sapere C)

Prendi `schermo/vga.h`, è corto:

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
spesso parte con:

```c
#include "vga.h"
#include "types.h"
```

cioè "prendi le dichiarazioni da questi file". Le cartelle del kernel sono
anche percorsi di include: per questo basta `"vga.h"` e non serve scrivere
`"schermo/vga.h"`.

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

## 5. Dove guardare per capire una cosa

| Domanda | File da aprire | Documento |
|---|---|---|
| come parte il PC? | `avvio/start.asm`, `tools/boot-tools/stage1.asm` | `02`, `03` |
| come parla la CPU con l'hardware? | `comune/port.h`, `disco/ata.c` | `03`, `07` |
| cosa succede quando premi un tasto? | `tastiera/keyboard.c`, `interrupt/isr.c` | `04`, `05` |
| come viene disegnato un carattere? | `schermo/vga.c` | `05` |
| come sono salvati i file? | `file/fs.c` | `07`, `09` |
| come funziona un comando? | `shell/shell.c` | `06` |
| cosa finisce nel disco? | `include.txt`, `mkimage.py` | `10`, `11` |

## 6. Aggiungere un file al kernel

1. scegli l'area giusta (per esempio `schermo/`);
2. crea `nome.c` e, se serve, `nome.h`;
3. aggiungi `nome` alla lista `$sources` in `build.ps1` e alla lista
   `C_SRCS` nel `Makefile`;
4. se il file sta in una cartella nuova, aggiungila anche a `$dirs` /
   `KERNEL_DIRS` (diventa un percorso di include);
5. Build: il resto lo fanno `gen_isr.py`, `ld` e `mkimage.py`.

Non serve modificare `include.txt`: la cartella `kernel` viene copiata
ricorsivamente, quindi i nuovi file entrano nell'OS da soli.

## 7. Cosa non troverai (ed è voluto)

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
