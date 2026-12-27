/* ============================================================================
 * disk/ata.c - driver ATA PIO (LBA28) per il disco raw da 8 MiB
 * ============================================================================
 * Legge e scrive settori da 512 byte sulle porte 0x1F0..0x1F7 con polling
 * (niente DMA, niente IRQ14). PIO e' scelto per semplicita' didattica: tutto
 * il trasferimento e' visibile riga per riga. I timeout evitano di bloccare
 * la shell se il disco manca. E' l'unico accesso al disco: l'immagine
 * OSIMAGE1 sta a partire da LBA 136.
 * Richiede: common/port.h. Dichiarazioni: disk/ata.h.
 * Chiamata da: boot/kernel.c (ata_init) e filesystem/fs.c (load/dump).
 * ============================================================================ */
#include "ata.h"
#include "port.h"

/* Porte del canale IDE primario. Il "master" e' il disco 1 della nostra
 * convenzione (d1): QEMU lo espone come primary master con if=ide,index=0. */
#define ATA_DATA      0x1F0
#define ATA_ERROR     0x1F1
#define ATA_SECCNT    0x1F2
#define ATA_LBA_LO    0x1F3
#define ATA_LBA_MID   0x1F4
#define ATA_LBA_HI    0x1F5
#define ATA_DRIVE     0x1F6
#define ATA_STATUS    0x1F7
#define ATA_COMMAND   0x1F7
#define ATA_CONTROL   0x3F6

/* Bit dello status register:
 *   BSY = il controller sta lavorando
 *   DRQ = pronto a trasferire una parola
 *   ERR/DF = errore */
#define STATUS_BSY  0x80
#define STATUS_DRQ  0x08
#define STATUS_ERR  0x01
#define STATUS_DF   0x20

#define CMD_READ    0x20   /* READ SECTOR(S), LBA28 */
#define CMD_WRITE   0x30   /* WRITE SECTOR(S), LBA28 */

static int drive_ok = 0;

/* Dopo ogni polling facciamo leggere lo status una volta in piu': serve
 * da ritardo minimo tra due IN consecutive sullo stesso registro. */
static void ata_delay(void)
{
    for (int i = 0; i < 4; i++) inb(ATA_STATUS);
}

/* Aspetta che BSY scenda. Un timeout evita di bloccare la shell per sempre
 * se il disco non c'e': e' la differenza tra "errore" e "freeze". */
static int wait_not_busy(void)
{
    for (u32 i = 0; i < 500000; i++) {
        u8 s = inb(ATA_STATUS);
        if (s == 0xFF) return 0;       /* bus flottante: nessun disco */
        if (!(s & STATUS_BSY)) return 1;
        ata_delay();
    }
    return 0;
}

static int wait_drq(void)
{
    for (u32 i = 0; i < 500000; i++) {
        u8 s = inb(ATA_STATUS);
        if (s & (STATUS_ERR | STATUS_DF)) return 0;
        if ((s & STATUS_BSY) == 0 && (s & STATUS_DRQ)) return 1;
        ata_delay();
    }
    return 0;
}

static void select_drive(u32 lba)
{
    /* 0xE0 = master, mode LBA, bit 6 alto. I 4 bit alti di LBA28 vanno
     * nei bit 0..3 di questo registro. LBA28 copre 128 MiB: il nostro
     * disco da 8 MiB ci sta largamente. */
    outb(ATA_DRIVE, 0xE0 | ((lba >> 24) & 0x0F));
}

int ata_init(void)
{
    /* nIEN=1: il controller non genera IRQ14. Noi facciamo polling,
     * quindi non vogliamo interrupt che nessuno gestisce. */
    outb(ATA_CONTROL, 0x02);
    drive_ok = 0;

    u8 s = inb(ATA_STATUS);
    if (s == 0xFF) return 0;           /* canale assente */

    select_drive(0);
    if (!wait_not_busy()) return 0;

    /* Verifica che il disco risponda a un'identificazione. Non ci servono
     * i dati: basta che entri in DRQ, altrimenti il canale e' vuoto. */
    outb(ATA_SECCNT, 0);
    outb(ATA_LBA_LO, 0);
    outb(ATA_LBA_MID, 0);
    outb(ATA_LBA_HI, 0);
    outb(ATA_COMMAND, 0xEC);
    if (!wait_drq()) return 0;

    /* Scarica le 256 parole dell'IDENTIFY: se le lasciamo nel FIFO, il
     * prossimo comando trova DRQ ancora acceso. */
    for (u32 w = 0; w < 256; w++) inw(ATA_DATA);

    drive_ok = 1;
    return 1;
}

static int transfer(u32 lba, u8 *buf, int write)
{
    if (!drive_ok || lba > 0x0FFFFFFF) return 0;

    select_drive(lba);
    if (!wait_not_busy()) return 0;

    outb(ATA_SECCNT, 1);
    outb(ATA_LBA_LO, (u8)(lba & 0xFF));
    outb(ATA_LBA_MID, (u8)((lba >> 8) & 0xFF));
    outb(ATA_LBA_HI, (u8)((lba >> 16) & 0xFF));
    outb(ATA_COMMAND, write ? CMD_WRITE : CMD_READ);

    if (!wait_drq()) return 0;

    /* 256 parole da 16 bit = 512 byte. Le porte ATA sono little endian,
     * quindi la prima parola e' buf[0] | buf[1] << 8. */
    for (u32 w = 0; w < 256; w++) {
        u16 word;
        if (write) {
            word = (u16)buf[w * 2] | ((u16)buf[w * 2 + 1] << 8);
            outw(ATA_DATA, word);
        } else {
            word = inw(ATA_DATA);
            buf[w * 2] = (u8)(word & 0xFF);
            buf[w * 2 + 1] = (u8)(word >> 8);
        }
    }

    /* Dopo l'ultima parola BSY deve scendere: se non succede, la scrittura
     * non e' stata committata e non possiamo fidarci del contenuto. */
    return wait_not_busy();
}

int ata_read_sector(u32 lba, u8 *buf)
{
    return transfer(lba, buf, 0);
}

int ata_write_sector(u32 lba, const u8 *buf)
{
    return transfer(lba, (u8 *)buf, 1);
}
