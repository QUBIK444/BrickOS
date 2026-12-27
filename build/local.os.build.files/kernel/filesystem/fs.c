/* ============================================================================
 * filesystem/fs.c - VFS in RAM e formato OSIMAGE1 su disco
 * ============================================================================
 * Mantiene l'albero live in un array statico di MAX_NODES=160 nodi, con i
 * contenuti in un'arena condivisa di FS_ARENA_SIZE=393216 byte (384 KiB).
 * Niente inode, bitmap o journal: il disco e' una sequenza di voci
 * (tipo + lunghezza + percorso + dati) a partire da LBA 136.
 * fs_load_image() ricostruisce l'albero all'avvio o su `mount`,
 * fs_dump_image() lo riscrive su `dump`. fs_minimal_tree() e' l'albero di
 * emergenza quando l'immagine non e' valida o dopo `umount`.
 * Le modifiche restano in RAM finche' non si esegue `dump`.
 * Richiede: disk/ata.h, common/string.h, video/vga.h.
 * Dichiarazioni: filesystem/fs.h. Usata da boot/kernel.c e shell/shell.c.
 * ============================================================================ */
#include "fs.h"
#include "ata.h"
#include "string.h"
#include "vga.h"

/* L'albero in RAM e' la versione live. L'immagine su disco e' solo un modo
 * di salvarlo: `dump` la riscrive, `mount` la rilegge. I dati dei file stanno
 * in un'arena condivisa, non dentro ogni nodo: cosi' un file puo' arrivare a
 * 64 KiB senza gonfiare il BSS di 160 nodi.
 * shortcut: i nodi rimossi restano negli slot (senza parent) e `dump` li salta;
 * riutilizzare gli slot e' per quando si gestiranno molte creazioni/cancellazioni. */
#define MAX_NODES 160

static fs_node_t nodes[MAX_NODES];
static int used = 0;
static fs_node_t *root = 0;
static char arena[FS_ARENA_SIZE];
static u32 arena_used = 0;
static const char magic[] = "OSIMAGE1";

static char *arena_alloc(u32 n)
{
    if (arena_used + n > FS_ARENA_SIZE) return 0;
    char *p = &arena[arena_used];
    memset(p, 0, n);
    arena_used += n;
    return p;
}

/* I dati passati a make_node_owned sono gia' dentro l'arena: il caricatore
 * dell'immagine li legge direttamente li' e non li copia una seconda volta. */
static fs_node_t *make_node_owned(fs_node_t *parent, const char *name,
                                   int is_dir, char *data, u32 size)
{
    if (used >= MAX_NODES) return 0;

    fs_node_t *n = &nodes[used++];
    memset(n, 0, sizeof(*n));

    u32 i = 0;
    while (name[i] && i < FS_NAME_MAX - 1) { n->name[i] = name[i]; i++; }
    n->name[i] = 0;
    n->is_dir = is_dir;
    n->parent = parent;
    n->data = data;
    n->size = size;

    if (parent) {
        n->next = parent->child;
        parent->child = n;
    }
    return n;
}

static fs_node_t *make_node(fs_node_t *parent, const char *name,
                             int is_dir, const char *content)
{
    char *data = 0;
    u32 size = 0;
    if (content) {
        size = strlen(content);
        if (size > FS_FILE_MAX) return 0;
        data = arena_alloc(size + 1);
        if (!data) return 0;
        memcpy(data, content, size);
    }
    return make_node_owned(parent, name, is_dir, data, size);
}

void fs_clear(void)
{
    used = 0;
    root = 0;
    arena_used = 0;
}

fs_node_t *fs_add_child(fs_node_t *dir, const char *name, int is_dir)
{
    fs_node_t *n = make_node(dir, name, is_dir, 0);
    if (n && !dir) root = n;
    return n;
}

