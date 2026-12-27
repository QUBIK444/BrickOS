# 09 - L'immagine, `dump` e i comandi del disco

Il disco di BrickOS è un solo file raw: `disk.img`. Non c'è nessun `.qcow2`,
nessuna conversione, nessuna partizione da montare con strumenti esterni.
QEMU apre il file e lo tratta come un disco IDE.

## 1. Com'è fatta l'immagine

8 MiB divisi in settori da 512 byte:

| Zona | LBA | Contenuto |
|---|---|---|
| MBR | 0 | `stage1.bin`, 512 byte, firma `55 AA` |
| stage2 | 1 - 7 | `stage2.bin`, 350 byte usati |
| kernel | 8 - 135 | `kernel.bin`, 26.784 byte usati |
| dati | 136+ | `OSIMAGE1`: intestazione + una voce per file/cartella |

Il dettaglio byte per byte, con esempi di valori reali, sta in
`11-albero-e-bit.md`.

## 2. `OSIMAGE1` in breve

```
"OSIMAGE1"   8 byte
count        4 byte, little endian
riservato    4 byte, zero
per ogni voce:
  tipo       1 byte   (01 file, 02 cartella)
  nome_len   2 byte   little endian
  dati_len   4 byte   little endian
  nome       nome_len byte (ASCII)
  dati       dati_len byte
```

Non è un filesystem: non ci sono inode, bitmap, blocchi, journal o superblock.
È una lista. Il kernel la legge tutta in RAM all'avvio e la riscrive tutta con
`dump`.

## 3. `dump`

```
dump
```

Riscrive da LBA 136 in poi: magica, numero di voci, ogni voce con il suo
contenuto. Serve perché le modifiche fatte nella shell vivono solo in RAM.

**Cosa cambia:** prima `dump` l'immagine su disco era una fotografia
dell'albero in quel momento.
**Cosa richiede:** il driver ATA (`ata.c`) e che `disk.img` sia scrivibile.
Se QEMU è avviato con il disco in sola lettura, `dump` fallisce.

## 4. `mount`, `umount`, `df`

| Comando | Effetto |
|---|---|
| `mount hw:disk1.part1` | rilegge l'immagine da disco e sostituisce l'albero in RAM |
| `umount hw:disk1.part1` | torna all'albero minimo di emergenza |
| `df` | mostra nodi usati, byte dell'arena, settori dell'immagine |

`umount` non cancella il disco: stacca solo l'albero live. Il registro dei
comandi e i cataloghi delle lingue restano disponibili, perché servono alla
shell per funzionare anche senza immagine.

Il nome `hw:disk1.part1` è l'unico nome canonico del disco. Nomi come
`/dev/sda`, `sda1` o `C:` vengono rifiutati: sono concetti di altri sistemi.

## 5. Quello che il kernel non fa

- non monta il disco all'avvio se l'immagine non è valida: usa un albero
  minimo e lo dice;
- non salva automaticamente: solo `dump` scrive;
- non conosce il formato qcow2: vede solo settori.

## 6. `diskfiles.py`: guardare `/files` senza avviare QEMU

Lo script in `build\local.os.build.tools` legge l'immagine e confronta la cartella
`/files` con quella dell'host:

```powershell
python build\local.os.build.tools\diskfiles.py list   disk.img
python build\local.os.build.tools\diskfiles.py diff   disk.img build\local.os.build.files\files
python build\local.os.build.tools\diskfiles.py export disk.img build\local.os.build.files\files
python build\local.os.build.tools\diskfiles.py export disk.img build\local.os.build.files\files --mirror
```

`list` elenca i file, `diff` mostra solo dentro l'immagine / solo sull'host /
diversi, `export` li copia nella cartella host. `--mirror` cancella anche i
file host che non esistono nell'immagine: è quello che usa la scelta
"Mantieni" del menu.

## 7. Il flusso completo

```
Build  -> mkimage.py -> disk.img (immagine nuova)
Run    -> QEMU -> kernel -> fs_load_image() -> albero in RAM
uso    -> modifiche in RAM
dump   -> fs_dump_image() -> disk.img (immagine aggiornata)
Build  -> chiede /files -> diskfiles.py export -> mkimage.py -> nuova immagine
```

Ogni Build riparte da zero: l'unico ponte tra due build è `/files`.
