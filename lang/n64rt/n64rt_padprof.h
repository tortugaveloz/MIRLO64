/* A controller profile: a text file that gives the Pocket's own buttons and the Dock's pads layouts and settings of their own (docs/controllers.md,
 * "Controller profiles", is the format's definition). The runtime reads /Assets/n64/common/default.pad and then /Saves/n64/common/<the ROM's name>.pad
 * when the game starts (n64rt_padfile.c); with neither file nothing here is used and the controllers are as the core's settings make them.
 *
 * The file: lines of `name = value`, `[section]` headers (a `name = value` may follow on the header's line), `#` or `;` comments; a line ends at LF, CR or
 * CR LF; a UTF-8 byte order mark at the file's start is skipped. In names and in the values that are words, case, spaces, '-' and '_' do not matter ("C-Up",
 * "cup", "c up"). A line with a control character is not understood, nor is a section line that has one (its lines are skipped with it).
 * Sections: [all] (also the lines before any header), [pocket] for the Pocket's own keys (KEY_TYPE 1), [dock] for a Dock pad (KEY_TYPE 2 or 3), then
 * for a Dock pad at most one of [dock n64], [dock modern] (its player's Dock style) and [dock no sticks] (a pad without sticks), [p1] .. [p4] for that player
 * alone; within a file a pad gets [all], then [pocket], or [dock] and its variant, then its player's, each over the one before.
 *
 * The Dock style: the Dock tells the core no more of a pad than "with sticks" or not (KEY_TYPE 2, 3: APF gives no maker or model), so an N64-shaped pad (the
 * 8BitDo 64: no X or Y, its Z trigger sent as ZL) and a modern one (A B X Y, L R, ZL ZR, two sticks) look the same; a profile may say which a player has:
 *   dock style  = n64, modern                             in [all], [dock] or [pN] (the player's over [dock] over [all]); the game's file's over
 *                                                         default.pad's; none when neither says ([dock] alone)
 *   sticks      = on, off                                 the same way: off for a pad whose sticks the Dock does not pass (over USB it drops the X axis'
 *                                                         four high bits, so a stick at rest reads as pushed, and the bytes do not tell such a pad from one
 *                                                         pushed)
 *   swap sticks = off, on                                 the same way: on for a pad whose two sticks the Dock swaps (an Xbox controller): every setting
 *                                                         that reads the L stick reads the R stick and the reverse, after everything else
 * A pad without sticks -- its player's sticks off, or a KEY_TYPE 2 pad sending no stick bytes (0 or all ones, as n64rt_pad_map takes them) -- gets [dock no
 * sticks] whatever its style, and then (n64rt_padprof_nostick) no setting that reads a stick, and a key for each C button its layout had on a stick only.
 *
 *   N64 button = Pocket keys    A, B, Z, L, R, Start, C-Up, C-Down, C-Left, C-Right = one or more of A, B, X, Y, L, R, ZL, ZR, Select,
 *                               Start (L1, R1, L2, R2 too), separated by ',', or none (alone): the keys that press that button. This is what
 *                               the Pocket's Controls menu does, before everything else, for one kind of pad: a button not given keeps its key
 *                               of the default table (A A, B B, Z L, L ZL, R R, Start Start, C-Up ZR, C-Down Select, C-Left Y, C-Right X),
 *                               and a key no button names presses nothing. The core's settings then see the keys of the default table: the
 *                               Start macro's chord is the keys of its two C buttons, the R modifier the key of R.
 *   stick       = D-pad, L stick, R stick, none           the core's "Stick" setting, for these pads
 *   d-pad       = none, D-pad, L stick, R stick           "D-pad"
 *   c buttons   = none, D-pad, L stick, R stick           "C buttons"
 *   start macro = none, C-Down + C-Up, C-Left + C-Right, C-Down + C-Left, C-Down + C-Right, C-Up + C-Left, C-Up + C-Right, Select + Start (either order)
 *   r modifier  = none, face C buttons (face), joystick half press (half)        (the menu's name "R as modifier" too)
 *   dead zone   = 0 .. 70, a '%' after it or not, in steps of 5                    (the menu's name "Stick dead zone" too)
 *   database    = on, off                                  (a file's, not a section's) whether the database's line for the game is used: the game's
 *                                                          file's over default.pad's; off when neither says
 * A setting not given is the core menu's. A line that is not understood is skipped (counted in `bad`); a later line for the same name wins.
 *
 * Two files: each is made a profile for every player and kind of pad on its own (n64rt_padprof_resolve), and the game's is then laid over
 * default.pad's (n64rt_padprof_layer): what the game's file names, in any section, replaces what default.pad gives that pad.
 *
 * The database (/Assets/n64/common/n64paddb.txt, optional, used only where a file says "database = on"): a profile for each game, by its ROM header, as
 * n64savedb.txt has its save type. A line:
 *   <ID> [rev=<n>[,<n>...]] [crc=<CRC1><CRC2>] <the profile, '|' where a file has a new line>        # a comment
 * ID: the header's four characters at 0x3B (a '?' matches any); rev=: the header's version byte (0x3F), 1 to 3 digits each; crc=: the header's CRC1 and
 * CRC2 (0x10 .. 0x17), 16 hex digits. A word after the ID that starts with "rev" or "crc" and is not one of these, a control character, or a profile with a
 * line that is not understood (or a "database =", or a "dock style =", "sticks =" or "swap sticks =": the player's, not the game's) or no statement at all makes the whole line one that is skipped, as if it were not there; '#' and ';' start a
 * comment to the line's end. The first line that matches and is understood wins; a profile that is "-" gives nothing (and ends the search). What its line gives a pad fills in only what neither file gives that pad (its [dock n64], [dock modern] and
 * [dock no sticks] parts by the player's Dock style and its pad, which only the files and the pad give)
 * (n64rt_padprof_layer_db), and a setting of it only while the core menu's option is at its default (n64rt_padprof_apply).
 *
 * Pure functions (no hardware): lang/n64rt/test/padprof_test.py runs them on the host against a spec written from docs/controllers.md. */
