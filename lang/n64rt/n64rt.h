/* n64rt: an N64 game's own code, run unmodified on Mirlo's game CPU.
 *
 * The game CPU is big-endian like the N64, and mips_core's N64 window maps
 * KSEG0/KSEG1 0x8000_0000 + 8 MiB onto SDRAM 0x4380_0000 (docs/mips.md,
 * "Running N64 code"): the game's instructions, data and pointers are the
 * N64's. What is not there is the N64's hardware. As in a static
 * recompilation (N64Recomp's runtime), the libultra functions that touch it
 * are replaced: at load, each one's first three instructions become a jump
 * to Mirlo's version here (n64rt_patch.S), which runs as ordinary native
 * code -- IDO's o32 calling convention is GCC's.
 *
 *   - threads, message queues, events, timers: a priority-preemptive
 *     scheduler of the game's threads (n64rt_os.c, n64rt_exc.S)
 *   - VI, PI (the ROM is split between SDRAM and PSRAM), SI (the Pocket's controllers), AI and
 *     the RSP's tasks (n64rt_io.c)
 *
 * A game supplies an n64rt_game_t: where its ROM is, how it boots, and the
 * address of each libultra function to replace (from a symbol map). Any
 * access to N64 hardware the game still makes traps (an address error) and
 * is reported with its address. */
#ifndef N64RT_H
#define N64RT_H

#include <stdint.h>

typedef int8_t   s8;   typedef uint8_t  u8;
typedef int16_t  s16;  typedef uint16_t u16;
typedef int32_t  s32;  typedef uint32_t u32;
typedef int64_t  s64;  typedef uint64_t u64;

/* ---- libultra's types, as laid out in the game's memory --------------- */
typedef s32 OSPri;
typedef s32 OSId;
typedef void *OSMesg;
typedef u32 OSEvent;
typedef u64 OSTime;

typedef struct OSThread_s {
    struct OSThread_s  *next;       /* 0x00 run queue / wait queue link */
    OSPri               priority;   /* 0x04 */
    struct OSThread_s **queue;      /* 0x08 the queue it waits in */
    struct OSThread_s  *tlnext;     /* 0x0C */
    u16                 state;      /* 0x10 OS_STATE_* */
    u16                 flags;      /* 0x12 */
    OSId                id;         /* 0x14 */
    s32                 fp;         /* 0x18 */
    u32                 thprof;     /* 0x1C */
    u32                 context[100]; /* 0x20 libultra's __OSThreadContext:
                                     * n64rt keeps its own saved state here
                                     * (n64rt_ctx_t), 0x190 bytes */
} __attribute__((aligned(8))) OSThread;   /* (as libultra's, whose context holds 64-bit registers: they are
                                           * saved with sd, which takes an address error anywhere else) */
#define OS_STATE_STOPPED  1
#define OS_STATE_RUNNABLE 2
#define OS_STATE_RUNNING  4
#define OS_STATE_WAITING  8

typedef struct {
    OSThread *mtqueue;              /* threads waiting for a message */
    OSThread *fullqueue;            /* threads waiting for room */
    s32       validCount;
    s32       first;
    s32       msgCount;
    OSMesg   *msg;
} OSMesgQueue;
#define OS_MESG_NOBLOCK 0
#define OS_MESG_BLOCK   1

typedef struct OSTimer_s {
    struct OSTimer_s *next, *prev;
    OSTime            interval;
    OSTime            value;
    OSMesgQueue      *mq;
    OSMesg            msg;
} OSTimer;

#define OS_EVENT_SW1        0
#define OS_EVENT_SW2        1
#define OS_EVENT_CART       2
#define OS_EVENT_COUNTER    3
#define OS_EVENT_SP         4
#define OS_EVENT_SI         5
#define OS_EVENT_AI         6
#define OS_EVENT_VI         7
#define OS_EVENT_PI         8
#define OS_EVENT_DP         9
#define OS_EVENT_CPU_BREAK  10
#define OS_EVENT_SP_BREAK   11
#define OS_EVENT_FAULT      12
#define OS_EVENT_THREADSTATUS 13
#define OS_EVENT_PRENMI     14
#define OS_NUM_EVENTS       15

