// MIRLO's MIPS SoC (rtl/soc/mirlo_mips.sv) under Verilator: the game CPU,
// the geom core, the audio core, RDP, the scan-out, the SDRAM controller +
// PHY -- all RTL -- against the SDR chip model of tb_sdr.cpp (with its
// protocol checks). The program is put where the Pocket loads data slot 0
// (SDRAM 0x4000_0000); the Pocket's reset exit comes LOAD_AT sys cycles in
// (NOLOAD=1: with nothing loaded -- the boot ROM's serial-boot path).
//
//   tb_soc prog.bin [-c Mcycles] [-o dir] [-e every_n_frames]
// The UART's bytes go to stdout; a 0x04 byte ends the run. Every n-th
// frame goes to dir/fNNNNNN.ppm (read back from the chip model's memory at
// the scan-out's base).
//
// The Pocket's side of the data slots (the addresses are data.json's, read
// from pkg/pocket/Cores/tortuga.Mirlo64 -- DATA_JSON=<file>: another):
//   prog.bin         slot 0, at the bridge's address 0: the program, or a
//                    game file with the program and a ROM in it
//   ROM=<file.z64>   the two files of an N64 game: the ROM is slot 0, as it
//                    is, at the bridge's 1 MiB, and prog.bin a slot of its
//                    own (3) at 0. The core's table has the ROM's size for
//                    slot 0 and the program's for slot 3
//   SLOT<n>=<file>   slot n's file (1 the save, 2 the Controller Pak, 4 the save-type database, 10 the GameShark picker's cheat database), after
//                    the others --
//                    SLOTS_FIRST=1: before them
//   INTERACT=<address>:<value>[,...]  the Pocket writes the core's settings (interact.json addresses, 0x10000108 is "Controller 1 pak")
//   INTERACT_AT=<frame>:<address>:<value>[,...]  the same, one write each, when the scan-out's frame <frame> is over (a setting
//                    changed while the game runs, or an action chosen: 0x10000130:1 is "Restart Game")
//   POCKET_FS=<dir> the Pocket's target commands for files the program asks by path (the Transfer Pak (SD)'s Game Boy saves,
//                    n64rt_gbvirt.c): GETFILE gives the path of the file in slots 8 and 9 (SLOT<n>_PATH=<path>, else /Assets/gbc/common/
//                    <the file's name>) and of the game's slot 0 (SLOT0_PATH=<path>, else /Assets/n64/common/<the ROM= file's name>), OPENFILE opens <dir><path> into the slot (created by flag 1), READ and WRITE move it
//                    (without POCKET_FS the bench is a Pocket with an empty card: GETFILE as above, OPENFILE "not there" (3), or "refused" (4) for one it
//                    should make -- the runtime looks for its controller profiles at every start, n64rt_padfile.c, and a Pocket always answers)
//   POCKET_SILENT=1  (without POCKET_FS) no answer to GETFILE and OPENFILE at all: a Pocket that does not answer them
//   (an OPENFILE of a file larger than its slot's data.json size_maximum prints "[pocket: ERROR File id [k] too large ...]": the framework's error)
//   POCKET_NO_TRUNC=1  an OPENFILE of a file that exists with the set-size flag leaves its size alone (a Pocket that does not shorten it: a shorter write leaves the old tail)
//   SLOT_AT=<frame>:<slot>:<file>[,...]  a slot's file the Pocket loads while the game runs (the core menu's "Load Transfer Pak 1":
//                    slot 8 or 9), when that scan-out frame is over, through the bridge's port
//   SLOTS_OUT=<dir>  when the run ends the Pocket quits the core: each
//                    nonvolatile slot is read back through the port, as many
//                    bytes as the program left in the core's table for it,
//                    into <dir>/slot<n>.bin
// What the Pocket writes below 65 MiB -- the program, the ROM -- is put into
// the chip models at once, where the bridge's map puts it (docs/mips.md); the
// rest -- the slots' files -- goes through the bridge's port, a word at a
// time. BRIDGE_ALL=1: all of it through the port, as the Pocket does it
// (some 6 clocks a word).
//   BRIDGE_ROM_PROBES=1  exercise selected ROM boundary words through the bridge
//   VERIFY=1         when the load is over, and again at the end (then less
//                    the program's megabyte and the saves), the chips'
//                    models are compared with the files, each byte where
//                    docs/mips.md says it is
// The Pocket's save states (Sleep, Memories: target/pocket/core_top.sv, lang/n64rt/n64rt_state.c):
//   SS_SAVE=<field>  the Pocket asks for a state at that field; when the core
//                    answers, the state's block is read out into SS_OUT
//                    (default <-o dir>/state.bin). SS_EXIT=1: the run ends then
//   SS_LOAD=<file>   a state the Pocket copies in at the field SS_LOAD_AT
//                    (default 60) and then asks the core to load
//   SS_BRIDGE=1      the state read out and copied in through the bridge's
//                    port, a word at a time, as the Pocket does (else straight
//                    to and from the chip model)
#include "Vsoc_sim_top.h"
// (the RSP's DMEM: in the overclocked build the RSP is the generate block oc of the SoC)
#ifdef MIRLO_RSP_OC
#define RSP_DMEM soc_sim_top__DOT__soc__DOT__oc__DOT__rsp__DOT__dmem__DOT__mem
#else
#define RSP_DMEM soc_sim_top__DOT__soc__DOT__noc__DOT__rsp__DOT__dmem__DOT__mem
#endif
#include "Vsoc_sim_top___024root.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <vector>
#include <array>
#include <deque>
#include <string>
#include <ctime>
#include <unistd.h>
#include <sys/stat.h>
#include <csignal>

static Vsoc_sim_top *t;
// The clocks. clk_sys is TB_SYS_HZ, clk_sys2x twice that; the game CPU's own
// clock (the SoC's MIRLO_CPU_CLK=32) is clk_sys
// x TB_CPU_N / TB_CPU_M, the three in the phase the PLL gives them: their
// rising edges together every TB_CPU_M cycles of clk_sys. Time is counted in
// units of a 4 x TB_CPU_N-th of clk_sys's period.
#ifndef TB_SYS_HZ
#define TB_SYS_HZ 62500000L
#endif
#ifndef TB_CPU_N
#define TB_CPU_N 3
#define TB_CPU_M 2
#endif
#define TB_SYS_KHZ (TB_SYS_HZ / 1000.0)
// the SDRAM's clock period (ps), for the chip model's checks
static const long SDR_PS = (long)(1e12 / (2.0 * TB_SYS_HZ) + 0.5);
static long errors, g_frames;
#define ERR(...) do { if (errors++ < 20) { printf(__VA_ARGS__); printf("\n"); fflush(stdout); } } while (0)

// ---- the chip (sys2x cycles): 4 banks x 8192 rows x 1024 columns x 16 bits
static std::vector<uint16_t> mem(1u << 25);
#include <map>
#include <algorithm>
static std::map<uint32_t, uint32_t> pc_hist;   // PCPROF
static std::map<uint32_t, uint32_t> gpc_hist;  // GPCPROF
static std::map<uint32_t, uint32_t> pct_hist;  // PCTOP
static uint32_t gpc_idle;
static int rows[4], opened[4];
static long t_act[4], t_pre[4], t_wr[4], t_ref = -1000;
static long cyc;
static uint16_t pend_v[8]; static long pend_c[8];      // read beats due (a small ring)
static int pend_b[8];
static long t_actany = -1000;
static long wburst = -1;
static uint32_t key(int ba, int row, int col) { return (uint32_t)ba << 23 | (uint32_t)row << 10 | (col & 0x3ff); }
// the controller's word address -> the halves' keys (sdr_ctrl: row a[23:11], bank a[10:9], column pair a[8:0])
static uint32_t wkey(uint32_t w, int half) { return key((w >> 9) & 3, (w >> 11) & 0x1fff, ((w & 0x1ff) << 1) | half); }
static uint32_t rd_word(uint32_t w) { return mem[wkey(w, 0)] | (uint32_t)mem[wkey(w, 1)] << 16; }
static void wr_word(uint32_t w, uint32_t v) { mem[wkey(w, 0)] = v & 0xffff; mem[wkey(w, 1)] = v >> 16; }

// MEMWATCH=lo,hi (SDRAM byte addresses, 0x4xxxxxxx): every write to a word in
// the range -- the 16 bits, their mask, the game CPU's pc and which ports
// have words on the bus (mem_stat's low six bits) -- who writes what there
static void store(uint32_t k, uint16_t dq, int dm)
{
    static int wn = -1; static uint32_t wlo, whi; static long wcount;
    if (wn < 0) { const char *e = getenv("MEMWATCH"); wn = e != nullptr; if (wn) { wlo = strtoul(e, 0, 0) & 0x3FFFFFFu; whi = strchr(e, ',') ? strtoul(strchr(e, ',') + 1, 0, 0) & 0x3FFFFFFu : wlo + 4; } }
    if (wn) {
        uint32_t ba = k >> 23, row = (k >> 10) & 0x1fff, col = k & 0x3ff;
        uint32_t addr = (row << 11 | ba << 9 | (col >> 1)) << 2;
        if (addr >= wlo && addr < whi && wcount++ < 200000)
            printf("[watch %08x %s = %04x mask %d; cpu pc %08x ports %02x]\n", 0x40000000u | addr, (col & 1) ? "high" : "low ", dq, dm, t->cpu_pc, t->mem_stat & 0x3f);
    }
    uint16_t v = mem[k];
    if (!(dm & 1)) v = (v & 0xff00) | (dq & 0x00ff);
    if (!(dm & 2)) v = (v & 0x00ff) | (dq & 0xff00);
    mem[k] = v;
}
// The chip's timing, checked in time and not in cycles, so that it means
// something at another clock -- the figures sdr_ctrl.sv was written to
// (AS4C32M16MSA-6: tRCD, tRP 18 ns, tRAS 48 ns, tRC their sum, tRFC 80 ns,
// tRRD 12 ns, tWR 15 ns after the last beat; a clock of 6 ns at least at CL
// 3). cyc_of(ns): the clock periods a command must be behind.
static long cyc_of(double ns) { return (long)((ns * 1000.0 + SDR_PS - 1) / SDR_PS); }
static void chip_step()
{
    static const long N_RCD = cyc_of(18), N_RP = cyc_of(18), N_RAS = cyc_of(48), N_RC = cyc_of(66), N_RFC = cyc_of(80),
                      N_RRD = cyc_of(12), N_WR = cyc_of(15);
    static bool first = true;
    if (first) {
        first = false;
        if (SDR_PS < 6000) ERR("the SDRAM's clock period is %ld ps: under the chip's 6 ns", SDR_PS);
    }
    int ba = t->sdram_ba, a = t->sdram_a, dm = t->sdram_dm;
    uint16_t dq = t->dq_out;
    bool oe = t->dq_oe;
    if (wburst >= 0) { store((uint32_t)wburst, dq, dm); if (!oe) ERR("cyc %ld: write beat 2 without DQ", cyc); wburst = -1; }
    for (int i = 0; i < 8; i++) if (pend_c[i] == cyc && oe) ERR("cyc %ld: DQ contention", cyc);
    if (!t->sdram_cke) return;
    int c = t->sdram_ras_n << 2 | t->sdram_cas_n << 1 | t->sdram_we_n;
    if (c != 7 && cyc - t_ref < N_RFC) ERR("cyc %ld: command %d inside tRFC", cyc, c);
    switch (c) {
    case 3:
        if (opened[ba]) ERR("cyc %ld: ACT to open bank %d", cyc, ba);
        if (cyc - t_pre[ba] < N_RP) ERR("cyc %ld: tRP", cyc);
        if (cyc - t_actany < N_RRD) ERR("cyc %ld: tRRD", cyc);
        if (cyc - t_act[ba] < N_RC) ERR("cyc %ld: tRC", cyc);
        if (cyc - t_ref < N_RFC) ERR("cyc %ld: tRFC", cyc);
        opened[ba] = 1; rows[ba] = a; t_act[ba] = cyc; t_actany = cyc; break;
    case 2:
        for (int b = 0; b < 4; b++) if ((a & 0x400) || b == ba) {
            if (opened[b] && cyc - t_act[b] < N_RAS) ERR("cyc %ld: tRAS", cyc);
            if (opened[b] && cyc - t_wr[b] < N_WR) ERR("cyc %ld: tWR", cyc);          // (t_wr: the burst's second beat)
            for (int i = 0; i < 8; i++) if (pend_c[i] >= cyc + 3 && pend_b[i] == b) ERR("cyc %ld: PRECHARGE cuts a read short", cyc);
            opened[b] = 0; t_pre[b] = cyc;
        }
        break;
    case 4: {
        if (!opened[ba]) ERR("cyc %ld: WRITE to closed bank", cyc);
        if (cyc - t_act[ba] < N_RCD) ERR("cyc %ld: tRCD (write)", cyc);
        int col = a & 0x3ff;
        store(key(ba, rows[ba], col), dq, dm);
        wburst = key(ba, rows[ba], col ^ 1);
        t_wr[ba] = cyc + 1;
        break;
    }
    case 5: {
        if (!opened[ba]) ERR("cyc %ld: READ from closed bank", cyc);
        if (cyc - t_act[ba] < N_RCD) ERR("cyc %ld: tRCD (read)", cyc);
        int col = a & 0x3ff;
        for (int k = 0; k < 2; k++) {
            int s = (int)((cyc + 3 + k) & 7);
            pend_c[s] = cyc + 3 + k; pend_v[s] = mem[key(ba, rows[ba], col ^ k)]; pend_b[s] = ba;
        }
        break;
    }
    case 1:
        for (int b = 0; b < 4; b++) {
            if (opened[b]) ERR("cyc %ld: REF with a bank open", cyc);
            if (cyc - t_pre[b] < N_RP) ERR("cyc %ld: REF inside tRP", cyc);
        }
        t_ref = cyc; break;
    default: break;
    }
}

// ---- the PSRAMs (AS1C8M16PL-70: two chips side by side as 32 bits, each two
// dies of 4 M words; rtl/soc/psram.sv selects them for the current layout). What the chips see is what the PHY's
// registers hold, stepped twice a sys cycle (h: half cycles, 7.96 ns): after
// clk's rising edge, and after its falling edge -- which is the chips' rising
// clock edge when the PHY has the clock on. The checks are the datasheet's,
// to that half cycle: a burst (the latency of the die's BCR, which the
// controller must have written; no burst over a row's 128 words; CE# high
// between two), an asynchronous access (70 ns from the address to the data,
// WE# low 45 ns, the data 20 ns before its end), a BCR's write (CRE). What a
// chip does not drive, or not yet, reads as rubbish.
static std::vector<uint16_t> psm[2][2];             // [die][chip]
static struct {
    uint16_t bcr[2] = { 0x9D1F, 0x9D1F };
    bool burst, bwr; int die, edges, lat; uint32_t baddr;
    bool ce_was[2] = { false, false }; long t_ce_hi[2] = { -100, -100 };
    bool adv_was = true, we_was = true, oe_was = true; long t_adv_lo = -100, t_we_lo = -100, t_oe_lo = -100, t_dq = -100;
    uint32_t aaddr, dq_was; int a_was;
    long n_burst, n_bword, n_async, n_cfg;
} ps;
static long ps_h;
static uint32_t ps_in_next; static int ps_wait_next; static bool ps_in_pend;
// Stepped twice a cycle of clk: after its rising edge (neg false) and three
// quarters into it (neg true), where the chips' clock rises -- the pin is
// looked at: high there and still high after clk's next rising edge.
static void psram_step(bool neg)
{
    ps_h++;
    static bool ck_was;
    if (!t->reset) {
        if (!neg && (bool)t->ps_clk_en != ck_was) ERR("psram h %ld: the chips' clock is not high from three quarters into a cycle to a quarter into the next", ps_h);
        ck_was = t->ps_clk_en;
    }
    // (what the chips drive after their clock's edge is at the pads after the
    // clock's way out and tACLK, past clk's next rising edge: here it changes
    // right after that edge)
    if (!neg && ps_in_pend) { t->ps_dq_in = ps_in_next; ps_in_pend = false; }
    const int ce_n = t->ps_ce_n;
    const bool ce[2] = { !(ce_n & 1), !(ce_n & 2) };
    const bool adv = t->ps_adv_n, we = t->ps_we_n, oe = t->ps_oe_n, drv = t->ps_dq_oe, cre = t->ps_cre, clk = t->ps_clk_en;
    const uint32_t dq = t->ps_dq_out; const int a = t->ps_a;
    if (t->reset) return;
    if (ce[0] && ce[1]) ERR("psram h %ld: both dies' CE# low", ps_h);
    for (int d = 0; d < 2; d++) {
        if (ce[d] && !ps.ce_was[d] && ps_h - ps.t_ce_hi[d] < 2) ERR("psram h %ld: die %d's CE# high for less than 15 ns", ps_h, d);
        if (!ce[d] && ps.ce_was[d]) { ps.t_ce_hi[d] = ps_h; if (ps.burst && ps.die == d) ps.burst = false; }
    }
    const int die = ce[1] ? 1 : 0;
    const bool sel = ce[0] || ce[1];
    if (dq != ps.dq_was || a != ps.a_was) ps.t_dq = ps_h;
    uint32_t in = 0x5AA55AA5u; int wait = 3;
    if (neg && clk && sel) {                                    // a clock edge at a selected die
        if (ps.bcr[die] & 0x8000u) ERR("psram h %ld: a clocked access to die %d, which is asynchronous (BCR %04x)", ps_h, die, ps.bcr[die]);
        if (!ps.burst) {
            if (adv) ERR("psram h %ld: a clock edge with CE# low and no burst begun", ps_h);
            else {
                if (!drv || (dq >> 16) != (dq & 0xFFFFu)) ERR("psram h %ld: a burst's address not driven alike to both chips", ps_h);
                if (cre) ERR("psram h %ld: a clocked register access (not modelled)", ps_h);
                static const int lc[8] = { 8, -1, 2, 3, 4, 5, 6, -1 };
                ps.burst = true; ps.die = die; ps.bwr = !we; ps.edges = 0; ps.lat = lc[(ps.bcr[die] >> 11) & 7];
                ps.baddr = (uint32_t)a << 16 | (dq & 0xFFFFu);
                ps.n_burst++;
                if (ps.lat < 0) ERR("psram h %ld: a reserved latency code", ps_h);
            }
        } else {
            ps.edges++;
            if (!adv) ERR("psram h %ld: ADV# low inside a burst", ps_h);
            int j = ps.bwr ? ps.edges - (ps.lat + 1) : ps.edges - ps.lat;
            if (j >= 0) {
                uint32_t w = (ps.baddr + (uint32_t)j) & 0x3FFFFFu;
                if (j > 0 && (w & 127u) == 0) ERR("psram h %ld: a burst over a row's end (word %06x)", ps_h, w);
                ps.n_bword++;
                if (ps.bwr) {
                    if (!drv) ERR("psram h %ld: a burst's write data not driven", ps_h);
                    const int bm = t->ps_bm_n;
                    uint16_t &m0 = psm[die][0][w], &m1 = psm[die][1][w];
                    if (!(bm & 8)) m0 = (m0 & 0x00FF) | ((dq >> 16) & 0xFF00);
                    if (!(bm & 4)) m0 = (m0 & 0xFF00) | ((dq >> 16) & 0x00FF);
                    if (!(bm & 2)) m1 = (m1 & 0x00FF) | (dq & 0xFF00);
                    if (!(bm & 1)) m1 = (m1 & 0xFF00) | (dq & 0x00FF);
                } else {
                    if (oe) ERR("psram h %ld: a burst's read data with OE# high", ps_h);
                    if (drv) ERR("psram h %ld: the bus driven against a burst's read data", ps_h);
                    in = (uint32_t)psm[die][0][w] << 16 | psm[die][1][w]; wait = 0;
                }
            }
        }
        ps_in_next = in; ps_wait_next = wait; ps_in_pend = true;
    } else if (!ps.burst) {
        // ---- asynchronous: the address while ADV# is low, then a write's WE# or a read's OE#
        if (sel && !clk) {
            if (!adv) { if (ps.adv_was) ps.t_adv_lo = ps_h; ps.aaddr = (uint32_t)a << 16 | (dq & 0xFFFFu); }
            if (!we && ps.we_was) ps.t_we_lo = ps_h;
            if (!oe && ps.oe_was) ps.t_oe_lo = ps_h;
            if (we && !ps.we_was) {                            // a write's end
                if (ps_h - ps.t_we_lo < 6) ERR("psram h %ld: WE# low for less than 45 ns", ps_h);
                if (ps_h - ps.t_adv_lo < 9) ERR("psram h %ld: a write ends less than 70 ns after its address", ps_h);
                if (ps_h - ps.t_dq < 3) ERR("psram h %ld: write data changed less than 20 ns before WE# rose", ps_h);
                if (cre) {
                    int rs = (int)((ps.aaddr >> 18) & 3u);
                    if (rs == 2) { ps.bcr[die] = (uint16_t)ps.aaddr; ps.n_cfg++; printf("[psram: die %d's BCR = %04x]\n", die, ps.bcr[die]); }
                    else if (rs == 0 && (uint16_t)ps.aaddr == 0x0010) ps.n_cfg++;      // the RCR: the whole array refreshed
                    else ERR("psram h %ld: a register write that is not the BCR's or the RCR's default (select %d, %04x)", ps_h, rs, (unsigned)(uint16_t)ps.aaddr);
                } else {
                    if (!drv) ERR("psram h %ld: an asynchronous write's data not driven", ps_h);
                    uint32_t w = ps.aaddr & 0x3FFFFFu; const int bm = t->ps_bm_n;
                    uint16_t &m0 = psm[die][0][w], &m1 = psm[die][1][w];
                    if (!(bm & 8)) m0 = (m0 & 0x00FF) | ((ps.dq_was >> 16) & 0xFF00);
                    if (!(bm & 4)) m0 = (m0 & 0xFF00) | ((ps.dq_was >> 16) & 0x00FF);
                    if (!(bm & 2)) m1 = (m1 & 0x00FF) | (ps.dq_was & 0xFF00);
                    if (!(bm & 1)) m1 = (m1 & 0xFF00) | (ps.dq_was & 0x00FF);
                    ps.n_async++;
                }
            }
            if (!oe && we && adv) {                            // a read
                if (drv) ERR("psram h %ld: the bus driven against an asynchronous read", ps_h);
                if (ps_h - ps.t_adv_lo >= 9 && ps_h - ps.t_oe_lo >= 3) {
                    uint32_t w = ps.aaddr & 0x3FFFFFu;
                    in = (uint32_t)psm[die][0][w] << 16 | psm[die][1][w];
                    if (ps.oe_was) ps.n_async++;
                }
            }
        }
        t->ps_dq_in = in; (void)wait;
    }
    ps.ce_was[0] = ce[0]; ps.ce_was[1] = ce[1]; ps.adv_was = adv; ps.we_was = we; ps.oe_was = oe; ps.dq_was = dq; ps.a_was = a;
}

