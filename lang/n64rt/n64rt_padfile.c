/* The controller profiles (n64rt_padprof.h; docs/controllers.md, "Controller profiles"): read when the game starts (loader/main.c, at the program's start and at
 * "Restart Game", which runs main() again), before the GameShark picker, which reads the controller through them too.
 *
 * Two files, each optional: /Assets/n64/common/default.pad, the player's profile for every game, and /Saves/n64/common/<the ROM's name>.pad (the place and the
 * name of the game's GameShark file, n64rt_gsfile.h), the game's, laid over it (n64rt_padprof_layer); and, only if one of them says "database = on" (the game's
 * over default.pad's), the database /Assets/n64/common/n64paddb.txt (at most PADPROF_DB_MAX bytes), whose line for the game's ROM header (n64rt_paddb_line) fills in
 * what neither file gives (n64rt_padprof_layer_db). Each is opened into data slot LAYOUT_GSIO_SLOT (the GameShark
 * file's: no file of its own, not nonvolatile, so the Pocket never writes it back, and a size_maximum of 4 MiB, so that opening a big file is not the framework's
 * "too large" error) with flags 0 (a file that is not there is not made), and read to its buffer, LAYOUT_GSIO -- the RDRAM, which holds nothing of the game's
 * before its boot, and which is zeroed again after the read, as the picker does -- if it has at most PADPROF_FILE_MAX bytes: a bigger file is not used. The path of
 * the ROM is GETFILE's (as n64rt_cheat.c asks it).
 *
 * The start with no file: two OPENFILEs answered "not found" and a GETFILE between them (the database is not looked for unless a file asks for it; the Pocket
 * answers each in some 20 ms), and nothing else. A Pocket that does not answer a command in CMD_MS is not asked again: a file read before it stays in use
 * (default.pad's, if the game's could not be looked for), nothing more is read, and with none read no profile is on. (A bench with no card -- tb_soc without
 * POCKET_FS -- answers as a Pocket with an empty card: "not found".) The time all this takes is n64rt_padfile_cycles, which the game's boot takes out of Count
 * as it does the picker's wait (n64rt_boot.c): the game starts with the age it would have had without it.
 *
 * With no file read, no profile is on: every pad is read as before (n64rt_padprof_apply does nothing). The profiles are kept in .bss: under 2 KiB, in
 * a save state with the rest of it (a state put back has the profiles of its own start). */
#include <stdio.h>
#include <string.h>
#include <generated/csr.h>
#include <generated/soc.h>
#include <layout.h>
#include <system.h>
#include "n64rt.h"
#include "n64rt_gsfile.h"
#include "n64rt_padprof.h"

#define CMD_MS 500u                             /* (a command's answer: some 20 ms; half a second, as the GameShark picker gives one: n64rt_gspick.c) */
_Static_assert(PADPROF_FILE_MAX <= LAYOUT_GSIO_MAX && PADPROF_DB_MAX <= LAYOUT_GSIO_MAX, "a profile and the database fit the slot's buffer");
#define HZ ((u32)CONFIG_CLOCK_FREQUENCY)
#define PARAM ((volatile u8 *)(uintptr_t)LAYOUT_GS_PARAM)

static n64rt_padprof_t s_file;                  /* (a file's parse) */
static n64rt_padset_t s_set;                    /* the profiles in force: each player's, Pocket and Dock (n64, modern, sticks off), and the players' Dock styles and sticks */
static int s_on;
static int s_mute;                              /* the Pocket did not answer: no more commands */
static u32 s_read;                              /* the bytes of LAYOUT_GSIO read */
u64 n64rt_padfile_cycles;

static u64 now(void) { timer0_uptime_latch_write(1); return timer0_uptime_cycles_read(); }
static void settle(void) { for (volatile int i = 0; i < 256; i++) { } }
/* a target command: 0 done, the result code (1 to 7) if the Pocket failed it (3: not found), -1 if it did not answer in CMD_MS (and then no other is given) */
static int command(void (*issue)(u32))
{
    if (s_mute) return -1;
    (void)apf_bridge_status_read();                         /* (a read clears it) */
    issue(1u);
    const u64 end = now() + (u64)(HZ / 1000u) * CMD_MS;
    while (!apf_bridge_status_read()) if (now() > end) { s_mute = 1; return -1; }
    return (int)(apf_bridge_command_result_code_read() & 7u);
}
/* the game ROM's path, as the Pocket has it (GETFILE of slot 0: the path, NUL-ended, in the parameter struct); 0 if there is none */
static int rom_path(char *path)
{
    for (u32 i = 0; i < 0x110u; i++) PARAM[i] = 0;
    flush_cpu_dcache_range((const void *)PARAM, 0x110u);
    apf_bridge_slot_id_write(0);
    apf_bridge_ram_data_address_write(LAYOUT_GS_PARAM);
    settle();
    if (command(apf_bridge_request_getfile_write) != 0) return 0;
    settle();
    flush_cpu_dcache_range((const void *)PARAM, 0x110u);
    u32 len = 0;
    for (; len < 255u && PARAM[len]; len++) path[len] = (char)PARAM[len];
    path[len] = 0;
    return len != 0;
}
/* a file to LAYOUT_GSIO if it has at most `max` bytes: 0 read (*len its bytes), -2 bigger (*len its size, nothing read), else the open's result (3 not there,
 * -1 no answer) */
