# GUIDA - BrickOS

Questa è la guida pratica: come si costruisce, si avvia e si modifica BrickOS.
Per la teoria leggi i documenti numerati da `01` a `11`, tutti dentro `/docs`.

## 1. Che cos'è BrickOS

BrickOS è un sistema operativo didattico scritto da zero:

- un bootloader in assembly (512 byte di MBR + uno stage2);
- un kernel C a 32 bit con VGA, tastiera, timer, interrupt, ATA e VFS;
- una shell con comandi con nomi Linux fissi;
- un albero di file in RAM che vive dentro un solo file su disco, `disk.img`.

Non è un filesystem con inode, bitmap o partizioni vere. È un'immagine
sequenziale: il kernel la legge all'avvio, la tiene in RAM, e il comando
`dump` la riscrive. Tutto il resto è spiegato in `11-albero-e-bit.md`.

## 2. Cosa ti serve

- Windows con PowerShell (va bene quello già installato);
- Python nel PATH;
- gli strumenti di compilazione e QEMU dentro `%TEMP%\opencode`:
  - `nasm\nasm-3.02\nasm.exe`
  - `i686-elf-tools\bin\i686-elf-gcc.exe`, `...-ld.exe`, `...-objcopy.exe`
  - `qemu\qemu-portable\qemu-system-x86_64.exe`

Il menu `Setup` controlla tutto e ti dice esattamente cosa manca e dove.
Se il compilatore manca ma i binari sono già compilati (`kernel.bin`,
`stage1.bin`, `stage2.bin`), `Build` funziona lo stesso: ricrea solo
`disk.img` senza ricompilare.

## 3. Avvio rapido

```powershell
cd $env:USERPROFILE\BrickOS
powershell -ExecutionPolicy Bypass -File .\brickos.ps1
```

Si apre un menu:

```
1) Setup        controlla gli strumenti
2) Build        ricrea disk.img (chiede cosa fare con /files)
3) Run          avvia QEMU su disk.img
4) Build + Run  ricrea e avvia subito
5) Differenze   confronta /files di disk.img con l'host
0) Esci
```

La prima volta: `1`, poi `2`, poi `3`. Per uscire da QEMU chiudi la finestra.

Puoi anche saltare il menu:

```powershell
.\brickos.ps1 -Action setup
.\brickos.ps1 -Action build -Files keep
.\brickos.ps1 -Action run
.\brickos.ps1 -Action build-run -Files reset
```

## 4. Build: cosa succede davvero

`Build` fa, in ordine:

1. ti chiede come gestire `/files` (vedi sotto);
2. se il compilatore c'è, esegue `build\os.build.tools\build.ps1`, che:
   - assembla `stage1.asm` e `stage2.asm`;
   - genera `kernel\isr.asm` con `gen_isr.py`;
   - compila tutti i `.c` del kernel e linka `kernel.elf`/`kernel.bin`;
3. esegue `mkimage.py`, che ricrea `disk.img` da zero leggendo
   `build\buildfiles\include.txt`.

Ogni `Build` ricrea l'immagine da zero. Non esiste un "aggiorna solo una
parte": l'immagine è sempre il ritratto esatto di ciò che c'è in
`build\buildfiles`.

## 5. /files: i file che crei dentro l'OS

I file che crei nella shell con `touch`, `echo`, `vi` vivono in RAM. Per
mandarli su disco devi scrivere `dump`. Anche dopo `dump` restano dentro
`disk.img`, non nella cartella del progetto.

Per questo `Build` chiede sempre:

| Scelta | Effetto |
|---|---|
| 1 Mantieni | prima di ricreare l'immagine esporta `/files` da `disk.img` nella cartella host, come specchio esatto |
| 2 Ripristina | ignora l'immagine: `/files` riparte dai file predefiniti nell'host |
| 3 Unisci | importa dall'immagine ma lascia anche i file host che non stanno nell'immagine |
| 4 Differenze | mostra solo cosa cambierebbe, poi richiede la scelta |
| 0 Annulla | non tocca niente |

Regola pratica: se hai lavorato dentro l'OS e vuoi tenere il lavoro, scegli
`1` e ricordati di aver fatto `dump` prima di chiudere QEMU. Se vuoi
ricominciare pulito, scegli `2`. Se hai file aggiunti a mano nell'host e
vuoi tenerli, scegli `3`.

## 6. Struttura del progetto

