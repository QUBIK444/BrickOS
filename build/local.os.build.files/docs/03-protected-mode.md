# 03 — Dal real mode al protected mode

È il passaggio più delicato di tutto il boot. Tre cose devono succedere
nell'ordine giusto, altrimenti la CPU si riavvia o esegue spazzatura.

## 1. A20: il cancello che sblocca il Megabyte

Il 8086 aveva 20 linee di indirizzo. Con `FFFF:FFFF` si calcola 0x10FFEF,
ma la line 21 (A20, contando da 0) non esisteva: l'indirizzo "ruotava" a
0x0FFEF. Per mantenere compatibilità, gli AT successivi misero un gate che tiene
A20 a 0 per default.

Il BIOS non ce lo apre. Lo facciamo noi via porta 0x92:

```asm
in  al, 0x92
or  al, 0x02       ; bit 1 = A20 enable
and al, 0xFE       ; bit 0 = fast reset, NON toccarlo
out 0x92, al
```

Qui restiamo comunque sotto 1 MiB, quindi A20 non è strettamente necessario:
lo attiviamo perché è la porta d'ingresso al mondo dei 32 bit e perché qui
non fa male.

## 2. GDT: la tabella dei segmenti

In protected mode i registri di segmento non contengono più un indirizzo ma
un **selettore**, cioè un indice nella GDT (Global Descriptor Table).
Ogni descrittore è 8 byte:

```
 63            56 55            48 47            40 39            32
+---------------------------------------------------------------+
| base 31..24   | flags+lim 19..16 | access        | base 23..16   |
+---------------------------------------------------------------+
 31                              16 15                           0
+---------------------------------------------------------------+
| base 15..0                        | limit 15..0                  |
+---------------------------------------------------------------+
```

| Campo | Significato |
|---|---|
| base | indirizzo iniziale del segmento (noi: 0) |
| limit | ultimo indirizzo valido (noi: 0xFFFFF) |
| access bit 7 (P) | presente |
| access bit 6-5 (DPL) | privilegio: 00 = ring 0 |
| access bit 4 (S) | 1 = descrittore di codice/dati |
| access bit 3 (E) | 0 = dati, 1 = codice |
| access bit 2 (C/WA) | dati: scrivibile; codice: conforming |
| flags bit 7 (G) | granularità: 1 = limit in pagine da 4 KiB |
| flags bit 6 (D) | 1 = istruzioni a 32 bit |

I nostri tre descrittori:

| Indice | Selettore | Valore 64 bit | Significato |
|---|---|---|---|
| 0 | 0x00 | `00 00 00 00 00 00 00 00` | null: non usarlo mai |
| 1 | 0x08 | `00 CF 9A 00 00 00 FF FF` | codice ring 0, 4 GiB, 32 bit |
| 2 | 0x10 | `00 CF 92 00 00 00 FF FF` | dati ring 0, 4 GiB, 32 bit |

`0xFFFFF * 4096 + 4095 = 0xFFFFFFFF`: copriamo tutta la memoria con un
unico segmento. È il **flat memory model**: i segmenti esistono ancora, ma
non limitano più nulla. Il controllo vero arriverà con il paging.

Il bootloader carica la GDT con:

```asm
lgdt [gdtr]
```

dove `gdtr` è una struttura di 6 byte: `limit (2 byte)` + `base (4 byte)`.
Il limit è `sizeof(gdt) - 1` perché la CPU si aspetta l'**ultimo byte valido**.

## 3. CR0.PE e il far jump

```asm
cli
mov eax, cr0
or  eax, 1
mov cr0, eax
jmp 0x08:protected
```

Tre punti:

- `cli`. Non vogliamo interrupt mentre i registri di segmento sono a metà.
- `CR0` è il registro di controllo. Il bit 0 (`PE`, Protection Enable)
  attiva la protected mode. Da quel momento i vecchi valori di CS/DS non
  sono più indirizzi: sono selettori.
- Il **far jump è obbligatorio**: `jmp 0x08:...` ricarica CS con il
  selettore 0x08 e svuota la "pipeline" di decodifica a 16 bit. Se provi a
  continuare con un near jump, la CPU continua a eseguire come se fosse in
  real mode e si schianta. È l'errore classico di chi scrive bootloader.

Subito dopo, in `protected:` (BITS 32), ricarichiamo tutti gli altri
registri di segmento con 0x10 e mettiamo `esp = 0x90000`.

## Perché il kernel reinstalla la GDT

`stage2` ha già messo una GDT identica, quindi tecnicamente `gdt_init()`
nel kernel è ridondante. Lo facciamo apposta: il kernel deve possedere le
proprie strutture di sistema. Quando aggiungeremo ring 3, la GDT del
bootloader non basterà (serviranno selettori utente DPL=3 e una TSS), e
sarà il kernel a decidere.

## Cosa può andare storto (e come si riconosce)

| Errore | Sintomo |
|---|---|
| GDT non allineata a 8 byte | `lgdt` carica descrittori sbagliati, triple fault |
| `gdtr.limit` sbagliato | selettore fuori tabella → eccezione 13 (GPF) |
| dimenticato il far jump | reset immediato |
| DS/SS non ricaricati | Eccezione 10/12 durante il primo `push` |
| kernel linkato a un indirizzo diverso da dove è caricato | salto nel vuoto |

Una **triple fault** è il modo in cui la x86 dice "non riesco nemmeno a
gestire l'errore": la CPU resetta. In QEMU si vede il vecchio schermo
che ricompare. Se succede, il registro da controllare per primo è `gdtr`.