void fs_remove_child(fs_node_t *dir, fs_node_t *n)
{
    if (!dir || !n) return;
    fs_node_t **p = &dir->child;
    while (*p) {
        if (*p == n) {
            *p = n->next;
            n->next = 0;
            n->parent = 0;             /* nodo morto: `dump` lo salta */
            n->name[0] = 0;
            n->size = 0;
            return;
        }
        p = &(*p)->next;
    }
}

static fs_node_t *find_child(fs_node_t *dir, const char *name)
{
    if (!dir) return 0;
    for (fs_node_t *c = dir->child; c; c = c->next)
        if (!strcmp(c->name, name)) return c;
    return 0;
}

/* Crea tutte le cartelle di un path assoluto e ritorna l'ultima. */
static fs_node_t *ensure_dir(const char *path)
{
    fs_node_t *n = root;
    const char *p = path;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *s = p;
        while (*p && *p != '/') p++;
        u32 len = (u32)(p - s);
        char name[FS_NAME_MAX];
        u32 i = 0;
        for (; i < len && i < FS_NAME_MAX - 1; i++) name[i] = s[i];
        name[i] = 0;
        fs_node_t *c = find_child(n, name);
        if (!c) c = make_node(n, name, 1, 0);
        if (!c) return 0;
        n = c;
    }
    return n;
}

/* --- lettura settore per settore (niente buffer da 64 KiB sullo stack) ------ */
typedef struct {
    u8  buf[512];
    u32 lba;
    int idx;
    int ok;
} reader_t;

static void rd_init(reader_t *r, u32 lba)
{
    r->lba = lba; r->idx = 512; r->ok = 1;
}

static int rd_byte(reader_t *r, u8 *out)
{
    if (r->idx >= 512) {
        if (!ata_read_sector(r->lba++, r->buf)) { r->ok = 0; return 0; }
        r->idx = 0;
    }
    *out = r->buf[r->idx++];
    return 1;
}

static int rd_bytes(reader_t *r, void *dst, u32 n)
{
    u8 *d = (u8 *)dst;
    for (u32 i = 0; i < n; i++) if (!rd_byte(r, &d[i])) return 0;
    return 1;
}

static u16 rd_u16(reader_t *r) { u8 b[2]; rd_bytes(r, b, 2); return (u16)(b[0] | (b[1] << 8)); }
static u32 rd_u32(reader_t *r) { u8 b[4]; rd_bytes(r, b, 4); return (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24); }

int fs_load_image(void)
{
    /* Ogni mount ricomincia da root vuota: senza questo, un mount dopo
     * un umount esaurirebbe i nodi con le dichiarazioni del ramfs minimo. */
    fs_clear();
    root = make_node(0, "", 1, 0);

    reader_t r;
    rd_init(&r, FS_IMAGE_LBA);

    u8 m[8];
    if (!rd_bytes(&r, m, 8) || memcmp(m, magic, 8)) return 0;
    u32 count = rd_u32(&r);
    rd_u32(&r);                       /* riservato */
    if (count > MAX_NODES) return 0;

    for (u32 i = 0; i < count; i++) {
        u8 type = 0;
        u16 plen = 0;
        u32 size = 0;
        if (!rd_byte(&r, &type)) return 0;
        plen = rd_u16(&r);
        size = rd_u32(&r);
        if (!r.ok || plen == 0 || plen >= 128 || size > FS_FILE_MAX) return 0;

        char path[128];
        if (!rd_bytes(&r, path, plen)) return 0;
        path[plen] = 0;

        if (type == 2) {              /* cartella, anche vuota */
            if (!ensure_dir(path)) return 0;
            continue;
        }
        if (type != 1) return 0;

        char *data = arena_alloc(size + 1);
        if (!data) return 0;
        if (!rd_bytes(&r, data, size)) return 0;
        data[size] = 0;

        char *slash = 0;
        for (char *q = path; *q; q++) if (*q == '/') slash = q;
        if (!slash) return 0;
        *slash = 0;
        fs_node_t *dir = ensure_dir(path);
        if (!dir) return 0;
        if (!make_node_owned(dir, slash + 1, 0, data, size)) return 0;
    }
    return 1;
}

