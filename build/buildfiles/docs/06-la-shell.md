# 06 — La shell: il primo "programma"

La shell è il posto migliore per vedere l'astrazione in azione. Non sa nulla
di porte I/O, PIC, ATA o indirizzi VGA: chiama solo `kprintf()`, `kgetline()`,
`fs_lookup()` e le API del VFS. Tutto il resto è nascosto.

Il codice sta in `kernel/shell/shell.c`. Per ora la shell è **dentro il kernel**: non
è un binario avviabile, anche se `/tools/shell-tools/` contiene un file per
ogni comando. Il loader che renderà quei file eseguibili verrà dopo.

## Il REPL

`shell_run()` è un **REPL**: Read → Eval → Print → Loop.

```c
for (;;) {
    stampa il prompt
    leggi una riga            <- kgetline(): IRQ1 + ring buffer
    dividi in parole         <- tokenizzazione in-place
    cerca in /config/shellcmd <- registro dei comandi (autoritativo)
    esegui la funzione C
}
```

Questo è il modello di qualunque REPL. Cambiano i comandi, non la struttura.
I nomi sono **quelli di Linux** (`help`, `ls`, `cd`, `cat`, `pwd`, `mkdir`,
`rm`, `cp`, `mv`, `echo`, `clear`, `mount`, `umount`, `df`, `set`, `dump`,
`reboot`, ...) e sono fissi: la lingua scelta con `set language` cambia i
messaggi, non questi nomi.

I vecchi nomi del corso (`hlp`, `cwd`, `lst`, `rd`, `wr`, `rst`, `snap`,
`lang`, ...) non sono più accettati e producono `comando sconosciuto`.

## Prompt e stato

```c
char path[128];
current_path(path, sizeof path);
vga_setcolor(0x0A, 0x00);
kprintf("%s@%s.%s> ", current_user, hostname, path);
vga_setcolor(0x07, 0x00);
```

Il formato è `utente@host.cartella-corrente`, per esempio
`user@brickos./tools> `. `current_path()` risale i genitori di `cwd` e viene
usata anche da `pwd`: una sola logica per due posti.

Per ora l'utente è fittizio (`user`). Quando aggiungeremo gli utenti veri,
root sarà `!` (`USER_ROOT` in `shell.c`): il prompt cambierà una sola
variabile, senza toccare la formattazione.

Il prompt è un **effetto collaterale**, non un output del comando: serve a
dire "sto aspettando". Il colore viene impostato prima e ripristinato dopo.

`cwd` è uno **stato del processo**. Con più processi ogni shell avrebbe il
proprio `cwd`; per ora ce n'è una sola e basta una variabile statica. È il
primo esempio di perché serve un PCB (Process Control Block).

## Tokenizzazione in-place

Invece di copiare le parole in nuovi buffer, modifichiamo la riga:

```
prima:  "cp  /files/motd /files/x\0"
         ^argv[0]     ^argv[1]     ^argv[2]

dopo:   "cp\0\0/files/motd\0/files/x\0"
         ^argv[0]     ^argv[1]     ^argv[2]
```

Gli spazi diventano `'\0'` e `argv[]` punta all'inizio di ogni parola.
Zero allocazioni, zero copie. È la stessa tecnica dei parser di
`kernel_cmdline` nei kernel veri.

Il limite a 8 argomenti è una scelta deliberata: qui non esiste una heap.

## Due tabelle, due ruoli

```c
typedef void (*cmd_fn)(int argc, char **argv);

typedef struct {
    const char *name;
    cmd_fn fn;
} command_t;

/* Tabella C: QUALI funzioni esistono. */
static const command_t commands[] = {
    {"help", cmd_help}, {"ls", cmd_ls}, {"cd", cmd_cd},
    {"set", cmd_set},   {"dump", cmd_dump}, {"reboot", cmd_reboot},
    /* ... */
};
```

