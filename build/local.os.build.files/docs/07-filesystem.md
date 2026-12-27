# 07 — Il filesystem: albero in RAM e immagine su disco

`fs.c` è il **VFS** (Virtual File System): fornisce alla shell un albero di
nodi con una sola interfaccia. Non c'è più BrickFS: per ora l'albero live sta
in RAM e un comando esplicito (`dump`) lo scrive su disco.

```
Prima:  shell -> fs.c -> albero statico in RAM (ramfs)

Ora:    boot:   disk.img (OSIMAGE1, LBA 136+) -> fs_load_image() -> albero in RAM
        uso:    shell -> fs.c -> albero in RAM
        salvataggio: `dump` -> fs_dump_image() -> disk.img
```

Il formato dell'immagine è descritto in `docs/09-immagine-e-dump.md`, byte per
byte in `docs/11-albero-e-bit.md`, e la costruzione del disco in
`docs/10-build-e-include.md`.

**Cosa cambia e cosa richiede:** prima ogni modifica andava subito sul disco
(write-through); adesso resta in RAM fino a `dump`. Richiede che il driver ATA
legga e scriva settori, ma non richiede inode, bitmap o journal.

---

## 1. L'albero dentro l'OS

Quello che vedi con `ls /` non è la cartella del progetto: è un albero
ricostruito dall'immagine dentro `disk.img`.

```
/
├── kernel/                   sorgenti divisi per area (kernel.bin non è qui)
├── tools/
│   ├── shell-tools/          dichiarazioni dei comandi
│   └── boot-tools/           VUOTA finché non c'è il loader
├── files/                    file dell'utente (motd)
├── docs/                     README.txt + testi del corso
├── hardware/
│   ├── disks/hw:disk1.part1  descrizione del disco
│   ├── keyboard
│   ├── video
│   └── timer
└── config/
    ├── shellcmd              registro dei comandi
    └── config-assets/
        ├── languages/        it_IT.lng, en_GB.lng, en_US.lng
        └── kblayout/         us.kb, it.kb, uk.kb
```

`hw:disk1.part1` vuol dire **Hardware, Disk 1, Partition 1**: primo disco,
prima partizione. È il nome che abbiamo scelto noi: niente `/dev/sdX` e niente
`C:`. Per comodità la shell accetta anche `d1p1` e il solo numero `1`.

Sull'host la cartella è `BrickOS/` e contiene le stesse cartelle, più `build/`
che è solo sua. `build/local.os.build.files/include.txt` dice a `mkimage.py` cosa copiare
nell'immagine mantenendo gli stessi percorsi. I documenti lunghi stanno dentro
`/docs` senza limiti di 4096 byte: il nuovo formato arriva a 65536 byte per
file.

Winzola Windows: `:` non è ammesso nei nomi di file. Sull'host il disco si
chiama `hardware/disks/disk1.part1`; `mkimage.py` lo rinomina in
`/hardware/disks/hw:disk1.part1` dentro l'immagine.

---

## 2. Il registro `/config/shellcmd`

`/config/` contiene le **regole del sistema**. Il file `shellcmd` usa una
sintassi volutamente semplice:

```
# comando = percorso della dichiarazione (nomi fissi, non tradotti)
help  = /tools/shell-tools/help
ls    = /tools/shell-tools/ls
cat   = /tools/shell-tools/cat
mount = /tools/shell-tools/mount
dump  = /tools/shell-tools/dump
```

La shell lo legge all'avvio (`refresh_shellcmd()`) e lo tiene in cache come
stringa. `find_command()` cerca la riga, verifica che il percorso esista con
`fs_lookup()` e poi chiama la funzione C della tabella. È qui che il registro
diventa autoritativo: se togli una riga, il comando non esiste più.

I file in `/tools/shell-tools/` contengono una frase tipo
`kernel/shell/shell.c (dichiarazione: il loader di binari non c'è ancora).`: sono
**dichiarazioni**, non binari eseguibili. `help` legge la prima riga di quei
file e la stampa. Quando avremo il loader, i binari veri andranno nei percorsi
indicati senza cambiare la shell.

---

## 3. Il nodo in memoria

```c
typedef struct fs_node {
    char name[FS_NAME_MAX];       /* 32 */
    int  is_dir;
    struct fs_node *parent;
    struct fs_node *child;        /* primo figlio */
    struct fs_node *next;         /* fratello successivo */
    char *data;                   /* puntatore dentro l'arena, 0-terminato */
    u32  size;
} fs_node_t;
```

È una **lista di figli concatenata**: `child` punta al primo figlio, `next`
collega i fratelli. È il modo più semplice per rappresentare un albero senza
allocazioni.

I nodi stanno in un array statico di `MAX_NODES` (= 160). I **dati** dei file
stanno in un'arena condivisa di 384 KiB (`FS_ARENA_SIZE`). Il caricatore
dell'immagine scrive i byte direttamente nell'arena e i nodi puntano dentro:
evita di tenere due copie degli stessi dati, che esauriva i nodi e l'arena.

