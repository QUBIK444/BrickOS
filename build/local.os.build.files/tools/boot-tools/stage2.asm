; ============================================================================
; stage2.asm — ponte tra REAL MODE e PROTECTED MODE
; ============================================================================
; Caricato da stage1 all'indirizzo fisico 0x0600. Compiti, in ordine:
;
;   1. dire "ci sono" con il BIOS (utile quando qualcosa non boota);
;   2. aprire il gate A20 (serve per oltrepassare 1 MiB);
;   3. leggere il kernel dal disco in memoria convenzionale;
;   4. costruire la GDT e caricare CR0.PE + far jump: siamo in 32 bit;
;   5. dare un stack sensato e saltare al kernel.
;
; Perché leggere il kernel in basso e non direttamente a 1 MiB?
; In real mode un indirizzo è SEG:OFF con SEG e OFF a 16 bit. Anche con
; SEG=0xFFFF, OFF=0xFFFF si arriva a 0x10FFEF, ma oltre 1 MiB serve A20 e
; comunque non si può attraversare il confine con un singolo ES:BX.
; Soluzione didattica: leggere in 0x2000:0000 = 0x20000 (128 KiB) e li
; restare. In protected mode con segmenti piatti quell'indirizzo è perfetto.
; ============================================================================

BITS 16
ORG 0x0600

KERNEL_LBA      equ 8       ; ottavo settore del disco
KERNEL_SECTORS  equ 128     ; 64 KiB di kernel, più che sufficienti
KERNEL_SEG      equ 0x2000  ; physical 0x20000
KERNEL_OFF      equ 0x0000

STACK_TOP       equ 0x90000 ; 576 KiB: sopra il kernel, sotto 1 MiB

jmp entry

; --- messaggi in real mode --------------------------------------------------
msg_stage2 db "stage2: avvio", 13, 10, 0
msg_a20    db "stage2: A20 attiva", 13, 10, 0
msg_kern   db "stage2: kernel caricato", 13, 10, 0
msg_pm     db "stage2: protected mode OK", 13, 10, 0
msg_err    db "stage2: ERRORE lettura kernel", 13, 10, 0

puts:
    lodsb
    test al, al
    jz   .fine
    mov  ah, 0x0E
    mov  bh, 0
    int  0x10
    jmp  puts
.fine:
    ret

; ---------------------------------------------------------------------------
entry:
    mov ax, 0
    mov ds, ax
    mov es, ax
    mov si, msg_stage2
    call puts

    ; --- A20 ---------------------------------------------------------------
    ; Il 8086 aveva 20 linee di indirizzo: 0xFFFF:0xFFFF = 0x10FFEF veniva
    ; "arrotondato" a 0x0FFEF (wrap-around). Per compatibilità l'IBM AT mise una porta
    ; che blocca la linea A20. Porta 0x92 bit 1 = "A20 gate".
    in  al, 0x92
    or  al, 0x02
    and al, 0xFE        ; non premere il reset (bit 0)
    out 0x92, al
    mov si, msg_a20
    call puts

    ; --- leggi il kernel ----------------------------------------------------
    mov si, dap
    mov byte  [si + 0], 16
    mov byte  [si + 1], 0
    mov word  [si + 2], KERNEL_SECTORS
    mov word  [si + 4], KERNEL_OFF
    mov word  [si + 6], KERNEL_SEG
    mov dword [si + 8], KERNEL_LBA

    mov ah, 0x42
    int 0x13
    jc  disk_error
    mov si, msg_kern
    call puts

    ; --- GDT ----------------------------------------------------------------
    ; Tre descrittori piatti da 4 GiB, accesso ring 0:
    ;   0: null   (selector 0x00, mai usato, serve per errori)
    ;   1: codice (selector 0x08, 0x9A = present|ring0|code|readable)
    ;   2: dati   (selector 0x10, 0x92 = present|ring0|data|writable)
    ; 0xCF in lim_flags: limite 0xFFFFF + granularità 4K + 32 bit.
    ; Il kernel reinstallerà una GDT identica: qui serve solo per entrare in PM.
    lgdt [gdtr]

    cli                     ; niente IRQ durante lo switch
    mov eax, cr0
    or  eax, 1              ; CR0.PE = 1  => protected mode
    mov cr0, eax

    ; SUBITO un far jump: in PM i VALORI di CS devono essere selettori GDT.
    ; È la regola numero uno dello switch: non si può continuare con l'IP vecchio.
    jmp 0x08:protected

; ===================== DA QUI IN POI: 32 BIT ================================
BITS 32
protected:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, STACK_TOP

    mov esi, msg_pm         ; in PM si usa ESI (il registro, non il suo mezzo)
    call puts32

    ; Salto FAR al kernel. Il binario del kernel è linkato a 0x20000 e il suo
    ; primo byte è _start, quindi l'entry point è esattamente 0x20000.
    jmp 0x08:0x20000

; In PM non si può più usare Int 10h: stampiamo direttamente in VGA text mode.
puts32:
    push eax
    push ebx
    mov ebx, 0xB8000
.loop:
    lodsb
    test al, al
    jz   .done
    mov  ah, 0x07           ; attributo: grigio chiaro su nero
    mov  [ebx], ax          ; AL = carattere, AH = attributo
    add  ebx, 2
    jmp  .loop
.done:
    pop ebx
    pop eax
    ret

disk_error:
    cli
    hlt
    jmp $-1

; Allineiamo la GDT a 8 byte: ogni descrittore è 8 byte.
align 8
gdt_start:
    dq 0x0000000000000000                 ; null descriptor
    dq 0x00CF9A000000FFFF                 ; code: base 0, limit 0xFFFFF, 32 bit
    dq 0x00CF92000000FFFF                 ; data: base 0, limit 0xFFFFF, 32 bit
gdt_end:

gdtr:
    dw gdt_end - gdt_start - 1            ; limit = ultimo byte valido
    dd gdt_start                          ; base fisica (ORG 0x0600)

dap times 16 db 0