La tabella dice **quali funzioni sono compilate**. Quali nomi siano *ammessi*
lo dice `/config/shellcmd`, letto con `scan_shellcmd()`:

```c
static cmd_fn find_command(const char *name)
{
    find_ctx_t c = { name, 0, 0 };
    scan_shellcmd(cb_find, &c);   /* cerca "name = percorso" nel registro */
    command_known = c.found;
    return c.fn;
}
```

`cb_find` fa tre controlli, in ordine:

1. il nome è nel registro? Se no → `comando sconosciuto`;
2. il percorso indicato esiste davvero come file? Se no → `err.notfound`;
3. il nome ha una funzione nella tabella C? Se no → `err.noexec`
   (tool presente ma non ancora eseguibile).

È questo che rende il registro **autoritativo**: non è un elenco decorativo.
Togli una riga da `/config/shellcmd` e quel comando smette di esistere, anche
se la funzione C resta compilata.

`scan_shellcmd()` è un solo parser per tutto il file: salta i commenti che
iniziano con `#`, separa `chiave = valore`, ripulisce gli spazi e passa le due
stringhe a un callback. Lo usano `find_command()`, `cmd_help()` e il ripristino
del registro dopo `umount`.

Nei kernel veri questa idea ritorna nella syscall table e nella driver table.

## I comandi e cosa insegnano

