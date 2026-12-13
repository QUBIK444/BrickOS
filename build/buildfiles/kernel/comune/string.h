#ifndef STUDIO_STRING_H
#define STUDIO_STRING_H

#include "types.h"

/* Niente libc: il kernel non può chiamare memcpy() di glibc perché glibc
 * assume di avere un processore, una heap e una syscall interface. Qui sono
 * funzioni nostre, compilate dentro il kernel. */
void *memcpy(void *dst, const void *src, u32 n);
void *memset(void *dst, int c, u32 n);
u32   strlen(const char *s);
int   strcmp(const char *a, const char *b);
int   strncmp(const char *a, const char *b, u32 n);
int   memcmp(const void *a, const void *b, u32 n);
char *strcpy(char *dst, const char *src);

#endif