typedef struct OSPiHandle_s {
    struct OSPiHandle_s *next;
    u8  type, latency, pageSize, relDuration, pulse, domain;
    u32 baseAddress;
    u32 speed;
    u32 transferInfo[24];
} OSPiHandle;

typedef struct {
    u16          type;
    u8           pri;
    u8           status;
    OSMesgQueue *retQueue;
} OSIoMesgHdr;
typedef struct {
    OSIoMesgHdr  hdr;
    void        *dramAddr;
    u32          devAddr;
    u32          size;
    OSPiHandle  *piHandle;
} OSIoMesg;
#define OS_READ  0
#define OS_WRITE 1

typedef struct {
    u32  type, flags;
    u64 *ucode_boot;  u32 ucode_boot_size;
    u64 *ucode;       u32 ucode_size;
    u64 *ucode_data;  u32 ucode_data_size;
    u64 *dram_stack;  u32 dram_stack_size;
    u64 *output_buff; u64 *output_buff_size;
    u64 *data_ptr;    u32 data_size;
    u64 *yield_data_ptr; u32 yield_data_size;
} OSTask_t;
typedef union { OSTask_t t; u64 force_structure_alignment; } OSTask;
#define M_GFXTASK 1
#define M_AUDTASK 2

typedef struct { u16 type; u8 status; u8 errnum; } OSContStatus;
typedef struct { u16 button; s8 stick_x; s8 stick_y; u8 errnum; } OSContPad;

/* ---- the replaced functions: X(libultra name) ------------------------- */
#define N64RT_FUNCS(X) \
    X(osInitialize) X(osGetMemSize) X(osVirtualToPhysical) X(osMapTLB) X(osUnmapTLB) X(osUnmapTLBAll) \
    X(osCreateThread) X(osStartThread) X(osStopThread) X(osDestroyThread) \
    X(osSetThreadPri) X(osGetThreadPri) X(osYieldThread) \
    X(osCreateMesgQueue) X(osSendMesg) X(osJamMesg) X(osRecvMesg) \
    X(osSetEventMesg) X(osSetTimer) X(osGetTime) X(osGetCount) \
    X(osSetIntMask) X(__osDisableInt) X(__osRestoreInt) X(__osSetFpcCsr) \
    X(osInvalDCache) X(osInvalICache) X(osWritebackDCache) X(osWritebackDCacheAll) \
    X(osCreateViManager) X(osViSetMode) X(osViSetEvent) X(osViSwapBuffer) X(osViBlack) \
    X(osViSetSpecialFeatures) X(osViSetXScale) X(osViSetYScale) X(osViGetCurrentFramebuffer) \
    X(osViGetNextFramebuffer) \
    X(osCreatePiManager) X(osCartRomInit) X(osEPiStartDma) X(osEPiRawStartDma) \
    X(osEPiReadIo) X(osEPiWriteIo) X(osEPiRawReadIo) X(osEPiRawWriteIo) \
    X(osPiStartDma) X(osPiRawStartDma) X(osPiGetStatus) \
    X(osContInit) X(osContStartReadData) X(osContGetReadData) X(osContStartQuery) X(osContGetQuery) \
    X(__osContRamRead) X(__osContRamWrite) X(__osPfsGetStatus) X(__osSiRawStartDma) X(osPfsIsPlug) \
    X(osEepromProbe) X(osEepromRead) X(osEepromWrite) X(osEepromLongRead) X(osEepromLongWrite) \
    X(osAiSetFrequency) X(osAiSetNextBuffer) X(osAiGetLength) X(osAiGetStatus) \
    X(osSpTaskLoad) X(osSpTaskStartGo) X(osSpTaskYield) X(osSpTaskYielded) X(__osSpSetPc) \
    X(osDpSetStatus) X(osDpGetCounters) X(osAfterPreNMI) \
    X(LeoDriveExist) X(osMotorInit) X(osMotorStart) X(osMotorStop) X(osSetTime) X(osViRepeatLine) \
    X(osPiRawReadIo) \
    X(__ll_div) X(__ll_mul) X(__ull_div) X(__ull_rem) X(__ll_rem) X(__ll_mod) \
    X(__ll_lshift) X(__ll_rshift) X(__ull_rshift) X(__ull_divremi) \
    X(osStopTimer) X(osGetThreadId)