| Comando | Concetto |
|---|---|
| `help` | interfaccia utente minima, lista generata dal registro |
| `clear` | il video è uno stato che si può riscrivere |
| `echo` | argomenti e tokenizzazione |
| `ver`, `uptime` | informazioni/kernel e timer come risorsa condivisa |
| `pwd` | lo stato si ricostruisce risalendo i parent |
| `ls` | iterare una struttura dati ad albero |
| `cd` | validazione: non si entra in un file |
| `cat` | leggere il contenuto di un nodo (dall'albero in RAM) |
| `vi` | creare e modificare un nodo: qui le modifiche sono in RAM |
| `mkdir`, `touch`, `rm` | creazione/cancellazione di nodi e cartelle |
| `cp`, `mv` | copy e rename: due operazioni diverse sull'albero |
| `mount`, `umount`, `df` | immagine, root minima e spazio usato |
| `set` | configurazione letta da file (`language`, `kb`, `disk`) |
| `dump` | scrive l'immagine live in `disk.img` |
| `reboot` | si può parlare all'hardware con una porta I/O |

Niente history, frecce, redirezione (`>`) o pipeline (`|`): servono un buffer di
riga più ricco, un parser di token speciali e — per le pipeline — i processi.

## `help` legge i file, non i cataloghi

`cmd_help()` non usa le chiavi `help.ls`, `help.cat`, ... dei file `.lng`.
Scorre il registro con `scan_shellcmd()` e, per ogni riga, apre il file
puntato e ne stampa la **prima riga**:

```c
fs_node_t *n = fs_lookup(path, fs_root());
const char *s = n->data;
while (*s == '\n' || *s == '\r') s++;
const char *colon = s;
while (*colon && *colon != '\n' && *colon != ':') colon++;
if (*colon == ':') { s = colon + 1; while (*s == ' ') s++; }
/* stampa fino a fine riga */
```

Il file `/tools/shell-tools/ls` contiene per esempio:

```
ls: elenca una cartella
Sorgente: kernel/shell/shell.c (dichiarazione: il loader di binari non c'è ancora).
```

**Conseguenza pratica:** modifichi la descrizione, fai `dump`, riavvii e `help`
cambia senza ricompilare il kernel. La lingua del titolo (`help.title`) viene
invece dal catalogo attivo.

## Path con cartelle: `split_path()`

`fs_lookup()` accetta un path intero, ma `fs_create()` e `fs_mkdir()` vogliono
`(cartella, nome)`. `split_path()` separa l'ultimo componente e risolve la
cartella madre:

```
touch /files/prova.txt
      -> dir = /files, name = "prova.txt"
      -> fs_create(dir, name, "")
```

è il motivo per cui `touch /files/prova.txt` crea il file dentro `/files` invece
di creare un file chiamato `/files/prova.txt` dentro la cartella corrente
(era un bug reale, corretto). La stessa funzione serve a `mkdir`, `cp`, `mv`,
`vi` e al ripristino delle dichiarazioni dopo `umount`.

## L'editore `vi`

`vi nome.txt` apre un editore a righe. Ogni riga digitata viene aggiunta al
file; dentro l'editore valgono solo tre comandi:

| Tasto | Effetto |
|---|---|
| `!` | mostra il testo scritto finora |
| `-` | rimuove l'ultima riga |
| `.` | salva ed esce |

Esempio:

```
cd /files
vi prova.txt
Editore di prova.txt
  ! mostra | - rimuove ultima riga | . salva ed esce
: Ciao
: Seconda riga
: .
salvato: prova.txt (17 byte)
cat prova.txt
```

Il testo sta in un buffer di `FS_FILE_MAX` byte (32768). Se il file esiste,
viene caricato nel buffer riscritto: è il caso in cui la shell **modifica**
l'albero. `fs_setdata()` aggiorna il nodo in RAM; per portare la modifica sul
disco devi usare `dump`. Non c'è più il write-through automatico di BrickFS.

## Il comando `set`

```
set language              lingua corrente
set language en_US.lng    cambia i messaggi
set kb it.kb              cambia la mappa tastiera
set kb                    mostra il layout attivo
set disk                  mostra il disco attivo
set disk d1p1             sceglie la partizione attiva
```

La sintassi è `set <chiave> <valore>`; le chiavi (`language`, `kb`, `disk`)
sono fisse e non tradotte. Il nome canonico della partizione è
`hw:disk1.part1`, ma `d1p1` e `1` sono accettati come scorciatoie.

`language` e `kb` richiedono un nome semplice con l'estensione giusta,
presente in `/config/config-assets/languages/` o `/config/config-assets/kblayout/`.
`valid_name()` rifiuta nomi con `/` o `\`: `set` non può leggere un file qualunque.
I percorsi vengono tenuti come **stringhe**, non come puntatori a nodi: dopo
un mount o un ripristino i nodi cambiano, le stringhe no.

## Come funziona la traduzione

Ogni file `.lng` è un catalogo di righe `chiave=testo` con i messaggi della
shell: `title`, `hint`, `help.title`, `err.unknown`, `err.notfound`,
`msg.mounted`, `msg.dumped`, ... `tr(key)` cerca la chiave nel catalogo attivo
e `say(key)` stampa il valore. Se una chiave manca, compare la chiave stessa:
una traduzione dimenticata è immediatamente visibile.

`cmd_set` attiva il nuovo catalogo **prima** di stampare la conferma, così il
messaggio è già nella lingua scelta. I nomi dei comandi non passano mai da
`say()`: restano `help`, `ls`, `cat` anche in inglese.
**Si traducono i messaggi, non l'interfaccia dei comandi.**

## Come funziona il layout

Un file `.kb` contiene righe `scancode=ascii_normale,ascii_shift` in
esadecimale, per esempio `03=32,22` (tasto 2 → `2`, Shift+2 → `"`).
`kb_load()` ripristina la tabella US di partenza e applica le differenze del
file; l'IRQ1 da quel momento traduce gli scancode con le nuove tabelle.
Shift+2 dà `@` con `us.kb` e `"` con `it.kb`: è un effetto reale nel driver.

Sia la lingua sia il layout sono stato della shell, come `cwd`: quando
arriveranno più processi andranno nel PCB insieme a directory corrente e
utente.

## `mount`, `umount` e il registro

`cmd_mount()` ricarica l'immagine `OSIMAGE1` da LBA 136 e sostituisce l'albero.
`cmd_umount()` torna al ramfs minimo. Il problema: il ramfs minimo non contiene
né i comandi né i cataloghi lingua. Senza precauzioni, dopo `umount` resterebbe
solo `help` e non ci sarebbe più nemmeno `mount` per tornare indietro.

La soluzione in `cmd_umount()`:

1. copia `/config/shellcmd` e il catalogo `.lng` attivo in buffer statici;
2. chiama `fs_minimal_tree()`;
3. `scan_shellcmd(cb_restore_decl)` ricrea nel ramfs minimo un file
   dichiarazione per ogni riga del vecchio registro;
4. riscrive registro e catalogo nei nodi appena creati;
5. aggiorna la cache con `refresh_lang()` e `refresh_shellcmd()`.

`fs_load_image()` a sua volta ricomincia da una root vuota: senza questo, un
`mount` dopo un `umount` esaurirebbe i 96 slot con le dichiarazioni minime.

## Lo zeroing del BSS e l'ASSERT

Il flat binary non contiene i byte del BSS, quindi `start.asm` azzera
`_sbss.._ebss` con `rep stosb` prima di `kmain()`. Senza questo passo i nodi
del VFS partirebbero con spazzatura.

Il BSS è cresciuto fino a ~0x8E364: la stack è stata spostata a 0x130000 e
`link.ld` ha `ASSERT(_ebss < 0xA0000, ...)`. Sopra 0xA0000 non c'è RAM ma
VGA/ROM: le scritture sparivano silenziosamente e `cwd` non si aggiornava.
L'ASSERT trasforma quel bug in un errore di build.

## Il bug del backspace

`vga_putc('\b')` scrive uno spazio nella cella precedente, oltre a spostare il
cursore. Prima il carattere cancellato restava sullo schermo e ricompariva
come "fantasma". Se il cursore è a inizio riga, risale alla riga precedente,
colonna 79: il video è un array lineare di 80 colonne.

## Il `reboot`

`cmd_reboot()` scrive `0xFE` nella porta `0x64` del controller PS/2: è un
reset hardware della CPU, non una "uscita" della shell. Poi il kernel resta
in `hlt` perché il reset arriva prima che la CPU riprenda.

**Il reboot sembrava non funzionare**: in realtà `build.ps1` e `Makefile`
avviavano QEMU con `-no-reboot`, che fa **uscire l'emulatore** quando la CPU
si resetta. Ora il flag è stato tolto: digitando `reboot` ricompaiono i
messaggi di boot (`Immagine hw:disk1.part1 caricata (83 voci)`, ecc.). Se vuoi
che QEMU esca al reset, aggiungi tu `-no-reboot` a mano.

## Aggiungere un comando (esercizio)

1. Scrivi la funzione in `shell.c`:

```c
static void cmd_hi(int argc, char **argv)
{
    kprintf("Ciao");
    for (int i = 1; i < argc; i++) kprintf(" %s", argv[i]);
    kprintf("\n");
}
```

2. Aggiungi la dichiarazione in cima e la riga alla tabella:
   `{"hi", cmd_hi},`.
3. Aggiungi `hi = /tools/shell-tools/hi` a `config/shellcmd`.
4. Crea il file `tools/shell-tools/hi` con una riga di descrizione:
   `hi: dice ciao`. `help` la legge da lì, non dai file `.lng`.
5. Aggiungi la chiave `help.hi=...` a tutti i file `.lng` solo se vuoi una
   frase tradotta altrove (per `help` non serve).
6. Ricompila: `mkimage.py` copia tutto in `disk.img` seguendo
   `build/buildfiles/include.txt`.

Il nome `hi` va scelto una volta e basta: non si traduce. La funzione resta
nello stesso file; se un giorno i comandi verranno spostati in file separati,
servirà una `.h` condivisa: è il momento in cui nasce un modulo.
