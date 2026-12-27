# 02 — Cosa succede quando premi Power

## Dal POST al MBR

1. Il processor esegue il firmware BIOS (o UEFI in modalità legacy/CSM).
2. Il BIOS fa il **POST** (Power-On Self Test), conta la RAM, inizializza
   PCI/USB/video.
3. Sceglie un dispositivo di boot. Noi gli diamo un'immagine raw con
   `-hda disk.img -boot c`: è il disco che nella shell chiamiamo
   `hw:disk1.part1` (Hardware, Disk 1, Partition 1).
4. Il BIOS legge il **primo settore** (LBA 0, 512 byte) e lo copia
   all'indirizzo fisico **0x7C00**.
5. Verifica che gli ultimi 2 byte siano `55 AA` (`dw 0xAA55` in NASM).
   Se non ci sono, passa al dispositivo successivo.
6. Salta a 0x7C00 con `CS:IP = 0x0000:0x7C00` (alcuni BIOS usano
   `0x7C0:0x0000`: due modi di indicare lo stesso indirizzo fisico).

Da quel momento il codice è **nostro**. Il BIOS è ancora disponibile come
"libreria di servizi" tramite interruzioni software (`int 10h`, `int 13h`,
`int 15h`), ma solo finché restiamo in real mode.

## Real mode: l'indirizzamento segmentato

In real mode i registri sono a 16 bit e l'indirizzo fisico si calcola:

```
fisico = segmento * 16 + offset
```

Esempi che equivalgono tutti a 0x7C00:

```
0000:7C00  →  0x0000*16 + 0x7C00 = 0x07C00
07C0:0000  →  0x07C0*16 + 0x0000 = 0x07C00
0400:3C00  →  0x0400*16 + 0x3C00 = 0x07C00
```

Questo è il motivo per cui `stage1.asm` azzera DS/ES/SS: con segmento 0,
l'offset è l'indirizzo fisico e la vita è semplice.

Limite: con 16 bit di offset si arriva al massimo a 0xFFFF + 0xFFFF*16 =
0x10FFEF, poco oltre 1 MiB. Sopra serve il gate A20 (prossimo documento).

## Perché 0x7C00

IBM PC del 1981: 0x7C00 = 31 KiB. Sotto c'era RAM per il bootloader, sopra
c'era spazio per stack e per i dati del BIOS. È una convenzione storica, non
un numero magico del processore. Tutti i bootloader lo usano.

## Cosa fa stage1 (512 byte, niente di più)

`tools/boot-tools/stage1.asm`:

```asm
cli
xor ax, ax
mov ds, ax          ; DS = ES = SS = 0
mov es, ax
mov ss, ax
mov sp, 0x7C00      ; stack cresce VERSO IL BASSO
sti
mov [boot_drive], dl
```

Perché `sp = 0x7C00` è sicuro? Lo stack parte esattamente dove inizia il
codice e cresce verso indirizzi minori: non sovrascrive il MBR in esecuzione.
Se invece mettessimo `sp = 0x7D00`, il primo `push` scriverebbe dentro il
nostro codice.

Il BIOS passa il disco in `DL`. È un dettaglio che tutti dimenticano: se lo
perdi, la lettura successiva va a caso.

## Leggere il disco: Int 13h AH=42h

CHS (Cylinder/Head/Sector) è il metodo vecchio, limitato a ~8 GiB e pieno di
conversioni. Usiamo LBA con "Extended Read": si prepara un **DAP** in memoria
e si passa `DS:SI` che lo punta.

| Offset DAP | Dimensione | Significato |
|---|---|---|
| 0 | 1 byte | 16 (dimensione del pacchetto) |
| 1 | 1 byte | 0 (riservato) |
| 2 | 2 byte | quanti settori leggere |
| 4 | 2 byte | offset di destinazione |
| 6 | 2 byte | segmento di destinazione |
| 8 | 8 byte | LBA di partenza (64 bit) |

Il nostro DAP legge 7 settori da LBA 1 e li mette in `0000:0600`.
`CF=1` dopo `int 13h` significa errore: stampiamo un messaggio e fermiamo
la CPU. È il nostro primo "error handling" a basso livello.

## Il salto a stage2

```asm
jmp 0x0000:0x0600
```

È un salto **far**: carica sia CS che IP. Serve perché non vogliamo ereditare
il CS del BIOS. Da qui in poi `stage2.asm` (ancora a 16 bit) fa il lavoro
sporco prima di passare ai 32 bit.

## Perché due stadi

Il MBR è 512 byte: non c'è spazio per A20, GDT, lettura del kernel e messaggi.
Lo stage1 ha **una sola responsabilità**: caricare lo stage2. È il primo
esempio di *separazione delle responsabilità* che incontri in questo corso.
Lo ritroverai nel bootloader di Linux (MBR → grub → kernel).

## Esperimento

Apri `tools/boot-tools/stage1.asm`, cambia `dw 0xAA55` in `dw 0x0000`, fai `make` e
avvia QEMU: il BIOS non boota. Rimetti la firma. Hai appena visto il
contratto più rigido di tutto il sistema: il settore di boot è validato
dal firmware, non dal tuo codice.