/* --- scrittura immagine ----------------------------------------------------- */
typedef struct {
    u8  buf[512];
    u32 lba;
    int idx;
    int ok;
} writer_t;

static void wr_init(writer_t *w)
{
    memset(w->buf, 0, sizeof w->buf);
    w->lba = FS_IMAGE_LBA; w->idx = 0; w->ok = 1;
}

static void wr_byte(writer_t *w, u8 b)
{
    if (w->idx >= 512) {
        if (!ata_write_sector(w->lba++, w->buf)) { w->ok = 0; return; }
        w->idx = 0;
        memset(w->buf, 0, sizeof w->buf);
    }
    w->buf[w->idx++] = b;
}

static void wr_bytes(writer_t *w, const void *src, u32 n)
{
    const u8 *s = (const u8 *)src;
    for (u32 i = 0; i < n && w->ok; i++) wr_byte(w, s[i]);
}

static void wr_u16(writer_t *w, u16 v) { u8 b[2] = {(u8)v, (u8)(v >> 8)}; wr_bytes(w, b, 2); }
static void wr_u32(writer_t *w, u32 v) { u8 b[4] = {(u8)v, (u8)(v>>8), (u8)(v>>16), (u8)(v>>24)}; wr_bytes(w, b, 4); }

static void node_path(fs_node_t *n, char *out, int cap)
{
    char parts[8][FS_NAME_MAX];
    int cnt = 0;
    while (n && n->parent && cnt < 8) {
        u32 i = 0;
        while (n->name[i] && i < FS_NAME_MAX - 1) { parts[cnt][i] = n->name[i]; i++; }
        parts[cnt][i] = 0;
        cnt++;
        n = n->parent;
    }
    int at = 0;
    out[at++] = '/';
    for (int k = cnt - 1; k >= 0 && at < cap - 1; k--) {
        u32 i = 0;
        while (parts[k][i] && at < cap - 1) out[at++] = parts[k][i++];
        if (k > 0 && at < cap - 1) out[at++] = '/';
    }
    out[at] = 0;
}

int fs_dump_image(void)
{
    writer_t w;
    wr_init(&w);
    u32 count = 0;
    for (int i = 1; i < used; i++)
        if (nodes[i].parent) count++;  /* i nodi rimossi non vanno nell'immagine */

    wr_bytes(&w, magic, 8);
    wr_u32(&w, count);
    wr_u32(&w, 0);

    char path[128];
    for (int i = 1; i < used && w.ok; i++) {
        fs_node_t *n = &nodes[i];
        if (!n->parent) continue;      /* nodo rimosso o radice implicita */
        node_path(n, path, sizeof path);
        u16 plen = (u16)strlen(path);
        wr_byte(&w, n->is_dir ? 2 : 1);
        wr_u16(&w, plen);
        wr_u32(&w, n->is_dir ? 0 : n->size);
        wr_bytes(&w, path, plen);
        if (!n->is_dir) wr_bytes(&w, n->data, n->size);
    }
    if (w.ok && w.idx > 0)
        if (!ata_write_sector(w.lba, w.buf)) w.ok = 0;
    return w.ok;
}

void fs_image_info(u32 *entries, u32 *blocks)
{
    u32 bytes = 16, count = 0;
    char path[128];
    for (int i = 1; i < used; i++) {
        if (!nodes[i].parent) continue;
        node_path(&nodes[i], path, sizeof path);
        bytes += 7 + strlen(path);
        count++;
        if (!nodes[i].is_dir) bytes += nodes[i].size;
    }
    if (entries) *entries = count;
    if (blocks) *blocks = (bytes + 511) / 512;
}

