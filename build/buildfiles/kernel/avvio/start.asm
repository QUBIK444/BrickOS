; ============================================================================
; start.asm — entry point del kernel in protected mode
; ============================================================================
; stage2 ci lascia già con CS=0x08, DS/ES/SS=0x10 e ESP=0x90000.
; Reimpostiamo ESP per rendere il kernel autonomo (utile se in futuro cambia
; il bootloader), poi chiamiamo kmain().
;
; Nota sul calling convention: il C compilato con i686-elf-gcc usa cdecl.
; Qui non passiamo argomenti, quindi basta `call`.
; ============================================================================

BITS 32

section .text
global _start
extern kmain
extern _sbss
extern _ebss

_start:
    ; Lo stack deve stare SOPRA il BSS: l'arena di fs.c e' 384 KiB e i nodi
    ; arrivano fino a circa 0x90000. A 0x90000 i frame di call
    ; sovrascriverebbero i nodi del filesystem.
    mov esp, 0x130000

    ; Il flat binary non contiene il BSS: i nodi del ramfs e le tabelle
    ; tastiera devono partire da zero, non da spazzatura rimasta in RAM.
    cld
    mov edi, _sbss
    mov ecx, _ebss
    sub ecx, edi
    xor eax, eax
    rep stosb

    call kmain

.halt:
    hlt                     ; hlt = "ferma fino alla prossima IRQ"
    jmp .halt               ; se non ci fossero IRQ, resteremmo qui dentro