#ifndef N64RT_PADPROF_H
#define N64RT_PADPROF_H
#include <stdint.h>
#include "n64rt_pad.h"

#define PADPROF_NBTN 10             /* A, B, Z, L, R, Start, C-Up, C-Down, C-Left, C-Right */
#define PADPROF_NSEC 10             /* all, pocket, dock, p1 .. p4, dock n64, dock modern, dock no sticks */
#define PADPROF_NKIND 5             /* the kinds of pad a profile is made for: 0 the Pocket's own keys, 1 a Dock pad of no style, 2 of the n64 style, 3 of the
                                     * modern style, 4 a Dock pad without sticks */
#define PADPROF_FILE_MAX 0x4000u    /* a file's limit, 16 KiB: a bigger one is not used at all (a profile is a few hundred bytes) */
#define PADPROF_DB_MAX   0x10000u   /* the database's, 64 KiB (as the save-type database's slot: some 150 bytes a game) */
typedef struct {
    uint16_t src[PADPROF_NBTN];  /* the keys of each N64 button */
    uint16_t has;                /* which of them the section gives */
    uint32_t m0, v0, m1, v1;     /* the settings it gives: the fields of the two words (mask) and their values */
    uint8_t used;                /* a line of the section was understood */
    uint8_t style;               /* "dock style =": 0 not given, 1 n64, 2 modern */
    uint8_t sticks;              /* "sticks =": 0 not given, 1 on, 2 off */
    uint8_t swap;                /* "swap sticks =": 0 not given, 1 off, 2 on */
} n64rt_padsec_t;
typedef struct { n64rt_padsec_t sec[PADPROF_NSEC]; uint32_t ok, bad; uint8_t db; } n64rt_padprof_t;     /* ok, bad: the lines understood and not; db: "database =" 0 not given, 1 on, 2 off */
/* what a pad gets: on = 0, nothing (the core's settings alone, as with no file); dm0 .. dv1: the database's settings, each only while the menu's is its default */
typedef struct n64rt_padeff_s { uint16_t src[PADPROF_NBTN]; uint16_t has; uint32_t m0, v0, m1, v1, dm0, dv0, dm1, dv1; uint8_t on, nostick, swap; } n64rt_padeff_t;

/* the default table's key of each N64 button, in PADPROF's order */
static const uint16_t n64rt_padprof_canon[PADPROF_NBTN] = { KEY_A, KEY_B, KEY_L1, KEY_L2, KEY_R1, KEY_START, KEY_R2, KEY_SELECT, KEY_Y, KEY_X };
#define PADPROF_CANON_ALL (KEY_A | KEY_B | KEY_L1 | KEY_L2 | KEY_R1 | KEY_START | KEY_R2 | KEY_SELECT | KEY_Y | KEY_X)

/* ---- the parse --------------------------------------------------------------------------------------------------------------------------------- */
static inline int n64rt_padprof_blank(char c) { return c == ' ' || c == '\t'; }
/* a name as the parse compares it: lower case, no spaces, '-' or '_'; 0 (not a name) if it is empty, has a control character (a NUL) or is longer
 * than any name (31) */