// CPUTRACE=from,count: the game CPU's instructions as it retires them (pc,
// word, the register written) and the exceptions it takes, `count` of them
// from the `from`-th
// (CPUTRACE, EXCSTAT, CPUSTAT, XTRACE, PCTOP: read by opts_load, at the start and again by a run resumed from a checkpoint -- CKPT)
static long ct_from = -1, ct_count, ct_n, o_exc_per = 60, o_xtrace, o_pctop;
static bool o_cstat, o_ctrace, o_excstat, o_pcprof, o_cmodel;
static uint32_t o_dump_pc;                       // RAMDUMP_AT
static long o_pcprof_from, o_rcpstat;
static uint32_t o_rcp_ilo, o_rcp_ihi;
static bool ck_run;                     // this is a run from a checkpoint
static bool o_pad_load = true;          // PAD.., PAD_MASH are to be read (at the start, and again by a run from a checkpoint)
static FILE *o_ailog; static bool o_ailog_load = true;   // AILOG likewise (a run from a checkpoint: its own file, or none)
static long o_ss_save, o_ss_load_at;    // SS_SAVE, SS_LOAD_AT (SS_LOAD, SS_OUT, SS_EXIT are read at their use): a run from a checkpoint's too
static bool ss_bridge;
static void opts_load()
{
    o_cmodel = getenv("CONMODEL") != nullptr;
    o_dump_pc = getenv("RAMDUMP") && getenv("RAMDUMP_AT") ? (uint32_t)strtoul(getenv("RAMDUMP_AT"), 0, 16) : 0;
    o_ss_save = getenv("SS_SAVE") ? atol(getenv("SS_SAVE")) : -1;
    o_ss_load_at = getenv("SS_LOAD_AT") ? atol(getenv("SS_LOAD_AT")) : 60;
    ss_bridge = getenv("SS_BRIDGE") != nullptr;
    o_cstat = getenv("CPUSTAT") != nullptr; o_ctrace = getenv("CPUTRACE") != nullptr; o_excstat = getenv("EXCSTAT") != nullptr;
    ct_from = -1; ct_n = 0;
    o_exc_per = o_excstat && atoi(getenv("EXCSTAT")) > 1 ? atoi(getenv("EXCSTAT")) : 60;
    o_xtrace = getenv("XTRACE") ? atol(getenv("XTRACE")) : 0;
    o_pctop = getenv("PCTOP") ? atol(getenv("PCTOP")) : 0;
    o_pcprof = getenv("PCPROF") != nullptr; o_pcprof_from = getenv("PCPROF_FROM") ? atol(getenv("PCPROF_FROM")) : 0;
    o_rcpstat = getenv("RCPSTAT") ? atol(getenv("RCPSTAT")) : 0;
    o_rcp_ilo = o_rcp_ihi = 0;
    if (ck_run) { o_pad_load = true; o_ailog = nullptr; o_ailog_load = true; }
    if (const char *e = getenv("RCPSTAT_IDLE")) { o_rcp_ilo = strtoul(e, 0, 0); o_rcp_ihi = strchr(e, ',') ? strtoul(strchr(e, ',') + 1, 0, 0) : o_rcp_ilo + 8; }
}
static void cpu_trace_step()
{
    long &from = ct_from, &count = ct_count, &n = ct_n;
    if (from < 0) { const char *e = getenv("CPUTRACE"); from = atol(e); count = strchr(e, ',') ? atol(strchr(e, ',') + 1) : 1000; }
    // CPUTRACE_AT=<pc>[,<before>]: the <before> (300) instructions and exceptions before the first retire at <pc>, and the first `count` from it
    static const char *at_e = getenv("CPUTRACE_AT");
    if (at_e) {
        static const uint32_t at_pc = (uint32_t)strtoul(at_e, 0, 16); static const int nb = strchr(at_e, ',') ? atoi(strchr(at_e, ',') + 1) : 300;
        static struct { char k; uint32_t pc, insn; unsigned rd, wr, code; uint32_t val; } ring[4096]; static int rn; static bool hit;
        if (!hit) {
            if (t->tr_exc) { auto &r = ring[rn++ & 4095]; r.k = 'x'; r.pc = t->tr_exc_pc; r.code = t->tr_exc_code; }
            if (t->tr_retire) {
                auto &r = ring[rn++ & 4095]; r.k = 'i'; r.pc = t->tr_pc; r.insn = t->tr_insn; r.wr = t->tr_wr; r.rd = t->tr_rd; r.val = (uint32_t)t->tr_val;
                if (t->tr_pc == at_pc) {
                    hit = true; from = n; count = 100;
                    for (int i = rn - nb; i < rn; i++) { if (i < 0) continue; auto &q = ring[i & 4095];
                        if (q.k == 'x') printf("[cpu      exception %u at %08x]\n", q.code, q.pc); else if (q.wr) printf("[cpu -%d %08x: %08x  r%u = %08x]\n", rn - i, q.pc, q.insn, q.rd, q.val); else printf("[cpu -%d %08x: %08x]\n", rn - i, q.pc, q.insn); }
                }
            }
        }
    }
    if (t->tr_exc && n >= from && n < from + count) printf("[cpu      exception %u at %08x]\n", t->tr_exc_code, t->tr_exc_pc);
    if (!t->tr_retire) return;
    if (n >= from && n < from + count) {
        if (t->tr_wr) printf("[cpu %ld %08x: %08x  r%u = %08x]\n", n, t->tr_pc, t->tr_insn, t->tr_rd, t->tr_val);
        else printf("[cpu %ld %08x: %08x]\n", n, t->tr_pc, t->tr_insn);
    }
    n++;
}

// EXCSTAT=1: the exceptions the game CPU takes (the monitor's entries in an OWN=1 build: an interrupt, a trap on a device access,
// a 64-bit instruction...), by cause code, a line every 60 fields (EXCSTAT=<n>: every n fields). Instrumentation only.
static void exc_stat_step()
{
    static long hist[32], tot, f_n; static bool vb_was; const long per = o_exc_per;
    static long retired, ex_total, mapped_pc;
    if (t->tr_exc) { hist[t->tr_exc_code & 31]++; tot++; ex_total++; }
    if (t->tr_retire) {
        retired++;
        const uint32_t pc = t->tr_pc, hi = pc >> 28;      // (an instruction of a mapped page: below 0x2000_0000, 0x5000_0000 - 0x7FFF_FFFF, 0xC000_0000 - 0xEFFF_FFFF)
        if (pc < 0x20000000u || (hi >= 5 && hi <= 7) || (hi >= 12 && hi <= 14)) mapped_pc++;
    }
    if (t->vblank && !vb_was && ++f_n % per == 0) {
        printf("[excstat fields %ld..%ld: %ld exceptions (%.1f a field)", f_n - per + 1, f_n, tot, (double)tot / per);
        static const char *nm[32] = { "int", "mod", "tlbl", "tlbs", "adel", "ades", "ibe", "dbe", "sys", "bp", "ri", "cpu", "ov", "tr", "", "fpe" };
        for (int i = 0; i < 32; i++) if (hist[i]) printf(" %s %ld", i < 16 && nm[i][0] ? nm[i] : "?", hist[i]);
        printf("; %ld instructions retired, %ld of them from mapped pages]\n", retired, mapped_pc);
        fflush(stdout);
        for (int i = 0; i < 32; i++) hist[i] = 0;
        tot = retired = mapped_pc = 0;
    }
    vb_was = t->vblank;
}

// CPUSTAT (see main): one cycle of the game CPU's clock
static void cpu_stat_step(long sys)
{
    enum { C_RUN, C_DMISS, C_SLOW, C_FPU, C_MD, C_WBFULL, C_TLB, C_MOTHER, C_IMISS, C_ISLOW, C_FOTHER, C_HAZ, C_N };
    static const char *nm[C_N] = { "running", "D-cache line", "slow path", "FPU", "mult/div", "write buffer full", "translation", "M other",
                                   "I-cache line", "uncached fetch", "F empty", "D hazard" };
    static const double khz = TB_SYS_KHZ * TB_CPU_N / TB_CPU_M;        // the CPU's clock
    static long c[C_N], n, ret, idle;
    static long f_busy, f_n, f_sum, f_max;                              // a field's cycles outside the idle loop; fields, their sum, the longest
    static uint32_t ilo, ihi; static int iinit, every;
    static bool marks, m0_was, m1_was, vb_was;
    if (!iinit) {
        iinit = 1; every = atoi(getenv("CPUSTAT")) > 1;
        if (const char *e = getenv("CPUSTAT_IDLE")) { ilo = strtoul(e, 0, 0); ihi = strchr(e, ',') ? strtoul(strchr(e, ',') + 1, 0, 0) : ilo + 8; }
    }
    unsigned s = t->cpu_stat;
    unsigned ms = (s >> 2) & 7, fs = (s >> 5) & 7;
    int k = C_RUN;
    if (s & 2) {
        if (ms == 1 || ms == 2) k = C_DMISS;
        else if (ms == 3 || ms == 4 || ms == 5) k = C_SLOW;
        else if (ms == 6 || ms == 7) k = C_TLB;
        else if (s & 0x400) k = C_FPU;
        else if (s & 0x800) k = C_MD;
        else if (s & 0x1000) k = C_WBFULL;
        else k = C_MOTHER;
    } else if (s & 0x200) k = C_HAZ;
    else if (!(s & 0x100)) {
        if (fs == 1) k = C_IMISS;
        else if (fs == 2 || fs == 4 || fs == 5) k = C_ISLOW;
        else k = C_FOTHER;
    }
    bool in_idle = ihi && t->cpu_pc >= ilo && t->cpu_pc < ihi;
    if (in_idle) idle++;
    else { c[k]++; f_busy++; if (s & 1) ret++; }
    n++;
    // (the marks and vblank are the SoC's clock's: their rising edges)
    bool m0 = t->x_ack && t->x_we && t->x_addr == 0xF0000504u && (t->x_wdata >> 24) == 0xA5u;
    bool m1 = t->x_ack && t->x_we && t->x_addr == 0xF0000504u && (t->x_wdata >> 24) == 0xA6u;
    bool mark0 = m0 && !m0_was, mark1 = m1 && !m1_was;
    m0_was = m0; m1_was = m1;
    if (t->vblank && !vb_was) {
        if (every) printf("[cpustat: a field's CPU time %.2f ms]\n", f_busy / khz);
        f_n++; f_sum += f_busy; if (f_busy > f_max) f_max = f_busy;
        f_busy = 0;
    }
    vb_was = t->vblank;
    static long last_out;
    bool out = marks ? mark1 : sys / TB_SYS_HZ != last_out;
    if (mark0) marks = true;
    if (out) {
        last_out = sys / TB_SYS_HZ;
        long busy = n - idle;
        printf("[cpustat %ld cycles: idle %.1f %%, a field's CPU time %.2f ms (the longest %.2f); of the rest %ld instructions, %.3f cycles each:", n,
               100.0 * idle / (n ? n : 1), f_n ? f_sum / khz / f_n : 0.0, f_max / khz, ret, ret ? (double)busy / ret : 0.0);
        for (int i = 0; i < C_N; i++) printf(" %s %.1f %%%s", nm[i], 100.0 * c[i] / (busy ? busy : 1), i + 1 < C_N ? "," : "]\n");
        fflush(stdout);
    }
    if (out || mark0) { for (int i = 0; i < C_N; i++) c[i] = 0; n = ret = idle = 0; f_n = f_sum = f_max = 0; }
}


