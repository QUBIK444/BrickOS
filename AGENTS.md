# AGENTS.md - BrickOS

Istruzioni per chi riprende questo progetto, con qualsiasi harness o agente.
Leggi questo file prima di toccare qualcosa. Le regole qui sotto non sono
preferenze: sono vincoli del progetto, e romperli significa rompere il corso.

Ultimo aggiornamento: 12 dicembre 2026 - versione `v0.1.0-alpha.1`.

## 1. Cos'è BrickOS

Sistema operativo didattico scritto da zero, in italiano: bootloader in
assembly, kernel C a 32 bit (VGA, tastiera, timer, PIC/IDT, ATA, VFS in RAM),
shell con nomi di comando Linux, immagine disco raw da 8 MiB. L'obiettivo non è
imitare Linux: è mostrare ogni pezzo e spiegarlo a chi non è tecnico.

Il progetto è pubblicato in privato su `github.com/qubik444/BrickOS`.

## 2. Vincoli non negoziabili

1. **Nomi dei comandi fissi.** `ls`, `cd`, `cat`, `pwd`, `mkdir`, `rm`, `cp`,
   `mv`, `echo`, `clear`, `help`, `touch`, `vi`, `mount`, `umount`, `df`,
   `dump`, `set`, `reboot`, `uptime`, `ver`. La lingua traduce solo i messaggi,
   mai i nomi. Un nome vecchio o diverso deve rispondere `comando sconosciuto`.
2. **`/config/shellcmd` è autoritativo.** Un comando esiste solo se compare lì
   e se il file dichiarato in `/tools/shell-tools` esiste.
3. **Un solo disco, raw.** `disk.img` da 8 MiB, magica `OSIMAGE1` a LBA 136.
   Niente qcow2, niente conversioni, niente BrickFS, niente inode/bitmap/
   journal/snapshot.
4. **Nomi del disco canonici.** `hw:disk1.part1`. Vietati `/dev/sdX`, `sda1`,
   `C:`. Su Windows l'host si chiama `disk1.part1` (i due punti non sono
   ammessi nei nomi), dentro l'OS diventa `hw:disk1.part1`.
5. **Documentazione in italiano.** Ogni documento chiave deve dire *cosa
   cambia* e *cosa richiede*, non solo come si usa.
6. **Niente lavoro minimo.** Le richieste si implementano complete, non con
   stub o "per dopo".

## 3. Albero reale (non spostarlo senza aggiornare gli script)

```
BrickOS\
├── brickos.ps1                 menu unico: setup/build/run/diff /files
├── disk.img                    immagine raw prodotta (8.388.608 byte)
├── AGENTS.md                   questo file (solo host, non entra nell'OS)
└── build\
    ├── buildfiles\             INPUT: tutto ciò che entra nell'OS
    │   ├── include.txt         una riga per cartella da copiare
    │   ├── kernel\             sorgenti C/asm + kernel.bin + link.ld
    │   ├── tools\boot-tools\   stage1.asm/bin, stage2.asm/bin
    │   ├── tools\shell-tools\  una dichiarazione per comando
    │   ├── files\              /files predefiniti
    │   ├── docs\               GUIDA, COSA_CE, README, 01-11
    │   ├── hardware\           video, keyboard, timer, disks/disk1.part1
    │   └── config\             shellcmd, config-assets/languages|kblayout
    └── os.build.tools\         esecutori (solo host)
        ├── build.ps1           compila bootloader + kernel
        ├── mkimage.py          crea disk.img e valida i limiti del VFS
        ├── diskfiles.py        list/diff/export di /files dentro disk.img
        ├── gen_isr.py          genera kernel\isr.asm (256 stub)
        └── Makefile            variante Linux/WSL
```

`brickos.ps1` è l'unico punto di ingresso. `build.ps1` esiste per debugging
diretto, ma non è il flusso consigliato.

## 4. Build e run

```powershell
cd C:\Users\qubik\BrickOS
powershell -ExecutionPolicy Bypass -File .\brickos.ps1
# 1 Setup, 2 Build, 3 Run

# senza menu:
.\brickos.ps1 -Action setup
.\brickos.ps1 -Action build -Files keep     # keep | reset | merge
.\brickos.ps1 -Action run
.\brickos.ps1 -Action build-run -Files reset
```

