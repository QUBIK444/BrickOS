# 05 — I primi driver: schermo e tastiera

Un "driver" è solo codice che conosce i dettagli di un dispositivo e li
nasconde dietro un'interfaccia semplice. I nostri due driver sono piccoli,
ma contengono già tutti i concetti dei driver veri: indirizzi fissi, porte
I/O, buffer, gestione dello stato, interruzioni.

## VGA in modalità testo

All'avvio QEMU lascia la scheda video in modalità testo 80x25. Lo schermo
è una matrice di 2000 **word** a partire da 0xB8000:

```
0xB8000 + (riga * 80 + colonna) * 2
```

Ogni word è:

```
+---+---+
|ATR|CHR|   ATR = attributo, CHR = codice ASCII
+---+---+
```

Attributo `0x07` = grigio chiaro su nero. Per provare altri colori:

| Valore | Colore |
|---|---|
| 0x00 | nero |
| 0x01 | blu |
| 0x02 | verde |
| 0x04 | rosso |
| 0x07 | grigio chiaro |
| 0x0A | verde chiaro |
| 0x0F | bianco |
| 0x1F | bianco su blu |

`vga_putc()` gestisce tre casi: newline (a capo), backspace (indietro),
carattere normale. Quando `cx` raggiunge 80 richiama sé stesso con `\n`:
è una ricorsione di un solo livello, voluta e documentata.

Lo scroll è un'operazione di memoria: copiamo 24 righe una sopra l'altra e
puliamo l'ultima. Non esiste un comando hardware "scorri".

## Il cursore

Il cursore non è un carattere speciale: è un registro del CRTC. Si scrive
l'indice sulla porta 0x3D4 e il valore sulla 0x3D5:

```
indice 14 → parte alta della posizione
indice 15 → parte bassa della posizione
posizione = riga*80 + colonna
```

È il primo esempio di **porta indicizzata**: due porte, centinaia di
registri. Lo stesso pattern ritorna con il PIC e con l'ATA.

## Tastiera PS/2

La tastiera è collegata al controller 8042. Due porte:

| Porta | Uso |
|---|---|
| 0x60 | data: leggere lo scancode |
| 0x64 | status (in) / comando (out) |

Ogni tasto genera due eventi: **make** (premuto) e **break** (rilasciato).
Lo scancode ha il bit 7 a 1 nel break. Per questo `keyboard_irq()` fa:

```c
u8 raw = inb(0x60);
int released = raw & 0x80;
u8 code = raw & 0x7F;
if (released) return;
```

Leggere 0x60 è obbligatorio anche per i tasti che ci interessano: se non
svuoti il buffer, il controller non invia più nulla.

Useremo lo **Scancode Set 1**, il default del 8042 e di QEMU. Le tabelle
`plain[]` e `shifted[]` in `tastiera/keyboard.c` traducono scancode → ASCII. Shift
(0x2A sinistro, 0x36 destro) non produce un carattere: cambia solo uno
stato (`shift_down`) usato per scegliere la tabella.

Le tabelle non sono più `const`: partono dalla mappa US, ma `set kb it.kb`
può riscriverle leggendo un file da `/config/config-assets/kblayout/`. Ogni riga del file
ha il formato `scancode=ascii_normale,ascii_shift` in esadecimale, per
esempio `03=32,22`: il tasto 2 dà `2`, Shift+2 dà `"`. È il primo caso in
cui un driver cambia comportamento a runtime leggendo un file, senza
ricompilare il kernel. Vedi `docs/06`.

## Il ring buffer: produttore e consumatore

L'IRQ1 è il **produttore**: mette caratteri in `buffer[head]`.
La shell è il **consumatore**: legge da `buffer[tail]`.

```
 0                                    255
 +---------------------------------------+
 |   |   | a | b | c |   |   |   |   |   |
 +---------------------------------------+
         ^tail            ^head
```

Quando `head == tail` il buffer è vuoto e `kb_getc()` esegue `hlt`.
Quando `(head+1) % 256 == tail` è pieno: buttiamo il tasto invece di
sovrascrivere dati non letti.

È un classico **producer/consumer su buffer circolare**. Funziona senza
lock perché c'è un solo produttore e un solo consumatore, e perché su x86
le letture/scritture allineate di `u16` sono atomiche. Con più CPU o più
produttori servirebbero spinlock o sezioni critiche: lo vedremo con lo
scheduler.

## Eco dei caratteri

`kgetline()` non si limita a restituire caratteri: li mostra subito a schermo
con `vga_putc()` e gestisce backspace. È un "line discipline" minimale:
il kernel decide cosa succede mentre l'utente digita, non la shell.
Nei sistemi Unix questa funzione è nel driver del terminale, perché così
tutti i programmi ottengono stessa modifica di riga, history, ecc.

## Cosa manca

- Shift+number funciona, ma non Caps Lock, Ctrl, Alt, tasti F1-F12.
- Niente history delle righe (freccia su).
- Niente UTF-8: gestiamo solo ASCII.
- Niente USB: solo PS/2 emulato.

Aggiungerli è esercizio utile: la struttura a ring buffer resta identica,
cambia solo la tabella di traduzione e qualche stato.
