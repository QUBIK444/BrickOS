# COSA C'È - BrickOS spiegato senza gergo

Questo file risponde a una domanda sola: **che cosa ho davanti?**
Nessun pezzo di codice, solo cose concrete.

## 1. L'idea in una frase

BrickOS è un piccolo sistema operativo completo, costruito da zero, che vive
in un unico file da 8 MiB chiamato `disk.img`. Lo apri con QEMU, che simula un
vecchio PC, e vedi una shell come quella di Linux.

## 2. Le tre cose che vedi nella cartella

```
BrickOS\
├── brickos.ps1    il telecomando: un menu per fare tutto
├── disk.img       il disco: un file da 8 MiB che contiene il sistema
└── build\         la fabbrica: sorgenti e script
```

- **`brickos.ps1`** non contiene il sistema: lo costruisce e lo avvia.
  Doppio clic non basta: si lancia da PowerShell.
- **`disk.img`** è il sistema già pronto. Non è una cartella, è un file.
  Dentro c'è tutto: il programma che parte per primo, il kernel, i documenti,
  la configurazione e i tuoi file.
- **`build\`** è la fabbrica. Contiene i testi sorgente, le istruzioni per
  compilare e gli script. Non serve per usare il sistema: serve per
  modificarlo.

## 3. Che cosa succede quando premi "Run"

1. `brickos.ps1` avvia QEMU, un programma che finge di essere un PC.
2. QEMU guarda il primo pezzetto di `disk.img` e ci trova le istruzioni di
   avvio, come un PC vero guarda il primo settore del disco.
3. Quelle istruzioni caricano il kernel, il programma principale.
4. Il kernel accende lo schermo, la tastiera e il disco, legge l'albero dei
   file dall'immagine e ti mostra il prompt.
5. Scrivi comandi. Ogni cosa che crei esiste in memoria.

## 4. Perché i file spariscono

L'albero dei file vive nella memoria del PC simulato. Il disco resta fermo
finché non gli dici di scrivere. Il comando che scrive si chiama `dump`:

```
dump
```

Da quel momento i file sono dentro `disk.img`. Se però ricostruisci il disco
(`Build`), l'immagine viene rifatta da zero partendo dai file della fabbrica.
Per non perdere il lavoro, `Build` ti chiede prima come trattare `/files`:
puoi tenerli, azzerarli o unire le due versioni. È l'unica cosa che devi
ricordare.

## 5. L'albero che vedi dentro l'OS

| Cartella | A cosa serve, in parole povere |
|---|---|
| `/kernel` | il programma principale e i suoi sorgenti |
| `/tools/shell-tools` | un foglietto per ogni comando, con la descrizione |
| `/tools/boot-tools` | vuota: servirà per il caricatore di programmi |
| `/files` | la tua cartella personale |
| `/docs` | i documenti che stai leggendo |
| `/hardware` | descrizioni di schermo, tastiera, timer e disco |
| `/config` | elenco dei comandi, lingue, layout di tastiera |

Nomi come `/dev/sda` o `C:` non esistono qui. Il disco si chiama
`hw:disk1.part1`: "disco 1, parte 1".

## 6. Il menu, voce per voce

| Voce | Cosa fa | Quando usarla |
|---|---|---|
| `Setup` | controlla che ci siano gli strumenti | la prima volta, o quando qualcosa non parte |
| `Build` | ricompila e rifà `disk.img` | dopo aver modificato un sorgente o un documento |
| `Run` | avvia il sistema | per usarlo |
| `Build + Run` | le due cose insieme | ciclo di lavoro veloce |
| `Differenze` | confronta i tuoi file con quelli nell'immagine | prima di scegliere cosa fare con `/files` |

## 7. Le regole che rendono BrickOS un corso

- I comandi hanno i nomi di Linux e non si traducono mai: `ls` resta `ls`.
- La lingua cambia solo i messaggi, non i nomi.
- L'elenco ufficiale dei comandi è `/config/shellcmd`: se un comando non è lì,
  non esiste.
- Il disco è uno solo, in formato raw. Niente qcow2, niente partizioni finte,
  niente filesystem con inode.
- Ogni documento spiega **cosa cambia** e **cosa richiede**, non solo come si
  usa.

## 8. Cosa NON c'è (ed è voluto)

| Non c'è | Perché |
|---|---|
| utenti e permessi | il corso si concentra su boot, memoria e file |
| rete | servirebbe un driver e uno stack TCP/IP |
| programma eseguibile separato | il caricatore è previsto ma non ancora scritto |
| qcow2 | un formato in più da spiegare senza vantaggi, qui |
| partizioni vere | l'immagine è lineare, più facile da leggere |

## 9. Se vuoi capire ogni byte

Apri `11-albero-e-bit.md`. Spiega cosa c'è in ogni cartella e come è fatto
`disk.img` byte per byte: dove comincia il sistema, dove finisce, cosa
significano `55 AA`, `OSIMAGE1` e tutti i numeri che trovi aprendo il file con
un visualizzatore esadecimale.

## 10. In una riga

`disk.img` è un quaderno di 8 MiB: le prime pagine contengono il sistema, le
seguenti l'elenco dei file, e `dump` è la penna che riscrive l'elenco.
