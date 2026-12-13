#include "shell.h"
#include "vga.h"
#include "keyboard.h"
#include "timer.h"
#include "fs.h"
#include "string.h"
#include "port.h"

/* La directory corrente, la lingua, la mappa tastiera e il registro dei
 * comandi sono STATO della shell (in un OS vero: PCB + filesystem di config).
 * `set` cambia i primi due, `/config/shellcmd` decide quali comandi esistono
 * e dove sta la loro dichiarazione. */
static fs_node_t *cwd;
static char lang_text[FS_FILE_MAX];
static char shellcmd_text[FS_FILE_MAX];
static char active_lang_path[128] = "/config/config-assets/languages/it_IT.lng";
static char active_lang_name[FS_NAME_MAX];
static char active_lang_locale[FS_NAME_MAX];
static char active_kb_file[FS_NAME_MAX];

/* ---------------- configurazione e traduzione ------------------------------ */

/* Cerca "chiave=valore" in un file di testo. Ritorna un puntatore DENTRO il
 * testo: niente copie e niente malloc. Il valore finisce al newline. */
static const char *cfg_find(const char *text, const char *key)
{
    if (!text) return 0;
    u32 klen = strlen(key);
    const char *p = text;

    while (*p) {
        while (*p == ' ' || *p == '\n' || *p == '\r') p++;
        if (!*p) break;
        if (*p == '#') { while (*p && *p != '\n') p++; continue; }

        const char *start = p;
        while (*p && *p != '=' && *p != '\n') p++;
        if (*p != '=') { while (*p && *p != '\n') p++; continue; }
        u32 len = (u32)(p - start);
        p++;
        if (len == klen && !strncmp(start, key, klen)) return p;
        while (*p && *p != '\n') p++;
    }
    return 0;
}

static void cfg_copy(const char *text, const char *key, char *out, u32 max)
{
    const char *v = cfg_find(text, key);
    u32 i = 0;
    if (v) while (*v && *v != '\n' && *v != '\r' && i < max - 1) out[i++] = *v++;
    out[i] = 0;
}

static void copy_file_text(const char *path, char *dst)
{
    fs_node_t *n = fs_lookup(path, fs_root());
    if (!n || n->is_dir) return;         /* se non c'è, teniamo la cache vecchia */
    u32 i = 0;
    while (n->data[i] && i < FS_FILE_MAX - 1) { dst[i] = n->data[i]; i++; }
    dst[i] = 0;
}

static void refresh_lang(void)
{
    copy_file_text(active_lang_path, lang_text);
    cfg_copy(lang_text, "language", active_lang_name, sizeof active_lang_name);
    cfg_copy(lang_text, "locale", active_lang_locale, sizeof active_lang_locale);
}

static void refresh_shellcmd(void)
{
    copy_file_text("/config/shellcmd", shellcmd_text);
}

/* Una traduzione mancante si vede subito: stampiamo la chiave stessa. */
static const char *tr(const char *key)
{
    const char *v = cfg_find(lang_text, key);
    return v ? v : key;
}

static void say(const char *key)
{
    const char *v = tr(key);
    while (*v && *v != '\n' && *v != '\r') { vga_putc(*v); v++; }
}

/* ---------------- registro dei comandi ------------------------------------- */

typedef void (*cmd_fn)(int argc, char **argv);

typedef struct {
    const char *name;
    cmd_fn fn;
} command_t;

/* Dichiarazioni: la tabella qui sotto usa funzioni definite piu' avanti. */
static void cmd_help(int, char **);
static void cmd_clear(int, char **);
static void cmd_echo(int, char **);
static void cmd_ver(int, char **);
static void cmd_uptime(int, char **);
static void cmd_pwd(int, char **);
static void cmd_ls(int, char **);
static void cmd_cd(int, char **);
static void cmd_cat(int, char **);
static void cmd_vi(int, char **);
static void cmd_mkdir(int, char **);
static void cmd_rm(int, char **);
static void cmd_touch(int, char **);
static void cmd_cp(int, char **);
static void cmd_mv(int, char **);
static void cmd_mount(int, char **);
static void cmd_umount(int, char **);
static void cmd_df(int, char **);
static void cmd_set(int, char **);
static void cmd_reboot(int, char **);
static void cmd_dump(int, char **);