/* The SI's among them -- the controllers, their accessories, the cartridge's
 * EEPROM. A runtime built with N64RT_SI_GAME has none of these: the game's
 * own run, on the PIF as n64rt_io.c emulates it, and a game's list may still
 * name them (they are left alone). The one they all go through, the SI's
 * transfer of the PIF's block, is the game's too with N64RT_SI_GAME 1 -- each
 * of its register accesses a trap -- and with N64RT_SI_GAME 2 is replaced
 * where a game's list has it, which saves the traps and nothing else. */
#define N64RT_SI_FUNCS(X) \
    X(osContInit) X(osContStartReadData) X(osContGetReadData) X(osContStartQuery) X(osContGetQuery) \
    X(__osContRamRead) X(__osContRamWrite) X(__osPfsGetStatus) X(osPfsIsPlug) \
    X(osEepromProbe) X(osEepromRead) X(osEepromWrite) X(osEepromLongRead) X(osEepromLongWrite) \
    X(osMotorInit) X(osMotorStart) X(osMotorStop)
#define N64RT_SI_DMA(X) X(__osSiRawStartDma)

enum {
#define N64RT_ENUM(n) N64RT_##n,
    N64RT_FUNCS(N64RT_ENUM)
#undef N64RT_ENUM
    N64RT_NFUNCS
};

/* ---- a game ------------------------------------------------------------- */
typedef struct {
    u16 func;                       /* N64RT_* */
    u32 vram;                       /* the libultra function's address in the game */
} n64rt_patch_t;
/* A libultra function in code the game loads after its boot segment (a
 * port's list, ended by vram 0; none: no such list). It is patched when its
 * first two words are in memory -- looked for when the game has had a chance
 * to put them there: after a DMA from the cartridge, at osInvalICache (a game
 * that writes code must call it), and at every field. */
typedef struct {
    u16 func;
    u32 vram;
    u32 w[2];
} n64rt_late_t;
extern const n64rt_late_t n64rt_late[] __attribute__((weak));
extern const unsigned n64rt_nlate __attribute__((weak));
void n64rt_late_poll(void);
/* The audio library's envelope rate in code that came into the RDRAM after the boot (n64rt_boot.c): looked for by a sweep of the RDRAM that starts when the game
 * sets the audio's rate and at a few ticks, and goes on a chunk a tick. */
#ifdef N64RT_OWN
void n64rt_ul_late(void);
void n64rt_ul_tick(void);
#else
static inline void n64rt_ul_late(void) { }
static inline void n64rt_ul_tick(void) { }
#endif
/* Where the boot segment goes into such code by itself -- a jump there once it
 * has unpacked it, with nothing of the runtime's called in between (a port's
 * list of those instructions, ended by 0). A break is put on each; the first
 * one met replaces the functions and puts the instructions back. */
extern const u32 n64rt_hooks[] __attribute__((weak));
extern const unsigned n64rt_nhooks __attribute__((weak));
int n64rt_hook_break(u32 epc);

typedef struct {
    const char  *name;
    u32          rom_sdram;         /* ROM's bridge address (legacy field name; the ROM can span both memories) */
    u32          rom_size;
    u32          boot_rom, boot_vram, boot_len;   /* what IPL3 copies (ROM offset -> RDRAM) */
    u32          entry;             /* where IPL3 jumps */
    u32          ipl3;              /* the boot code's kind: N64RT_IPL3_* (0: the console's, which copies boot_len bytes) */
    u32          elf_off;           /* N64RT_IPL3_ELF: the ROM offset of the ELF file the boot code loads */
    u32          mem_size;          /* RDRAM the game sees: 4 or 8 MiB */
    u32          cic;               /* 6101..6106: the CIC (osCicId, 0x80000310, is not this number: n64rt_boot.c) */
    const n64rt_patch_t *patches;
    u32          npatches;
    /* the game's own lists of functions in code loaded later and of the boot
     * segment's ways into it (as n64rt_late, n64rt_hooks above; null: those) */
    const n64rt_late_t *late;
    u32          nlate;
    const u32   *hooks;
    u32          nhooks;
} n64rt_game_t;

