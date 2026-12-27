# 10 - Build, `include.txt` e il menu `brickos.ps1`

Questa pagina spiega come BrickOS viene costruito e chi decide cosa finisce
dentro il disco. Non c'è nessun passaggio a qcow2: l'immagine prodotta è già
quella che QEMU usa.

## 1. Un solo punto di ingresso

```powershell
cd $env:USERPROFILE\BrickOS
powershell -ExecutionPolicy Bypass -File .\brickos.ps1
```

Il menu offre Setup, Build, Run, Build + Run, Differenze. `Setup` installa da
solo gli strumenti mancanti (Python, NASM, compilatore, QEMU). Ogni voce ha
anche una forma automatica:

```powershell
.\brickos.ps1 -Action setup
.\brickos.ps1 -Action build -Files keep
.\brickos.ps1 -Action build -Files reset
.\brickos.ps1 -Action build -Files merge
.\brickos.ps1 -Action run
```

`-Files` accetta solo `keep`, `reset`, `merge`. Senza `-Files` il default è
`keep`.

## 2. Albero della build

```
BrickOS\
├── brickos.ps1                 decisioni e menu
├── disk.img                    output
└── build\
    ├── local.os.build.files\             input: cosa entra nell'OS
    │   └── include.txt         la lista delle cartelle
    └── local.os.build.tools\         gli esecutori
        ├── build.ps1           nasm + gcc + ld + objcopy
        ├── toolpaths.ps1       dove stanno gli strumenti
        ├── mkimage.py          crea l'immagine
        ├── diskfiles.py        import/export/diff di /files
        ├── gen_isr.py          genera interrupt\isr_stubs.asm
        └── Makefile            variante Linux/WSL
```

## 3. Cosa fa `build.ps1`

1. assembla `stage1.asm` e `stage2.asm`;
2. esegue `gen_isr.py`, che riscrive `kernel\interrupt\isr_stubs.asm` (256 stub);
3. assembla `boot\start.asm` e `interrupt\isr_stubs.asm`;
4. compila i `.c` delle aree del kernel con `-ffreestanding -fno-pic -O2`,
   passando ogni cartella come percorso di include (`-I`);
5. linka `kernel.elf` con `link.ld`, poi `objcopy` produce `kernel.bin`;
6. chiama `mkimage.py`.

Se manca un compilatore, `brickos.ps1` non si blocca: se `kernel.bin` e i due
`.bin` di avvio esistono, ricrea solo l'immagine. Se non esistono nemmeno
quelli, spiega cosa installare e si ferma.

## 4. Cosa fa `mkimage.py`

1. controlla che `stage1.bin` sia esattamente 512 byte e finisca con `55 AA`;
2. scrive `stage1.bin` a LBA 0, `stage2.bin` a LBA 1, `kernel.bin` a LBA 8;
3. legge `include.txt` e costruisce l'elenco delle voci;
4. scrive `OSIMAGE1` a LBA 136;
5. lascia zero tutto il resto.

Regole della raccolta:

- una cartella elencata viene copiata ricorsivamente con lo stesso percorso;
- `@cartella` crea solo la cartella, vuota;
- i file `.o` e `.elf` vengono saltati;
- `kernel\kernel.bin` non viene copiato nell'albero: è già nella zona di boot
  e occuperebbe 33 KiB dell'arena in RAM;
- i file oltre 65.536 byte fermano la build con un errore;
- `hardware\disks\disk1.part1` diventa `hw:disk1.part1` dentro l'OS, perché
  Windows non permette i due punti nei nomi.

Alla fine `mkimage.py` controlla anche i limiti del VFS (160 nodi, 384 KiB di
contenuti) e stampa lo spazio libero: meglio un errore qui che un disco che
all'avvio mostra solo l'albero minimo.

## 5. `include.txt` oggi

```
kernel
@tools/boot-tools
tools/shell-tools
files
docs
hardware
config
```

Aggiungere una cartella significa aggiungere una riga e creare la cartella
sotto `build\local.os.build.files`. Non serve toccare altro.

## 6. Build su Linux/WSL

```bash
make -C build/local.os.build.tools          # compila e crea disk.img
make -C build/local.os.build.tools image    # solo immagine
make -C build/local.os.build.tools run      # avvia QEMU raw
make -C build/local.os.build.tools clean    # pulisce i prodotti
```

Serve `nasm`, `gcc` con supporto `-m32`, `ld`, `objcopy`, `python3`,
`qemu-system-i386`.

## 7. Cosa cambia e cosa richiede

**Cosa cambia:** un solo comando (`brickos.ps1`) gestisce tutto, e ogni Build
ricrea l'immagine da zero. Non esistono più script separati per il qcow2.

**Cosa richiede:** PowerShell con `winget` (Windows 10/11), Internet per il
primo Setup e QEMU. La scelta `/files` richiede che `disk.img` esista e sia
leggibile da `diskfiles.py`.

## 8. Se qualcosa non torna

| Sintomo | Causa probabile |
|---|---|
| `manca ...` all'avvio | percorso della toolchain diverso da `%TEMP%\opencode` |
| `MBR non valido` | `stage1.bin` non è 512 byte o manca `55 AA` |
| `file troppo grande` | un file in `local.os.build.files` supera 32 KiB |
| l'OS parte con poche cartelle | immagine troppo grande per l'arena da 384 KiB |
| Build ok ma modifiche assenti | il kernel non è stato ricompilato: manca il compilatore |
| `/files` vecchi | hai scelto `reset` o non avevi fatto `dump` |
