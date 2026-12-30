# BrickOS

Un sistema operativo didattico scritto da zero, in italiano: bootloader in
assembly, kernel C a 32 bit, shell con comandi Linux e un unico disco raw da
8 MiB chiamato `disk.img`. Non imita Linux: mostra ogni pezzo e lo spiega con
parole semplici.

**Non serve sapere C, assembly o cosa sia un "ring".** La documentazione parte
da zero: vedi [`docs/00-parole-semplici.md`](build/local.os.build.files/docs/00-parole-semplici.md).

---

## 1. Cosa ti serve

- Windows 10/11 con PowerShell (quello già installato);
- connessione a Internet la prima volta (Setup scarica gli strumenti);
- circa 4 GB liberi e qualche minuto di pazienza.

Python, NASM e il compilatore `i686-elf` **non** vanno installati a mano: ci
pensa `Setup`, che mette tutto in `%TEMP%\opencode` e riusa ciò che trova. QEMU
è l'unico che chiede il permesso di amministratore a Windows.

## 2. Setup: un comando

Apri PowerShell nella cartella del progetto e lancia:

```powershell
cd $env:USERPROFILE\BrickOS
powershell -ExecutionPolicy Bypass -File .\brickos.ps1 -Action setup
```

La prima volta scarica circa 930 MB (compilatore) più NASM e QEMU. Per QEMU
Windows chiede il permesso di amministratore: **clicca Sì** nella finestra che
compare. Alla fine deve dire **"Setup completato: puoi fare Build e Run."**

Se preferisci il menu:

```powershell
powershell -ExecutionPolicy Bypass -File .\brickos.ps1
```

e scegli `1) Setup`.

## 3. Build e avvio

```powershell
.\brickos.ps1 -Action build          # ricompila e ricrea disk.img
.\brickos.ps1 -Action run            # avvia BrickOS in QEMU
```

Oppure tutto insieme:

```powershell
.\brickos.ps1 -Action build-run
```

La Build chiede cosa fare con `/files`, cioè i file creati dentro l'OS:
`1` li mantiene, `2` riparte dai predefiniti, `3` unisce le due versioni.
Dentro BrickOS ricordati di `dump` per scriverli su `disk.img`.

## 4. Comandi della shell

I comandi sono un **albero per sottosistema**, con nomi fissi che non si
traducono:

```
radice:   help  clear  echo  ver  uptime  pwd  ls  cd  cat  vi  mkdir
          rm  touch  cp  mv  mount  umount  df  set  reboot  dump  run  exit
rami:     system  system.memory  files  disk  screen  keyboard  config
```

All'avvio la shell è la **radice delle sottoshell**: `help` elenca i rami e
digitando un ramo si apre la sottoshell (`files` porta al prompt `files> `,
dove `remove 1.txt` e `rm 1.txt` valgono come `files remove 1.txt` da un
ramo). `exit` torna su di un livello. `set default subshell <ramo|none>`
sceglie il ramo aperto all'avvio. Esempi:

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
exit
disk
dump
```

`run <file>` esegue un file `INSTALL` scritto in `INSTALLSCRIPT`, il linguaggio
dei pacchetti (vedi
[`docs/13-installscript.md`](build/local.os.build.files/docs/13-installscript.md)).

`/config/shellcmd` è il registro autoritativo: una chiave esiste solo se
compare lì **e** se il file dichiarato in `/tools/shell-tools` esiste davvero.
Le lingue traducono solo i messaggi, mai i nomi dei comandi; `set language`
salva la scelta in `/config/default-language` e la mantiene dopo il riavvio.

## 5. Come è organizzato il progetto

```
BrickOS\
├── brickos.ps1                  unico ingresso: Setup / Build / Run
├── disk.img                     l'unico disco, raw da 8 MiB
├── README.md                    questo file
├── AGENTS.md                    vincoli e stato per chi sviluppa
└── build\
    ├── local.os.build.files\              cosa entra nell'OS
    │   ├── include.txt          una riga per cartella
    │   ├── kernel\              sorgenti, divisi per area (vedi sotto)
    │   ├── tools\               bootloader e dichiarazioni dei comandi
    │   ├── files\  docs\  hardware\  config\  packages\
    └── local.os.build.tools\          script di build, mkimage, gen_isr
```

Il kernel è diviso in 9 aree con nomi inglesi, come l'albero dell'OS; ogni
file di codice ha un'intestazione che spiega ruolo, interfaccia, dipendenze e
limiti:

```
kernel\
├── boot\          start.asm, kernel.c       primo codice e ordine di avvio
├── common\        types.h, port.h, string   tipi, porte I/O e testo
├── video\         vga.c / vga.h             testo, colori e kprintf
├── memory\        gdt.c / gdt.h             descrittori di memoria
├── interrupt\     idt, isr, pic, timer      interrupt e clock
├── keyboard\      keyboard.c / .h           lettura dei tasti
├── disk\          ata.c / ata.h             lettura/scrittura settori
├── filesystem\    fs.c / fs.h               albero dei file in RAM e OSIMAGE1
└── shell\         shell.c / shell.h         albero dei comandi e INSTALLSCRIPT
```

La mappa completa, con cosa fa ogni file e come si legge un `.c`, è in
[`docs/12-mappa-del-kernel.md`](build/local.os.build.files/docs/12-mappa-del-kernel.md).

## 6. Documentazione

| File | Per chi |
|---|---|
| [`docs/GUIDA.md`](build/local.os.build.files/docs/GUIDA.md) | uso pratico: setup, build, run, `/files` |
| [`docs/COSA_CE.md`](build/local.os.build.files/docs/COSA_CE.md) | cosa si ha davanti, senza gergo |
| [`docs/00-parole-semplici.md`](build/local.os.build.files/docs/00-parole-semplici.md) | C, kernel, ring, interrupt, settore... |
| [`docs/12-mappa-del-kernel.md`](build/local.os.build.files/docs/12-mappa-del-kernel.md) | ogni cartella e ogni file del kernel, come leggere il codice |
| [`docs/13-installscript.md`](build/local.os.build.files/docs/13-installscript.md) | il linguaggio `INSTALLSCRIPT` dei file `INSTALL` |
| `docs/01` … `docs/11` | il corso, dal BIOS ai file |
| [`AGENTS.md`](AGENTS.md) | vincoli e checklist per chi modifica il progetto |

I documenti finiscono anche **dentro** l'OS: si leggono con
`cat /docs/GUIDA.md`.

## 7. Se qualcosa non parte

| Sintomo | Cosa fare |
|---|---|
| Setup si ferma su un download | controlla Internet e rilancia `-Action setup`; riprende da ciò che manca |
| `manca nasm` / `manca i686-elf-gcc` | rilancia Setup; se hai appena installato Python, chiudi e riapri PowerShell |
| QEMU non parte | rilancia Setup e accetta la finestra di Windows; oppure installalo da <https://qemu.weilnetz.de/w64/> |
| Build fallisce su `troppi nodi` o arena | togli file da `build/local.os.build.files` o alza i limiti in `kernel/filesystem/fs.h` e `mkimage.py` |
| Un comando risponde `comando sconosciuto` | deve stare in `/config/shellcmd` e in `/tools/shell-tools` |

## 8. Stato

Versione `v0.1.0-alpha.1`. Il kernel gira in **ring 0** (tutto il CPU è del
kernel): non ci sono processi utente, system call, rete o partizioni vere, ed è
voluto. Dettagli e prossimi passi in [`AGENTS.md`](AGENTS.md).
