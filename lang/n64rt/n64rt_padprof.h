/* A controller profile: a text file that gives the Pocket's own buttons and the Dock's pads layouts and settings of their own (docs/controllers.md,
 * "Controller profiles", is the format's definition). The runtime reads /Assets/n64/common/default.pad and then /Saves/n64/common/<the ROM's name>.pad
 * when the game starts (n64rt_padfile.c); with neither file nothing here is used and the controllers are as the core's settings make them.
 *
 * The file: lines of `name = value`, `[section]` headers (a `name = value` may follow on the header's line), `#` or `;` comments; a line ends at LF, CR or
 * CR LF; a UTF-8 byte order mark at the file's start is skipped. In names and in the values that are words, case, spaces, '-' and '_' do not matter ("C-Up",
 * "cup", "c up"). A line with a control character is not understood, nor is a section line that has one (its lines are skipped with it).
 * Sections: [all] (also the lines before any header), [pocket] for the Pocket's own keys (KEY_TYPE 1), [dock] for a Dock pad (KEY_TYPE 2 or 3),
 * [p1] .. [p4] for that player alone; within a file a pad gets [all], then [pocket] or [dock], then its player's, each over the one before.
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
 * A setting not given is the core menu's. A line that is not understood is skipped (counted in `bad`); a later line for the same name wins.
 *
 * Two files: each is made a profile for every player and kind of pad on its own (n64rt_padprof_resolve), and the game's is then laid over
 * default.pad's (n64rt_padprof_layer): what the game's file names, in any section, replaces what default.pad gives that pad.
 *
 * Pure functions (no hardware): lang/n64rt/test/padprof_test.py runs them on the host against a spec written from docs/controllers.md. */
#ifndef N64RT_PADPROF_H
#define N64RT_PADPROF_H
#include <stdint.h>
#include "n64rt_pad.h"

#define PADPROF_NBTN 10             /* A, B, Z, L, R, Start, C-Up, C-Down, C-Left, C-Right */
#define PADPROF_NSEC 7              /* all, pocket, dock, p1 .. p4 */
#define PADPROF_FILE_MAX 0x4000u    /* a file's limit, 16 KiB: a bigger one is not used at all (a profile is a few hundred bytes) */
typedef struct {
    uint16_t src[PADPROF_NBTN];  /* the keys of each N64 button */
    uint16_t has;                /* which of them the section gives */
    uint32_t m0, v0, m1, v1;     /* the settings it gives: the fields of the two words (mask) and their values */
    uint8_t used;                /* a line of the section was understood */
} n64rt_padsec_t;
typedef struct { n64rt_padsec_t sec[PADPROF_NSEC]; uint32_t ok, bad; } n64rt_padprof_t;     /* ok, bad: the lines understood and not */
/* what a pad gets: on = 0, nothing (the core's settings alone, as with no file) */
typedef struct n64rt_padeff_s { uint16_t src[PADPROF_NBTN]; uint16_t has; uint32_t m0, v0, m1, v1; uint8_t on; } n64rt_padeff_t;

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
    static const char *const secs[PADPROF_NSEC] = { "all", "pocket", "dock", "p1", "p2", "p3", "p4" };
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
        if (q < end && n64rt_padprof_norm(t + s, q - s, k) && n64rt_padprof_line(&p->sec[cur], k, t + q + 1, end - q - 1u)) { p->sec[cur].used = 1; ok++; }
        else p->bad++;
    }
    p->ok += ok;
    return ok;
}
static inline unsigned n64rt_padprof_parse(n64rt_padprof_t *p, const char *t, unsigned n) { return n64rt_padprof_parse_sep(p, t, n, -1); }

/* ---- a pad's layout and settings ---------------------------------------------------------------------------------------------------------------- */
/* nothing: the default table, no setting */
static inline void n64rt_padprof_none(n64rt_padeff_t *e)
{
    for (unsigned b = 0; b < PADPROF_NBTN; b++) e->src[b] = n64rt_padprof_canon[b];
    e->has = 0; e->m0 = e->v0 = e->m1 = e->v1 = 0; e->on = 0;
}
/* one file's profile for player `pl` (0 .. 3), a Dock pad or not: its sections in their order. on = 0 when no section of them has a line */
static inline void n64rt_padprof_resolve(const n64rt_padprof_t *p, unsigned pl, int dock, n64rt_padeff_t *e)
{
    const int order[3] = { 0, dock ? 2 : 1, 3 + (int)(pl & 3u) };
    n64rt_padprof_none(e);
    for (int i = 0; i < 3; i++) {
        const n64rt_padsec_t *s = &p->sec[order[i]];
        if (!s->used) continue;
        e->on = 1;
        for (unsigned b = 0; b < PADPROF_NBTN; b++) if ((s->has >> b) & 1u) e->src[b] = s->src[b];
        e->has |= s->has;
        e->m0 |= s->m0; e->v0 = (e->v0 & ~s->m0) | s->v0;
        e->m1 |= s->m1; e->v1 = (e->v1 & ~s->m1) | s->v1;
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
/* a file's profile over every player's and kind of pad's, eff[player][Dock pad]: the result is 1 if it gives any pad anything */
static inline int n64rt_padprof_add(n64rt_padeff_t eff[4][2], const n64rt_padprof_t *p)
{
    int on = 0;
    for (unsigned pl = 0; pl < 4u; pl++)
        for (int d = 0; d < 2; d++) {
            n64rt_padeff_t e;
            n64rt_padprof_resolve(p, pl, d, &e);
            n64rt_padprof_layer(&eff[pl][d], &e);
            on |= eff[pl][d].on;
        }
    return on;
}
/* which of the profiles, eff[player][Dock pad], is controller `index`'s (0 .. 3) with key word `k`: a Dock pad is KEY_TYPE 2 or 3, the Pocket's own keys 1;
 * any other kind (none, a keyboard, a mouse) has none */
static inline const n64rt_padeff_t *n64rt_padprof_pick(const n64rt_padeff_t eff[4][2], int index, uint32_t k)
{
    const uint32_t t = KEY_TYPE(k);
    return t >= 1u && t <= 3u ? &eff[index & 3][t != 1u] : 0;
}
/* the keys and the settings a pad's profile makes of what the dock and the menu give; nothing with none (e = 0 or e->on = 0) */
static inline void n64rt_padprof_apply(const n64rt_padeff_t *e, uint32_t *k, uint32_t *set0, uint32_t *set1)
{
    if (!e || !e->on) return;
    const uint32_t in = *k;
    uint32_t out = in & ~(uint32_t)PADPROF_CANON_ALL;
    for (unsigned b = 0; b < PADPROF_NBTN; b++) if (in & e->src[b]) out |= n64rt_padprof_canon[b];
    *k = out;
    *set0 = (*set0 & ~e->m0) | e->v0;
    *set1 = (*set1 & ~e->m1) | e->v1;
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
