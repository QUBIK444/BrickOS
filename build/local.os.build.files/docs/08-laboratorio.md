# 08 — Laboratorio: rompi cose (in sicurezza)

La teoria entra davvero quando vedi il sistema rompersi e sai perché.
Qualsiasi esperimento qui sotto è sicuro: QEMU è una macchina virtuale.

## Preparazione

```powershell
cd $env:USERPROFILE\BrickOS
powershell -ExecutionPolicy Bypass -File .\brickos.ps1      # poi 2 = Build, 3 = Run
```

Su Linux/WSL: `make -C build/local.os.build.tools` poi `make -C build/local.os.build.tools run`.

Per avere il monitor QEMU a portata di mano, avvia QEMU a mano con
`-monitor stdio`:

```powershell
qemu-system-x86_64 -drive file=disk.img,format=raw,if=ide -boot c -m 128 -monitor stdio
```

Dalla prompt QEMU puoi fare:

```
(qemu) info registers
(qemu) xp /16x 0x20000
(qemu) xp /8x 0xB8000
(qemu) x /8i 0x20000
```

`xp` legge memoria fisica, `x` disassembra memoria virtuale, `info
registers` mostra i registri. Sono gli strumenti che sostituiscono gdb
quando non hai ancora un debugger.

## Esperimento 1 — la firma del MBR

In `tools/boot-tools/stage1.asm` cambia `dw 0xAA55` in `dw 0x0000`.

**Atteso**: QEMU dice "No bootable device".

**Lezione**: il BIOS verifica la firma prima di fidarsi del settore. Il
tuo codice non parte nemmeno.

Ripristina e ricompila.

## Esperimento 2 — indirizzo di caricamento sbagliato

In `tools/boot-tools/stage2.asm` cambia `KERNEL_SEG equ 0x2000` in `0x3000`.
Il kernel viene caricato a 0x30000 ma `link.ld` lo aspetta a 0x20000.

**Atteso**: salto nel vuoto, triple fault o caratteri casuali.

**Lezione**: bootloader e linker condividono un **contratto sull'indirizzo**.
Se lo rompi, nessun compilatore ti avvisa: è uno dei pochi bug che il
toolchain non può prendere.

## Esperimento 3 — guarda il codice macchina

Dal monitor di QEMU (non dalla shell):

```
(qemu) x /8i 0x20000
```

Il comando `dump` della shell serve a salvare **l'immagine dei file**, non a
guardare la memoria: per quello c'è il monitor. I primi byte a 0x20000 sono il
setup dei segmenti fatto da `kernel/boot/start.asm`.

**Lezione**: il file `kernel.bin` non è un concetto astratto: è esattamente
una copia di quei byte, messi a LBA 8 da `build/local.os.build.tools/mkimage.py`.

## Esperimento 4 — il video è memoria

```
(qemu) xp /32bx 0xb8000
```

Ora scrivi qualcosa da shell e ripeti dal monitor: i byte cambiano. Cambia
riga/colonna e osserva l'offset: `riga*80 + colonna`, molte volte 2.

**Lezione**: non esiste una "API di stampa" a basso livello. Esiste un
indirizzo di memoria condiviso tra CPU e scheda video.

## Esperimento 5 — eccezioni con EIP

Aggiungi temporaneamente in `kernel.c`, subito dopo `vga_init()`:

```c
volatile int zero = 0;
kprintf("%d", 1 / zero);
```

**Atteso**: schermo rosso, "ECCEZIONE 0: Divide by zero", EIP visibile.

Prendi quell'EIP e in QEMU:

```
(qemu) x /4i 0x<EIP>
```

**Lezione**: l'EIP salvato nella `registers_t` dice esattamente quale
istruzione ha generato il fault. È il modo in cui si debugga un kernel
senza gdb.

Rimuovi il codice dopo il test.

## Esperimento 6 — dimentica l'EOI

Commenta `pic_eoi()` in `isr.c` per le IRQ.

**Atteso**: il primo tasto funziona, poi la tastiera muore. Il timer pure.

**Lezione**: il PIC resta in attesa di un segnale di fine. Uno dei bug più
comuni nei driver a interrupt.

## Esperimento 7 — aggiungi un comando

Segui `docs/06`, aggiungi `hi`, ricompila, prova `hi mondo`.

**Lezione**: il costo di una nuova funzionalità è una riga nella tabella
quando l'architettura è pulita.

## Esperimento 8 — naviga il filesystem

```
pwd
ls /
ls /tools
ls /hardware
ls /files
cat /docs/README.txt
cat /files/motd
cat /hardware/disks/hw:disk1.part1
cd /files
vi prova.txt
cat prova.txt
```

**Lezione**: `fs_lookup()` è un piccolo parser di path; gestire `..`
significa solo seguire `parent`. Tutto l'albero è in RAM: `ls` non legge il
disco a ogni comando.

Prova anche: crea un file con `touch /files/prova.txt`, poi `dump`, poi
`reboot`: il file c'è ancora. Senza `dump`, dopo il reboot sparisce.

## Checklist quando non boota

1. `disk.img` esiste e l'MBR ha AA55? (`xxd -l 512 disk.img | tail`)
2. `tools/boot-tools/stage1.bin` è esattamente 512 byte?
3. `kernel/kernel.bin` sta dentro i 128 settori riservati (64 KiB)?
4. A LBA 136 c'è la magica `OSIMAGE1`? (`xxd -s 69632 -l 16 disk.img`)
5. `link.ld` e `KERNEL_SEG` concordano su 0x20000?
6. L'IDT è installata prima di abilitare le IRQ?
7. Il PIC riceve EOI?
8. La GDT ha tre descrittori e `lgdt` punta alla base giusta?

Se tutto questo è a posto e non parte ancora, la colpa è quasi sempre
un TStruct sbagliato o una sezione linkata nell'ordine sbagliato: controlla
`kernel.elf` con `objdump -h`.