// ---- GELOG=<file>: a game study's counters (instrumentation only). A line for each field boundary (F: the field's sums), and events
// (X: the bus's accesses to the RCP's registers, R: the RSP's runs, S: the RDP's full syncs, B: the scan-out's base changes, D: RDP idle edges)
static void ge_step(FILE *gl, long sys, long frames)
{
    enum { C_RUN, C_DMISS, C_SLOW, C_FPU, C_MD, C_WBFULL, C_TLB, C_MOTHER, C_IMISS, C_ISLOW, C_FOTHER, C_HAZ, C_N };
    static long n, rsp_run, rsp_ins, rdp_busy, rdp_ivl, cpu_idle, cpu_ret, c[C_N], mp[6], mwords, mact, mrow, mturn, mwait, mswitch, last_dir = -1, rdp_last_idle_t, rdp_first_busy_t;
    static long exc[32], xr;
    static bool vb_was, init, rdp_was_idle = true, rsp_was_halt = true, ack_was; static uint32_t ilo, ihi, sync_last, base_last, x_la, x_ld; static bool x_lw;
    static long t_rsp0; static uint32_t rty, rfl;
    static long ps_busy, ps_acc, ps_cpurom; static bool ps_was;
    static long last_ev;
    if (!init) { init = true; if (const char *e = getenv("CPUSTAT_IDLE")) { ilo = strtoul(e, 0, 0); ihi = strchr(e, ',') ? strtoul(strchr(e, ',') + 1, 0, 0) : ilo + 8; } sync_last = t->rdp_sync; base_last = t->fb_base; }
    n++;
    { const bool pce = (t->ps_ce_n & 3) != 3; if (pce) ps_busy++; if (pce && !ps_was) ps_acc++; ps_was = pce; }   // (the PSRAM's chip enable low: busy cycles, accesses begun)
    const unsigned s = t->cpu_stat;
    const bool in_idle = ihi && t->cpu_pc >= ilo && t->cpu_pc < ihi;
    if (in_idle) cpu_idle++;
    else {
        unsigned ms = (s >> 2) & 7, fs = (s >> 5) & 7; int k = C_RUN;
        if (s & 2) { if (ms == 1 || ms == 2) k = C_DMISS; else if (ms == 3 || ms == 4 || ms == 5) k = C_SLOW; else if (ms == 6 || ms == 7) k = C_TLB;
            else if (s & 0x400) k = C_FPU; else if (s & 0x800) k = C_MD; else if (s & 0x1000) k = C_WBFULL; else k = C_MOTHER; }
        else if (s & 0x200) k = C_HAZ;
        else if (!(s & 0x100)) { if (fs == 1) k = C_IMISS; else if (fs == 2 || fs == 4 || fs == 5) k = C_ISLOW; else k = C_FOTHER; }
        c[k]++; if (s & 1) cpu_ret++;
    }
    if (t->tr_exc) exc[t->tr_exc_code & 31]++;
    if (t->rsp_stat & 1) rsp_run++;
    if (t->rsp_stat & 8) rsp_ins++;
    const bool idle = t->rootp->soc_sim_top__DOT__soc__DOT__rdp_idle;
    if (!idle) rdp_busy++;
    if (rdp_was_idle && !idle) { rdp_ivl++; if (rdp_first_busy_t == 0) rdp_first_busy_t = sys; }
    if (!rdp_was_idle && idle) rdp_last_idle_t = sys;
    rdp_was_idle = idle;
    unsigned m = t->mem_stat;
    for (int i = 0; i < 6; i++) if (m & (1u << i)) mp[i]++;
    unsigned cc = (m >> 6) & 7, ba = (m >> 9) & 3; (void)ba;
    if (cc == 3) mact++;
    if (cc == 5 || cc == 4) { mwords++; if (last_dir >= 0 && last_dir != (long)cc) mswitch++; last_dir = cc; }
    if (m & 0x2000) mwait++;
    if ((m & 0x1000) && !(m & 0x800)) { if (cc == 7 && t->mem_hit) mturn++; else mrow++; }

    // GEBIN=<cycles>: a line every <cycles> sys cycles -- B: the bin's RSP running, RDP busy, words of each port, words moved, CPU idle cycles
    {
        static long bw = -1, bn, b_rsp, b_rdp, b_idle, b_w, b_p[6], b_act, b_row, b_turn, b_wait; static FILE *bl;
        if (bw < 0) { const char *e = getenv("GEBIN"); bw = e ? atol(e) : 0; if (bw) bl = fopen(getenv("GEBINLOG"), "w"); }
        if (bw) {
            bn++; if (t->rsp_stat & 1) b_rsp++; if (!idle) b_rdp++; if (in_idle) b_idle++;
            for (int i = 0; i < 6; i++) if (m & (1u << i)) b_p[i]++;
            if (cc == 5 || cc == 4) b_w++; if ((m & 0x1000) && !(m & 0x800)) b_row++; if (m & 0x2000) b_wait++;
            if (bn == bw) {
                fprintf(bl, "B %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld\\n", sys, frames, b_rsp, b_rdp, b_idle, b_w, b_p[0], b_p[1], b_p[2], b_p[3], b_p[4], b_p[5], b_row, b_wait);
                bn = b_rsp = b_rdp = b_idle = b_w = b_row = b_wait = 0; for (int i = 0; i < 6; i++) b_p[i] = 0; fflush(bl);
            }
        }
    }
    // RSP runs
    const int halt = t->audio_state & 1;
    if (rsp_was_halt && !halt) { auto &dm = t->rootp->RSP_DMEM; t_rsp0 = sys; rty = dm[0x3F0]; rfl = dm[0x3F1]; }
    if (!rsp_was_halt && halt) fprintf(gl, "R %ld %ld %u %x %x\n", t_rsp0, sys, rty, rfl, (unsigned)t->rsp_sig);
    rsp_was_halt = halt;

    // GETHR=<addr>,... GEQ=<addr>,...: the game's OSThreads' state and OSMesgQueues' validCount (RDRAM vaddrs 0x80xxxxxx), polled every 64 cycles; a line when one changes
    {
        static std::vector<uint32_t> th, mq; static std::vector<uint32_t> th_s, mq_v; static bool pi;
        if (!pi) { pi = true;
            for (int k = 0; k < 2; k++) { const char *e = getenv(k ? "GEQ" : "GETHR"); while (e && *e) { uint32_t a = strtoul(e, (char **)&e, 16); (k ? mq : th).push_back(a); if (*e == ',') e++; } }
            th_s.assign(th.size(), 0xFFFFFFFFu); mq_v.assign(mq.size(), 0xFFFFFFFFu); }
        if ((sys & 63) == 0) {
            auto rw = [](uint32_t a) { return rd_word((0x03800000u + (a & 0x7FFFFFu)) >> 2); };
            for (size_t i = 0; i < th.size(); i++) { uint32_t v = rw(th[i] + 0x10) >> 16; if (v != th_s[i]) { th_s[i] = v; fprintf(gl, "T %ld %08x %u\n", sys, th[i], v); } }
            for (size_t i = 0; i < mq.size(); i++) { uint32_t v = rw(mq[i] + 8); if (v != mq_v[i]) { mq_v[i] = v; fprintf(gl, "Q %ld %08x %u\n", sys, mq[i], v); } }
        }
    }
    // RDP full syncs, scan-out base
    if (t->rdp_sync != sync_last) { fprintf(gl, "S %ld %u\n", sys, t->rdp_sync); sync_last = t->rdp_sync; }
    if (t->fb_base != base_last) { fprintf(gl, "B %ld %08x\n", sys, t->fb_base); base_last = t->fb_base; }
    // the bus's accesses to the RCP: SP (0x0404/0x0408), DPC (0x041), MI (0x043), VI (0x044), AI (0x045), SI (0x048)
    const bool ack = t->x_ack;
    if (ack && (!ack_was || t->x_addr != x_la || t->x_we != x_lw)) {
        const uint32_t a = t->x_addr; const uint32_t hi = (a >> 20) & 0x1FF;
        if (!(a >> 30) && (hi == 0x040 || hi == 0x041 || hi == 0x043 || hi == 0x044 || hi == 0x045 || hi == 0x048) && !(a >> 31 && 0)) {
            uint32_t d = t->x_we ? t->x_wdata : t->x_rdata;
            // reads of the same register with the same value as its last read are polling: counted, not logged
            static std::map<uint32_t, uint32_t> lastrd; 
            bool skip = false;
            if (!t->x_we) { auto it = lastrd.find(a); if (it != lastrd.end() && it->second == d) skip = true; lastrd[a] = d; } else lastrd.erase(a);
            if (skip) xr++;
            else fprintf(gl, "X %ld %c %08x %08x %08x\n", sys, t->x_we ? 'W' : 'R', a, d, t->cpu_pc);
        }
    }
    x_la = t->x_addr; x_lw = t->x_we; ack_was = ack;
    if (t->vblank && !vb_was) {
        fprintf(gl, "F %ld %ld n %ld rsp %ld rspins %ld rdp %ld rdpivl %ld rdpfirst %ld rdplast %ld idle %ld ret %ld", frames, sys, n, rsp_run, rsp_ins, rdp_busy, rdp_ivl, rdp_first_busy_t, rdp_last_idle_t, cpu_idle, cpu_ret);
        fprintf(gl, " cat"); for (int i = 0; i < C_N; i++) fprintf(gl, " %ld", c[i]);
        fprintf(gl, " ports"); for (int i = 0; i < 6; i++) fprintf(gl, " %ld", mp[i]);
        fprintf(gl, " psram busy %ld acc %ld", ps_busy, ps_acc); fprintf(gl, " mem words %ld act %ld row %ld turn %ld wait %ld sw %ld pollreads %ld exc", mwords, mact, mrow, mturn, mwait, mswitch, xr);
        for (int i = 0; i < 32; i++) fprintf(gl, " %ld", exc[i]);
        fprintf(gl, " base %08x pc %08x\n", t->fb_base, t->cpu_pc);
        fflush(gl);
        ps_busy = ps_acc = 0; n = rsp_run = rsp_ins = rdp_busy = rdp_ivl = cpu_idle = cpu_ret = mwords = mact = mrow = mturn = mwait = mswitch = xr = 0; rdp_last_idle_t = rdp_first_busy_t = 0;
        for (int i = 0; i < C_N; i++) c[i] = 0; for (int i = 0; i < 6; i++) mp[i] = 0; for (int i = 0; i < 32; i++) exc[i] = 0;
    }
    vb_was = t->vblank; (void)last_ev;
}


// ---- RDPLOSS=<file>: where the memory's cycles go while the RDP is busy (instrumentation only). A line every RDPLOSS_EVERY fields (default
// 1): the field's cycles, the RDP busy ones, and in those the controller's cycle sorted -- a word taken (by port; RDP reads / writes), the
// RDP's own request waiting (a row to precharge, a row to activate, tRCD, a bus turnaround, the refresh), another port's request
// waiting, no request at the controller (the RDP asking and not served: the arbiter's choice; the RDP not asking: its own work).
static void rdploss_step(FILE *lf, long frames)
{
    static long n, busy, f_last = -1, every = -1, last_p = -1, run_len, grants[8], gwords[8];
    static long tk[8][2], wt[8][5], no_ask, no_idle, tk_all, sw[8][8], fl[8][3], conf[8][8], own[4] = {7, 7, 7, 7}; static bool pv_wait;
    static bool hdr;
    if (every < 0) { const char *e = getenv("RDPLOSS_EVERY"); every = e ? atol(e) : 1; }
    n++;
    const bool b = !t->rootp->soc_sim_top__DOT__soc__DOT__rdp_idle;
    {   // RDPTRACE=<file>: every request the controller takes in field RDPTRACE_FIELD: cycle, port, we, word address (instrumentation)
        static FILE *tf; static bool ti; static long tfield = -1;
        if (!ti) { ti = true; const char *e = getenv("RDPTRACE"); if (e) tf = fopen(e, "w"); tfield = getenv("RDPTRACE_FIELD") ? atol(getenv("RDPTRACE_FIELD")) : 0; }
        const unsigned q = t->mem_rq;
        static long c0;
        if (tf && frames == tfield) { if (!c0) c0 = n; if ((q >> 11 & 1) && (q >> 10 & 1)) fprintf(tf, "%ld %u %u %06x\n", n - c0, q >> 4 & 7, q >> 9 & 1, (unsigned)t->mem_ra); }
    }
    {   // (every cycle: a request's first look at the controller -- a row hit, a closed bank, another row open there -- and who had the bank)
        const unsigned q = t->mem_rq;
        const bool rv = q >> 11 & 1, rr = q >> 10 & 1, hit = q >> 3 & 1, op = q >> 2 & 1;
        const unsigned tag = q >> 4 & 7, bank = q >> 7 & 3;
        if (rv && !pv_wait) {
            fl[tag][hit ? 0 : op ? 1 : 2]++;
            if (!hit) conf[tag][own[bank]]++;
        }
        pv_wait = rv && !rr;
        if (rv && rr) own[bank] = tag;
    }
    if (b) {
        busy++;
        const unsigned q = t->mem_rq;
        // {valid[11], ready[10], we[9], bank[8:7], tag[6:4], hit[3], open[2], run[1], rcd_done[0]}
        const bool rv = q >> 11 & 1, rr = q >> 10 & 1, we = q >> 9 & 1, hit = q >> 3 & 1, op = q >> 2 & 1, run = q >> 1 & 1, rcd = q & 1;
        const unsigned tag = q >> 4 & 7;
        const bool pv2 = t->mem_pv >> 2 & 1;
        if (rv && rr) {
            tk[tag][we]++; tk_all++;
            if ((long)tag != last_p) { if (last_p >= 0) sw[last_p][tag]++; last_p = tag; grants[tag]++; }
            gwords[tag]++;
        } else if (rv) {
            // 0 row to precharge, 1 row to activate, 2 tRCD, 3 turnaround (or the timers of a hit), 4 refresh
            wt[tag][!run ? 4 : hit ? (!rcd ? 2 : 3) : op ? 0 : 1]++;
        } else {
            if (pv2) no_ask++; else no_idle++;
        }
    }
    if (frames != f_last) {
        if (f_last >= 0 && frames % every == 0) {
            fprintf(lf, "L %ld n %ld busy %ld taken %ld noreq_rdp_asking %ld noreq_rdp_not_asking %ld |", frames, n, busy, tk_all, no_ask, no_idle);
            for (int p = 0; p < 6; p++) {
                fprintf(lf, " p%d: rd %ld wr %ld grants %ld wait pre %ld act %ld rcd %ld turn %ld ref %ld |", p, tk[p][0], tk[p][1], grants[p], wt[p][0], wt[p][1], wt[p][2], wt[p][3], wt[p][4]);
            }
            fprintf(lf, "\n");
            fprintf(lf, "M %ld first-look [hit open-miss closed]:", frames);
            for (int p = 0; p < 6; p++) fprintf(lf, " p%d %ld %ld %ld |", p, fl[p][0], fl[p][1], fl[p][2]);
            fprintf(lf, " conflicts [port <- last user of its bank]:");
            for (int p = 0; p < 6; p++) for (int o = 0; o < 8; o++) if (conf[p][o]) fprintf(lf, " p%d<-p%d %ld", p, o, conf[p][o]);
            fprintf(lf, "\n");
            fflush(lf);
            for (int p = 0; p < 8; p++) { fl[p][0] = fl[p][1] = fl[p][2] = 0; for (int o = 0; o < 8; o++) conf[p][o] = 0; }
            n = busy = tk_all = no_ask = no_idle = 0;
            for (int p = 0; p < 8; p++) { grants[p] = gwords[p] = 0; tk[p][0] = tk[p][1] = 0; for (int r = 0; r < 5; r++) wt[p][r] = 0; for (int r = 0; r < 8; r++) sw[p][r] = 0; }
        }
        f_last = frames;
    }
}


// ---- CPULAT=<file>: what a port's memory requests wait for (instrumentation only; ports 1, the game CPU, and 2, the RDP's colour / depth / texture
// stream). A line every CPULAT_EVERY fields (default 1) for each port and each state of the RDP (busy, idle): the cycles the port asked and was not
// taken, in episodes (a run of such cycles), sorted by what the controller was doing in them: a word for another port (which), another port's
// request waiting (which; no cause kept), the port's own request waiting (a row to precharge, to activate, tRCD, a turnaround or timer, the
// refresh), or no request at the controller (the arbiter's latency)
struct LatPort { long ep[2] = {0, 0}, wc[2] = {0, 0}, words[2] = {0, 0}, cyc[2] = {0, 0}, other_word[2][6] = {}, other_wait[2][6] = {}, own[2][5] = {}, noreq[2] = {0, 0}, hist[2][8] = {}; bool was = false; long run = 0; };
static void cpulat_one(FILE *lf, long frames, LatPort &L, int port, bool emit)
{
    const int b = !t->rootp->soc_sim_top__DOT__soc__DOT__rdp_idle ? 1 : 0;
    const bool pv = t->mem_pv >> port & 1, rdy = t->mem_stat >> port & 1;
    L.cyc[b]++; if (rdy) L.words[b]++;
    const bool w = pv && !rdy;
    if (w) {
        if (!L.was) { L.ep[b]++; L.run = 0; }
        L.run++; L.wc[b]++;
        const unsigned q = t->mem_rq;
        const bool rv = q >> 11 & 1, rr = q >> 10 & 1, hit = q >> 3 & 1, op = q >> 2 & 1, runn = q >> 1 & 1, rcd = q & 1;
        const unsigned tag = q >> 4 & 7;
        if (!rv) L.noreq[b]++;
        else if (rr) { if (tag < 6) L.other_word[b][tag]++; }
        else {
            const int cause = !runn ? 4 : hit ? (!rcd ? 2 : 3) : op ? 0 : 1;
            if ((int)tag == port) L.own[b][cause]++; else if (tag < 6) L.other_wait[b][tag]++;
        }
    }
    if (L.was && !w) { const long r = L.run; int h = r <= 1 ? 0 : r <= 3 ? 1 : r <= 6 ? 2 : r <= 10 ? 3 : r <= 16 ? 4 : r <= 32 ? 5 : r <= 64 ? 6 : 7; L.hist[b][h]++; }
    L.was = w;
    if (emit) {
        for (int bb = 1; bb >= 0; bb--) {
            fprintf(lf, "C%d %ld rdp %s cycles %ld words %ld episodes %ld waitcyc %ld | word-for:", port, frames, bb ? "busy" : "idle", L.cyc[bb], L.words[bb], L.ep[bb], L.wc[bb]);
            for (int k = 0; k < 6; k++) fprintf(lf, " %ld", L.other_word[bb][k]);
            fprintf(lf, " | other-waits:"); for (int k = 0; k < 6; k++) fprintf(lf, " %ld", L.other_wait[bb][k]);
            fprintf(lf, " | own pre act rcd turn ref:"); for (int k = 0; k < 5; k++) fprintf(lf, " %ld", L.own[bb][k]);
            fprintf(lf, " | noreq %ld | hist(1,2-3,4-6,7-10,11-16,17-32,33-64,65+):", L.noreq[bb]); for (int k = 0; k < 8; k++) fprintf(lf, " %ld", L.hist[bb][k]);
            fprintf(lf, "\n");
        }
        for (int bb = 0; bb < 2; bb++) { L.ep[bb] = L.wc[bb] = L.words[bb] = L.cyc[bb] = L.noreq[bb] = 0; for (int k = 0; k < 6; k++) L.other_word[bb][k] = L.other_wait[bb][k] = 0; for (int k = 0; k < 5; k++) L.own[bb][k] = 0; for (int k = 0; k < 8; k++) L.hist[bb][k] = 0; }
    }
}
static void cpulat_step(FILE *lf, long frames)
{
    static LatPort L1, L2; static long f_last = -1, every = -1;
    if (every < 0) { const char *e = getenv("CPULAT_EVERY"); every = e ? atol(e) : 1; }
    const bool emit = frames != f_last && f_last >= 0 && frames % every == 0;
    cpulat_one(lf, frames, L1, 1, emit); cpulat_one(lf, frames, L2, 2, emit);
    if (emit) fflush(lf);
    f_last = frames;
}


