#ifndef STUDIO_TYPES_H
#define STUDIO_TYPES_H

#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

/* Il kernel non ha <stdbool.h> garantito in modalità freestanding su tutti
 * i compilatori: usiamo int, dove 0 = falso e qualsiasi altro valore = vero. */
#define TRUE  1
#define FALSE 0

#endif
