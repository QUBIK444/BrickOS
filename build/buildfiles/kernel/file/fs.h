#ifndef BRICKOS_FS_H
#define BRICKOS_FS_H

#include "types.h"

/* fs.c e' un VFS in RAM. L'albero live sta in memoria; `dump` lo scrive in
 * disk.img a partire da LBA 136. Non c'e' piu' BrickFS: l'immagine e' una
 * sequenza di voci, non un filesystem con inode e bitmap.
 *
 * Formato dell'immagine (little endian):
 *   +0  char magic[8]   = "OSIMAGE1"
 *   +8  u32  count      voci successive
 *   +12  u32  riservato
 *   poi, per ogni voce:
 *   +0  u8   type       1 = file, 2 = cartella
 *   +1  u16  path_len
 *   +3  u32  data_len
 *   +7  char path[path_len]
 *   ... char data[data_len]
 */
#define FS_NAME_MAX   32
#define FS_FILE_MAX   32768      /* dimensione massima di un file */
#define FS_ARENA_SIZE 393216     /* 384 KiB di dati condivisi tra i file */
#define FS_IMAGE_LBA  136        /* dove comincia l'area dati del disco */

typedef struct fs_node {
    char name[FS_NAME_MAX];
    int  is_dir;
    struct fs_node *parent;
    struct fs_node *child;
    struct fs_node *next;
    char *data;                  /* puntatore dentro l'arena, sempre 0-terminato */
    u32  size;
} fs_node_t;

void      fs_init(void);
fs_node_t *fs_root(void);
fs_node_t *fs_lookup(const char *path, fs_node_t *cwd);
void      fs_list(fs_node_t *dir);

/* Costruzione dell'albero. */
void      fs_clear(void);
void      fs_minimal_tree(void);
fs_node_t *fs_add_child(fs_node_t *dir, const char *name, int is_dir);
void      fs_remove_child(fs_node_t *dir, fs_node_t *n);

/* Modifiche: restano in RAM finche' non arriva `dump`. */
fs_node_t *fs_create(fs_node_t *dir, const char *name, const char *content);
fs_node_t *fs_mkdir(fs_node_t *dir, const char *name);
void      fs_setdata(fs_node_t *n, const char *data);
int       fs_delete(fs_node_t *dir, fs_node_t *n);
int       fs_rename(fs_node_t *dir, fs_node_t *n, const char *newname);

/* Immagine su disco. */
int  fs_load_image(void);
int  fs_dump_image(void);
void fs_image_info(u32 *entries, u32 *blocks);

#endif
