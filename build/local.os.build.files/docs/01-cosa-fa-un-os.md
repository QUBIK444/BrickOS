# 01 — Che cosa fa davvero un sistema operativo

## L'idea in una frase

Un OS è un **intermediario**: prende le risorse fisiche (CPU, memoria, disco,
tastiera, schermo) e le trasforma in astrazioni comode (processi, file,
directory, finestre, shell). Non "fa" nulla di magico: esegue istruzioni come
qualsiasi altro programma. La differenza è **quando** parte, **con quali
permessi** e **chi può fermarlo**.

## I tre strati

```
+-------------------------------------------------------+
| Applicazioni / shell        (ring 3, "utente")         |  <-- fase 2
+-------------------------------------------------------+
| Kernel: driver, filesystem, scheduler, syscall  (ring 0)|
+-------------------------------------------------------+
| Hardware: CPU, PIC, PIT, disco, VGA, tastiera          |
+-------------------------------------------------------+
```

Oggi noi siamo **tutto nel livello kernel**: la shell è una funzione C
chiamata da `kmain()`, gira in ring 0 e può scrivere direttamente a 0xB8000
o leggere le porte I/O. È un ottimo punto di partenza perché elimina una
variabile (il confine utente/kernel) mentre impariamo le altre.

## Perché esiste il ring 0

La x86 ha 4 livelli di privilegio (ring 0..3). Il CPU vieta a chi è in ring 3
di:
- eseguire `in`/`out` sulle porte hardware;
- cambiare GDT/IDT/PIC;
- accedere a memoria non mappata nel proprio page table;
- eseguire certe istruzioni privilegiate (`cli`, `lgdt`, ...).

Se un programma utente potesse farlo, un errore o un virus potrebbe
distruggere il sistema. Per questo il kernel sta in ring 0 e tutto il resto
sta in ring 3. Il passaggio avviene tramite **system call**, non con una
chiamata di funzione normale: `int 0x80` (o `sysenter`) esegue un gate
controllato che va in ring 0. Lo faremo nella fase 2.

## Cosa c'è già adesso

| Astrazione | Come è implementata oggi | Diventerà |
|---|---|---|
| `echo` | `vga_putc()` scrive a 0xB8000 | `write(1, buf, n)` |
| `cat` | `kb_getc()` dall'IRQ1 | `read(0, buf, n)` |
| `uptime` | `timer_ticks()` | `clock_gettime()` |
| "file" | albero di nodi in RAM + immagine `OSIMAGE1` su disco | VFS con più filesystem |
| "processo" | non esiste | PCB + scheduling |
| "comando" | tabella di funzioni + `/config/shellcmd` | `/tools/shell-tools/ls` eseguibile |

Nota il pattern: **la shell non dipende da come l'astrazione è implementata**,
dipende solo dalla sua interfaccia. Per questo potremo sostituire `fs.c` con
un filesystem su disco senza toccare `shell.c`. È il principio che rende
un OS modificabile.

## Cosa il kernel DEVE fare anche da subito

1. **Configurare l'ambiente**: GDT, IDT, PIC. Il BIOS lascia la CPU in uno
   stato "di convenienza", non in uno stato adatto a un OS.
2. **Gestire l'hardware**: non possiamo chiamare il BIOS dopo l'entry in PM
   (le routine BIOS sono a 16 bit e spesso non sono rientranti). Da quel
   momento siamo soli: ogni dispositivo va pilotato da noi.
3. **Essere determinato all'avvio**: sequenza di inizializzazione ordinata.
   Se abiliti le IRQ prima di installare l'IDT, il primo tick fa saltare la
   CPU a un indirizzo a caso.

## Il loop di un OS

Alla fine, ogni OS è un loop:

```
while (1) {
    dormi finsché non succede qualcosa;
    gestisci l'evento (IRQ, syscall, eccezione);
    torna a dormire;
}
```

Nel nostro kernel quel loop è dentro `shell_run()`: la `hlt` in `kb_getc()`
è il "dormi", l'IRQ1 è l'evento, la stampa del risultato è la gestione.
Quando aggiungeremo il scheduler, il loop diventerà "scegli il prossimo
processo" invece di "aspetta un tasto". La struttura concettuale resta.

## Domande da porti mentre leggi il codice

- Chi mette il primo valore nello stack? (stage2, prima del salto al kernel)
- Cosa succede se una IRQ arriva mentre siamo dentro un'altra IRQ? (interrupt
  gate disabilita le IRQ fino a `iretd`)
- Perché `ticks` è `volatile`? (viene scritto dall'handler, letto dal loop
  principale: senza `volatile` il compilatore potrebbe cachingarlo in un registro)
- Perché non usiamo `printf`? (perché `printf` suppose di avere una libc e un
  ambiente POSIX; qui l'ambiente siamo noi)
