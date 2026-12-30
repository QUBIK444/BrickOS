# 11 - L'albero del sistema e il disco bit per bit

Questo documento è la mappa completa: prima ogni cartella e ogni file, poi
`disk.img` dall'inizio alla fine, con i numeri esatti. Non serve saper
programmare: serve solo la pazienza di leggere una tabella.

## 0. Tre parole prima di cominciare

- **bit**: la più piccola informazione possibile. Vale `0` oppure `1`.
- **byte**: 8 bit vicini. Un byte può rappresentare un numero da 0 a 255,
  oppure una lettera, oppure un pezzo di istruzione.
- **settore**: 512 byte. Il disco è una fila di settori numerati da 0. Quel
  numero si chiama **LBA** (Logical Block Address). Il settore 0 è il primo,
  il settore 1 il secondo, e così via.

`disk.img` è esattamente 8 MiB:

```
8 x 1024 x 1024 = 8.388.608 byte
8.388.608 / 512 = 16.384 settori (LBA da 0 a 16.383)
```

Per trovare un byte dentro il file: `offset = LBA x 512`. Per esempio il
settore 136 comincia al byte `136 x 512 = 69.632`.

## 1. L'albero sul PC (la fabbrica)

```
BrickOS\
├── brickos.ps1                 il menu: setup, build, run, /files
├── disk.img                    il disco prodotto (8 MiB)
└── build\
    ├── local.os.build.files\             tutto ciò che entra nell'OS
    └── local.os.build.tools\         gli script che lo costruiscono
```

### 1.1 `brickos.ps1`

L'unico file da lanciare. Non compila niente da solo: chiama gli script in
`build\local.os.build.tools`. Offre cinque azioni: installare gli strumenti
mancanti, compilare, avviare, fare entrambe, confrontare `/files`.

### 1.2 `disk.img`

Il disco finito. Lo produce `mkimage.py`. QEMU lo apre in formato **raw**:
nessuna conversione, nessun `.qcow2`.

### 1.3 `build\local.os.build.files\`

Questa cartella è il contenuto dell'OS. Ogni sottocartella diventa una
cartella dentro BrickOS con lo stesso nome.

#### `include.txt`

La lista di cosa copiare, una riga per cartella:

```
kernel              -> /kernel
@tools/boot-tools   -> /tools/boot-tools (solo la cartella, vuota)
tools/shell-tools   -> /tools/shell-tools
files               -> /files
docs                -> /docs
hardware            -> /hardware
config              -> /config
```

La `@` significa "crea solo la cartella, non copiarne il contenuto". Le righe
che cominciano con `#` sono commenti. Una cartella elencata qui e assente dal
disco ferma la build con un errore chiaro.

#### `kernel\`

Il programma principale e i suoi sorgenti, divisi per area:

| Cartella | File | Cosa è |
|---|---|---|
| `boot\` | `start.asm` | il primo codice a 32 bit: stack, azzeramento, chiamata a `kmain` |
| | `kernel.c` | accende i sottosistemi e chiama la shell |
| `common\` | `types.h`, `port.h` | tipi brevi (`u8`, `u32`) e accesso alle porte I/O |
| | `string.c` / `.h` | funzioni di testo minime (`strcmp`, `strlen`, ...) |
| `video\` | `vga.c` / `vga.h` | scrive caratteri e colori nella memoria video |
| `memory\` | `gdt.c` / `.h` | descrittori di memoria (segmenti) |
| `interrupt\` | `idt.c` / `.h` | tabella degli interrupt |
| | `isr.c` / `.h` | gestore comune delle eccezioni |
| | `isr_stubs.asm` | 256 stub di interrupt (generato, non modificare a mano) |
| | `pic.c` / `.h` | rimappa gli interrupt hardware |
| | `timer.c` / `.h` | conta i colpi di clock (100 Hz) |
| `keyboard\` | `keyboard.c` / `.h` | traduce i tasti in caratteri |
| `disk\` | `ata.c` / `.h` | legge e scrive settori sul disco |
| `filesystem\` | `fs.c` / `fs.h` | albero dei file in RAM + caricamento/salvataggio immagine |
| `shell\` | `shell.c` / `shell.h` | albero dei comandi, sottoshell e `INSTALLSCRIPT` |
| radice | `link.ld` | dice al linker che il kernel parte da `0x20000` |
| | `LEGGIMI.txt` | mappa rapida delle cartelle |
| | `kernel.elf`, `kernel.bin` | prodotti della compilazione (restano fuori dall'albero) |

I file `.o` e `.elf` restano nella fabbrica: `mkimage.py` li salta. `kernel.bin`
non viene copiato in `/kernel` perché è già nei settori 8-135: duplicarlo
occuperebbe 33 KiB dell'arena in RAM senza aggiungere nulla.

#### `tools\boot-tools\`

| File | Cosa è |
|---|---|
| `stage1.asm` | il codice del primo settore (MBR) |
| `stage1.bin` | 512 byte esatti, con firma `55 AA` |
| `stage2.asm` | il ponte tra real mode e protected mode |
| `stage2.bin` | 350 byte, caricato al settore 1 |

#### `tools\shell-tools\`

Una dichiarazione per comando e per ramo: `ls`, `cd`, `cat`, `pwd`, `mkdir`,
`rm`, `cp`, `mv`, `echo`, `clear`, `help`, `touch`, `vi`, `mount`, `umount`,
`df`, `dump`, `set`, `reboot`, `uptime`, `ver`, `run`, `exit`, più i file dei
rami (`files`, `system`, `memory`, ...) e i nuovi comandi (`mem-read`,
`mem-info`, `color`, `commands`). Ogni file contiene una riga di descrizione
che `help` mostra. Se una chiave è in `/config/shellcmd` ma il file qui manca,
la chiave non esiste.

#### `files\`

La cartella personale predefinita. Oggi contiene solo `motd`, il messaggio del
giorno. È la copia che finisce in `/files` a ogni Build, se scegli di non
conservare quella vecchia.

#### `docs\`

Questi documenti (`00`-`13`), `GUIDA.md`, `COSA_CE.md` e `README.txt`.
Sono dentro l'OS: si leggono con `cat /docs/...`.

#### `hardware\`

Righe descrittive, non driver: `video`, `keyboard`, `timer` e
`disks\disk1.part1`. Il disco sull'host si chiama `disk1.part1` perché Windows
vieta i due punti; dentro l'OS diventa `hw:disk1.part1`.

#### `config\`

| File | Cosa contiene |
|---|---|
| `shellcmd` | il registro autoritativo: chiave puntata = percorso della dichiarazione |
| `default-language`, `default-subshell` | lingua e sottoshell aperti all'avvio (salvati da `set`) |
| `config-assets\languages\it_IT.lng` | messaggi in italiano |
| `config-assets\languages\en_GB.lng`, `en_US.lng` | messaggi in inglese |
| `config-assets\kblayout\it.kb`, `uk.kb`, `us.kb` | mappe della tastiera |

`set language it_IT` salva la lingua in `default-language` e la mantiene dopo
il riavvio; `set default subshell files` (oppure `none`) salva la sottoshell
predefinita. `set kb it` cambia solo i tasti: i nomi dei comandi non si
traducono mai.

### 1.4 `build\local.os.build.tools\`

| File | Cosa fa |
|---|---|
| `build.ps1` | compila bootloader e kernel, poi chiama `mkimage.py` |
| `toolpaths.ps1` | cerca nasm, gcc, ld, objcopy, QEMU e Python |
| `mkimage.py` | crea `disk.img` da zero seguendo `include.txt` |
| `diskfiles.py` | legge `/files` dentro l'immagine: `list`, `diff`, `export` |
| `gen_isr.py` | genera `kernel\interrupt\isr_stubs.asm` con 256 stub |
| `Makefile` | la stessa build su Linux/WSL |

## 2. L'albero dentro l'OS (il risultato)

```
/                          radice
├── kernel\                sorgenti divisi per area (kernel.bin sta nei settori 8-135)
│   ├── boot\  common\  video\  memory\  interrupt\
│   └── keyboard\  disk\  filesystem\  shell\
├── tools\
│   ├── boot-tools\        vuota, per il futuro caricatore
│   └── shell-tools\       una dichiarazione per comando e per ramo
├── files\                 i tuoi file
├── docs\                  i documenti 00-13 + GUIDA, COSA_CE, README
├── hardware\              video, keyboard, timer, disks/hw:disk1.part1
├── config\                shellcmd, languages\, kblayout\
└── packages\              esempi di pacchetti con file INSTALL (INSTALLSCRIPT)
```

Le due cartelle non sono uguali: `local.os.build.files\` è l'host, `/` è ciò che il
kernel vede in RAM dopo aver letto l'immagine. Il ponte è `include.txt`.

## 3. `disk.img` dall'alto

| Zona | LBA | Byte (offset) | Dimensione | Contenuto |
|---|---|---|---|---|
| MBR / stage1 | 0 | 0 - 511 | 512 byte | codice di avvio + tabella + firma |
| stage2 | 1 - 7 | 512 - 4.095 | 3.584 byte | 350 usati, il resto zero |
| kernel | 8 - 135 | 4.096 - 69.631 | 65.536 byte | 26.784 usati, il resto zero |
| dati | 136 - 16.383 | 69.632 - 8.388.607 | 8.318.976 byte | magica `OSIMAGE1` + voci |

Le zone sono consecutive e non si sovrappongono. `mkimage.py` scrive prima i
tre binari, poi l'elenco dei file, e lascia zero tutto il resto.

## 4. LBA 0: i 512 byte che il BIOS esegue

Il BIOS, appena acceso il PC, legge il settore 0 e lo copia in memoria a
`0x7C00`, poi salta lì. Se gli ultimi due byte non sono `55 AA`, si rifiuta di
avviare.

| Offset nel settore | Byte | Cosa c'è |
|---|---|---|
| 0 - 445 | 446 | codice di `stage1.bin` (poi riempito di zero) |
| 446 | 1 | `80` = partizione attiva |
| 447 - 449 | 3 | `00 00 00` = inizio CHS, ignorato |
| 450 | 1 | `7B` = tipo riservato all'immagine BrickOS |
| 451 - 453 | 3 | `00 00 00` = fine CHS, ignorato |
| 454 - 457 | 4 | `88 00 00 00` = LBA di inizio = 136 |
| 458 - 461 | 4 | `78 3F 00 00` = settori = 16.248 |
| 462 - 509 | 48 | tre entry vuote (16 byte ciascuna) |
| 510 - 511 | 2 | `55 AA` = firma di avvio |

Perché `88 00 00 00` significa 136: i numeri sono **little endian**, il byte
meno significativo viene prima. `0x88 = 136`. Per 16.248: `0x3F78`, quindi
`78 3F 00 00`.

Cosa fa il codice:

1. salva in memoria il numero del disco che il BIOS passa in `DL`;
2. prepara un pacchetto di 16 byte (DAP) e chiede al BIOS di leggere 7 settori
   dal LBA 1 all'indirizzo `0x0600`;
3. salta a `0x0600`.

## 5. LBA 1 - 7: `stage2`

`stage2.bin` è 350 byte su 3.584 disponibili. Il resto è zero. Il suo lavoro:

1. apre il gate A20, che sblocca la memoria oltre 1 MiB;
2. legge 128 settori dal LBA 8 e li mette a `0x20000`;
3. costruisce una GDT minima e accende il bit `PE` di `CR0`: da qui la CPU è
   a 32 bit;
4. salta a `0x20000`, il primo byte del kernel.

Zero significa "niente": nessuna istruzione, nessun dato. Non è spazio
sprecato, è spazio riservato per far crescere lo stage2 senza spostare il
kernel.

## 6. LBA 8 - 135: il kernel

`kernel.bin` è 26.784 byte su 65.536. Viene caricato a `0x20000` perché il
linker (`link.ld`) ha scritto quell'indirizzo dentro ogni salto e ogni
variabile. Il primo byte è `_start`, cioè il codice di `start.asm`.

Se il kernel supera 64 KiB, `mkimage.py` si ferma: vuol dire che bisogna
spostare l'area dati più avanti e aggiornare `KERNEL_SECTORS`.

## 7. LBA 136: l'inizio dell'albero (`OSIMAGE1`)

Da qui in poi non ci sono più istruzioni da eseguire: ci sono nomi e
contenuti. Il formato è una fila di voci, non un filesystem.

### 7.1 Intestazione (16 byte)

| Offset | Byte | Valore | Significato |
|---|---|---|---|
| +0 | 8 | `4F 53 49 4D 41 47 45 31` | la scritta ASCII `OSIMAGE1` |
| +8 | 4 | per esempio `63 00 00 00` | numero di voci (99 = `0x63`) |
| +12 | 4 | `00 00 00 00` | riservato, oggi sempre zero |

La magica serve a distinguere un'immagine valida da un disco qualsiasi. Il
kernel la controlla: se non la trova, usa un albero minimo di emergenza.

### 7.2 Una voce (file o cartella)

| Offset | Byte | Significato |
|---|---|---|
| +0 | 1 | tipo: `01` = file, `02` = cartella |
| +1 | 2 | lunghezza del percorso in byte (`06 00` = 6) |
| +3 | 4 | lunghezza del contenuto in byte (solo per i file) |
| +7 | N | percorso ASCII, per esempio `/docs` o `/files/motd` |
| +7+N | M | contenuto del file (M byte) |

Non ci sono separatori, non ci sono blocchi da 512 byte, non c'è riempimento
tra una voce e l'altra. Si legge in sequenza: tipo, lunghezze, nome, dati, poi
si ricomincia. Per una cartella `M` è zero.

### 7.3 Esempio con numeri veri

La prima voce dopo l'intestazione è la cartella `/kernel` (l'ordine segue
`include.txt`; la radice `/` non è una voce: la crea il kernel):

```
02            tipo = cartella
07 00         nome lungo 7 byte
00 00 00 00   contenuto lungo 0 byte
2F 6B 65 72 6E 65 6C   nome = "/kernel"
```

Subito dopo il primo file, `/kernel/disk/ata.c`:

```
01            file
13 00         nome lungo 19
FE 0F 00 00   4.094 byte di contenuto (0x0FFE)
2F 6B 65 72 6E 65 6C 2F 64 69 73 63 6F 2F 61 74 61 2E 63
              "/kernel/disk/ata.c"