// ---- MISSLAT=<file>: what each game-CPU cache miss (a line read: the I-cache's, the D-cache's) waits for, in cycles of the CPU's clock from the
// miss's start (the memory port leaving idle for a line) to its first word and to its last, with the cycles sorted by cause: nothing yet at the arbiter
// (the clock crossing), another port's word being loaded (arb), another port's word in the controller's register waiting on a row (reg: the
// register's port by the controller's state: pre act rcd turn/timer refresh), the CPU's own words moving (ours), the rest (data). Aggregated by
// type (I, D) and by the RDP busy or idle at the miss's start; a line of sums and histograms every MISSLAT_EVERY fields (default 10)
struct MissAgg {
    long n = 0, sf = 0, sl = 0, mf = 0, ml = 0, hf[96] = {}, hl[96] = {};
    long a[2][2 + 6 + 30 + 2] = {};      // window (to the first word, after it) x {xing, ours, arb[6], reg[6][5], data}
    long nwf[2] = {}, dry = 0;
};
#ifdef TB_DHALF
#define TB_DH 1
#else
#define TB_DH 0
#endif
static MissAgg MA[2][2];
static long GR[6][18], GRs[6];
static long RS[6][6][3];                // the controller's requests of each port, by the port that last used the request's bank, as the request first appears: row open and right, other row open, closed
static long UND[2];                      // the scan-out's pixel FIFO empty while the picture is being drawn (sys cycles with vga_de), and the cycles with vga_de
static long STP[3][8];                   // M's refill (MS_REFILL), M's re-read, F's refill (FS_REFILL): the CPU cycles by the memory port's state (idle, write buffer, I line, D line, slow)           // grants by port: histogram of words (1..16, 17+) -- per sys cycle (MISSLAT's arbiter side)
static long CW[6][18];                   // the CPU's waits behind a port's grant: its words so far when the CPU began waiting
static void misslat_cpu_step(FILE *lf, long frames)
{
    static bool act; static int ty, busy; static long tm, tf; static int nw; static bool seen;
    static long cc[2][2 + 6 + 30 + 2];
    static long f_last = -1, every = -1;
    if (every < 0) { const char *e = getenv("MISSLAT_EVERY"); every = e ? atol(e) : 10; }
    const unsigned port = (t->cpu_stat >> 14) & 7;
    const bool isl = port == 2 || port == 3;
    { const unsigned ms = (t->cpu_stat >> 2) & 7, fs = (t->cpu_stat >> 5) & 7; if (ms == 1) STP[0][port]++; else if (ms == 2) STP[1][port]++; if (fs == 1) STP[2][port]++; }
    if (!act && isl) {
        act = true; ty = port == 3; busy = !t->rootp->soc_sim_top__DOT__soc__DOT__rdp_idle ? 1 : 0; tm = 0; tf = 0; nw = 0; seen = false;
        for (auto &r : cc) for (auto &x : r) x = 0;
    }
    if (act) {
        if (!isl) act = false;   // (left without the 8 words: not counted)
        else {
            tm++;
            const int w = seen ? 1 : 0;
            const unsigned pv = t->mem_pv, srv = t->mem_stat & 63, q = t->mem_rq, as = t->arb_st;
            const bool load = as >> 12 & 1; const unsigned pick = as >> 5 & 7;
            const bool cwe = as >> 13 & 1;                 // the CPU's own request is a store (they go through the same port before a read)
            int k;
            // not asking: before the request is at the arbiter (xing) if none of its words went yet, else (waiting for the data) data
            static bool asked; if (tm == 1) asked = false;
            if (pv & 2) asked = true;
            if (!(pv & 2)) k = asked ? 2 + 6 + 30 : 0;
            else if (cwe) { asked = false; k = 2 + 6 + 31; }
            else if (srv & 2) k = 1;
            else if (!load) {
                const bool rv = q >> 11 & 1, rr = q >> 10 & 1, hit = q >> 3 & 1, op = q >> 2 & 1, runn = q >> 1 & 1, rcd = q & 1;
                const unsigned tag = q >> 4 & 7;
                if (rv && !rr && tag < 6) { const int cause = !runn ? 4 : hit ? (!rcd ? 2 : 3) : op ? 0 : 1; k = 2 + 6 + tag * 5 + cause; }
                else k = 2 + 6 + 30;
            } else k = pick < 6 ? 2 + pick : 2 + 6 + 30;
            // (to the first word: once the first of its words is taken, only its own row's waits are counted, the rest is the pipeline)
            static bool fsrv; if (tm == 1) fsrv = false;
            if (!seen && fsrv && !(k >= 2 + 6 + 5 && k < 2 + 6 + 10)) k = 2 + 6 + 30;
            { static FILE *tf; static bool ti; if (!ti) { ti = true; if (const char *e = getenv("MISSTRACE")) tf = fopen(e, "wb"); }
              if (tf && !fsrv && (pv & srv & 2) && !cwe && g_frames >= 130) { uint32_t rec = (t->cpu_pa & 0xFFFFFF) | (uint32_t)ty << 24 | (uint32_t)busy << 25; fwrite(&rec, 4, 1, tf); } }
            if (pv & srv & 2) fsrv = true;
            // (the CPU begins to wait behind a grant: its words so far)
            static bool pw; if ((pv & 2) && !cwe && !(srv & 2) && !pw && load && pick != 1) { const int cur = as >> 8 & 7, held = as >> 11 & 1; if (cur < 6 && held && cur != 1) CW[cur][std::min<int>((as & 31), 17)]++; }
            pw = (pv & 2) && !cwe && !(srv & 2);
            cc[w][k]++;
            if (t->cpu_rv) {
                nw++;
                if (nw == 1) { seen = true; tf = tm; }
                if (nw == (ty && TB_DH ? 4 : 8)) {
                    MissAgg &m = MA[ty][busy];
                    m.n++; m.sf += tf; m.sl += tm; if (tf > m.mf) m.mf = tf; if (tm > m.ml) m.ml = tm;
                    m.hf[std::min<long>(tf / 4, 95)]++; m.hl[std::min<long>(tm / 4, 95)]++;
                    for (int ww = 0; ww < 2; ww++) for (int c = 0; c < 2 + 6 + 30 + 2; c++) m.a[ww][c] += cc[ww][c];
                    act = false;
                }
            }
        }
    }
    if (frames != f_last && f_last >= 0 && frames % every == 0) {
        for (int y = 0; y < 2; y++) for (int b = 0; b < 2; b++) {
            MissAgg &m = MA[y][b];
            fprintf(lf, "M %ld %s rdp %s n %ld sumfirst %ld sumlast %ld maxfirst %ld maxlast %ld", frames, y ? "D" : "I", b ? "busy" : "idle", m.n, m.sf, m.sl, m.mf, m.ml);
            fprintf(lf, " hf"); for (int i = 0; i < 96; i++) fprintf(lf, " %ld", m.hf[i]);
            fprintf(lf, " hl"); for (int i = 0; i < 96; i++) fprintf(lf, " %ld", m.hl[i]);
            for (int ww = 0; ww < 2; ww++) { fprintf(lf, " w%d", ww); for (int c = 0; c < 2 + 6 + 30 + 2; c++) fprintf(lf, " %ld", m.a[ww][c]); }
            fprintf(lf, "\n");
            m = MissAgg();
        }
        for (int p = 0; p < 6; p++) { fprintf(lf, "G %ld port %d grants", frames, p); for (int i = 0; i < 18; i++) fprintf(lf, " %ld", GR[p][i]); fprintf(lf, " cpuwait"); for (int i = 0; i < 18; i++) fprintf(lf, " %ld", CW[p][i]); fprintf(lf, "\n"); for (int i = 0; i < 18; i++) GR[p][i] = CW[p][i] = 0; }
        for (int p = 0; p < 6; p++) { fprintf(lf, "R %ld port %d by-last-user(scan cpu rdp rsp br cmd):hit/conflict/closed", frames, p); for (int u = 0; u < 6; u++) fprintf(lf, " %ld/%ld/%ld", RS[p][u][0], RS[p][u][1], RS[p][u][2]); fprintf(lf, "\n"); for (int u = 0; u < 6; u++) RS[p][u][0] = RS[p][u][1] = RS[p][u][2] = 0; }
        fprintf(lf, "U %ld fifo-empty-in-DE %ld of %ld\n", frames, UND[0], UND[1]); UND[0] = UND[1] = 0;
        for (int k = 0; k < 3; k++) { fprintf(lf, "P %ld %s port-state(idle wb iline dline slow)", frames, k == 0 ? "Mrefill" : k == 1 ? "Mreread" : "Frefill"); for (int i = 0; i < 5; i++) fprintf(lf, " %ld", STP[k][i]); fprintf(lf, "\n"); for (int i = 0; i < 8; i++) STP[k][i] = 0; }
        fflush(lf);
    }
    f_last = frames;
}
// the arbiter's grants (a sys cycle's): a port's words in a row
static void misslat_sys_step()
{
    if (t->vga_de) { UND[1]++; if (t->diag_line >> 30 & 1) UND[0]++; }
    {   // (ROWSTAT) a request appears at the controller's register: what state its bank is in, and who last used it
        static bool prev_rv, prev_rr; static int last_user[4] = {-1, -1, -1, -1};
        const unsigned q = t->mem_rq; const bool rv = q >> 11 & 1, rr = q >> 10 & 1, hit = q >> 3 & 1, op = q >> 2 & 1; const unsigned bank = q >> 7 & 3, tag = q >> 4 & 7;
        if (rv && (!prev_rv || prev_rr) && tag < 6) { const int lu = last_user[bank] < 0 ? 0 : last_user[bank]; RS[tag][lu][hit ? 0 : op ? 1 : 2]++; }
        if (rv && rr && tag < 6) last_user[bank] = tag;
        prev_rv = rv; prev_rr = rr;
    }
    static int run_p = -1; static int run_n;
    const unsigned as = t->arb_st; const bool load = as >> 12 & 1; const unsigned pick = as >> 5 & 7;
    if (load && pick < 6) {
        if ((int)pick == run_p) run_n++;
        else { if (run_p >= 0) GR[run_p][std::min(run_n, 17)]++; run_p = pick; run_n = 1; }
    }
}

#include "con_model.h"

// ---- the Pocket's data slots (data.json) and its side of the bridge
struct Slot { uint32_t addr = 0, size = 0, maxsize = 0; bool there = false, nv = false; std::vector<uint8_t> data, back; };
static Slot slots[12];                              // (0-7 as data.json has them, 8 and 9 the Transfer Paks' ROMs, 10 the GameShark picker's database, 11 its file; the program's state is read back from slot 7's place)
static std::vector<uint8_t> &img = slots[0].data;   // slot 0: the program / the game file (with ROM=: the ROM)
static const uint32_t FILE_PSRAM_END = 31u << 20;   // (lang/mips/include/layout.h's LAYOUT_FILE_PSRAM
static const uint32_t FILE_ROM_END = 65u << 20;     // and LAYOUT_FILE_MAX)
static const int PROG_SLOT = 3;                     // with ROM=: the program's (data.json's "Runtime")
static bool read_file(const char *path, std::vector<uint8_t> &d)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return false; }
    uint8_t b[65536]; size_t n;
    while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n);
    fclose(f);
    return true;
}
static uint32_t be32(const std::vector<uint8_t> &d, size_t i)
{
    uint32_t v = 0;
    for (size_t k = 0; k < 4; k++) v = v << 8 | (i + k < d.size() ? d[i + k] : 0);
    return v;
}
// data.json's slots: each one's "id", "address" and "nonvolatile"
static bool read_data_json(const std::string &path)
{
    std::vector<uint8_t> d;
    if (!read_file(path.c_str(), d)) return false;
    std::string j(d.begin(), d.end());
    for (size_t at = j.find("\"id\""); at != std::string::npos; at = j.find("\"id\"", at + 1)) {
        size_t lo = j.rfind('{', at), hi = j.find('}', at);
        if (lo == std::string::npos || hi == std::string::npos) continue;
        std::string o = j.substr(lo, hi - lo);
        size_t a = o.find("\"address\"");
        unsigned id = (unsigned)strtoul(o.c_str() + o.find(':', o.find("\"id\"")) + 1, nullptr, 0);
        if (a == std::string::npos || id >= 12) continue;
        slots[id].addr = (uint32_t)strtoul(o.c_str() + o.find('"', o.find(':', a)) + 1, nullptr, 0);
        slots[id].nv = o.find("\"nonvolatile\": true") != std::string::npos;
        { size_t m = o.find("\"size_maximum\""); if (m != std::string::npos) slots[id].maxsize = (uint32_t)strtoul(o.c_str() + o.find('"', o.find(':', m)) + 1, nullptr, 0); }
        slots[id].there = true;
    }
    return slots[0].there;
}
// one access after the other, a word each, each one's ack awaited
struct BrJob { int slot; bool write; uint32_t addr; size_t off, len; };
static std::deque<BrJob> br_jobs;
static size_t br_pos;
// ROM file bytes 1..31 MiB go to PSRAM at 2..32 MiB; 31..65 MiB go to SDRAM at 1..35 MiB.
static void place(uint32_t a, uint32_t w)
{
    if (a >= (1u << 20) && a < FILE_PSRAM_END) { uint32_t x = (a + (1u << 20)) / 4; psm[x >> 22][0][x & 0x3FFFFFu] = (uint16_t)(w >> 16); psm[x >> 22][1][x & 0x3FFFFFu] = (uint16_t)w; }
    else if (a >= FILE_PSRAM_END && a < FILE_ROM_END) wr_word((a - (30u << 20)) / 4, w);
    else wr_word((a & 0x3FFFFFFu) / 4, w);
}
static uint32_t placed(uint32_t a)
{
    if (a >= (1u << 20) && a < FILE_PSRAM_END) { uint32_t x = (a + (1u << 20)) / 4; return (uint32_t)psm[x >> 22][0][x & 0x3FFFFFu] << 16 | psm[x >> 22][1][x & 0x3FFFFFu]; }
    if (a >= FILE_PSRAM_END && a < FILE_ROM_END) return rd_word((a - (30u << 20)) / 4);
    if ((a >> 20) == 0x73) {
        uint32_t off = a & 0xfffffu;
        if ((off >> 17) == 1) off += 0x20000u;
        uint32_t x = (0x100000u + off) / 4;
        return (uint32_t)psm[x >> 22][0][x & 0x3FFFFFu] << 16 | psm[x >> 22][1][x & 0x3FFFFFu];
    }
    return rd_word((a & 0x3FFFFFFu) / 4);
}
// The chips' models against the files, each byte where the bridge's map puts its address. `end`: less what a program
// changes -- the first megabyte and the saves.
static long verify(const char *when, bool end)
{
    long bad = 0, n = 0;
    for (int k = 0; k < 8; k++) {
        const std::vector<uint8_t> &d = slots[k].data;
        if (d.empty() || (end && slots[k].nv)) continue;
        for (size_t i = 0; i < d.size(); i += 4) {
            uint32_t a = slots[k].addr + (uint32_t)i, got, want = be32(d, i);
            if (end && a < (1u << 20)) continue;
            got = placed(a);
            if (d.size() - i < 4) got &= ~0u << 8 * (4 - (d.size() - i));
            n++;
            if (got != want && bad++ < 8) printf("[verify %s: slot %d's file at bridge %08x: %08x, the file has %08x]\n", when, k, a, got, want);
        }
    }
    printf("[verify %s: %ld words compared, %ld differ]\n", when, n, bad);
    fflush(stdout);
    return bad;
}

// VGA=1: every frame the scan-out's pads send -- a pixel on each rising
// clk_vid with DE high and skip low, a row to DE's fall, a frame to vsync's rise -- to
// dir/vNNNNNN.ppm (one in `every`): 640 x 240, or 640 x 480 for a serrated picture's woven frame. The scaler slot the
// last line's end said (the word outside DE: 1 for a woven frame) goes in the VGAT log.
static long g_sys;                                   // (sys cycles, for the bench's own log)
static void vga_sample(const std::string &dir, long every)
{
    static std::vector<std::vector<uint8_t>> rows;
    static std::vector<uint8_t> row;
    static int pde, pvs;
    static long nf;
    if (t->vga_de && !t->vga_skip) { row.push_back((uint8_t)t->vga_r); row.push_back((uint8_t)t->vga_g); row.push_back((uint8_t)t->vga_b); }   // (8:8:8)
    static int slot;                                 // the slot the last line's end said
    const uint32_t word = (uint32_t)t->vga_r << 16 | (uint32_t)t->vga_g << 8 | t->vga_b;
    if (pde && !t->vga_de && !t->vga_skip) { rows.push_back(row); row.clear(); if ((word & 7u) == 0) slot = (word >> 13) & 0x7FF; }
    static long outside;                             // pads outside DE that are not 0 (the slot words)
    if (!t->vga_de && !t->vga_skip && (t->vga_r | t->vga_g | t->vga_b)) outside++;
    if (!pvs && t->vga_vsync) {
        static const bool vgat = getenv("VGAT") != nullptr;      // VGAT=1: each frame's size, slot and period (sys cycles) in the log
        static long last_sys;
        if (vgat) { printf("[vga frame %ld: %zu rows, %ld sys cycles since the last; %ld pad words outside DE not 0; slot %d]\n", nf, rows.size(), g_sys - last_sys, outside, slot); last_sys = g_sys; }
        size_t w = 0;
        for (auto &r : rows) if (r.size() > w) w = r.size();
        w /= 3;
        if (w && !dir.empty() && nf % every == 0) {
            char path[512];
            snprintf(path, sizeof path, "%s/v%06ld.ppm", dir.c_str(), nf);
            if (FILE *f = fopen(path, "wb")) {
                fprintf(f, "P6 %zu %zu 255\n", w, rows.size());
                for (auto &r : rows) { r.resize(3 * w, 0); fwrite(r.data(), 1, 3 * w, f); }
                fclose(f);
            }
        }
        rows.clear(); nf++;
    }
    if (!t->vga_skip) pde = t->vga_de;
    pvs = t->vga_vsync;
}

static void dump_frame(const std::string &dir, long n)
{
    char path[512];
    snprintf(path, sizeof path, "%s/f%06ld.ppm", dir.c_str(), n);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    // FB_STRIDE=<pixels>[,<rows>] (with FB_N64): the game's own framebuffer as it is, a row of <pixels> pixels (the VI's WIDTH:
    // 440 of a 440 x 330 picture), for a game whose picture the scan-out does not show whole yet; the file is that size
    if (const char *fs = getenv("FB_STRIDE")) {
        int w = atoi(fs), h = strchr(fs, ',') ? atoi(strchr(fs, ',') + 1) : 240;
        fprintf(f, "P6 %d %d 255\n", w, h);
        uint32_t w0 = (t->fb_base & 0x3FFFFFF) >> 2;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint32_t v = rd_word(w0 + ((uint32_t)y * w + x) / 2);
                uint16_t p = (x & 1) ? v & 0xffff : v >> 16;
                uint8_t rgb[3] = { (uint8_t)(((p >> 11) & 31) << 3), (uint8_t)(((p >> 6) & 31) << 3), (uint8_t)(((p >> 1) & 31) << 3) };
                fwrite(rgb, 1, 3, f);
            }
        fclose(f);
        return;
    }
    bool hi = t->fb_width >= 512;                    // a hi-res picture: 640 wide, 240 rows or (interlaced) 480
    int w = hi ? 640 : 320, h = hi && t->fb_tall ? 480 : 240;
    fprintf(f, "P6 %d %d 255\n", w, h);
    uint32_t w0 = (t->fb_base & 0x3FFFFFF) >> 2;
    // the scan-out's window (n64_video.sv): a framebuffer narrower than the screen
    // (Banjo-Kazooie: 292 wide) is read at ITS width, in the screen's middle with
    // black around it; width 0 / >= 320 / hi-res: the screen's own 320 x 240
    int vw = t->fb_width & ~1, vx0 = 0, vy0 = 0, vrows = 240;
    bool win = !hi && vw >= 2 && vw < 320;
    if (win) { vx0 = 0; vy0 = t->fb_y0; if (t->fb_rows && t->fb_rows <= 240) vrows = t->fb_rows; }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x += 2) {
            uint32_t v;
            if (win) {
                int fx = x - vx0, fy = y - vy0;
                bool in = fx >= 0 && fx < vw && fy >= 0 && fy < vrows;
                static const bool fbraw = getenv("FB_RAW") != nullptr;
                v = ((t->fb_on || fbraw) && in) ? rd_word(w0 + (fy * vw + fx) / 2) : 0;
            } else
                v = (t->fb_on || getenv("FB_RAW")) ? rd_word(w0 + (y * w + x) / 2) : 0;    // (the scan-out off: black)
            // FB_N64=1 (the SoC built with MIRLO_RSP): the game's own framebuffer --
            // RGBA5551, the left pixel in the word's high half
            static const bool n64fb = getenv("FB_N64") != nullptr;
            for (int h = 0; h < 2; h++) {
                uint16_t p = (h != n64fb) ? v >> 16 : v & 0xffff;
                uint8_t rgb[3] = { (uint8_t)((p >> 11) << 3), (uint8_t)(((p >> 5) & 63) << 2), (uint8_t)((p & 31) << 3) };
                if (n64fb) { rgb[1] = (uint8_t)(((p >> 6) & 31) << 3); rgb[2] = (uint8_t)(((p >> 1) & 31) << 3); }
                if (t->fb_gamma) {                    // as the scan-out shows it (n64_video's table)
                    static const uint8_t gam[32] = { 0, 44, 64, 78, 90, 100, 110, 118, 128, 134, 142, 150, 156, 162, 168, 174,
                                                     180, 186, 192, 196, 202, 206, 212, 216, 220, 226, 230, 234, 238, 242, 246, 250 };
                    for (int c = 0; c < 3; c++) rgb[c] = gam[rgb[c] >> 3];
                }
                fwrite(rgb, 1, 3, f);
            }
        }
    fclose(f);
}

