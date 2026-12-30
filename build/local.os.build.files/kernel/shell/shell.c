/* ============================================================================
 * kernel/shell/shell.c - REPL ad albero di comandi + interprete INSTALLSCRIPT
 * ============================================================================
 * La shell e' dentro il kernel: non ha processi ne' heap, legge righe dalla
 * tastiera via kgetline() e le esegue sul VFS in RAM.
 *
 * ALBERO DEI COMANDI
 *   Ogni riga di /config/shellcmd dichiara una chiave puntata:
 *       files.remove = /tools/shell-tools/rm
 *   Un prefisso senza foglia e' un RAMO (per esempio `files`, `system`,
 *   `system.memory`): digitarlo apre la sottoshell con prompt `files> `,
 *   dove `remove 1.txt` (o `files remove 1.txt`) esegue il comando.
 *   All'avvio la shell e' la RADICE DELLE SOTTSHELL: si possono solo aprire
 *   i rami (e `help` per vederli); ogni altro comando va dato dentro un ramo.
 *   I comandi di root restano richiamabili da qualunque ramo (fallback),
 *   cosi' help/clear/set/run funzionano sempre.
 *   `set default subshell <ramo|none>` sceglie il ramo aperto all'avvio e
 *   `set language <nome>` salva la lingua: entrambi scrivono in /config e
 *   aggiornano subito l'immagine. Il registro e' autoritativo: una chiave
 *   esiste solo se compare in /config/shellcmd e se il file esiste davvero.
 *
 * INSTALLSCRIPT
 *   `run <file>` legge uno script il cui primo rigo utile e' `INSTALLSCRIPT 1`
 *   e poi esegue una riga alla volta con LO STESSO parser dei comandi: ogni
 *   riga e' un comando che potresti digitare nella shell. Serve per i file
 *   INSTALL dei pacchetti. Si ferma al primo errore indicando il numero di riga.
 *
 * STATO DELLA SHELL (in un OS con processi: PCB + filesystem di config)
 *   cwd, scope, lingua, mappa tastiera, registro dei comandi.
 * ============================================================================ */
#include "shell.h"
#include "vga.h"
#include "keyboard.h"
#include "timer.h"
#include "fs.h"
#include "string.h"
#include "port.h"

extern char _sbss[];
extern char _ebss[];

/* I file di configurazione letti dalla shell stanno in BSS: non serve riservare
 * FS_FILE_MAX per ciascuno (sarebbero 128 KiB inutili). */
#define SHELL_CFG_MAX 8192

static int split_path(const char *arg, fs_node_t **dir, char *name, u32 max);

static fs_node_t *cwd;
static char scope[64];               /* ramo attivo: "", "files", "system.memory"... */
static int script_depth;             /* 0 = REPL, 1 = dentro INSTALLSCRIPT */
static int command_failed;           /* ultimo comando ha segnalato un errore */
static char lang_text[SHELL_CFG_MAX];
static char shellcmd_text[SHELL_CFG_MAX];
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
    while (n->data[i] && i < SHELL_CFG_MAX - 1) { dst[i] = n->data[i]; i++; }
    dst[i] = 0;
}

static void read_config(const char *path, char *out, u32 max)
{
    out[0] = 0;
    fs_node_t *n = fs_lookup(path, fs_root());
    if (!n || n->is_dir) return;
    u32 i = 0;
    while (n->data[i] && i < max - 1) { out[i] = n->data[i]; i++; }
    while (i > 0 && (out[i - 1] == '\n' || out[i - 1] == '\r' || out[i - 1] == ' ')) i--;
    out[i] = 0;
}

/* Salva un file di configurazione in /config e lo scrive subito in disk.img:
 * la scelta di lingua e di sottoshell predefinita sopravvive al riavvio. */