static inline unsigned n64rt_padprof_norm(const char *s, unsigned n, char *out)
{
    unsigned o = 0;
    for (unsigned i = 0; i < n; i++) {
        char c = s[i];
        if (n64rt_padprof_blank(c) || c == '-' || c == '_') continue;
        if ((unsigned char)c < 0x20u || c == 0x7F) return 0;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (o < 31u) out[o++] = c; else return 0;
    }
    out[o] = 0;
    return o;
}
static inline int n64rt_padprof_eq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static inline int n64rt_padprof_find(const char *s, const char *const *names, int n)
{
    for (int i = 0; i < n; i++) if (n64rt_padprof_eq(s, names[i])) return i;
    return -1;
}
/* a Pocket key's name -> its bit; 0 for "none"; -1 not a key */
static inline int32_t n64rt_padprof_key(const char *s)
{
    static const char *const names[] = { "a", "b", "x", "y", "l", "r", "zl", "zr", "select", "start", "l1", "r1", "l2", "r2", "none" };
    static const uint16_t bits[] = { KEY_A, KEY_B, KEY_X, KEY_Y, KEY_L1, KEY_R1, KEY_L2, KEY_R2, KEY_SELECT, KEY_START, KEY_L1, KEY_R1, KEY_L2, KEY_R2, 0 };
    const int i = n64rt_padprof_find(s, names, (int)(sizeof names / sizeof names[0]));
    return i < 0 ? -1 : (int32_t)bits[i];
}
/* the dead zone's value as written: 1 to 3 digits, then a '%' or not, blanks around them; -1 if it is anything else (a sign, a second number) */
static inline int n64rt_padprof_pct(const char *v, unsigned n)
{
    unsigned i = 0, d = 0;
    int x = 0;
    while (i < n && n64rt_padprof_blank(v[i])) i++;
    for (; i < n && v[i] >= '0' && v[i] <= '9'; i++) { if (++d > 3u) return -1; x = x * 10 + (v[i] - '0'); }
    if (!d) return -1;
    while (i < n && n64rt_padprof_blank(v[i])) i++;
    if (i < n && v[i] == '%') i++;
    while (i < n && n64rt_padprof_blank(v[i])) i++;
    return i == n ? x : -1;
}
/* one `name = value` of a section: 1 understood (and the section has it), 0 not (and the section is as it was) */
static inline int n64rt_padprof_line(n64rt_padsec_t *sec, const char *key, const char *val, unsigned vlen)
{
    static const char *const btn[PADPROF_NBTN] = { "a", "b", "z", "l", "r", "start", "cup", "cdown", "cleft", "cright" };
    char v[32];
    const int b = n64rt_padprof_find(key, btn, PADPROF_NBTN);
    if (b >= 0) {                                   /* a button: its keys, ',' between them; "none" alone */
        uint32_t keys = 0;
        unsigned s = 0, items = 0, none = 0;
        for (unsigned i = 0; i <= vlen; i++) {
            if (i < vlen && val[i] != ',') continue;
            if (!n64rt_padprof_norm(val + s, i - s, v)) return 0;
            const int32_t kb = n64rt_padprof_key(v);
            if (kb < 0) return 0;
            if (kb == 0) none = 1;
            keys |= (uint32_t)kb;
            items++;
            s = i + 1u;
        }
        if (none && items != 1u) return 0;
        sec->src[b] = (uint16_t)keys;
        sec->has |= (uint16_t)(1u << b);
        return 1;
    }
    int f = -1;                                     /* the setting's word (0, 1), shift, width and value */
    unsigned w = 0, sh = 0, width = 5u, x = 0;
    if (n64rt_padprof_eq(key, "deadzone") || n64rt_padprof_eq(key, "stickdeadzone")) {
        const int pct = n64rt_padprof_pct(val, vlen);   /* 0 .. 70 in steps of 5: code pct / 5 + 1 (the menu's 0 % is 1, 10 % 3) */
        f = pct >= 0 && pct <= 70 && pct % 5 == 0 ? 0 : -1; w = 1; sh = 5; x = (unsigned)pct / 5u + 1u;
    } else {
        if (!n64rt_padprof_norm(val, vlen, v)) return 0;
        static const char *const src4[] = { "none", "dpad", "lstick", "rstick" };
        if (n64rt_padprof_eq(key, "stick")) {           /* "Stick": 0 D-pad, 1 L stick, 2 R stick, 3 none */
            static const char *const n[] = { "dpad", "lstick", "rstick", "none" };
            f = n64rt_padprof_find(v, n, 4); w = 1; sh = 15; x = (unsigned)f;
        } else if (n64rt_padprof_eq(key, "dpad")) {     /* "D-pad": 0 none, 1 D-pad, 2 L stick, 3 R stick */
            f = n64rt_padprof_find(v, src4, 4); w = 1; sh = 22; width = 2; x = (unsigned)f;
        } else if (n64rt_padprof_eq(key, "cbuttons")) { /* "C buttons": 0 none, 3 D-pad, 2 L stick, 1 R stick */
            static const unsigned code[] = { 0, 3, 2, 1 };
            f = n64rt_padprof_find(v, src4, 4); w = 1; sh = 10; x = f >= 0 ? code[f] : 0;
        } else if (n64rt_padprof_eq(key, "startmacro")) {
            static const char *const n[] = { "none", "cleft+cright", "cdown+cup", "cdown+cleft", "cdown+cright", "cup+cleft", "cup+cright", "select+start",
                                             "cright+cleft", "cup+cdown", "cleft+cdown", "cright+cdown", "cleft+cup", "cright+cup", "start+select" };
            static const unsigned code[] = { 0, 13, 14, 15, 16, 17, 18, 12, 13, 14, 15, 16, 17, 18, 12 };
            f = n64rt_padprof_find(v, n, 15); w = 1; sh = 0; x = f >= 0 ? code[f] : 0;
        } else if (n64rt_padprof_eq(key, "rmodifier") || n64rt_padprof_eq(key, "rasmodifier")) {
            static const char *const n[] = { "none", "facecbuttons", "joystickhalfpress", "face", "half" };
            static const unsigned code[] = { 0, 1, 2, 1, 2 };
            f = n64rt_padprof_find(v, n, 5); w = 0; sh = 10; x = f >= 0 ? code[f] : 0;
        }
    }
    if (f < 0) return 0;
    const uint32_t m = ((1u << width) - 1u) << sh;
    if (w == 0) { sec->m0 |= m; sec->v0 = (sec->v0 & ~m) | ((uint32_t)x << sh); }
    else        { sec->m1 |= m; sec->v1 = (sec->v1 & ~m) | ((uint32_t)x << sh); }
    return 1;
}
/* a file's text (`n` bytes, no NUL needed) into the profile, over what it has (start from a zeroed one). A line ends at LF or CR, or at `sep` too
 * (-1: none). p->ok and p->bad count the lines understood and not; the result is the lines understood */