Toolchain attesa (fuori dal repo, in `%TEMP%\opencode`):

```
nasm\nasm-3.02\nasm.exe
i686-elf-tools\bin\i686-elf-gcc.exe
i686-elf-tools\bin\i686-elf-ld.exe
i686-elf-tools\bin\i686-elf-objcopy.exe
qemu\qemu-portable\qemu-system-x86_64.exe
```

Python deve essere nel PATH. Se il compilatore manca ma `kernel.bin`,
`stage1.bin`, `stage2.bin` esistono, la Build ricrea solo `disk.img` (fallback
voluto). Se mancano anche i binari, la Build si ferma spiegando cosa manca.

Linux/WSL: `make -C build/os.build.tools` (target `image`, `run`, `clean`).

## 5. Come funziona la build

1. `build.ps1`: `nasm` per stage1/stage2; `gen_isr.py`; `nasm` per start/isr;
   `gcc -ffreestanding -fno-pic -O2` per i `.c`; `ld -T link.ld`;
   `objcopy -O binary`.
2. `mkimage.py`: valida il MBR (512 byte + `55 AA`), scrive stage1 a LBA 0,
   stage2 a LBA 1, kernel a LBA 8; legge `include.txt`; scrive `OSIMAGE1` a
   LBA 136; lascia zero il resto.
3. `include.txt`: le righe normali copiano una cartella ricorsivamente; `@x`
   crea solo la cartella vuota. `.o` e `.elf` sono saltati. `kernel.bin` NON
   viene copiato nell'albero: è già nella zona di boot e occuperebbe 26 KiB
   dell'arena in RAM.

## 6. Formato di `disk.img` (non cambiarlo senza aggiornare kernel e doc)

| Zona | LBA | Byte | Contenuto |
|---|---|---|---|
| MBR | 0 | 512 | `stage1.bin`, partizione tipo `0x7B` a LBA 136, firma `55 AA` |
| stage2 | 1-7 | 3.584 | 350 byte usati, resto zero |
| kernel | 8-135 | 65.536 | `kernel.bin` (26.880 byte), resto zero, caricato a `0x20000` |
| dati | 136-16.383 | - | `OSIMAGE1` |

`OSIMAGE1`: `"OSIMAGE1"` (8) + count u32 + riservato u32. Ogni voce: tipo u8
(1 file, 2 dir) + lunghezza nome u16 + lunghezza dati u32 + nome ASCII + dati.
Little endian. La radice `/` non è una voce: la crea il kernel.

## 7. Limiti del VFS (importanti)

| Costante | Valore | Dove |
|---|---|---|
| `FS_NAME_MAX` | 32 | `kernel/fs.h` |
| `FS_FILE_MAX` | 32.768 | `kernel/fs.h` |
| `FS_ARENA_SIZE` | 196.608 (192 KiB) | `kernel/fs.h` |
| `MAX_NODES` | 96 | `kernel/fs.c` |

`mkimage.py` ricopia queste costanti e si ferma con un errore chiaro se
l'immagine le supera. Stato al commit: 88/96 nodi, 169.986/196.608 byte di
arena (circa 26 KiB liberi). Se cambi i limiti nel kernel, aggiorna anche
`MAX_NODES`/`ARENA_SIZE` in `mkimage.py` e la tabella in
`docs/11-albero-e-bit.md`.

## 8. Salvataggio e `/files`

Le modifiche fatte nella shell vivono in RAM. `dump` riscrive l'immagine da
LBA 136. Ogni Build ricrea `disk.img` da zero, quindi:

- `-Files keep`: esporta `/files` da `disk.img` nell'host (specchio esatto) e
  lo usa per la nuova immagine;
- `-Files reset`: ignora l'immagine, usa i predefiniti in `buildfiles/files`;
- `-Files merge`: importa dall'immagine e lascia anche i file host in più.

`diskfiles.py list|diff|export [--mirror]` è lo strumento che legge `/files`
senza avviare QEMU.

## 9. Stato attuale e cose da sapere

- L'immagine committata è valida: `OSIMAGE1` a 69.632, 87 voci, MBR `55 AA`,
  8.388.608 byte, arena libera ~26 KiB.
