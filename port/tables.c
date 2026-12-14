#include "tables.h"
#include "snesrecomp/game/runtime.h"
#include "snesrecomp/platform_hooks.h"
#include <string.h>

FZeroTables fzero_tables;

/* Copy directly from the cartridge's LoROM payload. The host comparison
 * uses the flat image. The DS port uses the normal paged reader. */
static void load(unsigned offset, uint8 *dest, unsigned size)
{
#if SNESRECOMP_ROM_PAGING
    sr_platform_rom_copy(offset, dest, size);
#else
    memcpy(dest, g_rom + offset, size);
#endif
}

void fzero_load_tables(void)
{
    load(0x06846, fzero_tables.direction, sizeof fzero_tables.direction);
    load(0x14a37, fzero_tables.acceleration, sizeof fzero_tables.acceleration);
    load(0x46c00, fzero_tables.rotation, sizeof fzero_tables.rotation);
    load(0x4ec00, fzero_tables.depth, sizeof fzero_tables.depth);
}