static int save_config(const char *path, const char *value)
{
    fs_node_t *n = fs_lookup(path, fs_root());
    if (n && n->is_dir) return 0;
    if (!n) {
        fs_node_t *dir = 0;
        char name[FS_NAME_MAX];
        if (!split_path(path, &dir, name, sizeof name)) return 0;
        if (!dir || !dir->is_dir) return 0;
        n = fs_create(dir, name, value);
    } else fs_setdata(n, value);
    return n && fs_dump_image();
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

/* Stampa un messaggio di errore e lo segnala all'interprete INSTALLSCRIPT. */
static void fail(const char *key)
{
    command_failed = 1;
    say(key);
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
static void cmd_run(int, char **);
static void cmd_exit(int, char **);
static void cmd_mem_read(int, char **);
static void cmd_mem_info(int, char **);
static void cmd_screen_color(int, char **);
static void cmd_language(int, char **);
static void cmd_layout(int, char **);
static void cmd_disk(int, char **);
static void cmd_commands(int, char **);

/* I NOMI NON si traducono. Questa tabella e' l'implementazione in C; QUALE
 * chiave sia ammessa lo decide /config/shellcmd. fn == 0 indica un RAMO:
 * digitarlo apre la sottoshell con prompt `<nome>`. */
static const command_t commands[] = {
    /* rami dell'albero */
    {"system", 0},          {"system.memory", 0}, {"files", 0},
    {"disk", 0},            {"screen", 0},        {"keyboard", 0},
    {"config", 0},
    /* livello principale */
    {"help", cmd_help},     {"clear", cmd_clear}, {"echo", cmd_echo},
    {"ver", cmd_ver},       {"uptime", cmd_uptime},{"pwd", cmd_pwd},
    {"ls", cmd_ls},         {"cd", cmd_cd},       {"cat", cmd_cat},
    {"vi", cmd_vi},         {"mkdir", cmd_mkdir}, {"rm", cmd_rm},
    {"touch", cmd_touch},   {"cp", cmd_cp},       {"mv", cmd_mv},
    {"mount", cmd_mount},   {"umount", cmd_umount},{"df", cmd_df},
    {"set", cmd_set},       {"reboot", cmd_reboot},{"dump", cmd_dump},
    {"run", cmd_run},       {"exit", cmd_exit},
    /* ramo system */
    {"system.memory.read", cmd_mem_read}, {"system.memory.info", cmd_mem_info},
    {"system.uptime", cmd_uptime},        {"system.ver", cmd_ver},
    {"system.reboot", cmd_reboot},
    /* ramo files */
    {"files.ls", cmd_ls},         {"files.list", cmd_ls},
    {"files.cd", cmd_cd},         {"files.pwd", cmd_pwd},
    {"files.cat", cmd_cat},       {"files.show", cmd_cat},
    {"files.vi", cmd_vi},         {"files.edit", cmd_vi},
    {"files.mkdir", cmd_mkdir},   {"files.touch", cmd_touch},
    {"files.create", cmd_touch},  {"files.rm", cmd_rm},
    {"files.remove", cmd_rm},     {"files.cp", cmd_cp},
    {"files.copy", cmd_cp},       {"files.mv", cmd_mv},
    {"files.move", cmd_mv},       {"files.help", cmd_help},
    {"files.clear", cmd_clear},
    /* ramo disk */
    {"disk.df", cmd_df},          {"disk.info", cmd_df},
    {"disk.mount", cmd_mount},    {"disk.umount", cmd_umount},
    {"disk.dump", cmd_dump},      {"disk.set", cmd_set},
    {"disk.help", cmd_help},      {"disk.clear", cmd_clear},
    /* ramo screen */
    {"screen.clear", cmd_clear},  {"screen.color", cmd_screen_color},
    {"screen.help", cmd_help},
    /* ramo keyboard */
    {"keyboard.layout", cmd_layout}, {"keyboard.info", cmd_layout},
    {"keyboard.help", cmd_help},     {"keyboard.clear", cmd_clear},
    /* ramo config */
    {"config.language", cmd_language}, {"config.layout", cmd_layout},
    {"config.disk", cmd_disk},         {"config.commands", cmd_commands},
    {"config.help", cmd_help},         {"config.clear", cmd_clear},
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
    int branch;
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
        fail("err.notfound");
        kprintf(" (%s)\n", path);
        return;
    }
    for (int i = 0; i < command_count; i++) {
        if (!strcmp(name, commands[i].name)) {
            c->fn = commands[i].fn;
            c->branch = (commands[i].fn == 0);
            return;
        }
    }
    fail("err.noexec"); kprintf("\n");
}

/* Cerca una chiave dell'albero nel registro. Ritorna la funzione, 0 per un
 * ramo valido (sottoshell), oppure -1 se la chiave non e' proprio registrata.
 * command_known dice se la chiave era presente nel registro. */
static cmd_fn find_command(const char *name, int *is_branch)
{
    find_ctx_t c = { name, 0, 0, 0 };
    scan_shellcmd(cb_find, &c);
    command_known = c.found;
    *is_branch = c.branch;
    if (!c.found) return (cmd_fn)-1;
    return c.fn;
}

static int is_branch_key(const char *name)
{
    int is_branch = 0;
    return find_command(name, &is_branch) != (cmd_fn)-1 && is_branch;
}

/* La descrizione dentro /tools/shell-tools/<nome> e' il primo rigo del file:
 * modifichi il file, `help` cambia senza ricompilare il kernel. */
static void print_desc(const char *name, const char *path)
{
    kprintf("  %s", name);
    u32 col = 2 + strlen(name);
    while (col++ < 28) vga_putc(' ');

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

typedef struct {
    const char *prefix;         /* "" = radice, "files." = ramo files */
    int branches_only;
    int count_only;             /* conta senza stampare */
    int count;
} help_ctx_t;

static int has_dot(const char *s)
{
    while (*s) if (*s++ == '.') return 1;
    return 0;
}

static void cb_help(const char *name, const char *path, void *opaque)
{
    help_ctx_t *h = (help_ctx_t *)opaque;
    u32 plen = strlen(h->prefix);
    if (plen) {
        if (strncmp(name, h->prefix, plen)) return;
        const char *rest = name + plen;
        if (!*rest || has_dot(rest)) return;   /* solo figli diretti, non foglie */
    } else if (has_dot(name)) {
        return;                                /* in radice solo i comandi root */
    }
    int is_branch = 0;
    if (find_command(name, &is_branch) == (cmd_fn)-1 || is_branch != h->branches_only)
        return;
    h->count++;
    if (h->count_only) return;
    if (h->branches_only) {
        char label[FS_NAME_MAX + 2];
        u32 i = 0;
        while (name[i] && i < FS_NAME_MAX) { label[i] = name[i]; i++; }
        label[i++] = '>'; label[i] = 0;
        print_desc(label, path);
        return;
    }
    print_desc(name, path);
}

/* ---------------- comandi di base ----------------------------------------- */

static void cmd_help(int argc, char **argv)
{
    char prefix[64] = "";
    int at_root = (scope[0] == 0 && script_depth == 0);
    if (argc > 1) {
        u32 i = 0;
        while (argv[1][i] && i < sizeof prefix - 1) { prefix[i] = argv[1][i]; i++; }
        prefix[i] = 0;
        if (i > 0 && prefix[i - 1] == '.') prefix[i - 1] = 0;
        at_root = 0;
    } else if (!at_root) {
        strcpy(prefix, scope);
    }
    u32 plen = strlen(prefix);
    if (plen && plen + 1 < sizeof prefix) { prefix[plen] = '.'; prefix[plen + 1] = 0; }

    vga_putc('\n');
    help_ctx_t ctx = { prefix, 1, 1, 0 };
    scan_shellcmd(cb_help, &ctx);      /* conta i rami (sottoshell) */
    if (ctx.count) {
        say("help.shells"); kprintf("\n");
        ctx.count_only = 0; ctx.count = 0;
        scan_shellcmd(cb_help, &ctx);
    }
    if (!at_root) {
        ctx.branches_only = 0; ctx.count_only = 1; ctx.count = 0;
        scan_shellcmd(cb_help, &ctx);  /* conta le foglie del ramo */
        if (ctx.count) {
            say("help.title"); kprintf("\n");
            ctx.count_only = 0; ctx.count = 0;
            scan_shellcmd(cb_help, &ctx);
        }
    }
    vga_putc('\n');
    if (at_root) say("help.roothint");
    else if (prefix[0]) say("msg.helphint");
    else say("msg.roothelp");
    kprintf("\n");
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
    if (!n) { fail("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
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
    if (!n) { fail("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (!n->is_dir) { fail("err.nodir"); kprintf(": '%s'\n", argv[1]); return; }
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
    if (argc < 2) { fail("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *n = fs_lookup(argv[1], cwd);
    if (!n) { fail("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (n->is_dir) { fail("err.isdir"); kprintf(": '%s'\n", argv[1]); return; }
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
    if (argc < 2) { fail("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *dir;
    char name[FS_NAME_MAX];
    if (!split_path(argv[1], &dir, name, sizeof name)) {
        fail("err.notfound"); kprintf(": '%s'\n", argv[1]); return;
    }
    if (fs_lookup(name, dir)) { fail("err.isdir"); kprintf("\n"); return; }
    if (!fs_mkdir(dir, name)) { fail("err.toomany"); kprintf("\n"); }
}

static void cmd_rm(int argc, char **argv)
{
    if (argc < 2) { fail("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *n = fs_lookup(argv[1], cwd);
    if (!n) { fail("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (n->is_dir) { fail("err.isdir"); kprintf("\n"); return; }
    if (!fs_delete(n->parent, n)) { fail("err.notfound"); kprintf("\n"); }
}

static void cmd_touch(int argc, char **argv)
{
    if (argc < 2) { fail("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *dir;
    char name[FS_NAME_MAX];
    if (!split_path(argv[1], &dir, name, sizeof name)) {
        fail("err.notfound"); kprintf(": '%s'\n", argv[1]); return;
    }
    if (fs_lookup(name, dir)) return;
    if (!fs_create(dir, name, "")) { fail("err.toomany"); kprintf("\n"); }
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
    if (argc < 3) { fail("err.usage_2"); kprintf("\n"); return; }
    fs_node_t *src = fs_lookup(argv[1], cwd);
    if (!src) { fail("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (src->is_dir) { fail("err.isdir"); kprintf("\n"); return; }

    fs_node_t *dir;
    char name[FS_NAME_MAX];
    if (!resolve_target(argv[1], argv[2], &dir, name, sizeof name)) {
        fail("err.notfound"); kprintf(": '%s'\n", argv[2]); return;
    }

    fs_node_t *dst = fs_lookup(name, dir);
    if (dst && dst->is_dir) { fail("err.isdir"); kprintf("\n"); return; }
    if (dst) fs_setdata(dst, src->data);
    else if (!fs_create(dir, name, src->data)) { fail("err.toomany"); kprintf("\n"); }
}

static void cmd_mv(int argc, char **argv)
{
    if (argc < 3) { fail("err.usage_2"); kprintf("\n"); return; }
    fs_node_t *src = fs_lookup(argv[1], cwd);
    if (!src) { fail("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }
    if (src->is_dir) { fail("err.isdir"); kprintf("\n"); return; }

    fs_node_t *dir;
    char name[FS_NAME_MAX];
    if (!resolve_target(argv[1], argv[2], &dir, name, sizeof name)) {
        fail("err.notfound"); kprintf(": '%s'\n", argv[2]); return;
    }

    fs_node_t *dst = fs_lookup(name, dir);
    if (dst && dst->is_dir) { fail("err.isdir"); kprintf("\n"); return; }
    if (dst) fs_setdata(dst, src->data);
    else if (!fs_create(dir, name, src->data)) { fail("err.toomany"); kprintf("\n"); return; }
    fs_delete(src->parent, src);
}

/* ---------------- editor (vi) --------------------------------------------- */

static void cmd_vi(int argc, char **argv)
{
    if (argc < 2) { fail("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *n = fs_lookup(argv[1], cwd);
    if (n && n->is_dir) { fail("err.isdir"); kprintf(": '%s'\n", argv[1]); return; }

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
        if (len + l + 2 >= FS_FILE_MAX) { fail("err.full"); kprintf("\n"); continue; }
        if (len) text[len++] = '\n';
        for (int i = 0; i < l; i++) text[len++] = line[i];
        text[len] = 0;
    }

    if (n) fs_setdata(n, text);
    else {
        fs_node_t *dir;
        char name[FS_NAME_MAX];
        if (!split_path(argv[1], &dir, name, sizeof name)) {
            fail("err.notfound"); kprintf(": '%s'\n", argv[1]); return;
        }
        n = fs_create(dir, name, text);
        if (!n) { fail("err.toomany"); kprintf("\n"); return; }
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
        fail("err.badpartition"); kprintf("\n"); return;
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
    else { fail("err.write"); kprintf("\n"); }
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
    if (argc < 2) { fail("err.usage_set"); kprintf("\n"); return; }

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
        if (!valid_name(name, ".lng")) { fail("err.lngname"); kprintf(": '%s'\n", name); return; }
        fs_node_t *n = find_in("/config/config-assets/languages/", name);
        if (!n || n->is_dir) { fail("err.notfound"); kprintf(": '%s'\n", name); return; }
        if (!cfg_find(n->data, "language")) { fail("err.langmissing"); kprintf("\n"); return; }

        /* path assoluto: teniamo la stringa, non il puntatore al nodo. */
        u32 i = 0;
        const char *pre = "/config/config-assets/languages/";
        while (*pre && i < sizeof(active_lang_path) - 1) active_lang_path[i++] = *pre++;
        for (u32 j = 0; name[j] && i < sizeof(active_lang_path) - 1; j++)
            active_lang_path[i++] = name[j];
        active_lang_path[i] = 0;

        refresh_lang();
        if (!save_config("/config/default-language", name)) {
            fail("err.write"); kprintf("\n"); return;
        }
        say("msg.langset");
        kprintf(": %s (%s)\n", active_lang_name, active_lang_locale);
        return;
    }

    if (!strcmp(argv[1], "default")) {
        char cur[FS_NAME_MAX];
        read_config("/config/default-subshell", cur, sizeof cur);
        int show = (argc == 2 || (argc == 3 && !strcmp(argv[2], "subshell")));
        const char *val = 0;
        if (argc == 4 && !strcmp(argv[2], "subshell")) val = argv[3];
        else if (argc == 3 && !show) val = argv[2];
        else if (!show) { fail("err.usage_set"); kprintf("\n"); return; }
        if (show) {
            say("msg.default"); kprintf(": %s\n", cur[0] ? cur : "none");
            return;
        }
        if (strcmp(val, "none") && !is_branch_key(val)) {
            fail("err.badsubshell"); kprintf(": %s\n", val); return;
        }
        if (!save_config("/config/default-subshell", val)) {
            fail("err.write"); kprintf("\n"); return;
        }
        say("msg.saved"); kprintf(": %s\n", val);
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
        if (!valid_name(name, ".kb")) { fail("err.kbname"); kprintf(": '%s'\n", name); return; }
        fs_node_t *n = find_in("/config/config-assets/kblayout/", name);
        if (!n || n->is_dir) { fail("err.notfound"); kprintf(": '%s'\n", name); return; }
        if (!cfg_find(n->data, "layout")) { fail("err.kbmissing"); kprintf("\n"); return; }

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
        if (parse_partition(argv[2]) != 1) { fail("err.badpartition"); kprintf("\n"); return; }
        say("msg.part"); kprintf(": hw:disk1.part1 selezionata\n");
        return;
    }

    fail("err.setkey"); kprintf(": %s\n", argv[1]);
}

/* ---------------- rami: set, memoria, schermo ------------------------------ */

/* I rami config/keyboard riusano cmd_set: una sola logica di configurazione. */
static void set_with(const char *key, int argc, char **argv)
{
    char k[8] = "set";
    char *a[4] = { k, (char *)key, 0, 0 };
    a[2] = (argc > 1) ? argv[1] : 0;
    cmd_set((argc > 1) ? 3 : 2, a);
}

static void cmd_language(int argc, char **argv) { set_with("language", argc, argv); }
static void cmd_layout(int argc, char **argv)   { set_with("kb", argc, argv); }
static void cmd_disk(int argc, char **argv)     { set_with("disk", argc, argv); }

static void cmd_commands(int argc, char **argv)
{
    (void)argc; (void)argv;
    kprintf("%s", shellcmd_text);
}

/* Accetta decimale o 0x...; *ok = 0 se la stringa non e' un numero. */
static u32 parse_u32(const char *s, int *ok)
{
    u32 v = 0;
    int base = 10;
    int any = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    while (*s) {
        int d;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (base == 16 && *s >= 'a' && *s <= 'f') d = *s - 'a' + 10;
        else if (base == 16 && *s >= 'A' && *s <= 'F') d = *s - 'A' + 10;
        else break;
        if (d >= base) break;
        v = v * (u32)base + (u32)d;
        any = 1;
        s++;
    }
    *ok = (*s == 0 && any);
    return v;
}

/* `system memory read 0x1000 [lunghezza]`: legge la memoria fisica bassa
 * (primo MiB, zona in cui vivono kernel, BSS, arena e buffer video). */
static void cmd_mem_read(int argc, char **argv)
{
    int ok = 0;
    u32 addr = (argc > 1) ? parse_u32(argv[1], &ok) : 0;
    u32 len = 16;
    if (argc < 2 || !ok || addr > 0x000FFFFF) {
        fail("err.badaddr"); kprintf("\n"); return;
    }
    if (argc > 2) {
        len = parse_u32(argv[2], &ok);
        if (!ok || len == 0 || len > 128 || addr + len > 0x00100000) {
            fail("err.badlen"); kprintf("\n"); return;
        }
    }
    const volatile u8 *mem = (const volatile u8 *)addr;
    for (u32 off = 0; off < len; off += 16) {
        char ascii[17];
        u32 row = (len - off < 16) ? len - off : 16;
        kprintf("0x%08x: ", addr + off);
        for (u32 i = 0; i < 16; i++) {
            if (i < row) {
                u8 b = mem[off + i];
                kprintf("%02x ", (u32)b);
                ascii[i] = (b >= 32 && b < 127) ? (char)b : '.';
            } else {
                kprintf("   ");
                ascii[i] = ' ';
            }
        }
        ascii[16] = 0;
        kprintf(" %s\n", ascii);
    }
}

static void cmd_mem_info(int argc, char **argv)
{
    (void)argc; (void)argv;
    u32 sbss = (u32)_sbss, ebss = (u32)_ebss;
    say("msg.mem.kernel"); kprintf(": 0x%x..0x%x (%d byte)\n", sbss, ebss, ebss - sbss);
    say("msg.mem.free");   kprintf(": %d byte (fino a 0xA0000)\n", 0xA0000 - ebss);
    say("msg.mem.stack");  kprintf(": 0x130000 | video 0xB8000 | arena VFS %d byte\n",
                                   FS_ARENA_SIZE);
}

static void cmd_screen_color(int argc, char **argv)
{
    int ok1 = 0, ok2 = 0;
    if (argc < 3) { fail("err.usage_2"); kprintf("\n"); return; }
    u32 fg = parse_u32(argv[1], &ok1), bg = parse_u32(argv[2], &ok2);
    if (!ok1 || !ok2 || fg > 15 || bg > 15) {
        fail("err.badcolor"); kprintf("\n"); return;
    }
    vga_setcolor((u8)fg, (u8)bg);
}

/* ---------------- tokenizzazione e albero dei comandi ---------------------- */

/* Gli spazi diventano '\0' e argv[] punta alle parole: zero copie, zero heap.
 * Ritorna -1 se ci sono piu' di max parole. */
static int tokenize(char *line, char **argv, int max)
{
    int argc = 0;
    char *p = line;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (argc >= max) return -1;
        argv[argc++] = p;
        while (*p && *p != ' ') p++;
        if (*p) *p++ = 0;
    }
    return argc;
}

static void cmd_exit(int argc, char **argv)
{
    (void)argc; (void)argv;
    say("msg.root"); kprintf("\n");
}

/* Esegue una riga (REPL o INSTALLSCRIPT). Risolve il prefisso piu' lungo
 * presente in /config/shellcmd: rami prima, poi la foglia con i sui argomenti.
 * In mode script lo scope resta vuoto e i prefissi valgono solo per la riga. */
static void execute_line(int argc, char **argv)
{
    if (argc < 1) return;
    command_failed = 0;

    if (!strcmp(argv[0], "exit")) {
        int is_branch = 0;
        if (find_command("exit", &is_branch) == (cmd_fn)-1 || is_branch) {
            fail("err.unknown"); kprintf(": %s\n", argv[0]); return;
        }
        if (script_depth) { fail("err.scriptforbid"); kprintf("\n"); return; }
        if (scope[0]) {
            char *dot = 0;
            for (char *p = scope; *p; p++) if (*p == '.') dot = p;
            if (dot) *dot = 0; else scope[0] = 0;
            if (scope[0]) { say("msg.scope"); kprintf(": %s\n", scope); }
            else say("msg.root");
        } else say("msg.root");
        kprintf("\n");
        return;
    }

    /* Radice delle sottoshell: non esegue comandi, apre solo i rami. */
    if (script_depth == 0 && !scope[0]) {
        if (!strcmp(argv[0], "help")) { cmd_help(argc, argv); return; }
        if (argc != 1 || !is_branch_key(argv[0])) {
            fail("err.entersub"); kprintf("\n"); return;
        }
        strcpy(scope, argv[0]);
        say("msg.scope"); kprintf(": %s\n", scope);
        cmd_help(1, argv);
        return;
    }

    char candidate[96] = "";
    if (script_depth == 0 && scope[0]) strcpy(candidate, scope);
    int consumed = 0;
    int entered = 0;

    while (consumed < argc && consumed < 3) {
        char next[96];
        u32 i = 0;
        if (candidate[0]) {
            while (candidate[i] && i < sizeof next - 2) { next[i] = candidate[i]; i++; }
            next[i++] = '.';
        }
        u32 j = 0;
        while (argv[consumed][j] && i + j < sizeof next - 1) {
            next[i + j] = argv[consumed][j];
            j++;
        }
        next[i + j] = 0;

        int is_branch = 0;
        cmd_fn fn = find_command(next, &is_branch);
        if (fn == (cmd_fn)-1) break;
        if (is_branch) {
            strcpy(candidate, next);
            consumed++;
            /* Si entra nel ramo solo se l'utente ha digitato SOLO il ramo:
             * `files remove 1.txt` esegue e lascia il prompt principale. */
            if (script_depth == 0 && consumed == argc) {
                strcpy(scope, candidate);
                entered = 1;
            }
            continue;
        }
        if (fn) {
            char *newargv[8];
            char keybuf[96];
            strcpy(keybuf, next);
            newargv[0] = keybuf;
            int n = 1;
            int k = consumed + 1;
            while (k < argc && n < 8) newargv[n++] = argv[k++];
            fn(n, newargv);
            return;
        }
        break;                       /* registrato ma senza funzione: errore gia' stampato */
    }

    if (command_failed) return;
    if (entered && consumed == argc) {
        say("msg.scope"); kprintf(": %s\n", scope);
        say("msg.helphint"); kprintf("\n");
        return;
    }
    if (candidate[0] && strcmp(candidate, scope)) {
        fail("err.unknown");
        kprintf(": %s\n", argv[consumed < argc ? consumed : argc - 1]);
        return;
    }

    /* Fallback: i comandi di root valgono anche dentro un ramo. */
    int is_branch = 0;
    cmd_fn fn = find_command(argv[0], &is_branch);
    if (fn != (cmd_fn)-1 && !is_branch && fn) { fn(argc, argv); return; }
    if (fn == (cmd_fn)-1) { fail("err.unknown"); kprintf(": %s\n", argv[0]); }
}

/* ---------------- INSTALLSCRIPT: `run <file>` ------------------------------ */

static int forbidden_in_script(const char *w)
{
    static const char *const bad[] = {
        "mount", "umount", "reboot", "run", "vi",
        "disk.mount", "disk.umount", "files.vi", "files.edit", "system.reboot",
        "exit", 0
    };
    for (int i = 0; bad[i]; i++) if (!strcmp(w, bad[i])) return 1;
    return 0;
}

static void cmd_run(int argc, char **argv)
{
    if (argc < 2) { fail("err.usage_1"); kprintf("\n"); return; }
    fs_node_t *n = fs_lookup(argv[1], cwd);
    if (!n || n->is_dir) { fail("err.notfound"); kprintf(": '%s'\n", argv[1]); return; }

    const char *p = n->data;
    const char *end = n->data + n->size;
    int started = 0;
    int line_no = 0;
    script_depth++;

    while (p < end) {
        const char *nl = p;
        while (nl < end && *nl != '\n') nl++;
        line_no++;
        u32 len = (u32)(nl - p);
        char line[256];
        if (len >= sizeof line) {
            say("err.scriptline"); kprintf(" %d: ", line_no);
            fail("err.scriptlong"); kprintf("\n");
            break;
        }
        memcpy(line, p, len);
        line[len] = 0;
        p = (nl < end) ? nl + 1 : end;

        char *q = line;
        while (*q == ' ' || *q == '\r' || *q == '\t') q++;
        if (!*q || *q == '#') continue;

        if (!started) {
            char magic[32];
            u32 i = 0;
            while (q[i] && q[i] != ' ' && q[i] != '\r' && i < sizeof magic - 1) {
                magic[i] = q[i]; i++;
            }
            magic[i] = 0;
            const char *ver = q + i;
            while (*ver == ' ') ver++;
            if (strcmp(magic, "INSTALLSCRIPT") || strcmp(ver, "1")) {
                fail("err.script"); kprintf("\n"); break;
            }
            started = 1;
            continue;
        }

        char *a[8];
        int cnt = tokenize(line, a, 8);
        if (cnt < 0) {
            say("err.scriptline"); kprintf(" %d: ", line_no);
            fail("err.manyargs"); kprintf("\n"); break;
        }
        if (cnt == 0) continue;
        if (!strcmp(a[0], "package") && cnt == 2) {
            say("msg.package"); kprintf(": %s\n", a[1]); continue;
        }
        if (forbidden_in_script(a[0])) {
            say("err.scriptline"); kprintf(" %d: ", line_no);
            fail("err.scriptforbid"); kprintf("\n"); break;
        }
        execute_line(cnt, a);
        if (command_failed) {
            say("err.scriptline"); kprintf(" %d: ", line_no);
            say("err.scriptfail"); kprintf("\n");
            break;
        }
    }
    script_depth--;
    if (started && !command_failed) { say("msg.scriptdone"); kprintf("\n"); }
}

/* ---------------- REPL ---------------------------------------------------- */

static const char *current_user = "user";
static const char *hostname = "brickos";

void shell_run(void)
{
    fs_node_t *start = fs_lookup("/files", fs_root());
    cwd = (start && start->is_dir) ? start : fs_root();
    scope[0] = 0;
    script_depth = 0;
    refresh_shellcmd();

    char saved[FS_NAME_MAX];
    read_config("/config/default-language", saved, sizeof saved);
    if (saved[0]) {
        char full[FS_NAME_MAX], path[128];
        const char *name = with_ext(saved, ".lng", full, sizeof full);
        if (valid_name(name, ".lng")) {
            u32 i = 0;
            const char *pre = "/config/config-assets/languages/";
            while (*pre && i < sizeof path - 1) path[i++] = *pre++;
            for (u32 j = 0; name[j] && i < sizeof path - 1; j++) path[i++] = name[j];
            path[i] = 0;
            fs_node_t *n = fs_lookup(path, fs_root());
            if (n && !n->is_dir && cfg_find(n->data, "language"))
                strcpy(active_lang_path, path);
        }
    }
    refresh_lang();

    read_config("/config/default-subshell", saved, sizeof saved);
    if (saved[0] && strcmp(saved, "none") && is_branch_key(saved))
        strcpy(scope, saved);

    vga_setcolor(0x0A, 0x00);
    say("title"); kprintf("\n");
    vga_setcolor(0x07, 0x00);
    say("hint"); kprintf("\n\n");

    char line[256];
    char *argv[8];

    for (;;) {
        vga_setcolor(0x0A, 0x00);
        if (scope[0]) {
            kprintf("%s> ", scope);
        } else {
            char path[128];
            current_path(path, (int)sizeof path);
            kprintf("%s@%s.%s> ", current_user, hostname, path);
        }
        vga_setcolor(0x07, 0x00);

        kgetline(line, sizeof line);
        int argc = tokenize(line, argv, 8);
        if (argc < 0) { fail("err.manyargs"); kprintf("\n"); continue; }
        if (argc == 0) continue;
        execute_line(argc, argv);
    }
}
