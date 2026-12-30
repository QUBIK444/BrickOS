# 13 — INSTALLSCRIPT: il linguaggio dei file INSTALL

Un pacchetto BrickOS è una cartella con un file `INSTALL`: la **procedura**
che dice alla shell cosa creare e configurare dentro l'OS. Il file `PACKAGES`
(nel REPO fuori dall'OS, quando esiste) è invece lo **stato**: elenca i
pacchetti già installati. Procedura e stato sono due cose diverse.

`INSTALLSCRIPT` è il linguaggio dedicato a quei file `INSTALL`. Si esegue
**dentro l'OS**, con il comando:

```
run /packages/esempio/INSTALL
```

**Cosa cambia:** prima i file `INSTALL` erano solo testo da leggere a mano;
ora la shell li interpreta riga per riga con lo stesso parser dei comandi,
quindi chi installa un pacchetto non deve digitare dieci comandi uno a uno.

**Cosa richiede:** il file deve esistere nell'albero dell'OS (entra in
`disk.img` tramite `include.txt`), la prima riga utile deve essere
`INSTALLSCRIPT 1`, e ogni riga seguente deve essere un comando che la shell
conosce già in `/config/shellcmd`. Non servono nuovi binari né un loader.

## Formato minimo

```
INSTALLSCRIPT 1
# Le righe che iniziano con # e le righe vuote sono ignorate.
package esempio
echo Installazione del pacchetto esempio
files touch /files/esempio.txt
files ls /files
system memory info
```

Regole:

| Regola | Dettaglio |
|---|---|
| Intestazione | la prima riga utile è esattamente `INSTALLSCRIPT 1` (versione 1). Qualsiasi altra cosa → `err.script` |
| Commenti | `#` a inizio riga (dopo gli spazi) e righe vuote saltate |
| Comandi | una riga = un comando della shell, con gli stessi nomi fissi e lo stesso albero (`files touch ...`, `system memory read ...`) |
| Lunghezza | righe fino a 255 byte, massimo 7 argomenti per riga |
| Metadati | `package <nome>` stampa `pacchetto: <nome>`, serve solo a rendere leggibile il log |
| Errori | al primo comando che fallisce la shell stampa `riga <N>: comando fallito` e si ferma; non continua a metà installazione |
| Fine | se tutto va bene stampa `INSTALLSCRIPT completato` |

## Cosa NON è permesso in uno script

Per sicurezza e per non lasciare l'OS in uno stato confuso, uno script non può:

- `run` (niente script dentro script);
- `mount`, `umount`, `disk.mount`, `disk.umount` (non può cambiare l'immagine montata);
- `reboot`, `system.reboot` (non può riavviare la macchina a metà installazione);
- `vi`, `files.vi`, `files.edit` (l'editore è interattivo e aspetta tasti);
- `exit` (non ha senso dentro uno script).

Un tentativo produce `riga <N>: comando non permesso in INSTALLSCRIPT` e
interrompe lo script.

## Cosa succede in memoria

`cmd_run()` apre il file con `fs_lookup()`, poi legge il testo dal nodo in RAM
una riga alla volta. Non esiste un interprete separato: `execute_line()` è la
stessa funzione usata dal REPL. L'unica differenza è che durante lo script lo
scope resta vuoto e la regola della radice delle sottoshell non si applica:
gli alias dei rami funzionano sempre con il prefisso esplicito
(`files remove ...`), i comandi di root valgono direttamente e `command_failed`
segnala al ciclo quando fermarsi.

Le modifiche fatte dallo script, come quelle fatte a mano, vivono in RAM:
per salvarle in `disk.img` serve poi `dump` (oppure `disk dump`).

## Esempio dentro l'immagine

```
files                              # entra in files>
cat /packages/esempio/INSTALL
run /packages/esempio/INSTALL      # run e' un comando di root, vale in ogni ramo
ls /files
exit
disk                               # entra in disk>
dump
```

`/packages/LEGGIMI.txt` indica dove sono gli esempi. Per aggiungere un
pacchetto nuovo: crea `build/local.os.build.files/packages/<nome>/INSTALL`,
controlla che `packages` sia in `include.txt`, fai Build e provalo con
`run /packages/<nome>/INSTALL`.

## Limiti voluti

Niente variabili, cicli, `if`, redirezioni (`>`), pipe (`|`) o wildcard:
non c'è un processore di scripting completo, solo una sequenza di comandi
verificati uno per uno. Se un domani serviranno installazioni condizionali,
si estenderà il formato con una versione 2 aggiornando `cmd_run()` e questa
pagina insieme.
