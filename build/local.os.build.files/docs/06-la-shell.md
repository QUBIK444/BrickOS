# 06 — La shell: albero di comandi e sottoshell

La shell è il posto migliore per vedere l'astrazione in azione. Non sa nulla
di porte I/O, PIC, ATA o indirizzi VGA: chiama solo `kprintf()`, `kgetline()`,
`fs_lookup()` e le API del VFS. Tutto il resto è nascosto.

Il codice sta in `kernel/shell/shell.c`. Per ora la shell è **dentro il kernel**:
non è un binario avviabile, anche se `/tools/shell-tools/` contiene un file per
ogni comando. Il loader che renderà quei file eseguibili verrà dopo.

**Cosa cambia:** i comandi non sono più una lista piatta ma un **albero per
sottosistema**. All'avvio la shell è la **radice delle sottoshell**: mostra il
prompt `user@brickos./files>` (la cartella di lavoro è `/files`), ma non
esegue comandi: `help` elenca le sottoshell e si entra digitando il nome di un
ramo, per esempio `files`, che apre `files>`. Dentro `files>` valgono `remove
1.txt` e `rm 1.txt`; allo stesso modo `system memory read 0xB8000 16` si può
scrivere entrando in `system>` poi `memory>` e poi `read 0xB8000 16`. Da un
ramo si può comunque scrivere il percorso intero (`files remove 1.txt`) e
richiamare i comandi di root come fallback. Con `set default subshell <ramo>`
si sceglie il ramo aperto automaticamente all'avvio, oppure `none` per restare
alla radice.

**Cosa richiede:** i nomi sono fissi e non si traducono; `/config/shellcmd`
resta autoritativo e ora contiene chiavi puntate (`files.remove = ...`).
La lingua traduce solo i messaggi nei file `.lng` e la scelta (`set language`)
viene salvata in `/config/default-language`, così resta attiva dopo il riavvio;
anche la sottoshell predefinita è salvata in `/config/default-subshell`.

## Il REPL

`shell_run()` è un **REPL**: Read → Eval → Print → Loop.

```c
for (;;) {
    stampa il prompt             <- 'user@brickos./files> ' (radice) oppure 'files> '
    leggi una riga               <- kgetline(): IRQ1 + ring buffer
    dividi in parole             <- tokenizzazione in-place (max 8)
    alla radice: 'help' o entra nel ramo digitato
    dentro un ramo: risolvi il percorso nell'albero di /config/shellcmd
    esegui la funzione C
}
```

Questo è il modello di qualunque REPL. Cambiano i comandi, non la struttura.

## L'albero dei comandi

Ogni riga di `/config/shellcmd` dichiara una **chiave puntata**:

```
files          = /tools/shell-tools/files       <- RAMO (sottoshell)
files.rm       = /tools/shell-tools/rm          <- FOGLIA (alias)
files.remove   = /tools/shell-tools/rm          <- FOGLIA (alias)
system.memory.read = /tools/shell-tools/mem-read
```

- Una chiave **senza punto** è un ramo: digitandola da sola si entra nella
  sottoshell e il prompt diventa `<ramo> ` (per esempio `files> `).
- Una chiave **con un punto** è una foglia: il prefisso indica il
  sottosistema, l'ultima parola è il comando.
- All'avvio `scope` è vuoto (**radice delle sottoshell**): si può solo dare
  `help` o il nome di un ramo; qualunque altro comando risponde
  `prima entra in una sottoshell`. La cartella di lavoro resta `/files`.
- `exit` torna al livello superiore (da `system.memory>` a `system>`, poi alla
  radice); non è permesso dentro un `INSTALLSCRIPT`.
- I comandi di root (`help`, `clear`, `ls`, `cd`, `cat`, `vi`, `df`, `set`,
  `dump`, `run`, ...) restano richiamabili come fallback dentro un ramo: così
  `help`, `clear` e `set` funzionano sempre una volta entrati in una sottoshell.

Rami attuali: `system` (con `system.memory`), `files`, `disk`, `screen`,
`keyboard`, `config`. Esempi:

