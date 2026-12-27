#!/usr/bin/env python3
"""Genera kernel/interrupt/isr_stubs.asm: 256 stub + tabella degli indirizzi.

Scriverli a mano è ripetitivo e facile sbagliare. Il generatore li produce
in forma esplicita (niente macro NASM) così il file generato è leggibile e
debugabile riga per riga.

Le eccezioni che il CPU 80386+ carica con un ERROR CODE sono:
  8  Double Fault, 10 Invalid TSS, 11 Segment Not Present,
  12 Stack-Segment Fault, 13 General Protection, 14 Page Fault,
  17 Alignment Check.
Per tutte le altre il costrutto `int n` (e le IRQ) non pushes error code.
"""
from pathlib import Path

WITH_ERROR = {8, 10, 11, 12, 13, 14, 17}

out: list[str] = [
    "; ============================================================================",
    "; interrupt/isr_stubs.asm — GENERATO da gen_isr.py. NON modificare a mano.",
    "; ============================================================================",
    "; Ogni stub sistema lo stack in modo che isr_handler() riceva SEMPRE la",
    "; stessa struct registers_t, anche quando il CPU ha messo un error code.",
    ";",
    "; Stack visto da isr_common (dal basso verso l'alto):",
    ";   [edi][esi][ebp][esp][ebx][edx][ecx][eax][ds][es][fs][gs]",
    ";   [int_no][err_code][eip][cs][eflags][useresp][ss]",
    "; ============================================================================",
    "BITS 32",
    "",
    "section .text",
    "extern isr_handler",
    "global isr_table",
    "",
    "%macro ISR_NOERR 1",
    "isr%1:",
    "    push dword 0        ; err_code fittizio",
    "    push dword %1       ; numero di interrupt",
    "    jmp isr_common",
    "%endmacro",
    "",
    "%macro ISR_ERR 1",
    "isr%1:",
    "    push dword %1       ; l'error code è già stato messo dal CPU",
    "    jmp isr_common",
    "%endmacro",
    "",
]

for i in range(256):
    kind = "ISR_ERR" if i in WITH_ERROR else "ISR_NOERR"
    out.append(f"{kind} {i}")

out += [
    "",
    "; --- percorso comune -------------------------------------------------------",
    "isr_common:",
    "    pusha",
    "    push ds",
    "    push es",
    "    push fs",
    "    push gs",
    "",
    "    mov ax, 0x10        ; i dati del kernel sono il descrittore 0x10",
    "    mov ds, ax",
    "    mov es, ax",
    "    mov fs, ax",
    "    mov gs, ax",
    "",
    "    mov eax, esp",
    "    push eax            ; primo (e unico) argomento: registers_t*",
    "    call isr_handler",
    "    add esp, 4          ; cdecl: ripulisce l'argomento il chiamante",
    "",
    "    pop gs",
    "    pop fs",
    "    pop es",
    "    pop ds",
    "    popa",
    "    add esp, 8          ; toglie int_no e err_code",
    "    iretd               ; ritorna a EIP/CS/EFLAGS salvati dal CPU",
    "",
    "; Tabella usata da idt_init() per installare i 256 gate.",
    "section .rodata",
    "isr_table:",
]

for i in range(256):
    out.append(f"    dd isr{i}")

target = Path(__file__).resolve().parents[2] / "build" / "local.os.build.files" / "kernel" / "interrupt" / "isr_stubs.asm"
target.write_text("\n".join(out) + "\n", encoding="utf-8")
print(f"generato {target}: 256 stub, {len(WITH_ERROR)} con error code")
