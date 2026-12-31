/* padprof_test.py's host side (and sim/mips_soc/padprof_check.py's): the controller profiles (../n64rt_padprof.h) put together as the runtime does
 * (n64rt_padfile.c), then n64rt_pad_map() with them over the lines on stdin ("player keys joy set0 set1", hex; player 0 .. 3) -> "button stick_x stick_y".
 *   padprof_host [-d | -P] [-G <the game's file>] [-B <database> -H <the ROM header's first 0x40 bytes, 128 hex digits>] [<default.pad>]
 * The database is read, as the runtime reads it, only if a file says "database = on" (the game's over default.pad's).
 * -P: the GameShark picker's inputs instead (n64rt_padprof_picker, n64rt_gspad: "player keys joy set0 set1" -> the GP_ bits, hex; the player is controller 1's, 0).
 * A file of more than PADPROF_FILE_MAX bytes is not used, as the runtime does not; with no file used no profile is on (v1.0.2).
 * With -d it prints instead what was made of them: the lines understood and not, the database's line, and each player's profile, Pocket and Dock (no style, n64, modern, no sticks), and the players' Dock styles and sticks. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../n64rt_padprof.h"
#include "../n64rt_gspad.h"

static char text[0x100000];
/* the file's bytes, or -1 if it is bigger than `max` (not used) */
static long slurp(const char *path, unsigned max)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    const size_t n = fread(text, 1, sizeof text, f);
    fclose(f);
    return n > max ? -1L : (long)n;
}

int main(int argc, char **argv)
{
    int dump = 0, picker = 0, a = 1, on = 0;
    const char *files[2] = { NULL, NULL };          /* default.pad, the game's: in this order, each over the one before */
    const char *dbf = NULL, *hex = NULL;
    for (; a < argc && argv[a][0] == '-'; a++) {
        if (!strcmp(argv[a], "-d")) dump = 1;
        else if (!strcmp(argv[a], "-P")) picker = 1;
        else if (!strcmp(argv[a], "-G") && a + 1 < argc) files[1] = argv[++a];
        else if (!strcmp(argv[a], "-B") && a + 1 < argc) dbf = argv[++a];
        else if (!strcmp(argv[a], "-H") && a + 1 < argc) hex = argv[++a];
        else { fprintf(stderr, "usage: padprof_host [-d | -P] [-G game.pad] [-B db -H header] [default.pad]\n"); return 2; }
    }
    if (a < argc) files[0] = argv[a++];
    if (a < argc) { fprintf(stderr, "padprof_host: one default.pad\n"); return 2; }
    static n64rt_padset_t set;
    n64rt_padprof_init(&set);
    unsigned ok = 0, bad = 0, db[2] = { 0, 0 }, line = 0, skipped = 0;
    static n64rt_padprof_t p;
    for (int i = 0; i < 2; i++) {
        if (!files[i]) continue;
        const long n = slurp(files[i], PADPROF_FILE_MAX);
        if (n < 0) { if (dump) printf("%s: too big, not used\n", files[i]); continue; }
        memset(&p, 0, sizeof p);
        n64rt_padprof_parse(&p, text, (unsigned)n);
        ok += p.ok; bad += p.bad; db[i] = p.db;
        on |= n64rt_padprof_add(&set, &p);
    }
    if (dbf && (db[1] ? db[1] : db[0]) == 1u) {
        unsigned char hdr[0x40] = { 0 };
        for (unsigned i = 0; hex && i < 0x40u && hex[2 * i] && hex[2 * i + 1]; i++) { char h[3] = { hex[2 * i], hex[2 * i + 1], 0 }; hdr[i] = (unsigned char)strtoul(h, 0, 16); }
        const long n = slurp(dbf, PADPROF_DB_MAX);
        if (n < 0) { if (dump) printf("%s: too big, not used\n", dbf); }
        else if ((line = n64rt_paddb_line(text, (unsigned)n, hdr, &p, &skipped)) != 0) on |= n64rt_padprof_add_as(&set, &p, 1);
    }
    if (dump) {
        printf("ok %u bad %u on %d database line %u skipped %u\n", ok, bad, on, line, skipped);
        for (unsigned pl = 0; pl < 4; pl++) for (int d = 0; d < PADPROF_NKIND; d++) {
            const n64rt_padeff_t *e = &set.eff[pl][d];
            printf("p%u %s on %u src", pl + 1, d == 0 ? "pocket" : d == 1 ? "dock" : d == 2 ? "dock-n64" : d == 3 ? "dock-modern" : "dock-nosticks", e->on);
            for (int b = 0; b < PADPROF_NBTN; b++) printf(" %x", e->src[b]);
            printf(" set %x %x %x %x db %x %x %x %x\n", (unsigned)e->m0, (unsigned)e->v0, (unsigned)e->m1, (unsigned)e->v1, (unsigned)e->dm0, (unsigned)e->dv0, (unsigned)e->dm1, (unsigned)e->dv1);
        }
        static const char *const st[3] = { "none", "n64", "modern" };
        printf("dock style %s %s %s %s\n", st[set.style[0]], st[set.style[1]], st[set.style[2]], st[set.style[3]]);
        printf("sticks %s %s %s %s\n", set.sticks[0] == 2 ? "off" : "on", set.sticks[1] == 2 ? "off" : "on", set.sticks[2] == 2 ? "off" : "on",
               set.sticks[3] == 2 ? "off" : "on");
        printf("swap sticks %s %s %s %s\n", set.swap[0] == 2 ? "on" : "off", set.swap[1] == 2 ? "on" : "off", set.swap[2] == 2 ? "on" : "off",
               set.swap[3] == 2 ? "on" : "off");
        return 0;
    }
    unsigned pl, k, j, s0, s1;
    while (scanf("%x %x %x %x %x", &pl, &k, &j, &s0, &s1) == 5) {
        const n64rt_padeff_t *e = on ? n64rt_padprof_pick(&set, (int)pl, k) : NULL;
        uint32_t kk = k, x0 = s0, x1 = s1;
        if (picker) { printf("%x\n", (unsigned)n64rt_gspad(n64rt_padprof_picker(e, k, &x0, &x1), j, x0, x1, 0)); continue; }
        n64rt_padprof_apply(e, &kk, &x0, &x1);
        uint16_t bt; int8_t x, y;
        n64rt_pad_map(kk, j, x0, x1, &bt, &x, &y);
        printf("%04x %d %d\n", bt, x, y);
    }
    return 0;
}