/* The boot code of an open-source IPL3 (an N64 program's own, in the ROM at 0x40) and what it loads, instead of the console's
 * copy of boot_len bytes from ROM 0x1000 to the header's entry. N64RT_IPL3_ELF: the program is an ELF file in the ROM (found by
 * the boot code from ROM 0x1000 on, at a 256-byte boundary, elf_off): every PT_LOAD segment goes to its address, the entry is
 * the ELF's, the boot flags are in DMEM's first 16 bytes and the rest of DMEM and IMEM are 0, and none of the console's boot
 * words are in the RDRAM's first 0x400 bytes. N64RT_IPL3_FLAT: a flat file at ROM 0x1000, to the header's entry, as many bytes
 * as the header's word at 0x10 says (boot_len; 0 or too many for the RDRAM: 1 MiB); the boot words are the console's, DMEM and
 * IMEM are 0. */
#define N64RT_IPL3_ELF  1u
#define N64RT_IPL3_FLAT 2u

/* The word a CIC's IPL3 writes as osCicId (0x8000_0310): the 6103's 0x17D7, the 6105's 0x17D9, the 6106's 0x17D8; the
 * others write nothing there (0). The 6103's and the 6106's IPL3 also leave it in IMEM's first word (n64rt_rsp.c). */
static inline u32 n64rt_cic_id(u32 cic)
{
    return cic == 6103u ? 0x17D7u : cic == 6105u ? 0x17D9u : cic == 6106u ? 0x17D8u : 0u;
}

/* The ROM as its own file, unchanged -- a .z64 the Pocket loaded at 1 MiB
 * (N64RT_ROM_FILE_OFF), the program being another file at 0: rom_size is that
 * file's size (data slot 0's). Places it and runs the game; never returns. */
void n64rt_boot_rom(n64rt_game_t *g, u32 rom_size) __attribute__((noreturn));

/* Load the game (RDRAM, patches), start it; never returns. */
void n64rt_run(const n64rt_game_t *g) __attribute__((noreturn));
/* The usual ways in. The Pocket loaded the program at 0x4000_0000 and the
 * ROM at N64RT_ROM_FILE_OFF from there, as the block ROM0 of a game file
 * that holds both (n64rt_boot_game_file) or as a file of its own, a .z64 as
 * it is, of rom_size bytes (n64rt_boot_rom). Each sets g->rom_sdram (the
 * bridge's place of it, 0x4000_0000 + its offset in the file) and rom_size,
 * then n64rt_run(g); the port fills in the rest of g.
 * The ROM is read where the Pocket's load leaves it and never moved
 * (lang/mips/include/layout.h): its first 30 MiB in PSRAM, the rest in
 * SDRAM, both through the core's window at
 * N64RT_ROM_WIN, whose byte o is the file's at 1 MiB + o -- the cartridge's
 * reads of the ROM, decoded as the game's are. n64rt_rom_word() and
 * n64rt_rom_copy() read it. */
#define N64RT_ROM_FILE_OFF 0x00100000u
#define N64RT_ROM_SPLIT 0x01E00000u    /* ROM offsets below this are in PSRAM */
#define N64RT_ROM_WIN      0x30000000u
u32  n64rt_rom_word(u32 off);
void n64rt_rom_copy(void *dst, u32 off, u32 size);
/* the random word an open-source IPL3 collects while it boots and leaves in DMEM (n64rt_boot.c) */
extern u32 n64rt_boot_entropy;
void n64rt_boot_game_file(n64rt_game_t *g) __attribute__((noreturn));

/* the RDRAM window, as the runtime's native code reaches it */
#define N64RT_RDRAM_SDRAM 0x43800000u
#define N64RT_K0(pa) (0x80000000u | ((u32)(pa) & 0x007FFFFFu))
#define N64RT_PHYS(va) ((u32)(va) & 0x1FFFFFFFu)
#define N64RT_K1(a)  (0xA0000000u | ((u32)(a) & 0x007FFFFFu))   /* the same RDRAM, past the D-cache */

