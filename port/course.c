/* US revision 0. Expand one horizontal or vertical strip of the Mode 7
 * course into the two staging buffers the game uploads later. The bank
 * config keeps the original routines for calls outside this domain. */
#include "hle.h"

static inline unsigned course_byte(const uint8 *ram, unsigned address)
{
    /* Carry out of $7F:FFFF reaches the low WRAM mirror in $80. */
    return ram[(0x10000u + address) & 0x1ffffu];
}

static inline unsigned course_word(const uint8 *ram, unsigned address)
{
    return course_byte(ram, address) | (course_byte(ram, address + 1u) << 8);
}

bool FZeroCourseReady(CpuState *cpu)
{
    /* PHP and PEA write three bytes. Keep them and the return address
     * separate from direct-page inputs and scratch. */
    return fzero_jsr(cpu, 0) && cpu->D <= 0x1f4e &&
           (cpu->S + 2 < cpu->D || cpu->S - 2 > cpu->D + 0xb1);
}

bool FZeroMapReady(CpuState *cpu)
{
    if (!FZeroCourseReady(cpu)) return false;
    const uint8 *dp = cpu->ram + cpu->D;
    return word(dp + 0x16) < 32 && word(dp + 0x18) < 512;
}

static inline void save_status(CpuState *cpu)
{
    cpu_mirrors_to_p(cpu);
    cpu->ram[cpu->S] = cpu->P;
    cpu->ram[cpu->S - 1] = 0;
    cpu->ram[cpu->S - 2] = 0x7f;
}

static inline RecompReturn finish(CpuState *cpu, unsigned a, unsigned x,
                                  unsigned y, uint32 last_block)
{
    cpu->A = a;
    cpu->X = x;
    cpu->Y = y;
    cpu->DB = 0;  /* PLB takes the high byte of PEA $007F. */
    cpu_p_to_mirrors(cpu);
    cpu_trace_block(cpu, last_block);
    return RECOMP_RETURN_NORMAL;
}

/* Sample a single tile using the same block -> strip -> tile indirection
 * as the two strip decoders. SEP truncates X even if PLP restores X16. */
FZERO_ARM RecompReturn FZeroCourseTile(CpuState *cpu)
{
    uint8 *ram = cpu->ram, *dp = ram + cpu->D;
    save_status(cpu);
    unsigned cell_x = dp[0x13] & 31;
    unsigned cell = cell_x | ((dp[0x15] & 15) << 5);
    unsigned row = (dp[0x14] >> 3) & 30;
    put(dp + 0x16, cell_x);
    put(dp + 0x0e, row);
    unsigned block = course_byte(ram, word(dp + 0xb0) + cell);
    unsigned strip = word(ram + 0x15000 + block * 32 + row);
    put(dp + 9, strip);
    unsigned tiles = course_word(ram, strip + ((dp[0x12] >> 3) & 30));
    put(dp + 12, tiles);
    dp[0] = (dp[0x14] & 8) >> 1;
    unsigned index = ((dp[0x12] & 8) | dp[0]) >> 2;
    return finish(cpu, (tiles & 0xff00) | course_byte(ram, tiles + index),
                  cpu->X & 255, index, 0x00a1e5);
}

FZERO_ARM RecompReturn FZeroMapRow(CpuState *cpu)
{
    uint8 *ram = cpu->ram, *dp = ram + cpu->D, *bank = ram + 0x10000;
    save_status(cpu);
    unsigned x = (word(dp + 0x12) >> 3) & 0x7e;
    unsigned row = (dp[0x14] >> 3) & 30;
    unsigned last = 0, tiles = 0;
    put(dp + 0x0e, row);
    put(dp + 4, 64);
    for (unsigned left = 64; ; ) {
        unsigned cell = word(dp + 0x16) | word(dp + 0x18);
        unsigned block = course_byte(ram, word(dp + 0xb0) + cell);
        unsigned strip = word(bank + 0x5000 + block * 32 + row);
        put(dp + 9, strip);
        do {
            tiles = course_word(ram, strip + (x & 30));
            put(dp + 12, tiles);
            /* Keep the original order even if a pointer reads an output. */
            bank[0x4a00 + x] = course_byte(ram, tiles);
            bank[0x4a80 + x] = course_byte(ram, tiles + 1);
            bank[0x4a01 + x] = course_byte(ram, tiles + 2);
            last = course_byte(ram, tiles + 3);
            bank[0x4a81 + x] = last;
            x += 2;
            dp[4] = --left;
            if (!left) return finish(cpu, (tiles & 0xff00u) | last, x, 3, 0x039414);
        } while (x & 30);
        dp[0x16] = (dp[0x16] + 1u) & 31u;
        x &= 0x7e;
    }
}

FZERO_ARM RecompReturn FZeroMapColumn(CpuState *cpu)
{
    uint8 *ram = cpu->ram, *dp = ram + cpu->D, *bank = ram + 0x10000;
    save_status(cpu);
    unsigned x = (word(dp + 0x14) >> 3) & 0x7e;
    unsigned column = (dp[0x12] >> 3) & 30;
    put(dp + 0x10, column);
    put(dp + 4, 64);
    for (unsigned left = 64; ; ) {
        unsigned cell = word(dp + 0x18);
        unsigned block = course_byte(ram, word(dp + 0xb0) + cell);
        put(dp + 0x0e, block * 32);
        do {
            unsigned strip = word(bank + 0x5000 + block * 32 + (x & 30));
            put(dp + 9, strip);
            unsigned tiles = course_word(ram, strip + column);
            put(dp + 12, tiles);
            put(bank + 0x4b00 + x, course_word(ram, tiles));
            unsigned last = course_word(ram, tiles + 2);
            put(bank + 0x4b80 + x, last);
            x += 2;
            put(dp + 4, --left);
            if (!left) return finish(cpu, last, x, 2, 0x039486);
        } while (x & 30);
        put(dp + 0x18, (cell + 32) & 511);
        x &= 0x7f;
    }
}