static inline unsigned n64rt_padprof_parse_sep(n64rt_padprof_t *p, const char *t, unsigned n, int sep)
{
    static const char *const secs[PADPROF_NSEC] = { "all", "pocket", "dock", "p1", "p2", "p3", "p4", "dockn64", "dockmodern", "docknosticks" };
    int cur = 0;
    unsigned ok = 0;
    for (unsigned i = 0; i < n;) {
        unsigned e = i;
        while (e < n && t[e] != '\n' && t[e] != '\r' && (int)(unsigned char)t[e] != sep) e++;
        unsigned s = i, end = e;
        i = e + 1u;
        if (s == 0 && end >= 3u && (unsigned char)t[0] == 0xEFu && (unsigned char)t[1] == 0xBBu && (unsigned char)t[2] == 0xBFu) s = 3u;   /* (a UTF-8 mark) */
        for (unsigned c = s; c < end; c++) if (t[c] == '#' || t[c] == ';') { end = c; break; }
        while (s < end && n64rt_padprof_blank(t[s])) s++;
        while (end > s && n64rt_padprof_blank(t[end - 1])) end--;
        if (s == end) continue;
        char k[32];
        int ctl = 0;
        for (unsigned c = s; c < end; c++) if (((unsigned char)t[c] < 0x20u && t[c] != '\t') || t[c] == 0x7F) ctl = 1;
        if (ctl) { if (t[s] == '[') cur = -1; p->bad++; continue; }     /* (a control character, a NUL: the line is not understood -- a section's, its lines with it) */
        if (t[s] == '[') {                              /* a section, to the first ']'; a line may go on after it ("[dock] Z = ZL") */
            unsigned c = s + 1u;
            while (c < end && t[c] != ']') c++;
            cur = c < end && n64rt_padprof_norm(t + s + 1, c - s - 1u, k) ? n64rt_padprof_find(k, secs, PADPROF_NSEC) : -1;
            if (cur < 0) p->bad++;                      /* (an unknown section: it and its lines are skipped) */
            s = c < end ? c + 1u : end;
            while (s < end && n64rt_padprof_blank(t[s])) s++;
            if (s == end) continue;
        }
        if (cur < 0) { p->bad++; continue; }
        unsigned q = s;
        while (q < end && t[q] != '=') q++;
        const int sel = q < end && n64rt_padprof_norm(t + s, q - s, k) ? (n64rt_padprof_eq(k, "dockstyle") ? 1 : n64rt_padprof_eq(k, "sticks") ? 2 : n64rt_padprof_eq(k, "swapsticks") ? 3 : 0) : 0;
        if (sel) {                                      /* (a player's or every Dock pad's: not [pocket]'s, nor a [dock ...] variant's) */
            char v[32];
            static const char *const n[3][2] = { { "n64", "modern" }, { "on", "off" }, { "off", "on" } };
            const int f = cur != 1 && cur < 7 && n64rt_padprof_norm(t + q + 1, end - q - 1u, v) ? n64rt_padprof_find(v, n[sel - 1], 2) : -1;
            if (f < 0) p->bad++;
            else { uint8_t *const to[3] = { &p->sec[cur].style, &p->sec[cur].sticks, &p->sec[cur].swap }; *to[sel - 1] = (uint8_t)(f + 1); ok++; }
            continue;
        }
        if (q < end && n64rt_padprof_norm(t + s, q - s, k) && n64rt_padprof_eq(k, "database")) {     /* (the file's, not the section's) */
            char v[32];
            static const char *const n[] = { "on", "off" };
            const int f = n64rt_padprof_norm(t + q + 1, end - q - 1u, v) ? n64rt_padprof_find(v, n, 2) : -1;
            if (f < 0) p->bad++; else { p->db = (uint8_t)(f + 1); ok++; }
        }
        else if (q < end && n64rt_padprof_norm(t + s, q - s, k) && n64rt_padprof_line(&p->sec[cur], k, t + q + 1, end - q - 1u)) { p->sec[cur].used = 1; ok++; }
        else p->bad++;
    }
    p->ok += ok;
    return ok;
}
static inline unsigned n64rt_padprof_parse(n64rt_padprof_t *p, const char *t, unsigned n) { return n64rt_padprof_parse_sep(p, t, n, -1); }