```
help                               # elenca le sottoshell
files                              # dalla radice, apre files>
remove 1.txt                       # dentro files>
files remove 1.txt                 # dentro un ramo, esegue senza cambiare prompt
files rm 1.txt                     # alias
exit                               # torna alla radice
system                             # apre system>
memory                             # apre system.memory>
read 0xB8000 16                    # legge 16 byte di memoria video
screen color 10 0                  # cambia i colori del testo
config commands                    # mostra /config/shellcmd
run /packages/esempio/INSTALL      # esegue uno script INSTALLSCRIPT
```

`execute_line()` alla radice accetta solo `help` e i rami registrati. Dentro
un ramo prova il prefisso più lungo partendo dallo scope corrente: per ogni
parola costruisce `chiave.parola` e interroga il registro. Quando trova una
foglia, le parole rimaste diventano i suoi argomenti. Se la riga contiene
**solo** un ramo, entra in quel ramo; se contiene un comando completo
(es. `files remove 1.txt`), esegue e lascia il prompt dov'era.
Gli `INSTALLSCRIPT` hanno `script_depth > 0` e non usano le sottoshell: le
loro righe sono comandi di root (o chiavi puntate) risolti dal registro.

## Prompt e stato

```c
if (scope[0]) kprintf("%s> ", scope);
else {
    current_path(path, sizeof path);
    kprintf("%s@%s.%s> ", current_user, hostname, path);
}
```

Alla radice delle sottoshell il formato è `utente@host.cartella-corrente`,
per esempio `user@brickos./files> `; dentro un ramo compare `files> `.
`current_path()` risale i genitori di `cwd` ed è usata anche da `pwd`: una
sola logica per due posti. All'avvio `cwd` è `/files`, indipendentemente dal
ramo predefinito.

Per ora l'utente è fittizio (`user`). Quando aggiungeremo gli utenti veri,
root sarà `!` (`USER_ROOT` in `shell.c`): il prompt cambierà una sola
variabile, senza toccare la formattazione.

Il prompt è un **effetto collaterale**, non un output del comando: serve a
dire "sto aspettando". Il colore viene impostato prima e ripristinato dopo.

`cwd`, `scope`, lingua, layout e registro sono **stato della shell**. Con più
processi ogni shell avrebbe il proprio; per ora ce n'è una sola e bastano
variabili statiche. È il primo esempio di perché serve un PCB
(Process Control Block).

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

Le righe misurano fino a 256 byte e il limite è di 8 parole: non esiste una
heap. Lo stesso `tokenize()` serve al REPL e all'interprete `INSTALLSCRIPT`.

## Due tabelle, due ruoli

```c
typedef void (*cmd_fn)(int argc, char **argv);

typedef struct {
    const char *name;
    cmd_fn fn;
} command_t;

/* Tabella C: QUALI funzioni esistono, e quali chiavi sono rami (fn == 0). */
static const command_t commands[] = {
    {"files", 0}, {"files.rm", cmd_rm}, {"files.remove", cmd_rm},
    /* ... */
};
```

La tabella dice **quali funzioni sono compilate**. Quali chiavi siano *ammesse*
lo dice `/config/shellcmd`, letto con `scan_shellcmd()`:

```c
static cmd_fn find_command(const char *name, int *is_branch)
{
    find_ctx_t c = { name, 0, 0, 0 };
    scan_shellcmd(cb_find, &c);   /* cerca "chiave = percorso" nel registro */
    command_known = c.found;
    *is_branch = c.branch;
    if (!c.found) return (cmd_fn)-1;
    return c.fn;                  /* 0 = ramo valido, (cmd_fn)-1 = non registrata */
}
```

`cb_find` fa tre controlli, in ordine:

1. la chiave è nel registro? Se no → `comando sconosciuto`;
2. il percorso indicato esiste davvero come file? Se no → `err.notfound`;
3. la chiave ha una funzione nella tabella C (oppure è un ramo)? Se no →
   `err.noexec` (tool presente ma non ancora eseguibile).

È questo che rende il registro **autoritativo**: non è un elenco decorativo.
Togli una riga da `/config/shellcmd` e quella chiave smette di esistere, anche
se la funzione C resta compilata.