... 4.094 byte di codice C ...
```

E un file, per esempio `/files/motd` da 151 byte:

```
01            file
0B 00         nome lungo 11
97 00 00 00   151 byte di contenuto
2F 66 69 6C 65 73 2F 6D 6F 74 64   "/files/motd"
... 151 byte di testo ...
```

`0x97 = 151`. I nomi sono ASCII puro: niente accenti, niente caratteri
strani, per non dipendere da una codifica.

## 8. I limiti che il kernel impone

| Costante | Valore | Dove | Cosa vuol dire |
|---|---|---|---|
| `FS_NAME_MAX` | 32 | `fs.h` | un nome di file al massimo 31 caratteri |
| `FS_FILE_MAX` | 65.536 | `fs.h` | un file al massimo 64 KiB |
| `FS_ARENA_SIZE` | 393.216 | `fs.h` | tutti i contenuti insieme: 384 KiB |
| `MAX_NODES` | 160 | `fs.c` | al massimo 160 nodi (file + cartelle + radice) |
| `FS_IMAGE_LBA` | 136 | `fs.h` | dove comincia l'area dati |

L'arena è come un quaderno condiviso: ogni file occupa una pagina, e la somma
non può superare 384 KiB. I documenti sono la parte più grossa: oggi l'immagine
usa 120 nodi su 160 e circa 238 KB su 384 KB (119 voci nell'immagine).
`mkimage.py` stampa i numeri
esatti e si ferma se sfori, invece di produrre un disco che all'avvio farebbe
scattare l'albero minimo di emergenza.

## 9. Dal disco alla RAM e ritorno

All'avvio:

```
ATA legge LBA 136 -> fs_load_image() -> nodi e arena in RAM -> shell
```

Quando modifichi un file, cambi solo la RAM. Quando scrivi `dump`:

```
albero in RAM -> fs_dump_image() -> ATA scrive da LBA 136 -> disk.img
```

`dump` riscrive tutto: intestazione, numero di voci, ogni voce. Non aggiorna
"un pezzo". Per questo un `dump` è atomico dal punto di vista logico: o
l'immagine è quella nuova, o è quella di prima.

`mount` rilegge l'immagine da disco e sostituisce l'albero in RAM. `umount`
torna all'albero minimo. `df` mostra quanti nodi e quanti byte sono occupati.

## 10. Come verificarlo con i tuoi occhi

Su Windows, dalla cartella `BrickOS`:

```powershell
Format-Hex .\disk.img -Offset 0 -Count 32        # inizio: codice di avvio
Format-Hex .\disk.img -Offset 510 -Count 2       # fine settore: 55 AA
Format-Hex .\disk.img -Offset 69632 -Count 32    # inizio OSIMAGE1
python .\build\local.os.build.tools\diskfiles.py list .\disk.img
```

La terza riga deve mostrare i byte `4F 53 49 4D 41 47 45 31`, cioè
`OSIMAGE1`. La seconda deve mostrare `55 AA`. Se una delle due non torna,
l'immagine non è quella che credi.

## 11. Perché è fatto così

| Scelta | Motivo |
|---|---|
| nessun inode, nessuna bitmap | un file è percorso + byte: si spiega in dieci righe |
| nessun journal | si salva con un comando esplicito, non a ogni scrittura |
| MBR con una entry vera | il BIOS non la usa, ma documenta il layout |
| tipo `0x7B` | valore non assegnato: segnala un formato nostro |
| immagine raw da 8 MiB | QEMU la apre senza conversioni; un solo formato |
| arena da 384 KiB | sta nei 640 KiB di memoria bassa; `_ebss = 0x8F884`, ~66 KiB liberi prima di `0xA0000` |
| nomi ASCII | nessuna dipendenza da codifiche o lingue |

Il compromesso: 8 MiB sono pochi e l'arena è già quasi piena. Quando servirà
più spazio, si allarga `FS_ARENA_SIZE`, si alza `MAX_NODES` e si ricompila il
kernel: è una modifica di due numeri (più gli stessi due in `mkimage.py`), non
un nuovo filesystem.
