# 00 - Parole semplici per capire BrickOS

Questo documento non spiega il codice: spiega le parole che trovi negli altri
documenti. Se una frase ti sembra cinese, cerca qui il termine. Niente
prerequisiti: si parte da zero.

## 1. Programma, codice, compilatore

| Parola | In una frase | Analogia |
|---|---|---|
| **programma** | una lista di istruzioni che il computer esegue | una ricetta |
| **codice sorgente** | il programma scritto in un linguaggio leggibile, in un file `.c` o `.asm` | la ricetta scritta in italiano |
| **C** | un linguaggio di programmazione vecchio e essenziale, usato per i kernel | l'italiano semplice delle ricette |
| **assembly** | il linguaggio più vicino alla CPU, una riga = un'istruzione | scrivere la ricetta passo per passo, senza abbreviazioni |
| **compilatore** | il programma che traduce il codice sorgente in istruzioni per la CPU | il cuoco che legge la ricetta e cucina |
| **compilare** | eseguire il compilatore su un sorgente | cucinare la ricetta |
| **NASA** | qui non c'entra: se leggi "NASM" è l'assemblatore, cioè il compilatore dell'assembly | — |
| **libreria** | codice già pronto che si può usare | ingredienti comprati |
| **`-ffreestanding`** | "non usare librerie del sistema": il kernel deve bastare a sé stesso | cucinare senza supermercato |

Un file `.c` è testo. Da solo non parte: va compilato in un file `.o`
(oggetto) e poi collegato agli altri in un `.elf` o `.bin`.

## 2. Sistema operativo, kernel, bootloader

| Parola | In una frase |
|---|---|
| **sistema operativo** | il programma che fa da ponte tra l'hardware e i programmi |
| **kernel** | il cuore del sistema operativo: gestisce memoria, dispositivi, file |
| **bootloader** | il primo codice che parte all'accensione e carica il kernel |
| **stage1** | il primo settore del disco (512 byte): carica lo stage2 |
| **stage2** | il piccolo programma che accende la modalità a 32 bit e carica il kernel |
| **shell** | la riga di comando: scrivi `ls`, il sistema risponde |
| **driver** | il pezzo di kernel che sa parlare con un dispositivo (schermo, tastiera, disco) |
| **filesystem** | il modo in cui il sistema organizza file e cartelle |
| **VFS** | "filesystem virtuale": l'albero di file che il kernel tiene in memoria |

BrickOS non ha processi utente: dopo l'avvio il kernel **è** il programma in
esecuzione, e chiama la shell. Per questo è piccolo e leggibile.

## 3. CPU, memoria, bit

| Parola | In una frase |
|---|---|
| **CPU** | il processore: esegue le istruzioni |
| **32 bit** | la CPU lavora con numeri e indirizzi larghi 32 bit (4 GB di spazio) |
| **registro** | una casella piccolissima dentro la CPU, più veloce della RAM |
| **RAM** | la memoria di lavoro: veloce, ma si svuota quando spegni |
| **indirizzo** | il numero di una cella di memoria, come il numero civico |
| **bit** | un'informazione che vale 0 o 1 |
| **byte** | 8 bit: un numero da 0 a 255, oppure un carattere |
| **KiB / MiB** | 1 KiB = 1024 byte; 1 MiB = 1024 KiB |

Il kernel di BrickOS viene caricato all'indirizzo `0x20000` (128 KiB) e usa la
memoria bassa del PC. Non c'è ancora la memoria virtuale: ogni indirizzo è
quello fisico.

## 4. Ring (anelli di protezione): la parola che spaventa

Le CPU x86 hanno livelli di privilegio chiamati **ring**, da 0 a 3:

```
ring 0  ->  tutto permesso: istruzioni privilegiate, memoria, hardware
ring 3  ->  poco permesso: è dove girano i normali programmi
```

L'immagine: un palazzo con quattro piani. Al piano 0 abitano i padroni
(kernel), al piano 3 gli ospiti (programmi). Un ospite non può entrare al
piano 0 senza permesso; il kernel invece può tutto.

- BrickOS gira **solo in ring 0**. Non esistono programmi utente, quindi non
  esistono system call né passaggi di anello.
- **protected mode** è la modalità a 32 bit in cui i ring hanno senso. Il
  bootloader la accende prima di saltare al kernel.
- **GDT** (Global Descriptor Table) è la tabella che descrive i segmenti di
  memoria e i loro privilegi. Senza GDT la protected mode non funziona.

Quando leggerai "ring 0" sappi solo questo: il kernel ha tutti i permessi, e
non c'è ancora nessun altro livello.

## 5. Interrupt: il campanello

| Parola | In una frase |
|---|---|
| **interrupt** | un segnale che interrompe il lavoro della CPU per fare altro subito |
| **IRQ** | un interrupt che arriva dall'hardware (tastiera, timer, disco) |
| **IDT** | la tabella che dice alla CPU dove andare per ogni interrupt |
| **ISR** | la funzione che gestisce un interrupt |
| **PIC** | il chip che smista gli interrupt hardware alla CPU |
| **timer** | un orologio interno che genera un interrupt 100 volte al secondo |