/* ---- the database ------------------------------------------------------------------------------------------------------------------------------- */
static inline int n64rt_padprof_hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static inline char n64rt_padprof_lc(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }
/* the line for a ROM (`hdr`: the header's first 0x40 bytes, as the console reads them) in the database's `len` bytes, parsed into `p` (zeroed first): its
 * number (1 for the first line) or 0 when no line matches. *skipped: the lines that would have matched but are not understood (and were passed over). Nothing
 * in the file can make it read past `len` */
static inline unsigned n64rt_paddb_line(const char *db, unsigned len, const unsigned char *hdr, n64rt_padprof_t *p, unsigned *skipped)
{
    unsigned no = 0;
    *skipped = 0;
    for (unsigned i = 0; i < len;) {
        unsigned e = i;
        while (e < len && db[e] != '\n' && db[e] != '\r') e++;
        unsigned s = i, end = e;
        i = e + 1u + (e + 1u < len && db[e] == '\r' && db[e + 1] == '\n');     /* (LF, CR LF or CR: a line) */
        no++;
        if (s == 0 && end >= 3u && (unsigned char)db[0] == 0xEFu && (unsigned char)db[1] == 0xBBu && (unsigned char)db[2] == 0xBFu) s = 3u;
        for (unsigned c = s; c < end; c++) if (db[c] == '#' || db[c] == ';') { end = c; break; }     /* (a comment, to the line's end) */
        int bad = 0;
        for (unsigned c = s; c < end; c++) if (((unsigned char)db[c] < 0x20u && db[c] != '\t') || db[c] == 0x7F) bad = 1;
        while (s < end && n64rt_padprof_blank(db[s])) s++;
        unsigned w = s;
        while (s < end && !n64rt_padprof_blank(db[s])) s++;
        if (s - w != 4u) continue;                      /* (not a game's line: a blank one, a comment, something else) */
        int hit = 1;
        for (unsigned c = 0; c < 4u; c++) if (db[w + c] != '?' && n64rt_padprof_lc(db[w + c]) != n64rt_padprof_lc((char)hdr[0x3B + c])) hit = 0;
        for (;;) {                                      /* rev= and crc=, before the profile; a word that starts as one and is not: the line is not understood */
            while (s < end && n64rt_padprof_blank(db[s])) s++;
            w = s;
            while (s < end && !n64rt_padprof_blank(db[s])) s++;
            const int rev = s - w >= 3u && n64rt_padprof_lc(db[w]) == 'r' && n64rt_padprof_lc(db[w + 1]) == 'e' && n64rt_padprof_lc(db[w + 2]) == 'v';
            const int crc = s - w >= 3u && n64rt_padprof_lc(db[w]) == 'c' && n64rt_padprof_lc(db[w + 1]) == 'r' && n64rt_padprof_lc(db[w + 2]) == 'c';
            if (!rev && !crc) { s = w; break; }         /* (the profile starts here) */
            if (s - w < 5u || db[w + 3] != '=') { bad = 1; continue; }
            if (rev) {
                int has = 0;
                unsigned v = 0, dg = 0;
                for (unsigned c = w + 4u; c <= s; c++) {
                    if (c < s && db[c] >= '0' && db[c] <= '9') { v = v * 10u + (unsigned)(db[c] - '0'); if (++dg > 3u) bad = 1; continue; }
                    if ((c < s && db[c] != ',') || !dg) { bad = 1; break; }
                    if (v == hdr[0x3F]) has = 1;
                    v = 0; dg = 0;
                }
                if (!has) hit = 0;
            } else {
                if (s - w != 20u) { bad = 1; continue; }     /* (16 hex digits) */
                for (unsigned c = 0; c < 16u; c++) {
                    const int x = n64rt_padprof_hex(db[w + 4 + c]);
                    if (x < 0) bad = 1;
                    else if ((unsigned)x != ((hdr[0x10 + c / 2u] >> (c & 1u ? 0 : 4)) & 15u)) hit = 0;
                }
            }
        }
        if (!hit) continue;
        unsigned q = end;
        while (q > s && n64rt_padprof_blank(db[q - 1])) q--;
        for (unsigned c = 0; c < sizeof *p; c++) ((unsigned char *)p)[c] = 0;
        if (!bad && !(q - s == 1u && db[s] == '-')) {
            const unsigned ok = n64rt_padprof_parse_sep(p, db + s, q - s, '|');
            int styled = 0;
            for (unsigned c = 0; c < PADPROF_NSEC; c++) styled |= p->sec[c].style | p->sec[c].sticks | p->sec[c].swap;
            if (p->bad || p->db || styled || !ok) bad = 1;     /* (a statement not understood, a file's "database =", "dock style =", "sticks =" or "swap sticks =", or none at all -- an
                                                                 * ID alone, a forgotten profile: the line is not understood; "-" is the line that gives nothing) */
        }
        if (bad) { (*skipped)++; continue; }
        if (q - s == 1u && db[s] == '-') for (unsigned c = 0; c < sizeof *p; c++) ((unsigned char *)p)[c] = 0;
        return no;
    }
    for (unsigned c = 0; c < sizeof *p; c++) ((unsigned char *)p)[c] = 0;
    return 0;
}

