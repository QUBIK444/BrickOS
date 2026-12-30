# GUIDA - BrickOS

Questa è la guida pratica: come si installa, si costruisce e si avvia
BrickOS. Per le parole sconosciute leggi `00-parole-semplici.md`; per la
mappa del codice `12-mappa-del-kernel.md`.

## 1. Che cos'è BrickOS

BrickOS è un sistema operativo didattico scritto da zero:

- un bootloader in assembly (512 byte di MBR + uno stage2);
- un kernel C a 32 bit con VGA, tastiera, timer, interrupt, ATA e VFS;
- una shell con comandi con nomi Linux fissi;
- un albero di file in RAM che vive dentro un solo file su disco, `disk.img`.

Non è un filesystem con inode, bitmap o partizioni vere. È un'immagine
sequenziale: il kernel la legge all'avvio, la tiene in RAM, e il comando
`dump` la riscrive. Tutto il resto è spiegato in `11-albero-e-bit.md`.

## 2. Cosa ti serve (e cosa installa Setup)

Serve solo:

- Windows 10/11 con PowerShell;
- Internet la prima volta;
- circa 4 GB liberi.

Al primo avvio, `Setup` controlla e **installa da solo** ciò che manca:

| Strumento | A cosa serve | Dove finisce |
|---|---|---|
| Python | esegue `mkimage.py` e `gen_isr.py` | installazione utente, con winget |
| NASM | assembla `.asm` | `%TEMP%\opencode\nasm\` |
| i686-elf-gcc / ld / objcopy | compilano e linkano il kernel | `%TEMP%\opencode\i686-elf-tools\` |
| QEMU | simula il PC e avvia `disk.img` | installazione di sistema, con il programma ufficiale (Windows chiede il permesso) |

Il download del compilatore è il pezzo grosso: circa 930 MB. Se un download
si interrompe, rilancia `Setup`: salta ciò che c'è già e rifà solo il mancante.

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
1) Setup        installa gli strumenti mancanti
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
2. se il compilatore c'è, esegue `build\local.os.build.tools\build.ps1`, che:
   - assembla `stage1.asm` e `stage2.asm`;
   - genera `kernel\interrupt\isr_stubs.asm` con `gen_isr.py`;
   - compila i `.c` delle aree del kernel e linka `kernel.elf`/`kernel.bin`;
3. esegue `mkimage.py`, che ricrea `disk.img` da zero leggendo
   `build\local.os.build.files\include.txt`.

Ogni `Build` ricrea l'immagine da zero. Non esiste un "aggiorna solo una
parte": l'immagine è sempre il ritratto esatto di ciò che c'è in
`build\local.os.build.files`.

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
├── README.md                   setup rapido, visibile su GitHub
└── build\
    ├── local.os.build.files\             COSA entra nell'OS (una riga per cartella)
    │   ├── include.txt         la lista delle cartelle da copiare
    │   ├── kernel\             sorgenti divisi per area (vedi sotto)
    │   ├── tools\boot-tools\    stage1.asm, stage2.asm e i .bin
    │   ├── tools\shell-tools\   una dichiarazione per comando e per ramo
    │   ├── files\               /files predefiniti
    │   ├── docs\                questa guida, 00-13 e COSA_CE
    │   ├── hardware\            descrizioni di video, tastiera, dischi
    │   ├── config\              shellcmd, lingue, layout tastiera
    │   └── packages\            esempi di pacchetti con file INSTALL
    └── local.os.build.tools\         gli script che costruiscono tutto
        ├── build.ps1            compila kernel e bootloader (Windows)
        ├── toolpaths.ps1        dove stanno gli strumenti
        ├── mkimage.py           crea disk.img da local.os.build.files
        ├── diskfiles.py         legge e confronta /files dentro disk.img
        ├── gen_isr.py           genera kernel\interrupt\isr_stubs.asm
        └── Makefile             stessa build su Linux/WSL
```

Il kernel è diviso per aree, come l'albero dell'OS:

```
kernel\
├── boot\          start.asm, kernel.c      primo codice, ordine di avvio
├── common\        types.h, port.h, string  tipi, porte I/O e testo
├── video\         vga.c / vga.h            testo, colori e kprintf
├── memory\        gdt.c / gdt.h            descrittori di memoria
├── interrupt\     idt, isr, pic, timer     interrupt e clock
├── keyboard\      keyboard.c / .h          lettura dei tasti
├── disk\          ata.c / ata.h            lettura/scrittura settori
├── filesystem\    fs.c / fs.h              albero dei file in RAM e OSIMAGE1
└── shell\         shell.c / shell.h        albero dei comandi e INSTALLSCRIPT
```

Non c'è più nessun `.qcow2`: QEMU usa `disk.img` così com'è, in formato raw.
Un solo file disco, un solo formato.

## 7. La shell in trenta secondi

I comandi sono un **albero per sottosistema**, con nomi fissi (non tradotti):

```
radice:   help  clear  echo  ver  uptime  pwd  ls  cd  cat  vi  mkdir
          rm  touch  cp  mv  mount  umount  df  set  reboot  dump  run  exit
rami:     system  system.memory  files  disk  screen  keyboard  config
```

All'avvio la shell è la **radice delle sottoshell**: `help` elenca i rami e
digitando un ramo si apre la sottoshell (`files> `), dove valgono i comandi
del ramo, per esempio `remove 1.txt` oppure `rm 1.txt`. `exit` torna su di un
livello. Dentro un ramo si può scrivere anche il percorso intero:
`files remove 1.txt`, `system memory read 0xB8000 16`. Con `set default
subshell <ramo|none>` si sceglie quale sottoshell aprire all'avvio.

Esempi:

```
help
files
remove prova.txt
exit
system
memory
read 0xB8000 16
exit
exit
config
set language en_US
set default subshell files
set kb it
run /packages/esempio/INSTALL
dump
```

`/config/shellcmd` è il registro autoritativo: una chiave esiste solo se
compare lì e se il file dichiarato in `/tools/shell-tools` esiste davvero.
`help` legge le descrizioni da quei file. La lingua cambia solo i messaggi:
i nomi dei comandi restano identici. `set language` salva la scelta in
`/config/default-language`, così resta attiva dopo il riavvio. `run` esegue un
file `INSTALL` scritto in `INSTALLSCRIPT` (vedi `13-installscript.md`).

## 8. I documenti

| File | Contenuto |
|---|---|
| `00-parole-semplici.md` | C, kernel, ring, interrupt, disco: le parole spiegate |
| `01-cosa-fa-un-os.md` | cosa fa un sistema operativo, con parole semplici |
| `02-boot-e-real-mode.md` | come il BIOS carica il primo settore |
| `03-protected-mode.md` | il passaggio a 32 bit e la GDT |
| `04-interrupt.md` | IDT, PIC, eccezioni e IRQ |
| `05-i-driver-vga-e-tastiera.md` | come si scrive sullo schermo e si legge un tasto |
| `06-la-shell.md` | albero dei comandi, sottoshell, registro e lingua |
| `07-filesystem.md` | il VFS in RAM e il rapporto con l'immagine |
| `08-laboratorio.md` | esperimenti sicuri in QEMU |
| `09-immagine-e-dump.md` | formato `OSIMAGE1`, `dump`, `mount`, `df` |
| `10-build-e-include.md` | come funziona la build e cosa copia |
| `11-albero-e-bit.md` | ogni cartella, ogni file, ogni byte del disco |
| `12-mappa-del-kernel.md` | il kernel cartella per cartella e file per file, come leggere un `.c` |
| `13-installscript.md` | il linguaggio degli file `INSTALL` dei pacchetti |

## 9. Problemi comuni

**Setup non scarica.** Controlla la connessione e rilancia: riprende solo i
pezzi mancanti. Se `winget` non c'è, installa Python da python.org e QEMU da
<https://qemu.weilnetz.de/w64/>, poi rilancia Setup.

**Ho appena installato Python e non lo trova.** Chiudi e riapri PowerShell:
il PATH della sessione vecchia non lo vede.

**QEMU non parte.** Manca `qemu-system-x86_64.exe`. Rilancia Setup e, quando
Windows chiede il permesso, clicca **Sì**; se non basta, installa QEMU a mano
da <https://qemu.weilnetz.de/w64/> e riapri PowerShell.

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