- Al momento del commit la toolchain e QEMU non erano presenti su questa
  macchina: la Build è stata provata in modalità "solo immagine" e la
  struttura è stata verificata via Python. Il boot QEMU non è stato rifatto
  dopo le ultime modifiche ai documenti. Se hai QEMU, esegui la checklist
  sotto prima di considerare chiuso un cambiamento.
- `kernel/isr.asm` è generato: non modificarlo a mano.
- I `.o`, `.elf` e i `.bin` sono committati apposta: permettono di ricreare
  `disk.img` anche senza compilatore.
- `brickos.ps1` non converte nulla: QEMU apre `disk.img` con `format=raw`.

## 10. Checklist di verifica

Struttura (sempre):

```powershell
Format-Hex .\disk.img -Offset 69632 -Count 8     # deve mostrare OSIMAGE1
Format-Hex .\disk.img -Offset 510 -Count 2       # deve mostrare 55 AA
python .\build\os.build.tools\diskfiles.py list .\disk.img
```

Boot (se QEMU c'è):

```powershell
.\brickos.ps1 -Action run
```

Dentro BrickOS, in ordine:

```
ls /
help
cat /config/shellcmd
set language en_US
set language it_IT
set kb it
df
touch /files/prova
ls /files
dump
umount hw:disk1.part1
mount hw:disk1.part1
ls /files              # deve mostrare ancora prova
```

Poi ricostruisci con `-Files keep` e verifica che `/files/prova` torni. Prova
anche nomi vecchi (`snap`, `lang`, `dir`) e verifica `comando sconosciuto`.

## 11. Come aggiungere un comando

1. Dichiarazione in `kernel/shell.c` (funzione + riga nella tabella).
2. File in `build/buildfiles/tools/shell-tools/<nome>` con una riga di
   descrizione (la legge `help`).
3. Riga `<nome> = /tools/shell-tools/<nome>` in
   `build/buildfiles/config/shellcmd`.
4. Build, poi `dump` non serve: il registro è nell'immagine.
5. Nome fisso: non tradurlo.

## 12. Come aggiungere o cambiare la documentazione

- I testi utente stanno in `build/buildfiles/docs` e finiscono in `/docs`.
- Aggiorna in cascata: `docs/README.txt` (indice), tabella documenti in
  `GUIDA.md`, tabella in `11-albero-e-bit.md` se cambia l'albero.
- Dopo ogni modifica ai documenti ricrea `disk.img` (Build) e controlla
  l'arena: i documenti sono la voce più pesante.
- Nuovi testi in italiano semplice, con "cosa cambia" e "cosa richiede".

## 13. Trappole note

- La shell **non** supporta `>`, `|`, `&`, wildcard o variabili: `echo` stampa
  soltanto, `touch` crea un file vuoto. Non scrivere checklist che li usano.
- `help` legge le descrizioni dai file in `/tools/shell-tools`, non dai `.lng`.
- I `.lng` contengono solo messaggi; i nomi dei comandi non si traducono.
- `dump` riscrive tutta l'area dati: se l'immagine è piena, può fallire.
- `mkimage.py` salta `.o`/`.elf` e non copia `kernel.bin`: non è un bug.
- Su Windows i due punti non sono validi nei nomi: `disk1.part1` →
  `hw:disk1.part1` solo dentro l'immagine.

## 14. Cosa è già stato deciso (non riaprire)

- Niente qcow2: il formato raw è l'unico.
- Niente BrickFS, inode, bitmap, snapshot, partizioni BrickFS.
- Niente `lang`: restano `set language` e `set kb`.
- Un solo PS1 di ingresso.
- La documentazione segue l'albero reale, non un albero ideale.

## 15. Prossimi passi sensati

1. Installare toolchain e QEMU e rifare la checklist di boot.
2. Alzare `FS_ARENA_SIZE`/`MAX_NODES` (con rebuild e test) per dare spazio a
   `/files` e ai documenti.
3. Scrivere il caricatore per `/tools/boot-tools` (oggi vuota) se si vogliono
   programmi eseguibili separati.
4. Solo dopo: valutare più dischi o partizioni vere, sempre aggiornando
   `mkimage.py` e le doc insieme.