/* ---- a pad's layout and settings ---------------------------------------------------------------------------------------------------------------- */
/* nothing: the default table, no setting */
static inline void n64rt_padprof_none(n64rt_padeff_t *e)
{
    for (unsigned b = 0; b < PADPROF_NBTN; b++) e->src[b] = n64rt_padprof_canon[b];
    e->has = 0; e->m0 = e->v0 = e->m1 = e->v1 = 0; e->dm0 = e->dv0 = e->dm1 = e->dv1 = 0; e->on = 0; e->nostick = 0; e->swap = 0;
}
/* one file's profile for player `pl` (0 .. 3) and a kind of pad (PADPROF_NKIND): its sections in their order. on = 0 when no section of them has a line */
static inline void n64rt_padprof_resolve(const n64rt_padprof_t *p, unsigned pl, unsigned kind, n64rt_padeff_t *e)
{
    const int order[4] = { 0, kind ? 2 : 1, kind == 2u ? 7 : kind == 3u ? 8 : kind == 4u ? 9 : -1, 3 + (int)(pl & 3u) };
    n64rt_padprof_none(e);
    for (int i = 0; i < 4; i++) {
        if (order[i] < 0) continue;
        const n64rt_padsec_t *s = &p->sec[order[i]];
        if (!s->used) continue;
        e->on = 1;
        for (unsigned b = 0; b < PADPROF_NBTN; b++) if ((s->has >> b) & 1u) e->src[b] = s->src[b];
        e->has |= s->has;
        e->m0 |= s->m0; e->v0 = (e->v0 & ~s->m0) | s->v0;
        e->m1 |= s->m1; e->v1 = (e->v1 & ~s->m1) | s->v1;
    }
}
/* one file's Dock style (which = 0), "sticks" (1) or "swap sticks" (2) for player `pl`: [all]'s, then [dock]'s, then the player's, each over the one before;
 * 0 if none says */
static inline unsigned n64rt_padprof_style(const n64rt_padprof_t *p, unsigned pl, int which)
{
    const int order[3] = { 0, 2, 3 + (int)(pl & 3u) };
    unsigned st = 0;
    for (int i = 0; i < 3; i++) {
        const n64rt_padsec_t *c = &p->sec[order[i]];
        const unsigned v = which == 2 ? c->swap : which ? c->sticks : c->style;
        if (v) st = v;
    }
    return st;
}
/* the profiles in force: each player's for each kind of pad, and each player's Dock style (0 none given, 1 n64, 2 modern), sticks (0 or 1 on, 2
 * off) and swap sticks (0 or 1 off, 2 on) */
