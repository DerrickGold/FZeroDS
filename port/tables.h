#pragma once

#include "snesrecomp/game/cpu.h"

/* Exact input spans of the native routines for the unmodified US ROM.
 * These are bytes, so odd-address word lookups are safe on ARM9. */
typedef struct {
    uint8 direction[0x173];  /* $00:E846 through $E8B9 + 255 */
    uint8 acceleration[0x15f]; /* $02:CA37 and $02:CA96 + 8-bit index */
    uint8 rotation[0x2e0];   /* $08:EC00 through $EDE0 + 255 */
    uint8 depth[0x392];      /* $09:EC00 through $ED00 + $291 */
} FZeroTables;

extern FZeroTables fzero_tables;
void fzero_load_tables(void);

static inline uint8 direction_byte(CpuState *cpu, unsigned address)
{
    /* A caller may select a different ROM bank. */
    if ((cpu->DB & 15) != 0) return cpu_read8(cpu, cpu->DB, address);
    return fzero_tables.direction[address - 0xe846];
}
