/* padprof_rom: a game that reads the four controllers through the PIF (the SI's DMA of a block of commands, as libultra's osContStartReadData does: 0x01, the
 * controller's status, on each channel) again and again, and logs each new answer -- for sim/mips_soc/padprof_check.py, which drives the controllers (the bench's
 * PAD .. PAD4) with and without controller profiles on the card (n64rt_padprof.h, n64rt_padfile.c) and checks the log against padprof_host.
 *
 * The log is in the RDRAM at 0x8030_0000 (the bench's DUMP=0x43B00000,<words>): word 0 the number of entries, then 4 words an entry, a controller each:
 * its buttons (bits 31:16), stick x (15:8) and y (7:0), or 0xFFFFFFFF if the channel said "no controller". At most LOG_MAX entries. Word 1020 (0x8030_0FF0): the CPU's
 * Count when the game started (its age: the boot takes the runtime's waits out of it).
 *
 *   make -f padprof_rom.mk [MIRLO=<checkout>] [BUILD=<dir>]       -> $(BUILD)/padprof_rom.z64 */
typedef unsigned int u32;
typedef unsigned char u8;
#define K1(pa) ((volatile u32 *)(0xA0000000u | (pa)))
#define REPORT ((volatile u32 *)0x80300000u)
#define LOG_MAX 250u
#define SI_DRAM_ADDR 0x04800000u
#define SI_RD64B     0x04800004u
#define SI_WR64B     0x04800010u
#define SI_STATUS    0x04800018u
#define PIF_RAM      0x1FC007C0u
static u32 blk[16] __attribute__((aligned(16)));
static volatile u8 *block(void) { return (volatile u8 *)(0xA0000000u | ((u32)blk & 0x1FFFFFFFu)); }
static void wait_si(void) { while (*K1(SI_STATUS) & 3u) ; }
static u32 count(void) { u32 c; __asm__ volatile("mfc0 %0, $9" : "=r"(c)); return c; }
static void read4(u32 out[4])
{
    volatile u8 *b = block();
    for (u32 i = 0; i < 64u; i++) b[i] = 0;
    for (u32 c = 0; c < 4u; c++) { b[7 * c] = 1u; b[7 * c + 1] = 4u; b[7 * c + 2] = 1u; for (u32 i = 3; i < 7u; i++) b[7 * c + i] = 0xFFu; }
    b[28] = 0xFEu; b[63] = 1u;
    *K1(SI_DRAM_ADDR) = (u32)blk & 0x1FFFFFFFu; *K1(SI_WR64B) = PIF_RAM; wait_si();
    *K1(SI_DRAM_ADDR) = (u32)blk & 0x1FFFFFFFu; *K1(SI_RD64B) = PIF_RAM; wait_si();
    for (u32 c = 0; c < 4u; c++) {
        volatile u8 *r = b + 7 * c;
        out[c] = (r[1] & 0xC0u) ? 0xFFFFFFFFu : (u32)r[3] << 24 | (u32)r[4] << 16 | (u32)r[5] << 8 | r[6];
    }
}
void game_main(void)
{
    REPORT[1020] = count();
    u32 last[4] = { 0x12345678u, 0, 0, 0 }, now[4];
    REPORT[0] = 0;
    for (;;) {
        const u32 t0 = count();
        while (count() - t0 < 100000u) ;               /* (some 2 ms between reads: several each field) */
        read4(now);
        if (now[0] == last[0] && now[1] == last[1] && now[2] == last[2] && now[3] == last[3]) continue;
        const u32 n = REPORT[0];
        if (n >= LOG_MAX) continue;
        for (u32 c = 0; c < 4u; c++) { REPORT[1 + 4 * n + c] = now[c]; last[c] = now[c]; }
        REPORT[0] = n + 1u;
    }
}
__attribute__((section(".text.start"))) void _start(void)
{
    __asm__ volatile(".set noreorder\n\tj game_main\n\tnop");
}