`scan_shellcmd()` è un solo parser per tutto il file: salta i commenti che
iniziano con `#`, separa `chiave = valore`, ripulisce gli spazi e passa le due
stringhe a un callback. Lo usano `find_command()`, `cmd_help()` e il ripristino
del registro dopo `umount`.

Nei kernel veri questa idea ritorna nella syscall table e nella driver table.

## I comandi e cosa insegnano

| Comando | Concetto |
|---|---|
| `help`, `help files` | interfaccia utente minima, lista generata dal registro per ramo |
| `clear`, `screen color` | il video è uno stato che si può riscrivere e ricolorare |
| `echo` | argomenti e tokenizzazione |
| `ver`, `uptime`, `system.memory.read`, `system.memory.info` | informazioni su kernel, timer e memoria fisica |
| `pwd` | lo stato si ricostruisce risalendo i parent |
| `ls`, `files.list` | iterare una struttura dati ad albero |
| `cd` | validazione: non si entra in un file |
| `cat`, `files.show` | leggere il contenuto di un nodo (dall'albero in RAM) |
| `vi`, `files.edit` | creare e modificare un nodo: qui le modifiche sono in RAM |
| `mkdir`, `touch`, `rm`/`remove`, `cp`, `mv` | nodi, alias, copy e rename |
| `mount`, `umount`, `df`, `dump` | immagine, root minima, spazio usato, salvataggio |
| `set`, `config.*`, `keyboard.layout` | configurazione letta da file |
| `run <file>` | esecuzione di `INSTALLSCRIPT` (vedi `13-installscript.md`) |
| `reboot` | si può parlare all'hardware con una porta I/O |
| `exit` | si torna indietro di un livello nell'albero dei comandi |

Niente history, frecce, redirezione (`>`) o pipeline (`|`): servono un buffer di
riga più ricco, un parser di token speciali e — per le pipeline — i processi.

## `help` legge i file, non i cataloghi

`cmd_help()` non usa le chiavi `help.ls`, `help.cat`, ... dei file `.lng`.
Scorre il registro con `scan_shellcmd()` e, per ogni riga, apre il file
puntato e ne stampa la **prima riga**. Alla radice `help` mostra solo le
**sottoshell** (con `>` dopo il nome) e il suggerimento per entrarvi; dentro
un ramo mostra i rami figli e i comandi del ramo; `help files` mostra i figli
di `files` da qualunque livello.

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

Il testo sta in un buffer di `FS_FILE_MAX` byte (65536). Se il file esiste,
viene caricato nel buffer riscritto: è il caso in cui la shell **modifica**
l'albero. `fs_setdata()` aggiorna il nodo in RAM; per portare la modifica sul
disco devi usare `dump`. Non c'è più il write-through automatico di BrickFS.

## Il comando `set`

```
set language                    lingua corrente
set language en_US.lng          cambia e salva i messaggi
set default subshell            sottoshell predefinita all'avvio
set default subshell files      apre files> all'avvio (anche none)
set kb it.kb                    cambia la mappa tastiera
set kb                          mostra il layout attivo
set disk                        mostra il disco attivo
set disk d1p1                   sceglie la partizione attiva
```

La sintassi è `set <chiave> <valore>`; le chiavi (`language`, `default`, `kb`,
`disk`) sono fisse e non tradotte. È richiamabile anche come `config language`,
`config layout`, `config disk`, `keyboard.layout` e `disk.set`.
Il nome canonico della partizione è `hw:disk1.part1`, ma `d1p1` e `1` sono
accettati come scorciatoie.
`save_config()` scrive `/config/default-language` e `/config/default-subshell`
e chiama subito `fs_dump_image()`: lingua e sottoshell predefinita restano
attive dopo il riavvio. All'avvio `shell_run()` rilegge quei due file, valida
il nome del catalogo e il ramo nel registro, e applica ciò che trova.

`language` e `kb` richiedono un nome semplice con l'estensione giusta,
presente in `/config/config-assets/languages/` o `/config/config-assets/kblayout/`.
`valid_name()` rifiuta nomi con `/` o `\`: `set` non può leggere un file qualunque.
I percorsi vengono tenuti come **stringhe**, non come puntatori a nodi: dopo
un mount o un ripristino i nodi cambiano, le stringhe no.

I buffer in BSS per il catalogo lingua e per `/config/shellcmd` sono
`SHELL_CFG_MAX = 8192` byte ciascuno: non serve riservare `FS_FILE_MAX`
per due file di configurazione.

## Come funziona la traduzione

Ogni file `.lng` è un catalogo di righe `chiave=testo` con i messaggi della
shell: `title`, `hint`, `help.shells`, `help.title`, `help.roothint`,
`err.entersub`, `err.unknown`, `err.notfound`, `msg.scope`, `msg.scriptdone`,
... `tr(key)` cerca la chiave nel catalogo attivo e `say(key)` stampa il
valore. Se una chiave manca, compare la chiave stessa: una traduzione
dimenticata è immediatamente visibile.

`cmd_set` attiva il nuovo catalogo **prima** di stampare la conferma, così il
messaggio è già nella lingua scelta. I nomi dei comandi non passano mai da
`say()`: restano `files`, `remove`, `cat` anche in inglese.
**Si traducono i messaggi, non l'interfaccia dei comandi.**

## Come funziona il layout

Un file `.kb` contiene righe `scancode=ascii_normale,ascii_shift` in
esadecimale, per esempio `03=32,22` (tasto 2 → `2`, Shift+2 → `"`).
`kb_load()` ripristina la tabella US di partenza e applica le differenze del
file; l'IRQ1 da quel momento traduce gli scancode con le nuove tabelle.
Shift+2 dà `@` con `us.kb` e `"` con `it.kb`: è un effetto reale nel driver.

Sia la lingua sia il layout sono stato della shell, come `cwd` e `scope`:
quando arriveranno più processi andranno nel PCB insieme a directory corrente
e utente.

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
`mount` dopo un `umount` esaurirebbe i 160 slot con le dichiarazioni minime.

## Lo zeroing del BSS e l'ASSERT

Il flat binary non contiene i byte del BSS, quindi `start.asm` azzera
`_sbss.._ebss` con `rep stosb` prima di `kmain()`. Senza questo passo i nodi
del VFS partirebbero con spazzatura.

Il BSS arriva a `0x8F884`: la stack è a `0x130000` e `link.ld` ha
`ASSERT(_ebss < 0xA0000, ...)`. Sopra `0xA0000` non c'è RAM ma VGA/ROM: le
scritture sparivano silenziosamente e `cwd` non si aggiornava. L'ASSERT
trasforma quel bug in un errore di build.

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
messaggi di boot (`Immagine hw:disk1.part1 caricata (112 voci)`, ecc.). Se vuoi
che QEMU esca al reset, aggiungi tu `-no-reboot` a mano.

## Aggiungere un comando o un alias (esercizio)

1. Scrivi la funzione in `shell.c` (oppure riusa una esistente per un alias):

```c
static void cmd_hi(int argc, char **argv)
{
    kprintf("Ciao");
    for (int i = 1; i < argc; i++) kprintf(" %s", argv[i]);
    kprintf("\n");
}
```

2. Aggiungi la dichiarazione in cima e la riga alla tabella:
   `{"files.hi", cmd_hi},` (oppure `{"hi", cmd_hi},` per la radice).
3. Aggiungi `files.hi = /tools/shell-tools/hi` a `config/shellcmd`.
4. Crea il file `tools/shell-tools/hi` con una riga di descrizione:
   `hi: dice ciao`. `help` la legge da lì, non dai file `.lng`.
5. Aggiungi chiavi ai file `.lng` solo per frasi tradotte (per `help` non serve).
6. Ricompila: `mkimage.py` copia tutto in `disk.img` seguendo
   `build/local.os.build.files/include.txt`.

Il nome va scelto una volta e basta: non si traduce. La funzione resta nello
stesso file; se un giorno i comandi verranno spostati in file separati,
servirà una `.h` condivisa: è il momento in cui nasce un modulo.