/* ---- inside the runtime ---------------------------------------------------- */
extern const n64rt_game_t *n64rt_game;
/* The console's TV system: libultra's osTvType (0 PAL, 1 NTSC, 2 MPAL), taken from the destination code of the ROM's header
 * (n64rt_boot.c) -- the only thing the runtime knows of a game's region. n64rt_vi_pal() is what the scan-out is using now: 50 Hz
 * (the game's PAL modes write V_SYNC 625; a PAL console's 60 Hz modes are NTSC's timing). */
extern u32 n64rt_tv;
u32 n64rt_vi_pal(void);
/* the VI's clock, libultra's osViClock for the TV system (the AI's DAC divides it: AI_DACRATE + 1 = osViClock / rate) */
static inline u32 n64rt_vi_clock(void) { return n64rt_tv == 0u ? 49656530u : n64rt_tv == 2u ? 48628316u : 48681812u; }
#define N64RT_FIELD_NTSC 1042710u              /* the scan-out's field, SoC cycles (rtl/soc/n64_video.sv): 59.940 Hz */
#define N64RT_FIELD_PAL  1250000u              /* 50.000 Hz */
extern OSThread *n64rt_cur;
void n64rt_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void n64rt_fatal(const char *fmt, ...) __attribute__((format(printf, 1, 2), noreturn));
int  n64rt_post_event(int event);          /* from the runtime (interrupts masked); 0: the game set no queue for it */
void n64rt_send_isr(OSMesgQueue *mq, OSMesg msg);   /* likewise: never blocks, never switches */
void n64rt_resched(void);                  /* switch if a higher-priority thread is ready */
OSTime n64rt_time(void);                   /* the N64's Count rate, 46.875 MHz, 64-bit */
void n64rt_tick(void);                     /* the timer interrupt: VI fields, timers */
void n64rt_io_init(void);
extern u32 n64rt_yield_wait_ms;            /* a port's: a graphics task's yield held back this long (n64rt_rsp.c) */
/* the accessories of controllers 1 and 2 (n64rt_pak.c): the game's own osPfs* and osGbpak*
 * run on these blocks */
enum { N64RT_PAK_NONE, N64RT_PAK_CONTROLLER, N64RT_PAK_TRANSFER, N64RT_PAK_VIRTUAL };   /* (the "Controller paks" setting's kinds: n64rt_pak.c) */
void n64rt_pak_init(void);
int  n64rt_pak_kind(int ch);
int  n64rt_pak_rw(int ch, u32 addr, u8 *block, int write);
/* the SNAC port's real controllers (n64rt_snac.c): where a device answers on a port it is that channel of the PIF */
int  n64rt_snac_hw(void);                  /* the SoC has the block */
void n64rt_snac_sync(void);                /* follow the setting, read who is there */
int  n64rt_snac_present(int ch);
int  n64rt_snac_xfer(int ch, const u8 *tx, u32 txlen, u8 *rx, u32 rxlen, u32 *got);
u32  n64rt_snac_wait_take(void);           /* the SoC clocks spent on the wire since the last call */
u8   n64rt_pak_crc(const u8 *block);
void n64rt_pak_state_begin(void);         /* around the copy of the runtime's memory in a save state: a Transfer Pak is unplugged in it */
void n64rt_pak_state_end(void);
void n64rt_pak_state_resumed(void);        /* after a state is put back: the Transfer Paks look for their cartridges again */
/* the GameShark codes (n64rt_cheat.c): read once, when the game starts, and run in every field */
void n64rt_cheat_init(void);
/* how long the GameShark picker ran, in the SoC's uptime cycles (0 when it did not): the game's start puts the CPU's Count back by it (n64rt_os_count_rewind), so that a wait in the picker is
 * not part of the console's age when the game starts: the game sees the Count it would have seen without the picker. Zero in every other start. */