Analogia: stai leggendo, suona il campanello. Lasci il segnalibro (la CPU
salva lo stato), vai alla porta (la ISR), torni e riprendi da dove eri. La
tastiera usa questo meccanismo: ogni tasto premuto è un campanello.

## 6. Disco, settori, immagini

| Parola | In una frase |
|---|---|
| **disco** | qui è un file: `disk.img`, 8 MiB di byte in fila |
| **settore** | 512 byte consecutivi del disco |
| **LBA** | il numero del settore: LBA 0 è il primo, LBA 136 il 137-esimo |
| **raw** | il file è il disco, senza conversioni né formati intermedi |
| **immagine** | la copia esatta del contenuto di un disco in un file |
| **MBR** | il primo settore, quello che il BIOS esegue all'accensione |
| **`OSIMAGE1`** | la scritta che identifica l'area dati di BrickOS a LBA 136 |
| **`dump`** | il comando che riscrive l'albero in RAM dentro `disk.img` |
| **`mount` / `umount`** | rileggere l'immagine dal disco / staccarla |

Qui non ci sono partizioni vere, inode, bitmap o journal: l'area dati è una
fila di voci "tipo, lunghezza, nome, contenuto". `11-albero-e-bit.md` la
mostra byte per byte.

## 7. File e cartelle del progetto

| Estensione | Cosa è |
|---|---|
| `.c` | codice sorgente C |
| `.h` | *header*: dichiarazioni condivise tra più `.c` |
| `.asm` | codice assembly (NASM) |
| `.o` | oggetto: un `.c` già compilato, non ancora collegato |
| `.elf` | eseguibile con informazioni per il linker |
| `.bin` | byte puri, quelli che finiscono nel disco |
| `.ps1` | script PowerShell per Windows |
| `.py` | script Python |
| `Makefile` | elenco di regole di compilazione per Linux/WSL |
| `.img` | immagine disco |

**`#include "vga.h"`** significa "prendi le dichiarazioni scritte in quel file".
Il compilatore non sa dove sta: la build gli dice le cartelle da cercare
(`-I`), e per questo nel codice basta il nome del file.

## 7 bis. Comandi, rami e pacchetti

| Parola | In una frase | Analogia |
|---|---|---|
| **comando** | una parola fissa che la shell capisce, per esempio `files remove 1.txt` | un ordine dato al computer |
| **ramo** | un gruppo di comandi (`files`, `system`, `disk`, ...) | un reparto di un negozio |
| **radice delle sottoshell** | il punto di partenza della shell: `help` elenca i rami e non esegue comandi | l'atrio da cui si sceglie il reparto |
| **sottoshell** | il prompt che si apre entrando in un ramo, per esempio `files> ` | essere entrati nel reparto |
| **alias** | un altro nome per lo stesso comando: `remove` e `rm` fanno la stessa cosa | due modi di chiedere la stessa cosa |
| **`/config/shellcmd`** | il registro che decide quali comandi esistono | l'elenco ufficiale dei reparti |
| **pacchetto** | una cartella con un file `INSTALL`, cioè la procedura per installarlo | una confezione con le istruzioni di montaggio |
| **`INSTALLSCRIPT`** | il linguaggio del file `INSTALL`, eseguito da `run <file>` | la ricetta che la shell legge da sola |

I nomi dei comandi sono fissi e non si traducono: cambiando lingua cambiano
solo i messaggi, e `set language` salva la scelta per il riavvio successivo.
Con `set default subshell <ramo|none>` si sceglie il reparto da aprire
automaticamente. `13-installscript.md` spiega il formato di `INSTALLSCRIPT`.

## 8. Emulatore e strumenti

| Parola | In una frase |
|---|---|
| **QEMU** | un programma che simula un PC: avvia `disk.img` come un PC vero |
| **BIOS** | il firmware del PC simulato: legge il primo settore e parte |
| **PowerShell** | la finestra dei comandi di Windows |
| **Python** | linguaggio usato dagli script `mkimage.py` e `gen_isr.py` |
| **NASM** | l'assemblatore: trasforma `.asm` in `.o` |
| **i686-elf-gcc** | il compilatore C che produce codice a 32 bit per il kernel |
| **winget** | l'installatore di programmi di Windows, usato da Setup |

## 9. Le tre frasi da ricordare

1. Il **kernel** è il programma principale; la **shell** è la sua interfaccia.
2. Tutto gira in **ring 0**: non ci sono ancora programmi utente.
3. `disk.img` è un disco **raw** da 8 MiB; `dump` è l'unico modo per
   scriverci i file creati nella shell.

Se una parola non è qui, cerca il documento numerato che la usa: ogni testo
spiega "cosa cambia" e "cosa richiede" prima dei dettagli.