Il numero 96 non è arbitrario: 83 voci servono all'albero generato da
`mkimage.py`, il resto lascia spazio ai file nuovi. Più nodi significano più
BSS, e il BSS deve restare sotto 0xA0000.

Qui non ci sono inode né blocchi: un nodo è struttura + nome + puntatore ai
dati. Il disco è solo un modo per salvare e ricaricare quest'albero.

---

## 4. Risoluzione dei path

`fs_lookup(path, cwd)` gestisce:

- `/` iniziale → parte dalla root;
- `.` → resta dove sei;
- `..` → sale al `parent`;
- `/` multipli → ignorati;
- nome non trovato → `0` (che la shell traduce in errore).

Prova: `cd /config`, poi `cat config-assets/languages/it_IT.lng`, poi `pwd`.

Chi crea o rinomina ha bisogno di `(cartella, nome)` invece che di un path:
in `shell.c` c'è `split_path()` che separa l'ultimo componente. Per questo
`touch /files/prova.txt` crea il file **dentro** `/files`.

---

## 5. All'avvio e con `mount` / `umount`

`kernel.c` chiama `ata_init()` e poi `fs_init()`. Quest'ultimo invoca
`fs_load_image()`:

1. `fs_clear()` e creazione di una root vuota;
2. lettura di LBA 136, controllo della magica `OSIMAGE1`;
3. per ogni voce: creazione cartelle intermedie con `ensure_dir()` e file con
   `make_node_owned()` (dati già nell'arena, nessuna seconda copia).

Se il disco non risponde o la magica è sbagliata, resta un **ramfs minimo**
creato da `fs_minimal_tree()`: la shell parte comunque. Stampa:

```
Immagine non valida: albero minimo in RAM
```

Con `umount` si torna a questo albero minimo; con `mount hw:disk1.part1` si
ricarica l'immagine. Entrambi i comandi preservano registro e catalogo lingua,
altrimenti dopo `umount` non resterebbe nemmeno `mount` per tornare indietro
(vedi `docs/06-la-shell.md`).

---

## 6. Scritture: restano in RAM fino a `dump`

Non c'è più il write-through. Ogni modifica aggiorna solo l'albero in memoria:

| API del VFS | Effetto |
|---|---|
| `fs_setdata(n, data)` | aggiorna i byte del nodo nell'arena |
| `fs_create(dir, name, content)` | crea un nodo e copia il contenuto nell'arena |
| `fs_mkdir(dir, name)` | crea una cartella |
| `fs_delete(dir, n)` | stacca il nodo dalla lista dei figli |
| `fs_rename(dir, n, newname)` | cambia il nome nel nodo |

Per salvare devi scrivere `dump`: `fs_dump_image()` riscrive l'intera area da
LBA 136 con la magica, il numero di voci e le voci correnti. **Ricompilare
ricrea `disk.img` da zero**: le modifiche non salvate spariscono, e quelle
salvate si possono conservare solo scegliendo "Mantieni" nella Build.

---

## 7. Un solo formato: raw

`disk.img` non viene convertito. QEMU lo apre con `format=raw`, il kernel legge
gli stessi settori, `dump` scrive gli stessi byte. Non esistono file
intermedi, e nessuno strumento esterno deve capire il formato.

Per confrontare `/files` senza avviare QEMU c'è `build\local.os.build.tools\diskfiles.py`
(`list`, `diff`, `export`), descritto in `docs/09-immagine-e-dump.md`.

---

## 8. Cosa cambia rispetto a BrickFS

| Prima (BrickFS) | Adesso |
|---|---|
| `shell -> fs.c -> brickfs.c -> ata.c` | `shell -> fs.c -> RAM`, poi `dump -> ata.c` |
| Ogni scrittura andava subito sul disco | Le modifiche restano in RAM fino a `dump` |
| Inode, dirent, bitmap, blocchi da 512 byte | Voci sequenziali con percorso + bytes |
| Superblock `BRICKFS1` | Magica `OSIMAGE1` a LBA 136 |
| 4 slot snapshot copy-on-write | Nessuno snapshot |
| File limitati a 4096 byte | File fino a 65536 byte, arena da 384 KiB |

**Cosa richiede:** un driver ATA funzionante (`ata.c`) e la magica `OSIMAGE1`
a LBA 136. La entry MBR che descrive l'area (`tipo 0x7B`, inizio 136) è solo
documentazione: il kernel non la legge, va dritto al LBA 136.

Per i dettagli vedi:

- `docs/09-immagine-e-dump.md` — formato `OSIMAGE1`, `dump`, persistenza
- `docs/10-build-e-include.md` — `build/`, `include.txt`, `brickos.ps1`
- `docs/11-albero-e-bit.md` — albero dei file e byte del disco
