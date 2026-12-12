# 04 — Interrupt: come il CPU ti avvisa

Un interrupt è un cambio di controllo **asynchrono**: il CPU smette quello
che sta facendo, salva lo stato, esegue un handler, poi torna indietro.
Senza interrupt un OS dovrebbe fare polling continuo e non potrebbe mai
dormire.

## Due famiglie diverse

| Intervallo | Origine | Nome |
|---|---|---|
| 0..31 | CPU (errori) | eccezioni / fault |
| 32..255 | dispositivi o software | interrupt |

Le eccezioni non sono "richieste": sono **errori del codice**: divisione per
zero (0), opcode non valido (6), page fault (14), general protection (13).
La IRQ è una richiesta di servizio: timer scaduto, tasto premuto, disco
pronoto.

Il numero 0..255 è l'indice nella **IDT** (Interrupt Descriptor Table).

## Il PIC a due chip

La x86 ha due 8259A in cascata:

```
IRQ 0..7   → master  → vettori 0x20..0x27 (32..39)
IRQ 8..15  → slave   → vettori 0x28..0x2F (40..47)
                         \
                          collegata alla IRQ2 del master
```

Per default la IRQ0 è il vettore 8, ma 0..31 sono riservati alle eccezioni:
se non li spostassimo, la IRQ0 verrebbe gestita come "double fault".
`pic_init()` fa questo con le ICW (Initialization Command Words) scritte
sulle porte 0x20/0x21 (master) e 0xA0/0xA1 (slave):

| Passo | Porta | Valore | Perché |
|---|---|---|---|
| ICW1 | 0x20 / 0xA0 | 0x11 | modo 8086 |
| ICW2 | 0x21 / 0xA1 | 0x20 / 0x28 | nuovo offset vettori |
| ICW3 | 0x21 / 0xA1 | 0x04 / 0x02 | slave sulla IRQ2 |
| ICW4 | 0x21 / 0xA1 | 0x01 | fine init |
| OCW1 | 0x21 / 0xA1 | 0xFF | maschera tutto |

Poi abilitiamo solo IRQ0 (timer) e IRQ1 (tastiera) con `pic_enable()`.
La maschera è **attiva basso**: bit=1 → IRQ bloccata.

## IDT e gate

Ogni entry IDT è un gate a 8 byte con: offset del gestore (split in due
metà), selettore del codice (0x08), attributi. Usiamo `0x8E`:

```
bit 7    P  = 1     presente
bit 6-5  DPL= 00    solo ring 0 può invocarlo via software
bit 4    S  = 0     gate di sistema
bit 3-0      0110   interrupt gate a 32 bit
```

Un **interrupt gate** disattiva automaticamente le IRQ (`cli`) all'ingresso
e le riattiva con `iretd`. Per questo i nostri handler non mettono `cli/sti`:
non possono essere interrotti da un'altra IRQ annidata. È una scelta di
semplicità; un OS avanzato può usare trap gate per permettere nesting.

**Attenzione al flag IF globale.** Il bootloader esegue `cli` prima dello
switch in protected mode, e `EFLAGS.IF` resta a 0: installare IDT e PIC non
basta. Se il kernel non esegue `sti`, il PIC ha pure le IRQ in sospeso
(`IRR=03`) ma nessuna viene mai consegnata, e `hlt` non si sveglia. È un bug
reale che può capitare durante lo sviluppo: controlla sempre `info registers`
e cerca `IF` in `EFLAGS` (0x202 = acceso, 0x046 = spento).

## Lo stack a ogni interrupt

Il CPU spinge automaticamente: `EFLAGS`, `CS`, `EIP` (e `ESP`, `SS` se
venivamo da ring 3). Per alcune eccezioni spinge anche un **error code**:
8, 10, 11, 12, 13, 14, 17. Chiunque scriva un IDT deve occuparsene, perché
se no l'handler si schifa di 4 byte e `iretd` torna all'indirizzo sbagliato.

`tools/gen_isr.py` genera due famiglie di stub:

```asm
; senza error code
push dword 0        ; campo uniforme
push dword 14       ; numero interrupt
jmp isr_common

; con error code (CPU l'ha già messo)
push dword 13
jmp isr_common
```

In questo modo `isr_common` costruisce sempre la stessa `registers_t`:

```
[edi][esi][ebp][esp][ebx][edx][ecx][eax][ds][es][fs][gs]
[int_no][err_code][eip][cs][eflags][useresp][ss]
```

`isr_handler()` in C riceve un puntatore a questa struct. Stampa il numero
di eccezione e l'EIP: sapere **dove** è successo è il 90% del debug kernel.

## EOI: il segnale di "fatto"

Il PIC non sa quando il software ha finito: glielo dobbiamo dire scrivendo
`0x20` sulla porta di comando:

```c
if (irq >= 8) outb(0xA0, 0x20);
outb(0x20, 0x20);
```

Se l'IRQ arriva dalla slave, serve EOI a **entrambi** i chip. Dimenticare
l'EOI è il bug classico: il sistema parte, gestisce un solo tasto e poi
silenzio assoluto.

## Il timer PIT

Il 8253/8254 ha un cristallo a 1193180 Hz. Per avere 100 tick/s:

```
divisore = 1193180 / 100 = 11931
```

Si programma il canale 0 in modalità 3 (square wave) scrivendo `0x36` su
0x43, poi il divisore byte basso/byte alto su 0x40. Ogni 10 ms scatta IRQ0
e `timer_tick()` incrementa `ticks`.

`volatile` non è decorativo: `ticks` è scritto dall'handler e letto dal loop
principale. Senza `volatile` il compilatore potrebbe tenerlo in un registro
e non rileggere mai il nuovo valore.

## HLT come "dormi"

```c
while (head == tail) __asm__ volatile ("hlt");
```

`hlt` ferma il processore fino alla prossima interrupt. È il risparmio
energetico più semplice che esista e la dimostrazione pratica che le IRQ
sono il cuore di un OS a eventi: non sprechiamo cicli a controllare la
tastiera, aspettiamo che sia lei a svegliarci.