/* I NOMI sono fissi e non si traducono. Questa tabella e' l'implementazione
 * in C; QUALE nome sia ammesso lo decide /config/shellcmd, non questa tabella. */
static const command_t commands[] = {
    {"help", cmd_help},     {"clear", cmd_clear}, {"echo", cmd_echo},
    {"ver", cmd_ver},       {"uptime", cmd_uptime},{"pwd", cmd_pwd},
    {"ls", cmd_ls},         {"cd", cmd_cd},       {"cat", cmd_cat},
    {"vi", cmd_vi},         {"mkdir", cmd_mkdir}, {"rm", cmd_rm},
    {"touch", cmd_touch},   {"cp", cmd_cp},       {"mv", cmd_mv},
    {"mount", cmd_mount},   {"umount", cmd_umount},{"df", cmd_df},
    {"set", cmd_set},       {"reboot", cmd_reboot},{"dump", cmd_dump},
};

static const int command_count = (int)(sizeof(commands) / sizeof(commands[0]));
static int command_known;

/* Un solo parser per tutto: nome = percorso, # commenta la riga. Il callback
 * riceve le due stringhe gia' ripulite. */
typedef void (*entry_fn)(const char *name, const char *path, void *ctx);

static void scan_shellcmd(entry_fn cb, void *ctx)
{
    const char *p = shellcmd_text;
    char key[FS_NAME_MAX];
    char path[128];

    while (*p) {
        while (*p == ' ' || *p == '\n' || *p == '\r') p++;
        if (!*p) break;
        if (*p == '#') { while (*p && *p != '\n') p++; continue; }

        int i = 0;
        while (*p && *p != '=' && *p != '\n' && i < FS_NAME_MAX - 1)
            key[i++] = *p++;
        while (i > 0 && key[i - 1] == ' ') i--;
        key[i] = 0;
        if (*p != '=') { while (*p && *p != '\n') p++; continue; }
        p++;
        while (*p == ' ') p++;

        int j = 0;
        while (*p && *p != '\n' && j < (int)sizeof(path) - 1)
            path[j++] = *p++;
        while (j > 0 && (path[j - 1] == ' ' || path[j - 1] == '\r')) j--;
        path[j] = 0;

        cb(key, path, ctx);
    }
}

typedef struct {
    const char *wanted;
    cmd_fn fn;
    int found;
} find_ctx_t;

static void cb_find(const char *name, const char *path, void *opaque)
{
    find_ctx_t *c = (find_ctx_t *)opaque;
    if (strcmp(name, c->wanted)) return;
    c->found = 1;

    /* Il percorso DEL REGISTRO deve esistere davvero: e' questo che rende
     * /config/shellcmd autoritativo, non un ornamento. */
    fs_node_t *n = fs_lookup(path, fs_root());
    if (!n || n->is_dir) {
        kprintf("%s: ", name);
        say("err.notfound");
        kprintf(" (%s)\n", path);
        return;
    }
    for (int i = 0; i < command_count; i++)
        if (!strcmp(name, commands[i].name)) { c->fn = commands[i].fn; return; }
    say("err.noexec"); kprintf("\n");
}

static cmd_fn find_command(const char *name)
{
    find_ctx_t c = { name, 0, 0 };
    scan_shellcmd(cb_find, &c);
    command_known = c.found;
    return c.fn;
}

/* La descrizione dentro /tools/shell-tools/<nome> e' il primo rigo del file:
 * modify il file, `help` cambia senza ricompilare il kernel. */
static void cb_help(const char *name, const char *path, void *ctx)
{
    (void)ctx;
    kprintf("  %s", name);
    u32 col = 2 + strlen(name);
    while (col++ < 24) vga_putc(' ');

    fs_node_t *n = fs_lookup(path, fs_root());
    if (!n || n->is_dir) { kprintf("(%s mancante)", path); kprintf("\n"); return; }
    const char *s = n->data;
    while (*s == '\n' || *s == '\r') s++;
    const char *colon = s;
    while (*colon && *colon != '\n' && *colon != ':') colon++;
    if (*colon == ':') { s = colon + 1; while (*s == ' ') s++; }
    while (*s && *s != '\n' && *s != '\r') { vga_putc(*s); s++; }
    kprintf("\n");
}