/* --- albero minimo di boot -------------------------------------------------- */
void fs_minimal_tree(void)
{
    fs_clear();
    root = make_node(0, "", 1, 0);

    fs_node_t *docs = make_node(root, "docs", 1, 0);
    make_node(docs, "README.txt", 0,
              "Documentazione del corso: vedi la cartella docs/ sull'host.\n");
    fs_node_t *tools = make_node(root, "tools", 1, 0);
    make_node(tools, "shell-tools", 1, 0);
    make_node(tools, "boot-tools", 1, 0);
    make_node(root, "kernel", 1, 0);
    make_node(root, "hardware", 1, 0);
    make_node(root, "files", 1, 0);
    fs_node_t *cfg = make_node(root, "config", 1, 0);
    fs_node_t *assets = make_node(cfg, "config-assets", 1, 0);
    fs_node_t *langs = make_node(assets, "languages", 1, 0);
    make_node(langs, "it_IT.lng", 0, "language=Italiano\nlocale=it_IT\n");
    fs_node_t *kbs = make_node(assets, "kblayout", 1, 0);
    make_node(kbs, "us.kb", 0, "layout=US\n");
    make_node(cfg, "shellcmd", 0, "help = /tools/shell-tools/help\n");
}

void fs_init(void)
{
    if (fs_load_image())
        kprintf("Immagine hw:disk1.part1 caricata (%d voci)\n", used - 1);
    else {
        fs_minimal_tree();
        kprintf("Immagine non valida: albero minimo in RAM\n");
    }
}

/* --- modifiche in RAM ------------------------------------------------------ */
void fs_setdata(fs_node_t *n, const char *data)
{
    if (!n) return;
    u32 size = strlen(data);
    if (size > FS_FILE_MAX) return;
    char *p = arena_alloc(size + 1);
    if (!p) return;
    memcpy(p, data, size);
    n->data = p;
    n->size = size;
}

fs_node_t *fs_create(fs_node_t *dir, const char *name, const char *content)
{
    if (!dir || used >= MAX_NODES) return 0;
    return make_node(dir, name, 0, content);
}

fs_node_t *fs_mkdir(fs_node_t *dir, const char *name)
{
    if (!dir || used >= MAX_NODES) return 0;
    return make_node(dir, name, 1, 0);
}

int fs_delete(fs_node_t *dir, fs_node_t *n)
{
    if (!dir || !n) return 0;
    fs_remove_child(dir, n);
    return 1;
}

int fs_rename(fs_node_t *dir, fs_node_t *n, const char *newname)
{
    (void)dir;
    if (!n) return 0;
    u32 i = 0;
    while (newname[i] && i < FS_NAME_MAX - 1) { n->name[i] = newname[i]; i++; }
    n->name[i] = 0;
    return 1;
}

/* --- lookup e listing ------------------------------------------------------ */
fs_node_t *fs_root(void) { return root; }

fs_node_t *fs_lookup(const char *path, fs_node_t *cwd)
{
    if (!path || !*path) return cwd;
    fs_node_t *n = (path[0] == '/') ? root : cwd;
    const char *p = path;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != '/') p++;
        u32 len = (u32)(p - start);
        if (len == 1 && start[0] == '.') continue;
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (n && n->parent) n = n->parent;
            continue;
        }
        char name[FS_NAME_MAX];
        u32 i = 0;
        for (; i < len && i < FS_NAME_MAX - 1; i++) name[i] = start[i];
        name[i] = 0;
        fs_node_t *found = find_child(n, name);
        if (!found) return 0;
        n = found;
    }
    return n;
}

static void pad_name(const char *name)
{
    u32 len = strlen(name);
    kprintf("%s", name);
    while (len++ < 20) vga_putc(' ');
}

void fs_list(fs_node_t *dir)
{
    if (!dir) return;
    for (fs_node_t *c = dir->child; c; c = c->next) {
        pad_name(c->name);
        if (c->is_dir) kprintf("<DIR>\n");
        else kprintf("%d byte\n", c->size);
    }
}
