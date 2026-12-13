#ifndef STUDIO_ATA_H
#define STUDIO_ATA_H

#include "types.h"

/* Driver ATA PIO (Programmed I/O) per il primo disco IDE, LBA28.
 *
 * Perché PIO e non DMA? Perché è il modo più semplice da INSEGNARE: il CPU
 * legge le parole direttamente dalle porte 0x1F0..0x1F7. Il DMA è più veloce
 * ma richiede descrittori, buffer fisici e uno scheduler; viene dopo.
 *
 * Un settore ATA è 512 byte: è l'unità con cui leggiamo e scriviamo
 * l'immagine OSIMAGE1, senza bisogno di un layer di conversione. */
int  ata_init(void);
int  ata_read_sector(u32 lba, u8 *buf);
int  ata_write_sector(u32 lba, const u8 *buf);

#endif