extern u64 n64rt_picker_cycles;
void n64rt_os_count_rewind(u64 cycles);
/* the GameShark picker (n64rt_gspick.c): the ROM's first 0x40 bytes, a .z64's; returns when the game is to start */
void n64rt_gspick(const u8 *head);
/* the controller profiles (n64rt_padfile.c, n64rt_padprof.h): read at the game's start; a controller's (0 .. 3, its key word), 0 with none */
void n64rt_padfile_load(const unsigned char *hdr);    /* hdr: the ROM header's first 0x40 bytes (the database's key) */
extern u64 n64rt_padfile_cycles;            /* (the time it took: the boot takes it out of Count, as the picker's) */
struct n64rt_padeff_s;
const struct n64rt_padeff_s *n64rt_padfile_eff(int index, u32 k);
void n64rt_cheat_field(void);
u32  n64rt_slot_size(u32 slot, u32 want);  /* a data slot's file size in the core's table (0: no file); want != 0 sets it (n64rt_pak.c) */
/* the Transfer Paks (SD)' Game Boy cartridges, n = 0 (controller 1's) and 1 (controller 2's), each made of a data.json ROM slot and the Game Boy game's own save file (n64rt_gbvirt.c) */
int  n64rt_gbv_look(int n);               /* 1: a cartridge is in its slot (a ROM with a header checksum and logo right, of a mapper it has) and n64rt_gbv_field has made it */
u32  n64rt_gbv_id(int n);                 /* its header's CRC */
void n64rt_gbv_power(int n, int on);      /* the cartridge's power: on is its reset */
void n64rt_gbv_block(int n, u32 addr);     /* before the pak reads a block of 32 bytes at addr: the cache's lines of them are dropped, so that the game reads the memory's bytes */
u8   n64rt_gbv_read(int n, u32 addr);     /* its bus, 0x0000 - 0xBFFF */
void n64rt_gbv_write(int n, u32 addr, u8 value);
void n64rt_gbv_field(void);               /* every video field: a new ROM makes its cartridge and reads its save, the RAM the game wrote and left alone for 2 s is written to the Game Boy game's save file; the only place that talks to the Pocket */
void n64rt_gbv_make(int n);                /* the ROM in its slot is made a cartridge now, if the pak is the SD one (n64rt_pak_init), not at the next video field */
void n64rt_gbv_restart_prep(void);         /* the game is about to start over (n64rt_restart.c): the ROMs just loaded made cartridges, the RAM written back, the cartridges power-cycled */
void *n64rt_gbv_keep(u32 *bytes);          /* the cartridges' state, which a restart keeps */
/* "Restart Game" (n64rt_restart.c): the action in the core's settings starts the game over, as a console switched off and on */
void n64rt_restart_snapshot(void);         /* main(), at the program's own start: the .data a restart puts back */
void n64rt_restart_booted(void);           /* main(), on a start that is a restart's: says so */
void n64rt_restart_poll(void);             /* every tick (MONITOR.PEND bit 2): was the action chosen */
extern u32 n64rt_restarted;                /* 0, or how many times the program has started over */
#ifdef N64RT_RESTART_FP
void n64rt_restart_fp(void);               /* a test build: the hardware's registers as the game is about to start, one line each */
#endif
void *n64rt_rdram_alloc(u32 size);         /* zeroed RDRAM the game can reach (above its mem_size) */
/* a task of another microcode (not graphics or audio): a game port may
 * provide it (weak; 1 = done) */
int n64rt_other_task(OSTask *t);
void n64rt_vi_field(void);                 /* a VI field elapsed (n64rt_tick) */
/* an RCP register the game reaches itself (the trap): 1 = done */
int n64rt_hw_read(u32 addr, u32 *v);
extern u32 n64rt_tlbreal;                  /* the CPU has the VR4300's own TLB (COP0 23): no tables here */
int n64rt_tlb_phys(u32 va, u32 *pa);       /* a page the game mapped (osMapTLB): 1, and its RDRAM address */
void n64rt_tlb_frames_loaded(u32 pa, u32 bytes);   /* the cartridge read into the RDRAM there: the TLB entries kept of those frames go (n64rt_os.c) */
int n64rt_hw_write(u32 addr, u32 v);

#endif