typedef struct { n64rt_padeff_t eff[4][PADPROF_NKIND]; uint8_t style[4], sticks[4], swap[4]; } n64rt_padset_t;
static inline void n64rt_padprof_init(n64rt_padset_t *set)
{
    for (unsigned pl = 0; pl < 4u; pl++) {
        for (unsigned d = 0; d < PADPROF_NKIND; d++) n64rt_padprof_none(&set->eff[pl][d]);
        set->eff[pl][4].nostick = 1;
        set->style[pl] = set->sticks[pl] = set->swap[pl] = 0;
    }
}
/* `src` (a later file's, resolved for the same pad) over `dst`: every button and setting it gives replaces dst's */
static inline void n64rt_padprof_layer(n64rt_padeff_t *dst, const n64rt_padeff_t *src)
{
    for (unsigned b = 0; b < PADPROF_NBTN; b++) if ((src->has >> b) & 1u) dst->src[b] = src->src[b];
    dst->has |= src->has;
    dst->m0 |= src->m0; dst->v0 = (dst->v0 & ~src->m0) | src->v0;
    dst->m1 |= src->m1; dst->v1 = (dst->v1 & ~src->m1) | src->v1;
    dst->on |= src->on;
}
/* the database's line (`src`, resolved for the same pad) under what the files gave (`dst`): a button only if no file gave it, a setting only if no file gave it,
 * and that as one of the database's (dm0 .. dv1: only while the menu's option is at its default) */
static inline void n64rt_padprof_layer_db(n64rt_padeff_t *dst, const n64rt_padeff_t *src)
{
    for (unsigned b = 0; b < PADPROF_NBTN; b++) if (((src->has & ~dst->has) >> b) & 1u) dst->src[b] = src->src[b];
    dst->has |= src->has;
    dst->dm0 = src->m0 & ~dst->m0; dst->dv0 = src->v0 & dst->dm0;
    dst->dm1 = src->m1 & ~dst->m1; dst->dv1 = src->v1 & dst->dm1;
    dst->on |= src->on;
}
/* a file's profile over every player's and kind of pad's (db: the database's line, under them), and its Dock styles over the ones before (a later file's, the
 * game's, beats default.pad's): the result is 1 if any pad has anything */
static inline int n64rt_padprof_add_as(n64rt_padset_t *set, const n64rt_padprof_t *p, int db)
{
    int on = 0;
    for (unsigned pl = 0; pl < 4u; pl++) {
        for (unsigned d = 0; d < PADPROF_NKIND; d++) {
            n64rt_padeff_t e;
            n64rt_padprof_resolve(p, pl, d, &e);
            if (db) n64rt_padprof_layer_db(&set->eff[pl][d], &e); else n64rt_padprof_layer(&set->eff[pl][d], &e);
            on |= set->eff[pl][d].on;
        }
        const unsigned st = n64rt_padprof_style(p, pl, 0), sk = n64rt_padprof_style(p, pl, 1);
        if (st && !db) set->style[pl] = (uint8_t)st;
        if (sk && !db) set->sticks[pl] = (uint8_t)sk;
        if (set->sticks[pl] == 2u) on |= set->eff[pl][4].on = 1;     /* (a pad with its sticks off has a profile: n64rt_padprof_nostick's) */
        const unsigned sw = n64rt_padprof_style(p, pl, 2);
        if (sw && !db) set->swap[pl] = (uint8_t)sw;
        for (unsigned d = 1; d < 4u; d++) {                          /* (a Dock pad with sticks; swapped, it has a profile: the swap) */
            set->eff[pl][d].swap = set->swap[pl] == 2u;
            if (set->swap[pl] == 2u) on |= set->eff[pl][d].on = 1;
        }
    }
    return on;
}
static inline int n64rt_padprof_add(n64rt_padset_t *set, const n64rt_padprof_t *p) { return n64rt_padprof_add_as(set, p, 0); }
/* which of the profiles is controller `index`'s (0 .. 3) with key word `k`: the Pocket's own keys (KEY_TYPE 1), or a Dock pad (2 or 3): without sticks if
 * its player's are off or it is a type 2 pad ("no analog support", whatever its stick bytes: the APF docs give none for it), else of its player's Dock style;
 * any other kind (none, a keyboard, a mouse) has none */
static inline const n64rt_padeff_t *n64rt_padprof_pick(const n64rt_padset_t *set, int index, uint32_t k)
{
    const uint32_t t = KEY_TYPE(k);
    const unsigned pl = (unsigned)index & 3u;
    if (t == 1u) return &set->eff[pl][0];
    if (t != 2u && t != 3u) return 0;
    if (set->sticks[pl] == 2u || t == 2u) return &set->eff[pl][4];
    return &set->eff[pl][set->style[pl] == 1u ? 2 : set->style[pl] == 2u ? 3 : 1];
}
/* a pad without sticks: no setting that reads one (Stick L or R stick is the D-pad, D-pad or C buttons a stick none), and if C buttons was a stick, each C
 * button (C-Up, C-Down, C-Left, C-Right) that has no key gets one: its key of the default table (ZR, Select, Y, X) if no other button has it or every one that
 * has it has another key too (and then loses it), else the first of ZR, Select, Y, X that is so, else its key of the table, shared (docs/controllers.md) */
