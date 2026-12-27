/* ============================================================================
 * common/string.c - copia e confronto di byte e stringhe (niente libc)
 * ============================================================================
 * Implementa memcpy, memset, memcmp, strlen, strcmp, strncmp e strcpy.
 * Il kernel e' compilato con -ffreestanding: non puo' usare la libreria C
 * del sistema perche' lei assume processi, heap e system call. Queste
 * funzioni sono quindi codice nostro, sempre disponibile in ring 0.
 * Nessuna dipendenza hardware, nessuna allocazione.
 * Dichiarazioni: common/string.h. Usata da filesystem, shell e tastiera.
 * ============================================================================ */
#include "string.h"

void *memcpy(void *dst, const void *src, u32 n)
{
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (u32 i = 0; i < n; i++) d[i] = s[i];
    return dst;
}

void *memset(void *dst, int c, u32 n)
{
    u8 *d = (u8 *)dst;
    for (u32 i = 0; i < n; i++) d[i] = (u8)c;
    return dst;
}

u32 strlen(const char *s)
{
    u32 n = 0;
    while (s[n]) n++;
    return n;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (u8)*a - (u8)*b;
}

int strncmp(const char *a, const char *b, u32 n)
{
    for (u32 i = 0; i < n; i++) {
        if (a[i] != b[i]) return (u8)a[i] - (u8)b[i];
        if (!a[i]) return 0;
    }
    return 0;
}

int memcmp(const void *a, const void *b, u32 n)
{
    const u8 *x = (const u8 *)a;
    const u8 *y = (const u8 *)b;
    for (u32 i = 0; i < n; i++)
        if (x[i] != y[i]) return (int)x[i] - (int)y[i];
    return 0;
}

char *strcpy(char *dst, const char *src)
{
    char *p = dst;
    while ((*p++ = *src++)) { }
    return dst;
}
