BrickOS - documentazione
========================

Tutti i testi stanno in build/local.os.build.files/docs e vengono copiati dentro
disk.img (cartella /docs) da build/local.os.build.files/include.txt. Si leggono
dall'OS con `cat /docs/nome.md`.

Prima di tutto:

  00-parole-semplici.md           C, kernel, ring, interrupt, settore...
  COSA_CE.md                      cosa hai davanti, senza gergo

Corso, in ordine:

  01-cosa-fa-un-os.md             cosa fa un sistema operativo
  02-boot-e-real-mode.md          il BIOS e il primo settore
  03-protected-mode.md            il passaggio a 32 bit
  04-interrupt.md                 IDT, PIC, eccezioni, IRQ
  05-i-driver-vga-e-tastiera.md   schermo e tastiera
  06-la-shell.md                  albero dei comandi, sottoshell, registro, lingua
  07-filesystem.md                VFS in RAM e immagine
  08-laboratorio.md               esperimenti in QEMU
  09-immagine-e-dump.md           OSIMAGE1, dump, mount, df
  10-build-e-include.md           brickos.ps1, build, include.txt
  11-albero-e-bit.md              ogni cartella e ogni byte del disco
  12-mappa-del-kernel.md          il kernel cartella per cartella e file per file
  13-installscript.md             il linguaggio degli file INSTALL dei pacchetti

Guida pratica:

  GUIDA.md      setup automatico, build, run, /files

Albero dentro l'OS:

  /kernel             sorgenti divisi per area (boot, video, ...)
  /tools/shell-tools  una dichiarazione per comando e per ramo
  /tools/boot-tools   vuota finche' non c'e' il caricatore
  /files              i file dell'utente
  /docs               questo file e i testi del corso
  /hardware           descrizioni di video, tastiera, timer, dischi
  /config             shellcmd, languages/, kblayout/
  /packages           pacchetti di esempio con file INSTALL in INSTALLSCRIPT

Il disco e' un solo file raw, disk.img. Niente qcow2. `dump` riscrive
l'albero in RAM dentro l'immagine; `brickos.ps1` ricrea disk.img e chiede
come conservare /files.