/* ---------------- comandi di base ----------------------------------------- */

static void cmd_help(int argc, char **argv)
{
    (void)argc; (void)argv;
    vga_putc('\n');
    say("help.title"); kprintf("\n");
    scan_shellcmd(cb_help, 0);
    vga_putc('\n');
}

static void cmd_clear(int argc, char **argv)
{
    (void)argc; (void)argv;
    vga_clear();
}

static void cmd_echo(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (i > 1) vga_putc(' ');
        kprintf("%s", argv[i]);
    }
    vga_putc('\n');
}

static void cmd_ver(int argc, char **argv)
{
    (void)argc; (void)argv;
    kprintf("BrickOS 0.1 - x86 32 bit, protected mode, immagine raw su ATA PIO\n");
}

static void cmd_uptime(int argc, char **argv)
{
    (void)argc; (void)argv;
    say("msg.uptime");
    kprintf(": %d ms  (%d tick a 100 Hz)\n", timer_uptime_ms(), timer_ticks());
}

static void cmd_ls(int argc, char **argv)
{
    fs_node_t *n = (argc > 1) ? fs_lookup(argv[1], cwd) : cwd;
    if (!n) { say("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (!n->is_dir) {
        kprintf("%s  %d byte\n", n->name, n->size);
        return;
    }
    say("msg.list");
    kprintf(" %s:\n", n->name[0] ? n->name : "/");
    fs_list(n);
}

static void cmd_cd(int argc, char **argv)
{
    if (argc < 2) { cwd = fs_root(); return; }
    fs_node_t *n = fs_lookup(argv[1], cwd);
    if (!n) { say("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (!n->is_dir) { say("err.nodir"); kprintf(": '%s'\n", argv[1]); return; }
    cwd = n;
}

/* `fs_lookup()` accetta un path, ma `fs_create` e `fs_mkdir` vogliono
 * (cartella, nome). Questa funzione separa l'ultimo componente e risolve la
 * cartella: e' il motivo per cui `touch /files/a.txt` crea il file in /files. */
static void copy_basename(const char *path, char *out, u32 max)
{
    u32 i = 0;
    const char *p = path;
    while (*p) {
        if (*p == '/') i = 0;
        else if (i < max - 1) out[i++] = *p;
        p++;
    }
    out[i] = 0;
}

static int split_path(const char *arg, fs_node_t **dir, char *name, u32 max)
{
    const char *last = 0;
    for (const char *p = arg; *p; p++) if (*p == '/') last = p;
    if (!last) {
        copy_basename(arg, name, max);
        *dir = cwd;
        return name[0] != 0;
    }
    if (!last[1]) return 0;              /* finisce con '/' */
    copy_basename(last + 1, name, max);
    if (!name[0]) return 0;
    if (last == arg) { *dir = fs_root(); return 1; }   /* /nome */
    char parent[128];
    u32 n = 0;
    while (&arg[n] < last && n < sizeof parent - 1) { parent[n] = arg[n]; n++; }
    parent[n] = 0;
    *dir = fs_lookup(parent, cwd);
    return *dir && (*dir)->is_dir;
}

/* Risale i parent per ricostruire il percorso. La stessa funzione serve a
 * `pwd` e al prompt: due posti, una sola logica. */
static void current_path(char *out, int max)
{
    char names[16][FS_NAME_MAX];
    int n = 0;
    fs_node_t *p = cwd;
    while (p && p != fs_root() && n < 16) {
        strcpy(names[n++], p->name);
        p = p->parent;
    }
    int i = 0;
    out[i++] = '/';
    for (int k = n - 1; k >= 0; k--) {
        const char *name = names[k];
        for (int j = 0; name[j] && i < max - 1; j++) out[i++] = name[j];
        if (k > 0 && i < max - 1) out[i++] = '/';
    }
    out[i] = 0;
}

static void cmd_pwd(int argc, char **argv)
{
    (void)argc; (void)argv;
    char path[128];
    current_path(path, (int)sizeof path);
    kprintf("%s\n", path);
}

static void cmd_cat(int argc, char **argv)
{
    if (argc < 2) { say("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *n = fs_lookup(argv[1], cwd);
    if (!n) { say("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (n->is_dir) { say("err.isdir"); kprintf(": '%s'\n", argv[1]); return; }
    kprintf("%s\n", n->data);
}

static void cmd_reboot(int argc, char **argv)
{
    (void)argc; (void)argv;
    say("msg.reboot"); kprintf("\n");
    outb(0x64, 0xFE);        /* reset della CPU via controller PS/2 */
    for (;;) __asm__ volatile ("hlt");
}

/* ---------------- file: mkdir, rm, touch, cp, mv --------------------------- */

static void cmd_mkdir(int argc, char **argv)
{
    if (argc < 2) { say("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *dir;
    char name[FS_NAME_MAX];
    if (!split_path(argv[1], &dir, name, sizeof name)) {
        say("err.notfound"); kprintf(": '%s'\n", argv[1]); return;
    }
    if (fs_lookup(name, dir)) { say("err.isdir"); kprintf("\n"); return; }
    if (!fs_mkdir(dir, name)) { say("err.toomany"); kprintf("\n"); }
}

static void cmd_rm(int argc, char **argv)
{
    if (argc < 2) { say("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *n = fs_lookup(argv[1], cwd);
    if (!n) { say("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (n->is_dir) { say("err.isdir"); kprintf("\n"); return; }
    if (!fs_delete(n->parent, n)) { say("err.notfound"); kprintf("\n"); }
}

static void cmd_touch(int argc, char **argv)
{
    if (argc < 2) { say("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *dir;
    char name[FS_NAME_MAX];
    if (!split_path(argv[1], &dir, name, sizeof name)) {
        say("err.notfound"); kprintf(": '%s'\n", argv[1]); return;
    }
    if (fs_lookup(name, dir)) return;
    if (!fs_create(dir, name, "")) { say("err.toomany"); kprintf("\n"); }
}

/* Sorgente e destinazione: se la destinazione e' una cartella, il nome del
 * file resta quello della sorgente (come in Linux). */
static int resolve_target(const char *src_name, const char *dst_arg,
                           fs_node_t **dir, char *name_out, u32 max)
{
    fs_node_t *d = fs_lookup(dst_arg, cwd);
    if (d && d->is_dir) {
        *dir = d;
        copy_basename(src_name, name_out, max);
        return name_out[0] != 0;
    }
    if (d) {                              /* destinazione già esistente */
        *dir = d->parent;
        u32 i = 0;
        while (d->name[i] && i < max - 1) { name_out[i] = d->name[i]; i++; }
        name_out[i] = 0;
        return 1;
    }
    return split_path(dst_arg, dir, name_out, max);
}

static void cmd_cp(int argc, char **argv)
{
    if (argc < 3) { say("err.usage_2"); kprintf("\n"); return; }
    fs_node_t *src = fs_lookup(argv[1], cwd);
    if (!src) { say("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (src->is_dir) { say("err.isdir"); kprintf("\n"); return; }

    fs_node_t *dir;
    char name[FS_NAME_MAX];
    if (!resolve_target(argv[1], argv[2], &dir, name, sizeof name)) {
        say("err.notfound"); kprintf(": '%s'\n", argv[2]); return;
    }

    fs_node_t *dst = fs_lookup(name, dir);
    if (dst && dst->is_dir) { say("err.isdir"); kprintf("\n"); return; }
    if (dst) fs_setdata(dst, src->data);
    else if (!fs_create(dir, name, src->data)) { say("err.toomany"); kprintf("\n"); }
}

static void cmd_mv(int argc, char **argv)
{
    if (argc < 3) { say("err.usage_2"); kprintf("\n"); return; }
    fs_node_t *src = fs_lookup(argv[1], cwd);
    if (!src) { say("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (src->is_dir) { say("err.isdir"); kprintf("\n"); return; }

    fs_node_t *dir;
    char name[FS_NAME_MAX];
    if (!resolve_target(argv[1], argv[2], &dir, name, sizeof name)) {
        say("err.notfound"); kprintf(": '%s'\n", argv[2]); return;
    }

    fs_node_t *dst = fs_lookup(name, dir);
    if (dst && dst->is_dir) { say("err.isdir"); kprintf("\n"); return; }
    if (dst) fs_setdata(dst, src->data);
    else if (!fs_create(dir, name, src->data)) { say("err.toomany"); kprintf("\n"); return; }
    fs_delete(src->parent, src);
}

/* ---------------- editor (vi) --------------------------------------------- */

static void cmd_vi(int argc, char **argv)
{
    if (argc < 2) { say("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *n = fs_lookup(argv[1], cwd);
    if (n && n->is_dir) { say("err.isdir"); kprintf(": '%s'\n", argv[1]); return; }

    char text[FS_FILE_MAX];
    int len = 0;
    if (n)
        while (n->data[len] && len < FS_FILE_MAX - 1) {
            text[len] = n->data[len];
            len++;
        }
    text[len] = 0;

    say("msg.edit"); kprintf(" %s\n", argv[1]);
    say("msg.edithelp"); kprintf("\n");

    char line[128];
    for (;;) {
        vga_setcolor(0x0E, 0x00);
        kprintf(": ");
        vga_setcolor(0x07, 0x00);
        kgetline(line, (int)sizeof line);

        if (!strcmp(line, ".")) break;
        if (!strcmp(line, "!")) {
            if (!len) { say("msg.empty"); kprintf("\n"); }
            else kprintf("%s", text);
            continue;
        }
        if (!strcmp(line, "-")) {
            while (len > 0 && text[len - 1] != '\n') len--;
            if (len > 0) len--;
            text[len] = 0;
            continue;
        }
        int l = strlen(line);
        if (len + l + 2 >= FS_FILE_MAX) { say("err.full"); kprintf("\n"); continue; }
        if (len) text[len++] = '\n';
        for (int i = 0; i < l; i++) text[len++] = line[i];
        text[len] = 0;
    }

    if (n) fs_setdata(n, text);
    else {
        fs_node_t *dir;
        char name[FS_NAME_MAX];
        if (!split_path(argv[1], &dir, name, sizeof name)) {
            say("err.notfound"); kprintf(": '%s'\n", argv[1]); return;
        }
        n = fs_create(dir, name, text);
        if (!n) { say("err.toomany"); kprintf("\n"); return; }
    }
    say("msg.saved");
    kprintf(": %s (%d ", argv[1], n->size);
    say("msg.byte");
    kprintf(")\n");
}

/* ---------------- immagine: mount, umount, df, dump ------------------------- */

/* Nome canonico: hw:disk1.part1 (disco 1, partizione 1); niente /dev/sdX.
 * Accettiamo anche d1p1 e il solo numero per comodita' didattica. */
static int parse_partition(const char *s)
{
    if (!s || !s[0]) return 0;
    if (!strncmp(s, "hw:disk1.part", 13))
        return (s[13] >= '1' && s[13] <= '4' && s[14] == 0) ? s[13] - '0' : 0;
    if (!strncmp(s, "hw:disk1p", 9))
        return (s[9] >= '1' && s[9] <= '4' && s[10] == 0) ? s[9] - '0' : 0;
    if (!strncmp(s, "d1p", 3))
        return (s[3] >= '1' && s[3] <= '4' && s[4] == 0) ? s[3] - '0' : 0;
    if (s[0] >= '1' && s[0] <= '4' && s[1] == 0) return s[0] - '0';
    return 0;
}

/* `mount` qui non formatta e non ha inode: attacca l'immagine raw letta dal
 * disco e ricostruisce l'albero in RAM. `umount` torna all'albero minimo. */
static void cmd_mount(int argc, char **argv)
{
    if (argc < 2) {
        say("msg.mounted"); kprintf(": hw:disk1.part1\n");
        return;
    }
    if (parse_partition(argv[1]) != 1 || !fs_load_image()) {
        say("err.badpartition"); kprintf("\n"); return;
    }
    cwd = fs_root();
    refresh_lang();
    refresh_shellcmd();
    say("msg.mounted"); kprintf(": hw:disk1.part1\n");
}

/* Ogni riga del registro deve avere il suo file dichiarazione anche nel
 * ramfs minimo: find_command verifica che il percorso esista davvero. */
static void cb_restore_decl(const char *name, const char *path, void *ctx)
{
    (void)name; (void)ctx;
    fs_node_t *dir;
    char base[FS_NAME_MAX];
    if (!split_path(path, &dir, base, sizeof base)) return;
    if (!fs_lookup(base, dir))
        fs_create(dir, base, "# dichiarazione minima del ramfs\n");
}

static void cmd_umount(int argc, char **argv)
{
    (void)argc; (void)argv;

    /* Il ramfs minimo non ha comandi ne' cataloghi: registro e lingua sono
     * gia' in shellcmd_text/lang_text (li riempie refresh_*), quindi li
     * ricopiamo dopo aver buttato l'albero. Niente altri 64 KiB di BSS. */
    fs_minimal_tree();
    cwd = fs_root();

    scan_shellcmd(cb_restore_decl, 0);   /* usa ancora il registro vecchio */
    fs_node_t *fresh = fs_lookup("/config/shellcmd", fs_root());
    if (fresh && shellcmd_text[0]) fs_setdata(fresh, shellcmd_text);

    fs_node_t *dir;
    char base[FS_NAME_MAX];
    if (lang_text[0] && split_path(active_lang_path, &dir, base, sizeof base)) {
        fs_node_t *f = fs_lookup(base, dir);
        if (f) fs_setdata(f, lang_text);
        else fs_create(dir, base, lang_text);
    }

    refresh_lang();
    refresh_shellcmd();
    say("msg.unmounted"); kprintf("\n");
}

static void cmd_df(int argc, char **argv)
{
    (void)argc; (void)argv;
    u32 entries = 0, blocks = 0;
    fs_image_info(&entries, &blocks);
    kprintf("hw:disk1.part1 | %d voci | %d settori x 512 byte | LBA %d+\n",
            entries, blocks, FS_IMAGE_LBA);
}

static void cmd_dump(int argc, char **argv)
{
    (void)argc; (void)argv;
    if (fs_dump_image()) { say("msg.dumped"); kprintf("\n"); }
    else { say("err.write"); kprintf("\n"); }
}

/* ---------------- set: lingua, tastiera, disco ----------------------------- */

static int valid_name(const char *name, const char *ext)
{
    u32 len = strlen(name);
    u32 elen = strlen(ext);
    if (len <= elen || len >= FS_NAME_MAX) return 0;
    for (u32 i = 0; i < len; i++)
        if (name[i] == '/' || name[i] == '\\') return 0;
    return !strcmp(name + len - elen, ext);
}

static fs_node_t *find_in(const char *dir, const char *name)
{
    char path[128];
    u32 p = 0;
    while (dir[p] && p < sizeof(path) - 1) { path[p] = dir[p]; p++; }
    for (u32 i = 0; name[i] && p < sizeof(path) - 1; i++) path[p++] = name[i];
    path[p] = 0;
    return fs_lookup(path, fs_root());
}

/* "it" e "it.kb" devono funzionare uguale: la doc usa entrambe le forme. */
static const char *with_ext(const char *name, const char *ext, char *buf, u32 cap)
{
    u32 n = strlen(name), e = strlen(ext);
    if (n >= e && !strcmp(name + n - e, ext)) return name;
    if (n + e >= cap) return name;      /* valid_name dira' che non va bene */
    memcpy(buf, name, n);
    memcpy(buf + n, ext, e + 1);
    return buf;
}

static void cmd_set(int argc, char **argv)
{
    if (argc < 2) { say("err.usage_set"); kprintf("\n"); return; }

    if (!strcmp(argv[1], "language")) {
        if (argc < 3) {
            if (active_lang_name[0]) {
                say("msg.langcur");
                kprintf(": %s (%s)\n", active_lang_name, active_lang_locale);
            } else {
                say("msg.langnone"); kprintf("\n");
            }
            return;
        }
        char full[FS_NAME_MAX];
        const char *name = with_ext(argv[2], ".lng", full, sizeof full);
        if (!valid_name(name, ".lng")) { say("err.lngname"); kprintf(": '%s'\n", name); return; }
        fs_node_t *n = find_in("/config/config-assets/languages/", name);
        if (!n || n->is_dir) { say("err.notfound"); kprintf(": '%s'\n", name); return; }
        if (!cfg_find(n->data, "language")) { say("err.langmissing"); kprintf("\n"); return; }

        /* path assoluto: teniamo la stringa, non il puntatore al nodo. */
        u32 i = 0;
        const char *pre = "/config/config-assets/languages/";
        while (*pre && i < sizeof(active_lang_path) - 1) active_lang_path[i++] = *pre++;
        for (u32 j = 0; name[j] && i < sizeof(active_lang_path) - 1; j++)
            active_lang_path[i++] = name[j];
        active_lang_path[i] = 0;

        refresh_lang();
        say("msg.langset");
        kprintf(": %s (%s)\n", active_lang_name, active_lang_locale);
        return;
    }

    if (!strcmp(argv[1], "kb")) {
        if (argc < 3) {
            say("msg.kbcur");
            kprintf(": %s (%s)\n", kb_layout_name(),
                    active_kb_file[0] ? active_kb_file : "us.kb");
            return;
        }
        char full[FS_NAME_MAX];
        const char *name = with_ext(argv[2], ".kb", full, sizeof full);
        if (!valid_name(name, ".kb")) { say("err.kbname"); kprintf(": '%s'\n", name); return; }
        fs_node_t *n = find_in("/config/config-assets/kblayout/", name);
        if (!n || n->is_dir) { say("err.notfound"); kprintf(": '%s'\n", name); return; }
        if (!cfg_find(n->data, "layout")) { say("err.kbmissing"); kprintf("\n"); return; }

        kb_load(n->data);            /* effetto reale: l'IRQ1 usa le nuove tabelle */
        u32 iz = 0;
        while (name[iz] && iz < FS_NAME_MAX - 1) { active_kb_file[iz] = name[iz]; iz++; }
        active_kb_file[iz] = 0;
        say("msg.kbset");
        kprintf(": %s (%s)\n", kb_layout_name(), name);
        return;
    }

    if (!strcmp(argv[1], "disk")) {
        if (argc < 3) {
            say("msg.disk"); kprintf(": d1\n");
            kprintf("  hw:disk1.part1  LBA %d..16247 (immagine BrickOS)\n", FS_IMAGE_LBA);
            return;
        }
        if (parse_partition(argv[2]) != 1) { say("err.badpartition"); kprintf("\n"); return; }
        say("msg.part"); kprintf(": hw:disk1.part1 selezionata\n");
        return;
    }

    say("err.setkey"); kprintf(": %s\n", argv[1]);
}

/* ---------------- REPL ---------------------------------------------------- */

static const char *current_user = "user";
static const char *hostname = "brickos";

void shell_run(void)
{
    cwd = fs_root();
    refresh_lang();
    refresh_shellcmd();

    vga_setcolor(0x0A, 0x00);
    say("title"); kprintf("\n");
    vga_setcolor(0x07, 0x00);
    say("hint"); kprintf("\n\n");

    char line[128];

    for (;;) {
        char path[128];
        current_path(path, (int)sizeof path);
        vga_setcolor(0x0A, 0x00);
        kprintf("%s@%s.%s> ", current_user, hostname, path);
        vga_setcolor(0x07, 0x00);

        kgetline(line, sizeof line);
        if (!line[0]) continue;

        char *argv[8];
        int argc = 0;
        char *p = line;
        while (*p && argc < 8) {
            while (*p == ' ') p++;
            if (!*p) break;
            argv[argc++] = p;
            while (*p && *p != ' ') p++;
            if (*p) *p++ = 0;
        }

        cmd_fn fn = find_command(argv[0]);
        if (fn) fn(argc, argv);
        else if (!command_known) { say("err.unknown"); kprintf(": %s\n", argv[0]); }
    }
}
