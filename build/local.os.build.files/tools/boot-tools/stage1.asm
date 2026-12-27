; ============================================================================
; stage1.asm — Master Boot Record (esattamente 512 byte)
; ============================================================================
; Il BIOS, dopo il POST, carica il primo settore del disco (LBA 0) all'indirizzo
; fisico 0x7C00 e salta lì con la CPU ancora in REAL MODE (16 bit).
;
; Due fatti importanti:
;   1) il BIOS passa il numero del disco in DL: dobbiamo salvarlo, ci serve
;      per tutte le letture successive.
;   2) l'ultimo word del settore DEVE essere 0x55AA (little endian: AA 55),
;      altrimenti il BIOS non lo considera avviabile.
;
; Questo stage1 fa una sola cosa: leggere 8 settori dal disco (stage2) e
; saltarci. Non entra in protected mode: è troppo poco spazio e troppo poco
; utile per un primo stadio.
;
; Domanda che spesso confonde: perché 0x7C00?
; È una scelta storica dell'IBM PC: 0x7C00 = 31 KiB, lasciava sotto 31 KiB
; di RAM libera e sopra spazio per stack e BIOS. È una convenzione, non una
; legge fisica.
; ============================================================================

BITS 16
ORG 0x7C00

STAGE2_LBA      equ 1       ; settore 2 del disco (gli LBA partono da 0)
STAGE2_SECTORS  equ 7       ; 7 * 512 = 3584 byte, più che sufficienti
STAGE2_SEG      equ 0x0000
STAGE2_OFF      equ 0x0600  ; physical 0x0600: sotto 0x7C00, nessun conflitto

start:
    cli                     ; disattiva IRQ mentre sistemiamo i segmenti
    xor ax, ax
    mov ds, ax              ; DS=ES=SS=0 => indirizzi = offset
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00          ; stack cresce VERSO IL BASSO da 0x7C00
    sti                     ; lo stack non sovrappone il codice (0x7C00+)

    mov [boot_drive], dl    ; salva il disco scelto dal BIOS

    ; --- Int 13h AH=42h: "Extended Read" -----------------------------------
    ; Si passa un DAP (Disk Address Packet) di 16 byte puntato da DS:SI.
    ; CHS è morto: LBA è semplice e il BIOS di QEMU lo supporta.
    mov si, dap
    mov byte  [si + 0], 16              ; dimensione del pacchetto
    mov byte  [si + 1], 0               ; riservato
    mov word  [si + 2], STAGE2_SECTORS  ; quanti settori leggere
    mov word  [si + 4], STAGE2_OFF      ; dove metterli (offset)
    mov word  [si + 6], STAGE2_SEG      ; ...e segmento
    mov dword [si + 8], STAGE2_LBA      ; LBA di partenza (64 bit, qui bassi 32)

    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jc  disk_error          ; CF=1 => errore

    mov si, msg_ok
    call puts

    ; Salto FAR: CS=0, IP=0x0600. È "far" perché dopo il caricamento vogliamo
    ; essere sicuri del valore di CS, non ereditare quello del BIOS.
    jmp STAGE2_SEG:STAGE2_OFF

; --- stampa stringa terminata da 0 con Int 10h AH=0Eh (teletype) -------------
puts:
    lodsb                   ; AL = [DS:SI], SI++
    test al, al
    jz   .fine
    mov  ah, 0x0E
    mov  bh, 0x00           ; pagina video 0
    int  0x10
    jmp  puts
.fine:
    ret

disk_error:
    mov si, msg_err
    call puts
    cli
    hlt
    jmp $-1

boot_drive db 0
msg_ok     db "stage1: stage2 letto dal disco", 13, 10, 0
msg_err    db "stage1: ERRORE lettura disco", 13, 10, 0
dap        times 16 db 0

; --- tabella partizioni (standard MBR, 4 entry da 16 byte a partire da 446) --
; Il BIOS non la usa per avviarci (legge comunque LBA 0). La teniamo come
; documentazione del layout: il kernel legge direttamente LBA 136.
;   hw:disk1.part1 = Disk 1, Partition 1. Niente /dev/sdX, niente C:.
;
; Tipo 0x7B e' un valore non assegnato: lo riserviamo all'immagine OSIMAGE1.
; Un tipo nuovo e' il modo standard per dire "qui dentro c'e' un formato nostro".
times 446-($-$$) db 0
partition1:
    db 0x80                 ; 0x80 = partizione attiva
    db 0x00, 0x00, 0x00     ; CHS inizio (ignorato: usiamo LBA)
    db 0x7B                 ; tipo: immagine OSIMAGE1 di BrickOS
    db 0x00, 0x00, 0x00     ; CHS fine (ignorato)
    dd 136                  ; LBA di inizio: subito dopo il kernel
    dd 16248                ; settori: fino a 8 MiB (16384 - 136)
partitions_empty:
    times 16*3 db 0         ; le altre tre entry non sono usate

; Riempimento fino a 510 byte + firma di boot
times 510-($-$$) db 0
dw 0xAA55