// the save state's block (lang/mips/include/layout.h LAYOUT_STATE; target/pocket/core_top.sv SS_ADDR, SS_SIZE)
static const uint32_t SS_SDRAM = 0x02300000u, SS_BRIDGE_ADDR = 0x06300000u, SS_BYTES = 0x00A00000u;
static int ss_req;                  // 1 a save asked, 2 a load asked, 3 a load's copy under way, 4 a save's read-out under way
static long ss_req_sys;
static bool ss_done_was;
static std::string ss_out;
static void ss_write(const std::string &path, const std::vector<uint8_t> &d)
{
    FILE *f = fopen(path.c_str(), "wb");
    if (!f || fwrite(d.data(), 1, d.size(), f) != d.size()) printf("[state: cannot write %s]\n", path.c_str());
    else printf("[state: %zu bytes into %s]\n", d.size(), path.c_str());
    if (f) fclose(f);
    fflush(stdout);
}

// RAMDUMP=<file>: the game's 8 MiB of RDRAM (SDRAM 0x4380_0000), the N64's bytes. RAMDUMP_AT=<pc>: when the game CPU first retires an
// instruction at <pc> (the game's entry, 80000400: what the boot left for it) instead of as the run ends, and the run stops there
// (the D-cache's dirty lines are not in the SDRAM: the runtime has written the game's memory back by the time it starts it).
static void ram_dump(const char *f)
{
    if (FILE *pf = fopen(f, "wb")) {
        std::vector<uint8_t> ram(8u << 20);
        for (uint32_t a = 0; a < (8u << 20); a += 4) { uint32_t w = rd_word((0x03800000u + a) >> 2); ram[a] = w >> 24; ram[a + 1] = w >> 16; ram[a + 2] = w >> 8; ram[a + 3] = w; }
        fwrite(ram.data(), 1, ram.size(), pf); fclose(pf);
    }
}
int main(int argc, char **argv)
{
    Verilated::commandArgs(argc, argv);
    if (argc < 2) { fprintf(stderr, "usage: tb_soc prog.bin [-c Mcycles] [-o dir] [-e every]\n"); return 2; }
    long mcycles = 30, every = 1;
    std::string outdir;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-c") && i + 1 < argc) mcycles = atol(argv[++i]);
        else if (!strcmp(argv[i], "-o") && i + 1 < argc) outdir = argv[++i];
        else if (!strcmp(argv[i], "-e") && i + 1 < argc) every = atol(argv[++i]);
    }
    // the program, where the Pocket puts slot 0: SDRAM 0x4000_0000, the file's
    // big-endian words as their values (the bridge does not swap: the CPU is big-endian)
    bool noload = getenv("NOLOAD") != nullptr;
    {   // data.json, beside the sources: sim/mips_soc/../../pkg
        std::string here(__FILE__), dj = getenv("DATA_JSON") ? getenv("DATA_JSON") :
            here.substr(0, here.rfind('/') + 1) + "../../pkg/pocket/Cores/tortuga.Mirlo64/data.json";
        if (!read_data_json(dj)) { fprintf(stderr, "%s: no slot 0 in it\n", dj.c_str()); return 2; }
    }
    // the slots' files: the program (ROM=: and the ROM, which is then slot 0
    // at 1 MiB whatever this data.json says), SLOT<n>
    int prog = 0;
    if (const char *rom = getenv("ROM")) {
        prog = PROG_SLOT;
        slots[0].addr = 1u << 20; slots[PROG_SLOT].addr = 0; slots[PROG_SLOT].there = true; slots[PROG_SLOT].nv = false;
        if (!read_file(rom, slots[0].data)) return 2;
        printf("ROM: %zu bytes at bridge 0x%08x\n", slots[0].data.size(), slots[0].addr);
    }
    if (!read_file(argv[1], slots[prog].data)) return 2;
    for (int k = 1; k < 12; k++) {
        char name[16]; snprintf(name, sizeof name, "SLOT%d", k);
        const char *f = getenv(name);
        if (!f) continue;
        if (!slots[k].there || k == prog) { fprintf(stderr, "%s: data.json has no such slot\n", name); return 2; }
        if (!read_file(f, slots[k].data)) return 2;
        printf("slot %d: %zu bytes at bridge 0x%08x\n", k, slots[k].data.size(), slots[k].addr);
    }
    // the Pocket's writes, in their order. What is the SDRAM's as it is goes
    // into the chip model at once, unless BRIDGE_ALL
    const bool bridge_all = getenv("BRIDGE_ALL") != nullptr, slots_first = getenv("SLOTS_FIRST") != nullptr;
    const bool verify_on = getenv("VERIFY") != nullptr;
    for (int d = 0; d < 2; d++) for (int c = 0; c < 2; c++) {
        psm[d][c].resize(1u << 22);
        for (uint32_t i = 0; i < (1u << 22); i++) psm[d][c][i] = (uint16_t)(i * 2654435761u >> 13 ^ (0xC3A5u << c));   // (never written: not zeros)
    }
    for (int pass = 0; pass < 2 && !noload; pass++)
        for (int k = 0; k < 12; k++) {
            const std::vector<uint8_t> &d = slots[k].data;
            if (d.empty() || ((k == 0 || k == prog) != (pass == (slots_first ? 1 : 0)))) continue;
            slots[k].size = (uint32_t)d.size();
            size_t len = (d.size() + 3) & ~(size_t)3, direct = 0;
            if (!bridge_all && !(getenv("BRIDGE_SLOT") && k == atoi(getenv("BRIDGE_SLOT"))) && slots[k].addr < FILE_ROM_END) {
                direct = len < FILE_ROM_END - slots[k].addr ? len : FILE_ROM_END - slots[k].addr;
                for (size_t i = 0; i < direct; i += 4) {
                    const uint32_t a = slots[k].addr + (uint32_t)i;
                    place(a, be32(d, i));
                }
            }
            if (direct < len) br_jobs.push_back({k, true, slots[k].addr + (uint32_t)direct, direct, len - direct});
        }
    // Exercise the real bridge decoder at the ends of both ROM regions without
    // sending the entire 64 MiB image through the simulated bus.
    if (getenv("BRIDGE_ROM_PROBES") && slots[0].data.size() == (64u << 20)) {
        const uint32_t offsets[] = {0, 0x00dffffc, 0x00e00000, 0x01dffffc, 0x01e00000, 0x02000000, 0x03000000, 0x03700000, 0x03fffffc};
        for (uint32_t off : offsets) {
            uint32_t a = slots[0].addr + off;
            place(a, 0);
            br_jobs.push_back({0, true, a, off, 4});
        }
    }
    const std::vector<uint8_t> &program = slots[prog].data;
    printf("program: %zu bytes at 0x40000000%s\n", program.size(), noload ? " (NOLOAD: not given)" : "");
    // PRELOAD=file@0xADDR[@0xMARK]: a file's big-endian words straight into SDRAM
    // (e.g. a ROM where a program would read it; MARK: the n64 port's "already
    // there" stamp, the header CRC words, 8 bytes below)
    if (const char *pl = getenv("PRELOAD")) {
        std::string spec(pl);
        size_t at = spec.find('@');
        uint32_t addr = (uint32_t)strtoul(spec.c_str() + at + 1, nullptr, 0);
        FILE *pf = fopen(spec.substr(0, at).c_str(), "rb");
        if (!pf) { perror("PRELOAD"); return 2; }
        std::vector<uint8_t> d; { uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, pf)) > 0) d.insert(d.end(), b, b + n); }
        fclose(pf);
        d.resize((d.size() + 3) & ~3u);
        for (size_t i = 0; i < d.size(); i += 4)
            wr_word(((addr & 0x3FFFFFF) >> 2) + (uint32_t)(i / 4), (uint32_t)d[i] << 24 | d[i + 1] << 16 | d[i + 2] << 8 | (uint32_t)d[i + 3]);
        if (d.size() >= 24) {        // the stamp: CRC1 ^ "ROM0", CRC2
            uint32_t c1 = (uint32_t)d[16] << 24 | d[17] << 16 | d[18] << 8 | d[19], c2 = (uint32_t)d[20] << 24 | d[21] << 16 | d[22] << 8 | d[23];
            wr_word(((addr - 8) & 0x3FFFFFF) >> 2, c1 ^ 0x524F4D30u);
            wr_word(((addr - 4) & 0x3FFFFFF) >> 2, c2);
        }
        printf("PRELOAD: %zu bytes at 0x%08x\n", d.size(), addr);
    }

    t = new Vsoc_sim_top;
    long load_at = getenv("LOAD_AT") ? atol(getenv("LOAD_AT")) : 3000;
    t->host_reset_n = 0; t->host_loaded = 0; t->cont1_key = 0; t->cont2_key = 0; t->cont3_key = 0; t->cont4_key = 0;
    t->cont1_joy = 0; t->cont2_joy = 0; t->cont3_joy = 0; t->cont4_joy = 0;
    t->ia_address = 0; t->ia_data = 0; t->ia_wr = 0;
    // INTERACT=<address>:<value>[,...] the Pocket writes the core's settings: <address> is interact.json's (0x10000108) or the interact
    // bus' own (mirlo_regs.sv: 2 is `interact0[4:0]` = 0x1000_0100 + 4 x 2)
    // once, 200 sys cycles after the core's reset ends
    std::vector<std::pair<int, uint32_t>> ia_list;
    if (const char *e = getenv("INTERACT")) for (const char *q = e; *q; ) { int a = (int)strtol(q, (char **)&q, 0); if (*q == ':') q++; uint32_t v = (uint32_t)strtoul(q, (char **)&q, 0); ia_list.push_back({a, v}); if (*q == ',') q++; }
    // INTERACT_AT=<frame>:<address>:<value>[,...]: a write of the settings' bus when that frame is over (frames, below)
    struct IaAt { long frame; int addr; uint32_t val; };
    std::vector<IaAt> ia_at;
    std::deque<std::pair<int, uint32_t>> ia_q;
    struct SlotAt { long frame; int slot; std::string file; };
    std::vector<SlotAt> slot_at;
    if (const char *e = getenv("SLOT_AT")) for (const char *q = e; *q; ) {
        long f = strtol(q, (char **)&q, 0); if (*q == ':') q++;
        int k = (int)strtol(q, (char **)&q, 0); if (*q == ':') q++;
        const char *c = strchr(q, ','); std::string file = c ? std::string(q, c - q) : std::string(q);
        q += file.size(); if (*q == ',') q++;
        slot_at.push_back({f, k, file});
    }
    if (const char *e = getenv("INTERACT_AT")) for (const char *q = e; *q; ) {
        long f = strtol(q, (char **)&q, 0); if (*q == ':') q++;
        int a = (int)strtol(q, (char **)&q, 0); if (*q == ':') q++;
        uint32_t v = (uint32_t)strtoul(q, (char **)&q, 0); ia_at.push_back({f, a, v}); if (*q == ',') q++;
    }
    t->file_size = slots[0].size; t->br_complete = 0;
    t->ss_save_t = 0; t->ss_load_t = 0;
    long br_done_at = -1;                           // the bridge's read completes then (sys cycles)
    // POCKET_FS: the target commands the program gives a path to (GETFILE, OPENFILE) and the READ and WRITE of the file opened
    const char *pocket_fs = getenv("POCKET_FS");
    const bool pocket_answers = pocket_fs || !getenv("POCKET_SILENT");     // (no POCKET_FS: an empty card, unless POCKET_SILENT)
    std::map<int, std::string> opened;              // slot -> the host file opened into it
    t->br_result = 0; t->br_complete = 0;
    auto path_at = [&](uint32_t a) { std::string p; for (uint32_t i = 0; i < 256; i++) { char c = (char)(rd_word(((a & 0x3FFFFFF) + i) >> 2) >> (24 - 8 * (i & 3))); if (!c) break; p += c; } return p; };
    auto file_size_of = [&](const std::string &f) { struct stat st; return stat(f.c_str(), &st) == 0 ? (long)st.st_size : -1L; };
    t->reset = 1;
    t->wbm_cyc = 0; t->wbm_we = 0; t->wbm_adr = 0; t->wbm_dat_w = 0;
    bool quit = false;                              // the run is over: the Pocket reads the nonvolatile slots back
    long bad = 0;
    for (int i = 0; i < 8; i++) pend_c[i] = -1;
    for (int b = 0; b < 4; b++) t_act[b] = t_pre[b] = t_wr[b] = -1000;
    long sys = 0, frames = 0;
    static long rs_cnt[4][6]; static unsigned rs_type = 0;
    long max_sys = mcycles * 1000000;
    auto cmd_done = [&](int result, uint32_t len) { t->br_result = result; t->br_complete = 0; br_done_at = sys + 200 + len * (double)TB_SYS_HZ / 40e6; };
    opts_load();
    time_t t0 = time(nullptr);
    int vid_phase = 0;                              // clk_vid: sys / 2.5 (25 MHz)
    int pvb = 0;
    long audio_words = 0;
    bool done = false;
    // the game CPU's clock: its edges every 2 x TB_CPU_M units, clk_sys2x's every TB_CPU_N
    long cpu_t = 0;                                 // its next edge
    const bool &cstat = o_cstat, &ctrace = o_ctrace, &excstat = o_excstat;
    auto cpu_to = [&](long now) {                   // its edges before `now`, each on its own; one at `now` with what follows
        for (; cpu_t <= now; cpu_t += 2 * TB_CPU_M) {
            bool rise = (cpu_t / (2 * TB_CPU_M)) % 2 == 0;
            if (rise && cstat) cpu_stat_step(sys);
            if (rise && ctrace) cpu_trace_step();
            if (rise && o_dump_pc && t->tr_retire && t->tr_pc == o_dump_pc) { ram_dump(getenv("RAMDUMP")); printf("[RAMDUMP_AT: the game CPU at %08x after %ld sys cycles]\n", t->tr_pc, sys); done = true; }
            if (rise && excstat) exc_stat_step();
            if (rise && o_cmodel) con_step();
            if (rise) { static FILE *ml; static bool mi; if (!mi) { mi = true; const char *e = getenv("MISSLAT"); if (e) ml = fopen(e, "w"); } if (ml) misslat_cpu_step(ml, g_frames); }
            t->clk_cpu = rise;
            if (cpu_t < now) t->eval();
        }
    };
    for (cyc = 0; ; cyc++) {
        bool sys_edge = (cyc & 1) == 0;
        if (sys_edge && (sys >= max_sys || done) && !quit) {
            quit = true;
            if (getenv("SLOTS_OUT"))
                for (int k = 1; k < 8; k++) if (slots[k].nv && slots[k].size) {
                    slots[k].back.assign((slots[k].size + 3) & ~3u, 0);
                    br_jobs.push_back({k, false, slots[k].addr, 0, slots[k].back.size()});
                }
        }
        if (sys_edge && quit && br_jobs.empty() && !t->wbm_cyc) break;
        cpu_to(cyc * 2L * TB_CPU_N);
        t->clk_sys2x = 1;
        if (sys_edge) {
            t->clk_sys = 1;
            if (sys == 20) t->reset = 0;
            t->file_size = slots[t->br_slot < 12 ? t->br_slot : 7].size;         // the core's table, by the slot the program selected
            { const long k = (sys - 200) / 4; t->ia_wr = 0;                            // (the settings: one write each, from 200 cycles in)
              if (sys >= 200 && (sys & 3) == 0 && k < (long)ia_list.size()) { t->ia_wr = 1; t->ia_address = (uint32_t)(ia_list[k].first >= 0x10000000 ? (ia_list[k].first - 0x10000100) >> 2 : ia_list[k].first) & 31u; t->ia_data = ia_list[k].second; }
              else if ((sys & 3) == 0 && k >= (long)ia_list.size() && !ia_q.empty()) {
                  const auto w = ia_q.front(); ia_q.pop_front();
                  t->ia_wr = 1; t->ia_address = (uint32_t)(w.first >= 0x10000000 ? (w.first - 0x10000100) >> 2 : w.first) & 31u; t->ia_data = w.second;
              } }
            // the bridge: an access (as apf_wishbone_master hands it on: the address's
            // bits 26-2, bit 28 set), its ack awaited; the reset's end after the load
            if (sys >= load_at && !br_jobs.empty()) {
                BrJob &j = br_jobs.front();
                if (!t->boot_ready) { }
                else if (t->wbm_cyc && t->wbm_ack) {
                    if (!j.write) for (int k = 0; k < 4; k++) slots[j.slot].back[br_pos + k] = (uint8_t)(t->wbm_dat_r >> (24 - 8 * k));
                    t->wbm_cyc = 0; br_pos += 4;
                    if (br_pos >= j.len) {
                        if (!j.write) printf("[bridge: slot %d read back, %u bytes from 0x%08x]\n", j.slot, slots[j.slot].size, j.addr);
                        br_jobs.pop_front(); br_pos = 0;
                    }
                } else if (!t->wbm_cyc && !t->wbm_ack) {
                    uint32_t a = j.addr + (uint32_t)br_pos;
                    t->wbm_cyc = 1; t->wbm_we = j.write; t->wbm_adr = 0x10000000u | ((a >> 2) & 0x1FFFFFFu);
                    t->wbm_dat_w = j.write ? be32(slots[j.slot].data, j.off + br_pos) : 0;
                    if (j.slot == 0 && (a & 0xFFFFF) == 0) { printf("[bridge: at %u MiB]\n", a >> 20); fflush(stdout); }
                }
            } else if (sys >= load_at && !t->host_reset_n && !t->wbm_cyc) {
                static int settle;                  // (the last word acknowledged is in the chip a few cycles on)
                if (++settle == 64) {
                    if (verify_on && !noload) bad += verify("after the load", false);
                    t->host_reset_n = 1; t->host_loaded = !noload;
                }
            }
            // the save states: a load asked for once its copy through the bridge is done; the core's answer, and a state read out
            if (ss_req == 3 && br_jobs.empty() && !t->wbm_cyc) { ss_req = 2; ss_req_sys = sys; t->ss_load_t = !t->ss_load_t; }
            if (t->ss_done_t != ss_done_was) {
                ss_done_was = t->ss_done_t;
                printf("[state: the core answers the %s at field %ld: %s, %.1f ms after the request]\n", ss_req == 1 ? "save" : "load", frames,
                       t->ss_err ? "FAILED" : "done", (sys - ss_req_sys) / TB_SYS_KHZ);
                fflush(stdout);
                if (o_ailog) fprintf(o_ailog, "M %s\n", ss_req == 1 ? "save" : "load");     // (state_compare.py --audio: where it was)
                if (ss_req == 1 && !t->ss_err) {
                    ss_out = getenv("SS_OUT") ? getenv("SS_OUT") : (outdir.empty() ? std::string(".") : outdir) + "/state.bin";
                    const uint32_t n = ((uint32_t)t->br_length >> 20 & 0xFu) << 20;          // (what the core says it wrote: the Pocket reads that much)
                    printf("[state: %u bytes of %u]\n", n, SS_BYTES);
                    if (ss_bridge) {
                        slots[7].back.assign(n, 0); slots[7].size = n;
                        br_jobs.push_back({7, false, SS_BRIDGE_ADDR, 0, n});
                        ss_req = 4;
                    } else {
                        std::vector<uint8_t> d(n);
                        for (uint32_t i = 0; i < n; i += 4) { uint32_t v = rd_word((SS_SDRAM + i) / 4); d[i] = v >> 24; d[i + 1] = v >> 16; d[i + 2] = v >> 8; d[i + 3] = v; }
                        ss_write(ss_out, d);
                        ss_req = 0;
                        if (getenv("SS_EXIT")) done = true;
                    }
                } else ss_req = 0;
            }
            if (ss_req == 4 && br_jobs.empty() && !t->wbm_cyc) { ss_write(ss_out, slots[7].back); ss_req = 0; if (getenv("SS_EXIT")) done = true; }
            // PAD="from-to:keys[/joy],...": controller 1's keys (hex, the Pocket's: 0010 A, 0020 B,
            // 8000 Start, 0001/2/4/8 the D-pad; KEY_TYPE in the top nibble: 30000000 a dock pad with
            // analog) held over those fields, and optionally its four stick bytes (hex: LX, LY, RX, RY from
            // the low byte up); PAD2, PAD3, PAD4 the same for the dock's other pads (no keys, no pad)
            {
                struct Seg { long a, b; unsigned k, j; };
                static std::vector<Seg> pad[4];
                const bool pad_load = o_pad_load;
                if (pad_load) {
                    o_pad_load = false;
                    for (int c = 0; c < 4; c++) pad[c].clear();
                    static const char *const names[4] = { "PAD", "PAD2", "PAD3", "PAD4" };
                    for (int c = 0; c < 4; c++) if (const char *e = getenv(names[c])) {
                        long a, b; unsigned k, j; int n;
                        while (*e) {
                            if (sscanf(e, "%ld-%ld:%x%n", &a, &b, &k, &n) != 3) break;
                            e += n; j = 0;
                            if (*e == '/') { if (sscanf(e + 1, "%x%n", &j, &n) != 1) break; e += 1 + n; }
                            pad[c].push_back({a, b, k, j});
                            if (*e == ',') e++;
                        }
                    }
                }
                unsigned keys[4] = { 0, 0, 0, 0 }, joy[4] = { 0, 0, 0, 0 };
                for (int c = 0; c < 4; c++) for (auto &q : pad[c]) if (frames >= q.a && frames <= q.b) { keys[c] |= q.k; joy[c] = q.j; }
                // PAD_FILE=path: a file with one hex word (the keys) re-read once per frame -- interactive driving
                static long pf_frame = -1; static unsigned pf_keys;
                if (const char *pf = getenv("PAD_FILE")) {
                    if (frames != pf_frame) { pf_frame = frames; if (FILE *f = fopen(pf, "r")) { unsigned v; if (fscanf(f, "%x", &v) == 1) { if (v != pf_keys) printf("[pad %ld: %x]\n", frames, v); pf_keys = v; } fclose(f); } }
                    keys[0] |= pf_keys;
                }
                // PAD_MASH=from,period,hold,keys: controller 1's keys (hex) held `hold` fields in every `period`, from the field `from` on
                // (PAD_MASH_TO=n: up to the field n)
                { static long mf = -1, mp, mh, mto; static unsigned mk;
                  if (pad_load) mf = -1;
                  if (mf == -1) { mf = -2; if (const char *e = getenv("PAD_MASH")) { if (sscanf(e, "%ld,%ld,%ld,%x", &mf, &mp, &mh, &mk) != 4) mf = -2; } mto = getenv("PAD_MASH_TO") ? atol(getenv("PAD_MASH_TO")) : -1; }
                  if (mf >= 0 && frames >= mf && (mto < 0 || frames <= mto) && (frames - mf) % mp < mh) keys[0] |= mk; }
                t->cont1_key = keys[0]; t->cont2_key = keys[1]; t->cont3_key = keys[2]; t->cont4_key = keys[3];
                t->cont1_joy = joy[0]; t->cont2_joy = joy[1]; t->cont3_joy = joy[2]; t->cont4_joy = joy[3];
            }
        }
        {   // clk_vid: its period in clk_sys2x cycles -- 5 (25 MHz: sys / 2.5); VID_DIV2=10 the 12.5 MHz of old
            static const int vdiv2 = getenv("VID_DIV2") ? atoi(getenv("VID_DIV2")) : 5;
            if (++vid_phase == vdiv2) vid_phase = 0;
            t->clk_vid = vid_phase < (vdiv2 + 1) / 2;
        }
        t->eval();
        { static const bool vga_on = getenv("VGA") != nullptr; if (vga_on && vid_phase == 0) { g_sys = sys; vga_sample(outdir, every); } }
        // VITRACE=1: the swap's timing -- the field's pulse (mon_field: the VI interrupt), the scan-out's latch of its base (the
        // frame boundary) and the runtime's writes of the base, in sys cycles from the last field pulse
        if (sys_edge) {
            static const bool vit = getenv("VITRACE") != nullptr;
            static long f0 = -1; static uint32_t pb = 0; static int pf = 0, pl = 0;
            if (vit) {
                int fpl = t->rootp->soc_sim_top__DOT__soc__DOT__mon_field, lat = t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__fb_sys;
                if (fpl && !pf) { f0 = sys; printf("[vi %ld: field pulse, base %08x]\n", sys, t->fb_base); }
                // (MIRLO_VI: the VI's V_INTR interrupt, with the line counter then, and the scan-out's latch of the base)
                { static int pi = 0, pll = 0; static long li = -1;
                  int irq = t->rootp->soc_sim_top__DOT__soc__DOT__vi_irq, ll = t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__fb_sys;
                  if (ll && !pll) li = sys;
                  if (irq && !pi) printf("[vi %ld: V_INTR irq, line %u, %ld cycles after the last latch, base %08x]\n", sys, (unsigned)t->rootp->soc_sim_top__DOT__soc__DOT__vi__DOT__nl, li < 0 ? -1L : sys - li, t->fb_base);
                  pi = irq; pll = ll; }
                { static int pon = -1; if (t->fb_on != pon) { printf("[vi %ld: fb_on %d -> %d]\n", sys, pon, (int)t->fb_on); pon = t->fb_on; } }
                if (lat && !pl) printf("[vi %ld: latch (+%ld after the field pulse), base %08x]\n", sys, sys - f0, t->fb_base);
                if (t->fb_base != pb) printf("[vi %ld: fb_base %08x -> %08x (+%ld after the field pulse)]\n", sys, pb, t->fb_base, sys - f0);
                if (t->tr_exc && f0 >= 0 && sys - f0 < 40000) printf("[vi %ld: exception %u at %08x (+%ld after the field pulse)]\n", sys, t->tr_exc_code, t->tr_exc_pc, sys - f0);
                pf = fpl; pl = lat; pb = t->fb_base;
            }
            // STARVE=1: the scan-out's FIFO empty where a line of the window starts its pixels (the row's words not there yet:
            // the line is black and the rows after it come a line late) -- per scan frame, the lines it happened on and the first
            {
                static const bool starve = getenv("STARVE") != nullptr;
                if (starve) {
                    static long nst, first = -1, nfr; static uint32_t lastv = ~0u;
                    uint32_t vc = t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__vcount;
                    uint32_t hc = t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__hcount;
                    if (t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__fb_sys) {
                        if (nst) printf("[starve scan frame %ld (field %ld): %ld lines started with the FIFO empty, the first at line %ld]\n", nfr, frames, nst, first);
                        nst = 0; first = -1; nfr++;
                    }
                    if (hc == 740 && vc != lastv) {
                        lastv = vc;
                        if (t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__nv && t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__f_empty) { if (!nst++) first = vc; }
                    }
                }
            }
            // TEAR=1: a tear detector -- the displayed buffer's rows at the scan-out's latch, and, as the scan-out's reads pass each
            // row, whether it still has what it had (a row that changed between the latch and its being read is a mix of two frames
            // on the screen). One line per scan frame: its base, the rows changed, the first, and when the first was. A 320-wide
            // picture's 240 rows, or a woven frame's 480 rows of 640 pixels (n64_video's wv_f, taken a cycle after the latch, when
            // it holds the frame's); another hi-res picture is not checked
            static const bool tear = getenv("TEAR") != nullptr;
            if (tear) {
                static bool have, pend; static uint32_t w0, rw = 160; static int rd, nrows = 240, torn, first = -1, lat_n; static long lat_sys, first_sys; static std::vector<uint32_t> h;
                static uint32_t pv;
                auto rowhash = [&](int r) { uint32_t x = 2166136261u; for (uint32_t i = 0; i < rw; i++) x = (x ^ rd_word(w0 + (uint32_t)r * rw + i)) * 16777619u; return x; };
                auto finish = [&](void) {
                    if (!have) return;
                    int rp = nrows;
                    for (; rd < rp; rd++) if (rowhash(rd) != h[rd]) { if (!torn++) { first = rd; first_sys = sys; } }
                    printf("[tear frame %d: base %08x, rows changed under the scan %d of %d%s, first row %d at +%ld cycles from the latch]\n", lat_n, w0 * 4, torn, nrows, torn ? " TORN" : "", first, torn ? first_sys - lat_sys : 0L);
                };
                int latp = t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__fb_sys;
                static int pl2;
                if (latp && !pl2) {
                    finish();
                    have = false; pend = true; w0 = (t->fb_base & 0x3FFFFFFu) >> 2; rd = 0; torn = 0; first = -1; lat_sys = sys; lat_n++;
                } else if (pend) {
                    pend = false;
                    const bool wv = t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__wv_f;
                    have = t->fb_on && (t->fb_width < 512 || wv); rw = wv ? 320 : 160; nrows = wv ? 480 : 240;
                    if (have) { h.assign(nrows, 0); for (int r = 0; r < nrows; r++) h[r] = rowhash(r); }
                }
                pl2 = latp;
                uint32_t vc = t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__vcount;
                if (have && vc != pv) {
                    pv = vc;
                    uint32_t ra = t->rootp->soc_sim_top__DOT__soc__DOT__video__DOT__raddr;
                    int rp = (int)(((ra - w0) & 0xFFFFFFu) / rw); if (rp > nrows) rp = nrows;
                    for (; rd < rp; rd++) if (rowhash(rd) != h[rd]) { if (!torn++) { first = rd; first_sys = sys; } }
                }
            }
        }
        if (sys_edge) psram_step(false);
        chip_step();
        uint16_t v = 0;
        for (int i = 0; i < 8; i++) if (pend_c[i] == cyc) { v = pend_v[i]; pend_c[i] = -1; }
        t->dq_in = v;
        t->eval();
        cpu_to(cyc * 2L * TB_CPU_N + TB_CPU_N);
        t->clk_sys2x = 0; if (!sys_edge) t->clk_sys = 0;
        t->eval();
        if (!sys_edge) psram_step(true);
        if (!sys_edge) {
            static long ut = getenv("UTRACE") ? atol(getenv("UTRACE")) : 0;
            if (ut && t->uart_we) { ut--; printf("[u %ld pc %08x xreq %d xaddr %08x byte %02x]\n", sys, t->cpu_pc, t->x_req, t->x_addr, t->uart_byte); }
            if (t->uart_we) {
                if (t->uart_byte == 4) done = true;
                else { putchar(t->uart_byte); if (t->uart_byte == '\n') fflush(stdout); }
            }
            if (t->file_size_wr) {
                slots[t->br_slot < 12 ? t->br_slot : 7].size = t->file_size_new;
                printf("[bridge: slot %u's file size set to %u]\n", t->br_slot, t->file_size_new);
            }
            if (t->audio_wr) {
                audio_words++;
                // AUDIO_RAW=<file>: every word the SoC pushes to the APF audio
                // FIFO ([31:16] left, [15:0] right, 48 kHz), as written
                static FILE *araw = getenv("AUDIO_RAW") ? fopen(getenv("AUDIO_RAW"), "wb") : nullptr;
                if (araw) { uint32_t w = t->audio_out; fwrite(&w, 4, 1, araw); if ((audio_words & 4095) == 0) fflush(araw); }
            }
            // AILOG=<file> (MIRLO_AI, rtl/soc/rcp_ai.sv): the AI's own events, one a line: F <word> a frame the reader fetched,
            // S <step> the runtime's resampler step, O <word> <silence> a word the AI wrote to the FIFO, I its interrupt,
            // R the reader started over (dry for a while), W <addr> <value> a game's write to an AI register (sys cycle first)
            {
                if (o_ailog_load) { o_ailog_load = false; o_ailog = getenv("AILOG") ? fopen(getenv("AILOG"), "w") : nullptr; }
                FILE *const al = o_ailog;
                static int prst = 0;
                if (al) {
                    auto *r = t->rootp;
                    if (r->soc_sim_top__DOT__soc__DOT__ai_ack) fprintf(al, "F %08x\n", r->soc_sim_top__DOT__soc__DOT__pa_dat_r);
                    if (r->soc_sim_top__DOT__soc__DOT__ai_step_we) fprintf(al, "S %u\n", (unsigned)r->soc_sim_top__DOT__soc__DOT__ai_step_wd);
                    if (r->soc_sim_top__DOT__soc__DOT__ai_fw) fprintf(al, "O %08x %d\n", t->audio_out, (int)r->soc_sim_top__DOT__soc__DOT__ai__DOT__sil);
                    if (r->soc_sim_top__DOT__soc__DOT__ai_irq) fprintf(al, "I\n");
                    int hr = r->soc_sim_top__DOT__soc__DOT__ai__DOT__have_rst;
                    if (hr != prst) { fprintf(al, "R\n"); prst = hr; }
                    if (t->x_ack && t->x_we && ((t->x_addr >> 20) & 0x1FF) == 0x045)
                        fprintf(al, "W %ld %02x %08x\n", sys, t->x_addr & 0xFF, t->x_wdata);
                    // B <addr> <bytes> <words...>: the buffer as it is in the RDRAM when its length is written (the hardware starts or
                    // queues it: tools/ai_check.py --snap compares them with the frames the reader fetched)
                    {
                        static uint32_t baddr;
                        if (t->x_ack && t->x_we && ((t->x_addr >> 20) & 0x1FF) == 0x045) {
                            uint32_t reg = t->x_addr & 0x1C;
                            if (reg == 0x00) baddr = t->x_wdata & 0x7FFFF8u;
                            else if (reg == 0x04 && (t->x_wdata & 0x3FFF8u)) {
                                uint32_t n = t->x_wdata & 0x3FFF8u;
                                fprintf(al, "B %06x %u", baddr, n);
                                for (uint32_t i = 0; i < n; i += 4) fprintf(al, " %08x", rd_word((0x03800000u + baddr + i) >> 2));
                                fprintf(al, "\n");
                            }
                        }
                    }
                }
            }
            // the Pocket's bridge: slot 0 is the program's file; a read lands in SDRAM
            // at ~40 MB/s (the APF bridge's rate), then the completion toggles high
            if (t->br_req_read) {
                uint32_t off = t->br_offset, len = t->br_length, a = t->br_addr;
                if (t->br_slot == 0 && off + len <= img.size() && (a & 3) == 0 && (len & 3) == 0)
                    for (uint32_t i = 0; i < len; i += 4)
                        wr_word(((a & 0x3FFFFFF) >> 2) + i / 4, (uint32_t)img[off + i] << 24 | img[off + i + 1] << 16 |
                                img[off + i + 2] << 8 | (uint32_t)img[off + i + 3]);
                else if (opened.count(t->br_slot)) {
                    std::vector<uint8_t> d; { FILE *i = fopen(opened[t->br_slot].c_str(), "rb"); if (i) { uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, i)) > 0) d.insert(d.end(), b, b + n); fclose(i); } }
                    for (uint32_t i = 0; i < len; i += 4) {
                        uint32_t v = 0;
                        for (uint32_t b = 0; b < 4; b++) v = v << 8 | (off + i + b < d.size() ? d[off + i + b] : 0u);
                        wr_word(((a & 0x3FFFFFF) + i) >> 2, v);
                    }
                    printf("[pocket: READ slot %u %s: %u bytes at %u]\n", t->br_slot, opened[t->br_slot].c_str(), len, off); fflush(stdout);
                }
                else printf("[bridge: read slot %u off %u len %u -> %08x not modelled]\n", t->br_slot, off, len, a);
                t->br_result = 0; t->br_complete = 0;
                br_done_at = sys + 200 + len * (double)TB_SYS_HZ / 40e6;
            }
            if (pocket_answers && t->br_req_getfile) {
                const int k = t->br_slot;
                const char *e = k == 0 ? getenv("SLOT0_PATH") : k == 8 ? getenv("SLOT8_PATH") : getenv("SLOT9_PATH");
                std::string path = e ? e : "", f = k == 8 ? (getenv("SLOT8") ? getenv("SLOT8") : "") : (getenv("SLOT9") ? getenv("SLOT9") : "");
                if (k == 0 && path.empty() && getenv("ROM")) path = std::string("/Assets/n64/common/") + (strrchr(getenv("ROM"), '/') ? strrchr(getenv("ROM"), '/') + 1 : getenv("ROM"));   // (the game's slot: the ROM= file's name)
                if (path.empty() && !f.empty()) path = "/Assets/gbc/common/" + f.substr(f.rfind('/') + 1);
                if (path.empty() && !slot_at.empty()) for (const auto &w : slot_at) if (w.slot == k) path = "/Assets/gbc/common/" + w.file.substr(w.file.rfind('/') + 1);
                for (uint32_t i = 0; i < 256; i += 4) {
                    uint32_t v = 0;
                    for (int b = 0; b < 4; b++) { const uint32_t j = i + (uint32_t)b; v = v << 8 | (j < path.size() && j < 255 ? (uint8_t)path[j] : 0u); }
                    wr_word(((t->br_addr & 0x3FFFFFF) + i) >> 2, v);
                }
                printf("[pocket: GETFILE slot %d -> %s]\n", k, path.c_str()); fflush(stdout);
                cmd_done(path.empty() ? 3 : 0, 0);
            }
            if (!pocket_fs && pocket_answers && t->br_req_openfile) {            // (the empty card: nothing to open, nowhere to make a file)
                const uint32_t flags = rd_word(((t->br_addr & 0x3FFFFFF) + 0x100) >> 2);
                printf("[pocket: OPENFILE slot %d %s flags %u -> %d, -1 bytes]\n", (int)t->br_slot, path_at(t->br_addr).c_str(), flags, (flags & 1) ? 4 : 3); fflush(stdout);
                cmd_done((flags & 1) ? 4 : 3, 0);
            }
            if (pocket_fs && t->br_req_openfile) {
                const int k = t->br_slot;
                const std::string path = path_at(t->br_addr);
                const uint32_t flags = rd_word(((t->br_addr & 0x3FFFFFF) + 0x100) >> 2), size = rd_word(((t->br_addr & 0x3FFFFFF) + 0x104) >> 2);
                const std::string f = std::string(pocket_fs) + path;
                int r = 3;
                long fs = file_size_of(f);
                if (fs >= 0) { r = 0; if ((flags & 2) && (uint32_t)fs != size && !getenv("POCKET_NO_TRUNC")) { if (truncate(f.c_str(), size) == 0) fs = (long)size; } }       // (bit 1: the file's size is set)
                else if (flags & 1) {
                    std::string d = f.substr(0, f.rfind('/'));
                    if (system(("mkdir -p '" + d + "'").c_str()) == 0) { std::vector<uint8_t> z((flags & 2) ? size : 0, 0); if (FILE *o = fopen(f.c_str(), "wb")) { fwrite(z.data(), 1, z.size(), o); fclose(o); r = 1; fs = (long)z.size(); } }
                }
                // the Pocket's framework checks a file open in a slot against the slot's size_maximum (a bigger one: "File id [k] too large", and a later reset or Load Game fails)
                if (r <= 1 && slots[k].maxsize && (uint32_t)fs > slots[k].maxsize) { printf("[pocket: ERROR File id [%d] too large: %ld bytes, size_maximum %u]\n", k, fs, slots[k].maxsize); fflush(stdout); }
                if (r <= 1) { opened[k] = f; slots[k].size = (uint32_t)fs; }
                printf("[pocket: OPENFILE slot %d %s flags %u -> %d, %ld bytes]\n", k, path.c_str(), flags, r, r <= 1 ? fs : -1L); fflush(stdout);
                cmd_done(r, 0);
            }
            if (pocket_fs && t->br_req_write && opened.count(t->br_slot)) {
                const std::string &f = opened[t->br_slot];
                uint32_t off = t->br_offset, len = t->br_length, a = t->br_addr;
                std::vector<uint8_t> d; { FILE *i = fopen(f.c_str(), "rb"); if (i) { uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, i)) > 0) d.insert(d.end(), b, b + n); fclose(i); } }
                if (d.size() < off + len) d.resize(off + len, 0);
                for (uint32_t i = 0; i < len; i++) d[off + i] = (uint8_t)(rd_word(((a & 0x3FFFFFF) + i) >> 2) >> (24 - 8 * (i & 3)));
                if (FILE *o = fopen(f.c_str(), "wb")) { fwrite(d.data(), 1, d.size(), o); fclose(o); }
                slots[t->br_slot].size = (uint32_t)d.size();
                printf("[pocket: WRITE slot %d %s: %u bytes at %u]\n", t->br_slot, f.c_str(), len, off); fflush(stdout);
                cmd_done(0, len);
            }
            if (br_done_at >= 0 && sys >= br_done_at) { t->br_complete = 1; br_done_at = -1; }
            // AIDUMP=<file>: the buffers the game gives the AI (n64rt_rsp.c's marks, a port
            // built with RSPDUMP=1), one after the other as the N64's bytes
            if (t->x_ack && t->x_we && t->x_addr == 0xF0000504u && (t->x_wdata >> 28) == 0xAu) {
                static const char *ad = getenv("AIDUMP");
                static uint32_t aaddr;
                if ((t->x_wdata >> 24) == 0xA1u) aaddr = t->x_wdata & 0x7FFFFFu;
                else if ((t->x_wdata >> 24) == 0xA3u || (t->x_wdata >> 24) == 0xA4u) {
                    rs_type = (t->x_wdata >> 24) == 0xA3u ? (t->x_wdata & 3u) : 0u;
                    if (ad) printf("[%.3f ms: task type %u %s]\n", sys / TB_SYS_KHZ, t->x_wdata & 0xFFu,
                                   (t->x_wdata >> 24) == 0xA3u ? "starts" : (t->x_wdata & 0x100u) ? "yielded" : "ended");
                }
                else if (ad) {
                    // <file>: each buffer as it is handed over; <file>.late: the same buffer
                    // again when the next one is (had it still been written to?)
                    static FILE *af = fopen(ad, "wb");
                    static FILE *al = fopen((std::string(ad) + ".late").c_str(), "wb");
                    static uint32_t paddr, pn;
                    uint32_t n = t->x_wdata & 0xFFFFFFu;
                    auto put = [&](FILE *f, uint32_t a, uint32_t len) {
                        for (uint32_t i = 0; f && i < len; i += 4) {
                            uint32_t w = rd_word((0x03800000u + a + i) >> 2);
                            uint8_t b[4] = { (uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w };
                            fwrite(b, 1, 4, f);
                        }
                        if (f) fflush(f);
                    };
                    put(af, aaddr, n);
                    put(al, paddr, pn);
                    paddr = aaddr; pn = n;
                    printf("[%.3f ms: ai buffer %06x, %u bytes]\n", sys / TB_SYS_KHZ, aaddr, n);
                }
            }
            // RSPDUMP=<dir> [RSPDUMP_MAX=n] [RSPDUMP_EVERY=k] [RSPDUMP_FROM=n] [RSPDUMP_FRAME_FROM=a]: on n64rt's mark (CTRL.SCRATCH =
            // 0xD000_0000 | the OSTask's RDRAM address, N64RT_RSPDUMP) the 8 MiB
            // RDRAM (SDRAM 0x4380_0000, as the N64's bytes) with the task's
            // address in front: sim/rsp runs it on the RSP reference model
            if (t->x_ack && t->x_we && t->x_addr == 0xF0000504u && (t->x_wdata >> 28) == 0xDu) {
                static const char *rd = getenv("RSPDUMP");
                static long rmax = getenv("RSPDUMP_MAX") ? atol(getenv("RSPDUMP_MAX")) : 16;
                static long rn[4], seen[4];
                static long revery = getenv("RSPDUMP_EVERY") ? atol(getenv("RSPDUMP_EVERY")) : 1;
                uint32_t ta = t->x_wdata & 0x7FFFFFu;
                uint32_t ty = rd_word((0x03800000u + ta) >> 2);
                static long rfrom = getenv("RSPDUMP_FROM") ? atol(getenv("RSPDUMP_FROM")) : 0;   // RSPDUMP_FROM=n: from the n-th task of its kind
                static long ffrom = getenv("RSPDUMP_FRAME_FROM") ? atol(getenv("RSPDUMP_FRAME_FROM")) : 0;   // RSPDUMP_FRAME_FROM=a: from the VI frame a
                // RSPDUMP_CTL=path: "from max" (the VI frame to start at, how many gfx tasks), re-read once per frame;
                // a new pair restarts the count
                if (const char *cf = getenv("RSPDUMP_CTL")) {
                    static long cf_frame = -1, la = -1, lb = -1;
                    if (frames != cf_frame) {
                        cf_frame = frames;
                        if (FILE *f = fopen(cf, "r")) { long a, b; if (fscanf(f, "%ld %ld", &a, &b) == 2 && (a != la || b != lb)) { la = ffrom = a; lb = rmax = b; rn[1] = 0; } fclose(f); }
                    }
                }
                if (rd && ty < 4 && seen[ty]++ >= rfrom && (seen[ty] - 1 - rfrom) % revery == 0 && rn[ty] < rmax && frames >= ffrom) {
                    char path[512];
                    snprintf(path, sizeof path, "%s/task_%s_%03ld.bin", rd, ty == 1 ? "gfx" : ty == 2 ? "audio" : "other", rn[ty]++);
                    if (FILE *f = fopen(path, "wb")) {
                        uint8_t hdr[16] = { 'R', 'S', 'P', 'T', (uint8_t)(ta >> 24), (uint8_t)(ta >> 16), (uint8_t)(ta >> 8), (uint8_t)ta };
                        fwrite(hdr, 1, 16, f);
                        std::vector<uint8_t> ram(8u << 20);
                        for (uint32_t i = 0; i < (8u << 20) / 4; i++) {
                            uint32_t w = rd_word((0x03800000u >> 2) + i);
                            ram[4 * i] = w >> 24; ram[4 * i + 1] = w >> 16; ram[4 * i + 2] = w >> 8; ram[4 * i + 3] = w;
                        }
                        fwrite(ram.data(), 1, ram.size(), f);
                        fclose(f);
                        printf("[rspdump %s, task at %06x]\n", path, ta);
                    }
                }
            }
            {   // RSPDUMP with the game's own libultra: the RSP leaves halt with a gfx task in DMEM[0xFC0..]; its OSTask goes
                // to the dump's last 64 bytes (the header's address), the RDRAM as it is
                static int phalt = 1;
                int halt = t->audio_state & 1;
                const char *rd2 = getenv("RSPDUMP");
                static long n2;
                if (rd2 && phalt && !halt) {
                    auto &dm = t->rootp->RSP_DMEM;
                    uint32_t task[16];
                    for (int i = 0; i < 16; i++) task[i] = dm[0x3F0 + i];
                    // (the CTL file as above)
                    static long cf_frame = -1, la = -1, lb = -1, ffrom2 = getenv("RSPDUMP_FRAME_FROM") ? atol(getenv("RSPDUMP_FRAME_FROM")) : 0, rmax2 = getenv("RSPDUMP_MAX") ? atol(getenv("RSPDUMP_MAX")) : 16;
                    if (const char *cf = getenv("RSPDUMP_CTL")) if (frames != cf_frame) {
                        cf_frame = frames;
                        if (FILE *f = fopen(cf, "r")) { long a, b; if (fscanf(f, "%ld %ld", &a, &b) == 2 && (a != la || b != lb)) { la = ffrom2 = a; lb = rmax2 = b; n2 = 0; } fclose(f); }
                    }
                    if (getenv("RSPDUMP_LOG")) printf("[rsp start at frame %ld: task type %u flags %08x]\n", frames, task[0], task[1]);
                    if (task[0] == 1 && !(task[1] & 1) && frames >= ffrom2 && n2 < rmax2) {
                        char path[512];
                        snprintf(path, sizeof path, "%s/task_gfx_%03ld.bin", rd2, n2++);
                        if (FILE *f = fopen(path, "wb")) {
                            uint32_t ta = (8u << 20) - 64;
                            uint8_t hdr[16] = { 'R', 'S', 'P', 'T', (uint8_t)(ta >> 24), (uint8_t)(ta >> 16), (uint8_t)(ta >> 8), (uint8_t)ta };
                            fwrite(hdr, 1, 16, f);
                            std::vector<uint8_t> ram(8u << 20);
                            for (uint32_t i = 0; i < (8u << 20) / 4; i++) {
                                uint32_t w = rd_word((0x03800000u >> 2) + i);
                                ram[4 * i] = w >> 24; ram[4 * i + 1] = w >> 16; ram[4 * i + 2] = w >> 8; ram[4 * i + 3] = w;
                            }
                            for (int i = 0; i < 16; i++) { uint32_t w = task[i]; uint8_t *q = &ram[ta + 4 * i]; q[0] = w >> 24; q[1] = w >> 16; q[2] = w >> 8; q[3] = w; }
                            fwrite(ram.data(), 1, ram.size(), f);
                            fclose(f);
                            printf("[rspdump %s at frame %ld, task type %u]\n", path, frames, task[0]);
                        }
                    }
                }
                phalt = halt;
            }
            long &xt = o_xtrace;
            static const bool xvi = getenv("XTRACE_VI") != nullptr;   // XTRACE_VI=1: only the VI's registers (0x044xxxxx), with the frame and the cycle
            if (xt && t->x_ack && (!xvi || (t->x_addr >> 20) == 0x044u)) { xt--; if (xvi) printf("[x f%ld c%ld %s %08x = %08x]\n", frames, sys, t->x_we ? "W" : "R", t->x_addr, t->x_we ? t->x_wdata : t->x_rdata); else printf("[x %s %08x = %08x]\n", t->x_we ? "W" : "R", t->x_addr, t->x_we ? t->x_wdata : t->x_rdata); }
            if (t->vblank && !pvb) {
                // FBLOG=1: each frame boundary where the scan-out's base is not the one of the last (a frame the game showed): the
                // frame count and the time (sys cycles) -- the game's own rate (30 / 25 a second) is these, counted
                static const bool fblog = getenv("FBLOG") != nullptr;
                static uint32_t last_b; static long last_f;
                if (fblog && t->fb_base != last_b) { printf("[fb frame %ld sys %ld base %08x, %ld frames since the last]\n", frames, sys, t->fb_base, frames - last_f); last_b = t->fb_base; last_f = frames; }
                static const bool vgat = getenv("VGAT") != nullptr;
                if (vgat && frames % every == 0)
                    printf("[vi frame %ld: base %08x on %d width %u tall %d window %u/%u/%u; VI: H_START 0 %d black %d hw %d origin %06x thr %05x WIDTH %u tv %s (V_SYNC %s)]\n",
                           frames, t->fb_base, t->fb_on, t->fb_width, t->fb_tall, t->fb_px0, t->fb_y0, t->fb_rows,
                           t->vi_dbg0 >> 31, (t->vi_dbg0 >> 30) & 1, (t->vi_dbg0 >> 29) & 1, t->vi_dbg0 & 0x7FFFFF, (t->vi_dbg1 >> 12) & 0x1FFFF, t->vi_dbg1 & 0xFFF,
                           (t->vi_dbg0 >> 28) & 1 ? "PAL" : "NTSC", (t->vi_dbg0 >> 27) & 1 ? ((t->vi_dbg0 >> 26) & 1 ? "625" : "525") : "-");
                if (!outdir.empty() && frames % every == 0) dump_frame(outdir, frames);
                frames++; g_frames = frames;
                for (const auto &w : ia_at) if (w.frame == frames) { ia_q.push_back({w.addr, w.val}); printf("[interact: 0x%08x <- 0x%x at field %ld, sys %ld]\n", w.addr, w.val, frames, sys); fflush(stdout); }
                for (const auto &w : slot_at) if (w.frame == frames) {
                    Slot &sl = slots[w.slot];
                    if (!sl.there || !read_file(w.file.c_str(), sl.data)) { printf("[slot %d: cannot load %s]\n", w.slot, w.file.c_str()); continue; }
                    sl.size = (uint32_t)sl.data.size();
                    br_jobs.push_back({w.slot, true, sl.addr, 0, (sl.data.size() + 3) & ~(size_t)3});
                    printf("[slot %d: %s, %u bytes loaded at field %ld]\n", w.slot, w.file.c_str(), sl.size, frames); fflush(stdout);
                }
                // SS_SAVE / SS_LOAD (the header): the Pocket's request, at its field -- a load once the state is in
                {
                    if (frames == o_ss_save) {
                        printf("[state: the Pocket asks for a save state at field %ld, sys %ld]\n", frames, sys); fflush(stdout);
                        ss_req = 1; ss_req_sys = sys; t->ss_save_t = !t->ss_save_t;
                    }
                    if (frames == o_ss_load_at && getenv("SS_LOAD")) {
                        std::vector<uint8_t> d;
                        if (!read_file(getenv("SS_LOAD"), d) || d.size() > SS_BYTES || d.empty()) { printf("[state: %s is no state]\n", getenv("SS_LOAD")); return 2; }
                        printf("[state: the Pocket copies a state in at field %ld, sys %ld]\n", frames, sys); fflush(stdout);
                        if (ss_bridge) {
                            slots[7].data = d; slots[7].size = (uint32_t)d.size();
                            br_jobs.push_back({7, true, SS_BRIDGE_ADDR, 0, d.size()});
                            ss_req = 3;             // (the load is asked for when the bridge is done)
                        } else {
                            for (size_t i = 0; i < d.size(); i += 4) wr_word((SS_SDRAM + (uint32_t)i) / 4, be32(d, i));
                            ss_req = 2; ss_req_sys = sys; t->ss_load_t = !t->ss_load_t;
                        }
                    }
                }
                // CKPT=<dir>,<n>: every n fields a copy of the run is left waiting (a process forked from it, asleep). A file
                // <dir>/go_<field> starts a run from that copy, as many times as wanted: its lines are NAME=value -- LOG (its
                // output), OUT and EVERY (-o, -e), MCYCLES (how many more million cycles), and any of the options read again
                // then (CPUTRACE, counted from there, EXCSTAT, CPUSTAT, XTRACE, PCTOP, PCPROF, PAD.., PAD_MASH, AILOG and RSPLOG: the run's own file, none
                // unless named) or at each use (PAD_FILE, RAMDUMP, RSPDUMP and its RSPDUMP_CTL ...).
                // <dir>/quit ends the copies.
                if (const char *ck = getenv("CKPT")) {
                    static const std::string cdir = std::string(ck).substr(0, std::string(ck).find(','));
                    static const long cn = strchr(ck, ',') ? atol(strchr(ck, ',') + 1) : 300;
                    if (cn > 0 && frames % cn == 0) {
                        fflush(nullptr);
                        if (fork() == 0) {
                            signal(SIGCHLD, SIG_IGN);
                            std::string go = cdir + "/go_" + std::to_string(frames), q = cdir + "/quit";
                            { FILE *f = fopen((cdir + "/ckpt_" + std::to_string(frames)).c_str(), "w"); if (f) { fprintf(f, "%d %ld\n", (int)getpid(), sys); fclose(f); } }
                            struct stat sb;
                            for (;;) {
                                if (stat(q.c_str(), &sb) == 0) _exit(0);
                                if (stat(go.c_str(), &sb) == 0) {
                                    std::string run = go + ".run";
                                    rename(go.c_str(), run.c_str());
                                    if (fork() == 0) {
                                        unsetenv("CKPT"); unsetenv("AILOG"); unsetenv("RSPLOG");
                                        long more = 30;
                                        if (FILE *f = fopen(run.c_str(), "r")) {
                                            char ln[1024];
                                            while (fgets(ln, sizeof ln, f)) {
                                                ln[strcspn(ln, "\r\n")] = 0;
                                                char *eq = strchr(ln, '='); if (!eq) continue;
                                                *eq = 0; const char *v = eq + 1;
                                                if (!strcmp(ln, "LOG")) { if (!freopen(v, "w", stdout)) _exit(3); }
                                                else if (!strcmp(ln, "OUT")) outdir = v;
                                                else if (!strcmp(ln, "EVERY")) every = atol(v);
                                                else if (!strcmp(ln, "MCYCLES")) more = atol(v);
                                                else setenv(ln, v, 1);
                                            }
                                            fclose(f);
                                        }
                                        max_sys = sys + more * 1000000;
                                        ck_run = true;
                                        opts_load();
                                        printf("[run from the checkpoint at field %ld, sys %ld]\n", frames, sys); fflush(stdout);
                                        break;
                                    }
                                }
                                sleep(1);
                            }
                        }
                    }
                }
                // PCTOP=n: every n fields the game CPU's busiest 32-byte blocks of code (pc sampled every 64 sys cycles), then cleared
                const long pctop = o_pctop;
                if (pctop && frames % pctop == 0) {
                    std::vector<std::pair<uint32_t, uint32_t>> v(pct_hist.begin(), pct_hist.end());
                    std::sort(v.begin(), v.end(), [](auto &a, auto &b) { return a.second > b.second; });
                    uint64_t tot = 0; for (auto &kv : v) tot += kv.second;
                    printf("[pctop fields %ld: %llu samples:", frames, (unsigned long long)tot);
                    for (size_t i = 0; i < v.size() && i < 8; i++) printf(" %08x:%u", v[i].first << 5, v[i].second);
                    printf("]\n"); fflush(stdout);
                    pct_hist.clear();
                }
            }
            pvb = t->vblank;
            if (o_pctop && (sys & 63) == 0) pct_hist[t->cpu_pc >> 5]++;
            // the geom core's busy share: anything but its "waiting for a list"
            // heartbeat (lang/c/geom/main.c HB 0xB0000040), per EVERY window
            static long g_busy, g_win;
            g_win++; if (t->geom_msg != 0xB0000040u) g_busy++;
            long ev = getenv("EVERY") ? atol(getenv("EVERY")) : 0;
            if (ev && sys % ev == 0) {
                printf("[%ld M cycles, %lds] frame %ld cpu pc %08x geom pc %08x hb %08x audio pc %08x st %08x words %ld rdp syncs %u geom busy %.1f%%\n",
                       sys / 1000000, (long)(time(nullptr) - t0), frames, t->cpu_pc, t->geom_pc, t->geom_msg,
                       t->audio_pc, t->audio_state, audio_words, t->rdp_sync, g_win ? 100.0 * g_busy / g_win : 0.0);
                g_busy = g_win = 0;
                fflush(stdout);
            }
            // PCPROF=file [PCPROF_FROM=cycles]: the game CPU's PC every 256 cycles
            const bool pcprof = o_pcprof; const long pcprof_from = o_pcprof_from;
            if (pcprof && sys >= pcprof_from && (sys & 255) == 0) pc_hist[t->cpu_pc]++;
            // GPCPROF=file: the geom core's PC likewise (from PCPROF_FROM), and
            // how many of the samples it was waiting for a list (lang/c/geom/main.c HB)
            static const char *gpcprof = getenv("GPCPROF");
            if (gpcprof && sys >= pcprof_from && (sys & 255) == 0) {
                if (t->geom_msg == 0xB0000040u) gpc_idle++; else gpc_hist[t->geom_pc]++;
            }
            if (getenv("TBLINETRACE") && (t->diag_line & 0x80000000u)) {
                static unsigned lastline=~0u;
                unsigned line=(t->diag_line >> 4) & 1023u;
                if (line!=lastline) { lastline=line; printf("[line %ld %u diag=%08x flow=%08x]\n",sys,line,t->diag_line,t->diag_flow); }
            }
            if (getenv("TBVIDTRACE") && (t->diag_vid_flags & 0x80)) {
                static long nv=0;
                unsigned f=t->diag_vid_flags;
                if (((f & 0x30)==0x30 || (f & 8)) && nv++ < 20000)
                    printf("[vid %ld f=%02x addr=%06x data=%08x tag=%02x]\n",sys,f,t->diag_vid_addr,t->diag_vid_data,t->diag_vid_tag);
            }
            // MEMSTAT=1: the SDRAM's use -- the words each port had, the rows
            // opened (and of them, those in a bank nothing had used for 8
            // cycles: a row another request could have had opened behind the
            // one under way), the cycles the controller kept a request for a
            // row or for the bus to turn, the RDP's and the RSP's time. A line
            // a second, or between a program's marks (0xA5 / 0xA6 to the
            // scratch register: rsp_replay's runs).
            static const bool mstat = getenv("MEMSTAT") != nullptr;
            if (mstat) {
                static long mp[6], mact, mact_idle, mwords, mwait, mrow, mturn, rdp, mrsp, mn, last_use[4], last_dir = -1, mswitch;
                static bool marks; static long hidden[6], saves[6];
                for (int i=0;i<6;i++) { if (t->mem_hidden & (1u<<i)) hidden[i]++; if (t->mem_save & (1u<<i)) saves[i]++; }
                unsigned m = t->mem_stat;
                unsigned c = (m >> 6) & 7, ba = (m >> 9) & 3;
                bool mark0 = t->x_ack && t->x_we && t->x_addr == 0xF0000504u && (t->x_wdata >> 24) == 0xA5u;
                bool mark1 = t->x_ack && t->x_we && t->x_addr == 0xF0000504u && (t->x_wdata >> 24) == 0xA6u;
                bool out = marks ? mark1 : sys % TB_SYS_HZ == TB_SYS_HZ - 1;
                if (mark0) marks = true;
                for (int i = 0; i < 6; i++) if (m & (1u << i)) mp[i]++;
                if (c == 3) { mact++; if (sys - last_use[ba] >= 8) mact_idle++; }
                if (c == 5 || c == 4) { mwords++; last_use[ba] = sys; if (last_dir >= 0 && last_dir != (long)c) mswitch++; last_dir = c; }
                if (m & 0x2000) mwait++;
                if ((m & 0x1000) && !(m & 0x800)) { if (c == 7 && t->mem_hit) mturn++; else mrow++; }
                if (m & 0x4000) rdp++;
                if (m & 0x8000) mrsp++;
                mn++;
                if (out) {
                    printf("[memstat %.1f ms: words scan-out %ld, CPU %ld, RDP %ld, RSP %ld, bridge %ld, command fetch %ld; %ld rows opened (%ld in an idle bank); "
                           "a word moved %.0f %% of the cycles, the controller on a row %.0f %%, on the bus's turn %.0f %% (%ld turns), a port asking %.0f %%; "
                           "RDP at work %.1f ms, RSP running %.1f ms]\n", mn / TB_SYS_KHZ, mp[0], mp[1], mp[2], mp[3], mp[4], mp[5],
                           mact, mact_idle, 100.0 * mwords / mn, 100.0 * mrow / mn, 100.0 * mturn / mn, mswitch, 100.0 * mwait / mn, rdp / TB_SYS_KHZ, mrsp / TB_SYS_KHZ);
                    printf("[memdetail hidden scan %ld cpu %ld rdp %ld rsp %ld bridge %ld dpc %ld; save scan %ld cpu %ld rdp %ld rsp %ld bridge %ld dpc %ld]\n", hidden[0], hidden[1], hidden[2], hidden[3], hidden[4], hidden[5], saves[0], saves[1], saves[2], saves[3], saves[4], saves[5]);
                    fflush(stdout);
                }
                if (out || mark0) { for (int i = 0; i < 6; i++) { hidden[i] = 0; saves[i] = 0; } for (int i = 0; i < 6; i++) mp[i] = 0; mact = mact_idle = mwords = mwait = mrow = mturn = rdp = mrsp = mn = mswitch = 0; }
            }
            // CPUSTAT=1 [CPUSTAT_IDLE=lo,hi]: where the game CPU's cycles go, a
            // line a second or between a program's marks (as MEMSTAT's): the
            // instructions retired, and each cycle by what held it -- M waiting
            // (a line for the D-cache, the slow path: uncached, a device; the
            // FPU, a multiply or divide, the write buffer full, a translation),
            // F without an instruction (a line for the I-cache, an uncached
            // fetch, the cycle after a refill or a flush), D waiting on a
            // hazard -- or none. CPUSTAT_IDLE: a range of pc (the game's idle
            // loop) whose cycles are counted apart; what is left of a field
            // is its CPU time (CPUSTAT=2: a line for every field).
            // RCPSTAT=n [RCPSTAT_IDLE=lo,hi]: every n fields, what the RCP and the CPU did in them -- the time the RSP ran, the
            // time the RDP was not idle (a command under way or waiting), the RDP's full syncs (a frame each), and the CPU's
            // time outside the game's idle loop (the range of its pc)
            { static FILE *gl; static bool gi; if (!gi) { gi = true; const char *e = getenv("GELOG"); if (e) gl = fopen(e, "w"); } if (gl) ge_step(gl, sys, frames); }
            { static FILE *rl; static bool ri; if (!ri) { ri = true; const char *e = getenv("RDPLOSS"); if (e) rl = fopen(e, "w"); } if (rl) rdploss_step(rl, frames); }
            { static const bool ml = getenv("MISSLAT") != nullptr; if (ml) misslat_sys_step(); }
            { static FILE *cl; static bool ci; if (!ci) { ci = true; const char *e = getenv("CPULAT"); if (e) cl = fopen(e, "w"); } if (cl) cpulat_step(cl, frames); }
            if (o_rcpstat) {
                static long rsp_run, rdp_busy, cpu_idle, n_cyc, f_last = -1; static uint32_t sync_last;
                n_cyc++;
                if (t->rsp_stat & 1) rsp_run++;
                if (!t->rootp->soc_sim_top__DOT__soc__DOT__rdp_idle) rdp_busy++;
                if (o_rcp_ihi && t->cpu_pc >= o_rcp_ilo && t->cpu_pc < o_rcp_ihi) cpu_idle++;
                if (frames != f_last && frames % o_rcpstat == 0) {
                    if (f_last >= 0)
                        printf("[rcpstat field %ld: %.2f ms; RSP running %.2f ms, RDP busy %.2f ms, %u full syncs, CPU busy %.2f ms]\n", frames, n_cyc / TB_SYS_KHZ,
                               rsp_run / TB_SYS_KHZ, rdp_busy / TB_SYS_KHZ, (unsigned)(t->rdp_sync - sync_last), (n_cyc - cpu_idle) / TB_SYS_KHZ);
                    rsp_run = rdp_busy = cpu_idle = n_cyc = 0; sync_last = t->rdp_sync;
                }
                f_last = frames;
            }
            // RSPLOG=<file>: the RSP's runs, a line each as it halts: the sys cycle it left halt at, the task's type and flags (the
            // OSTask in DMEM 0xFC0: 1 gfx, 2 audio; flags bit 0: a task taken up again after a yield), the cycles it ran, SP_STATUS's
            // signals as it stopped (libultra's: bit 0 a yield asked for, 1 yielded, 2 task done), the instructions, the cycles
            // with a DMA under way, with a run of RDP commands waiting behind the one being fetched, and -- a yield was asked
            // for while it ran -- the cycles from the asking to the halt (else -1). (A run from a checkpoint: its own file.)
            {
                static FILE *rl; static const char *rl_name;
                const char *rn = getenv("RSPLOG");
                if (rn != rl_name) { rl_name = rn; rl = rn ? fopen(rn, "w") : nullptr; }
                if (rl) {
                    static int was_halt = 1, was_sig0; static long t_start, n_ins, n_dma, n_wait, t_yield = -1; static uint32_t ty, fl;
                    const int halt = t->audio_state & 1, sig0 = t->rsp_sig & 1;
                    if (was_halt && !halt) {
                        auto &dm = t->rootp->RSP_DMEM;
                        t_start = sys; ty = dm[0x3F0]; fl = dm[0x3F1]; n_ins = n_dma = n_wait = 0; t_yield = sig0 ? sys : -1;
                    }
                    if (!halt) {
                        if (t->rsp_stat & 8) n_ins++;
                        if (t->rsp_stat & 2) n_dma++;
                        if (t->rsp_stat & 16) n_wait++;
                        if (sig0 && !was_sig0) t_yield = sys;
                    }
                    if (!was_halt && halt) {
                        fprintf(rl, "%ld %u %x %ld %x %ld %ld %ld %ld\n", t_start, ty, fl, sys - t_start, (unsigned)t->rsp_sig, n_ins, n_dma, n_wait,
                                t_yield >= 0 ? sys - t_yield : -1L);
                        static unsigned n_lines; if ((++n_lines & 63) == 0) fflush(rl);
                    }
                    was_halt = halt; was_sig0 = sig0;
                }
            }
            // RSPSTAT=1: where the RSP's time goes, by the task under way (the
            // port's 0xA3 / 0xA4 marks: built with RSPDUMP=1), a line a second
            static const bool rstat = getenv("RSPSTAT") != nullptr;
            if (rstat) {
                unsigned st = t->rsp_stat;
                long *c = rs_cnt[rs_type];
                if (st & 1) { c[0]++; if (st & 2) c[1]++; if (st & 4) c[2]++; if (st & 16) c[4]++; if ((st & 32) && !(st & 2)) c[5]++; }
                if (st & 8) c[3]++;
                if (sys % TB_SYS_HZ == TB_SYS_HZ - 1) {
                    for (int k = 1; k <= 2; k++) {
                        long *d = rs_cnt[k];
                        printf("[rspstat second %ld %s: running %.1f ms, %ld instructions (%.2f cycles each); DMA %.1f ms (its requests waiting %.1f); "
                               "a command run waiting %.1f ms]\n", sys / TB_SYS_HZ, k == 1 ? "gfx" : "audio", d[0] / TB_SYS_KHZ, d[3],
                               d[3] ? (double)d[0] / d[3] : 0.0, d[1] / TB_SYS_KHZ, d[2] / TB_SYS_KHZ, d[4] / TB_SYS_KHZ);
                        for (int i = 0; i < 6; i++) d[i] = 0;
                    }
                    fflush(stdout);
                }
            }
            sys++;
        }
    }
    // RAMDUMP=<file>: the game's 8 MiB of RDRAM (SDRAM 0x4380_0000) as the run ends, the N64's bytes
    if (const char *f = getenv("RAMDUMP")) if (!o_dump_pc) ram_dump(f);
    // SHDUMP=<file>: the RDP's shadow plane (docs/video_options.md; SDRAM 0x0320_0000, 2 MiB) as the run ends, its words as they are
    if (const char *f = getenv("SHDUMP")) {
        if (FILE *pf = fopen(f, "wb")) {
            std::vector<uint8_t> pl(2u << 20);
            for (uint32_t a = 0; a < (2u << 20); a += 4) { uint32_t w = rd_word((0x03200000u + a) >> 2); pl[a] = w >> 24; pl[a + 1] = w >> 16; pl[a + 2] = w >> 8; pl[a + 3] = w; }
            fwrite(pl.data(), 1, pl.size(), pf); fclose(pf);
        }
    }
    if (const char *f = getenv("GPCPROF")) {
        FILE *pf = fopen(f, "w");
        if (pf) { fprintf(pf, "idle %u\n", gpc_idle); for (auto &kv : gpc_hist) fprintf(pf, "%08x %u\n", kv.first, kv.second); fclose(pf); }
    }
    if (const char *f = getenv("PCPROF")) {
        FILE *pf = fopen(f, "w");
        if (pf) { for (auto &kv : pc_hist) fprintf(pf, "%08x %u\n", kv.first, kv.second); fclose(pf); }
    }
    fflush(stdout);
    printf("\n%ld sys cycles, %ld frames, %ld SDRAM protocol errors; cpu pc %08x cause %08x epc %08x\n",
           sys, frames, errors, t->cpu_pc, t->cpu_cause, t->cpu_epc);
    printf("VI diagnostic: %08x\n", t->diag_vi);
    printf("PSRAM: %ld asynchronous accesses, %ld register writes%s%s\n", ps.n_async, ps.n_cfg, t->ps_ready ? "" : "; NOT set up",
           ps.n_burst ? "; bursts too (there should be none)" : "");
    if (const char *so = getenv("SLOTS_OUT"))
        for (int k = 1; k < 8; k++) if (!slots[k].back.empty()) {
            std::string path = std::string(so) + "/slot" + std::to_string(k) + ".bin";
            if (FILE *f = fopen(path.c_str(), "wb")) { fwrite(slots[k].back.data(), 1, slots[k].size, f); fclose(f); }
            else perror(path.c_str());
        }
    if (verify_on && !noload) bad += verify("at the end", true);
    if (bad) errors += bad;
    if (o_cmodel) con_end();
    if (const char *d = getenv("DUMP")) {               // DUMP=addr,len: SDRAM words out (hex)
        uint32_t a = strtoul(d, 0, 0), n = strchr(d, ',') ? strtoul(strchr(d, ',') + 1, 0, 0) : 16;
        for (uint32_t i = 0; i < n; i++) printf("%08x: %08x\n", a + 4 * i, rd_word(((a & 0x3FFFFFF) >> 2) + i));
    }
    if (ck_run) { fflush(nullptr); _exit(errors ? 1 : 0); }     // (a forked copy: the model's threads are not there to be joined)
    t->final();
    delete t;
    return errors ? 1 : 0;
}