```
BrickOS\
├── brickos.ps1                 il menu: setup, build, run, /files
├── disk.img                    l'unico disco: immagine raw da 8 MiB
└── build\
    ├── buildfiles\             COSA entra nell'OS (una riga per cartella)
    │   ├── include.txt         la lista delle cartelle da copiare
    │   ├── kernel\              sorgenti C/asm, link.ld, kernel.bin
    │   ├── tools\boot-tools\    stage1.asm, stage2.asm e i .bin
    │   ├── tools\shell-tools\   una dichiarazione per comando
    │   ├── files\               /files predefiniti
    │   ├── docs\                questa guida e i documenti 01-11
    │   ├── hardware\            descrizioni di video, tastiera, dischi
    │   └── config\              shellcmd, lingue, layout tastiera
    └── os.build.tools\         gli script che costruiscono tutto
        ├── build.ps1            compila kernel e bootloader (Windows)
        ├── mkimage.py           crea disk.img da buildfiles
        ├── diskfiles.py         legge e confronta /files dentro disk.img
        ├── gen_isr.py           genera kernel\isr.asm
        └── Makefile             stessa build su Linux/WSL
```

Non c'è più nessun `.qcow2`: QEMU usa `disk.img` così com'è, in formato raw.
Un solo file disco, un solo formato.

## 7. La shell in trenta secondi

Comandi disponibili (i nomi sono fissi, non si traducono):

```
ls  cd  pwd  cat  echo  touch  mkdir  rm  cp  mv  clear
help  mount  umount  df  dump  set  reboot  uptime  ver  vi
```

Esempi:

```
ls /
cat /config/shellcmd
set language en_US
set kb it
df
dump
```

`/config/shellcmd` è l'elenco autoritativo: un comando esiste solo se compare
lì e se il file dichiarato in `/tools/shell-tools` esiste davvero. `help` legge
le descrizioni da quei file. La lingua cambia solo i messaggi: i nomi dei
comandi restano identici.

## 8. I documenti

| File | Contenuto |
|---|---|
| `01-cosa-fa-un-os.md` | cosa fa un sistema operativo, con parole semplici |
| `02-boot-e-real-mode.md` | come il BIOS carica il primo settore |
| `03-protected-mode.md` | il passaggio a 32 bit e la GDT |
| `04-interrupt.md` | IDT, PIC, eccezioni e IRQ |
| `05-i-driver-vga-e-tastiera.md` | come si scrive sullo schermo e si legge un tasto |
| `06-la-shell.md` | parsing, comandi, registro e lingua |
| `07-filesystem.md` | il VFS in RAM e il rapporto con l'immagine |
| `08-laboratorio.md` | esperimenti sicuri in QEMU |
| `09-immagine-e-dump.md` | formato `OSIMAGE1`, `dump`, `mount`, `df` |
| `10-build-e-include.md` | come funziona la build e cosa copia |
| `11-albero-e-bit.md` | ogni cartella, ogni file, ogni byte del disco |

## 9. Problemi comuni

**QEMU non parte.** Manca `qemu-system-x86_64.exe` nel percorso indicato dal
Setup. Controlla il percorso o reinstalla la toolchain portatile.

**Il disco non è avviabile.** Verifica che `disk.img` cominci con il bootloader
e che gli ultimi due byte del primo settore siano `55 AA`. `mkimage.py` lo
controlla e si ferma se il MBR non è valido.

**Dopo la Build ho perso i file.** Non avevi fatto `dump`, oppure hai scelto
`2 Ripristina`. L'immagine viene sempre ricreata: la scelta `/files` è l'unico
modo per conservare il lavoro.

**Un comando non esiste.** Controlla che sia in `/config/shellcmd` e che il
file corrispondente in `/tools/shell-tools` esista. Se manca uno dei due, il
comando viene rifiutato con `comando sconosciuto`.

**Ho cambiato un parametro del kernel ma non succede nulla.** Serve una Build
con il compilatore: senza compilatore il PS1 ricrea solo l'immagine con il
`kernel.bin` vecchio.

## 10. Se lavori al progetto con un agente

Nella radice del progetto (sulla macchina host, non dentro l'OS) c'è
`AGENTS.md`: contiene vincoli, albero reale, formato dell'immagine, limiti del
VFS, checklist di verifica e stato del lavoro. Leggilo prima di modificare
qualsiasi cosa.