static int read_file(const char *path, u32 max, u32 *len)
{
    n64rt_open_param(PARAM, path, 0u, 0u);                  /* (flags 0: open a file that is there, no more) */
    flush_cpu_dcache_range((const void *)PARAM, 0x110u);
    apf_bridge_slot_id_write(LAYOUT_GSIO_SLOT);
    apf_bridge_ram_data_address_write(LAYOUT_GS_PARAM);
    settle();
    int r = command(apf_bridge_request_openfile_write);
    settle();
    if (r != 0) return r;
    const u32 n = apf_bridge_file_size_read();
    *len = n;
    if (n > max) return -2;
    if (n) {
        apf_bridge_slot_id_write(LAYOUT_GSIO_SLOT);
        apf_bridge_data_offset_write(0);
        apf_bridge_transfer_length_write(n);
        apf_bridge_ram_data_address_write(LAYOUT_GSIO);
        settle();
        if (n > s_read) s_read = n;
        r = command(apf_bridge_request_read_write);
        if (r != 0) return r;
        flush_cpu_dcache_range((const void *)(uintptr_t)LAYOUT_GSIO, n);
    }
    return 0;
}
/* a profile file, laid over the profiles in force: its "database =" (0 if it has none) */
static unsigned load(const char *path)
{
    u32 n = 0;
    const int r = read_file(path, PADPROF_FILE_MAX, &n);
    if (r == -2) printf("n64rt: controller profile %s: %lu bytes, more than %u: not used\n", path, (unsigned long)n, PADPROF_FILE_MAX);
    if (r != 0) return 0;
    memset(&s_file, 0, sizeof s_file);
    n64rt_padprof_parse(&s_file, (const char *)(uintptr_t)LAYOUT_GSIO, n);
    s_on |= n64rt_padprof_add(&s_set, &s_file);
    printf("n64rt: controller profile %s: %lu bytes, %lu lines used, %lu not understood\n", path, (unsigned long)n, (unsigned long)s_file.ok, (unsigned long)s_file.bad);
    return s_file.db;
}
/* the database's line for the game's header (`hdr`, 0x40 bytes), under the files' profiles */
static void load_db(const unsigned char *hdr)
{
    static const char path[] = "/Assets/n64/common/n64paddb.txt";
    u32 n = 0;
    const int r = read_file(path, PADPROF_DB_MAX, &n);
    if (r == -2) printf("n64rt: controller database %s: %lu bytes, more than %u: not used\n", path, (unsigned long)n, PADPROF_DB_MAX);
    if (r != 0) return;
    char id[5];                                             /* (the ID for the log: '?' for a byte that is not a character) */
    for (u32 i = 0; i < 4u; i++) id[i] = hdr[0x3B + i] > 0x20u && hdr[0x3B + i] < 0x7Fu ? (char)hdr[0x3B + i] : '?';
    id[4] = 0;
    unsigned skipped = 0;
    const unsigned line = n64rt_paddb_line((const char *)(uintptr_t)LAYOUT_GSIO, n, hdr, &s_file, &skipped);
    if (line) s_on |= n64rt_padprof_add_as(&s_set, &s_file, 1);
    if (line) printf("n64rt: controller database %s: %lu bytes, line %u for %s: %lu used, %u lines for it not understood\n", path, (unsigned long)n, line, id,
                     (unsigned long)s_file.ok, skipped);
    else printf("n64rt: controller database %s: %lu bytes, no line for %s, %u lines for it not understood\n", path, (unsigned long)n, id, skipped);
}

/* `hdr`: the ROM header's first 0x40 bytes, from the loader (the game is not set up yet: n64rt_rom_word is not for now) */
void n64rt_padfile_load(const unsigned char *hdr)
{
    const u64 t0 = now();
    n64rt_padprof_init(&s_set);
    s_on = 0; s_mute = 0; s_read = 0;
    const unsigned db_def = load("/Assets/n64/common/default.pad");
    char rp[256], pp[300];
    const unsigned db_game = rom_path(rp) && n64rt_savefile_path(rp, ".pad", pp, sizeof pp) ? load(pp) : 0u;
    if ((db_game ? db_game : db_def) == 1u) load_db(hdr);
    unsigned any = 0;
    for (unsigned pl = 0; pl < 4u; pl++) any |= s_set.style[pl] | s_set.sticks[pl] | s_set.swap[pl];
    if (any) {
        static const char *const st[3] = { "none", "n64", "modern" }, *const sk[3] = { "", "", " (sticks off)" }, *const sw[3] = { "", "", " (sticks swapped)" };
        printf("n64rt: controller profiles: Dock style p1 %s%s%s, p2 %s%s%s, p3 %s%s%s, p4 %s%s%s\n", st[s_set.style[0]], sk[s_set.sticks[0]], sw[s_set.swap[0]],
               st[s_set.style[1]], sk[s_set.sticks[1]], sw[s_set.swap[1]], st[s_set.style[2]], sk[s_set.sticks[2]], sw[s_set.swap[2]], st[s_set.style[3]],
               sk[s_set.sticks[3]], sw[s_set.swap[3]]);
    }
    apf_bridge_slot_id_write(0);
    if (s_read) {                                           /* (the RDRAM as it was) */
        for (u32 i = 0; i < (s_read + 3u) / 4u; i++) ((volatile u32 *)(uintptr_t)LAYOUT_GSIO)[i] = 0;
        flush_cpu_dcache_range((const void *)(uintptr_t)LAYOUT_GSIO, s_read);
    }
    n64rt_padfile_cycles = now() - t0;
}

/* the profile of controller `index` (0 .. 3) with its key word `k` (its KEY_TYPE; a Dock pad's by its player's Dock style): 0 with none */
const n64rt_padeff_t *n64rt_padfile_eff(int index, u32 k)
{
    return s_on ? n64rt_padprof_pick(&s_set, index, k) : 0;
}