static inline void n64rt_padprof_nostick(uint16_t src[PADPROF_NBTN], uint32_t *set1)
{
    const uint32_t st = (*set1 >> 15) & 31u, cb = (*set1 >> 10) & 31u, dp = (*set1 >> 22) & 3u;
    if (st == 1u || st == 2u) *set1 &= ~(31u << 15);
    if (dp == 2u || dp == 3u) *set1 &= ~(3u << 22);
    if (cb != 1u && cb != 2u) return;
    *set1 &= ~(31u << 10);
    for (unsigned b = 6; b < PADPROF_NBTN; b++) {
        if (src[b]) continue;
        uint16_t got = 0;
        for (unsigned c = 0; c < 5u && !got; c++) {
            const uint16_t key = n64rt_padprof_canon[c ? 5u + c : b];
            int free = 1;
            for (unsigned o = 0; o < PADPROF_NBTN; o++) if (o != b && (src[o] & key) && !(src[o] & ~key)) free = 0;
            if (free) got = key;
        }
        if (got) { for (unsigned o = 0; o < PADPROF_NBTN; o++) src[o] &= (uint16_t)~got; }
        else got = n64rt_padprof_canon[b];
        src[b] = got;
    }
}
/* the keys and the settings a pad's profile makes of what the dock and the menu give; nothing with none (e = 0 or e->on = 0) */
static inline void n64rt_padprof_apply(const n64rt_padeff_t *e, uint32_t *k, uint32_t *set0, uint32_t *set1)
{
    if (!e || !e->on) return;
    /* the database's settings, each where the menu's option is at its default (docs/controllers.md: interact.json's defaultval): Stick D-pad, D-pad none,
     * C buttons none, Start macro none, R as modifier none, dead zone 10 % -- whose code is 3, or 0, the register's value before the Pocket has written the
     * option, which n64rt_pad_stick reads as 10 % too (n64rt_pad.h) */
    static const uint32_t f1[5] = { 31u << 15, 3u << 22, 31u << 10, 31u, 31u << 5 }, d1[5] = { 0, 0, 0, 0, 3u << 5 };
    uint32_t m0 = 0, m1 = 0;
    if ((e->dm0 & (31u << 10)) && (*set0 & (31u << 10)) == 0) m0 = 31u << 10;
    for (unsigned i = 0; i < 5u; i++) if ((e->dm1 & f1[i]) && ((*set1 & f1[i]) == d1[i] || (i == 4u && (*set1 & f1[i]) == 0))) m1 |= f1[i];
    *set0 = (*set0 & ~m0) | (e->dv0 & m0);
    *set1 = (*set1 & ~m1) | (e->dv1 & m1);
    *set0 = (*set0 & ~e->m0) | e->v0;
    *set1 = (*set1 & ~e->m1) | e->v1;
    if (e->swap) {                                        /* (swap sticks: L stick <-> R stick in Stick, C buttons and D-pad, after every setting) */
        static const uint8_t st[4] = { 0, 2, 1, 3 }, cb[4] = { 0, 2, 1, 3 }, dp[4] = { 0, 1, 3, 2 };
        const uint32_t a = (*set1 >> 15) & 31u, c = (*set1 >> 10) & 31u, d = (*set1 >> 22) & 3u;
        *set1 = (*set1 & ~(31u << 15 | 31u << 10 | 3u << 22)) | (uint32_t)(a < 4u ? st[a] : a) << 15 | (uint32_t)(c < 4u ? cb[c] : c) << 10
              | (uint32_t)dp[d] << 22;
    }
    uint16_t src[PADPROF_NBTN];
    for (unsigned b = 0; b < PADPROF_NBTN; b++) src[b] = e->src[b];
    if (e->nostick) n64rt_padprof_nostick(src, set1);     /* (after every setting, the files', the database's and the menu's) */
    const uint32_t in = *k;
    uint32_t out = in & ~(uint32_t)PADPROF_CANON_ALL;
    for (unsigned b = 0; b < PADPROF_NBTN; b++) if (in & src[b]) out |= n64rt_padprof_canon[b];
    *k = out;
}
/* the GameShark picker's keys (n64rt_gspick.c): controller 1's word `raw` through its profile, and the Start key as it is, whatever the profile made of it -- in the picker
 * the Start key always counts (n64rt_gspad.h), so no profile can keep the player in it */
static inline uint32_t n64rt_padprof_picker(const n64rt_padeff_t *e, uint32_t raw, uint32_t *set0, uint32_t *set1)
{
    uint32_t k = raw;
    n64rt_padprof_apply(e, &k, set0, set1);
    return k | (raw & KEY_START);
}
#endif
