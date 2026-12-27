/* ============================================================================
 * memory/gdt.c - Global Descriptor Table in modalita' piatta
 * ============================================================================
 * Costruisce 3 descrittori (nulla, codice ring 0, dati ring 0) che coprono
 * tutti 4 GiB e carica la tabella nel CPU con LGDT. Lo stage2 ha gia' messo
 * CS=0x08 e DS/ES/SS=0x10: i selettori restano gli stessi, quindi non serve
 * un far jump. Non c'e' ancora paging ne' isolamento tra task.
 * Richiede: common/types.h. Dichiarazioni: memory/gdt.h.
 * Chiamata da: boot/kernel.c (prima di IDT e interrupt).
 * ============================================================================ */
#include "gdt.h"

typedef struct {
    u16 limit_low;
    u16 base_low;
    u8  base_mid;
    u8  access;
    u8  limit_high_flags;
    u8  base_high;
} __attribute__((packed)) gdt_entry_t;

typedef struct {
    u16 limit;
    u32 base;
} __attribute__((packed)) gdtr_t;

static gdt_entry_t gdt[3];
static gdtr_t gdtr;

static void set_entry(int i, u32 base, u32 limit, u8 access, u8 flags)
{
    gdt[i].limit_low        = (u16)(limit & 0xFFFF);
    gdt[i].base_low         = (u16)(base & 0xFFFF);
    gdt[i].base_mid         = (u8)((base >> 16) & 0xFF);
    gdt[i].access           = access;
    gdt[i].limit_high_flags = (u8)(((limit >> 16) & 0x0F) | (flags & 0xF0));
    gdt[i].base_high        = (u8)((base >> 24) & 0xFF);
}

void gdt_init(void)
{
    /* access:
     *   0x9A = 1001 1010 → presente, ring 0, codice, leggibile
     *   0x92 = 1001 0010 → presente, ring 0, dati, scrivibile
     * flags 0xCF = 1100 1111 → granularità 4 KiB, 32 bit, limite alto 0xF
     * limite 0xFFFFF * 4 KiB = 0xFFFFFFFF (4 GiB - 1) */
    set_entry(0, 0, 0, 0, 0);
    set_entry(1, 0, 0xFFFFF, 0x9A, 0xCF);
    set_entry(2, 0, 0xFFFFF, 0x92, 0xCF);

    gdtr.limit = (u16)(sizeof(gdt) - 1);
    gdtr.base  = (u32)&gdt;
    __asm__ volatile ("lgdt %0" : : "m"(gdtr));

    /* Non serve un far jump qui: il bootloader ha già messo CS=0x08 e SS=0x10,
     * e la nuova tabella usa gli stessi selettori. Se in futuro i valori
     * cambiassero, qui andrebbe rimesso il far jump. */
}
