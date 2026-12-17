#include <stdio.h>
#include "tables.h"
#include <stdlib.h>
#include <string.h>
#include "snesrecomp/game/cpu.h"
#include "snesrecomp/game/runtime.h"
#include "snesrecomp/game/generated_support.h"
#include "snesrecomp/game/trace.h"
#include "snesrecomp/runner/events.h"
#include "snes/snes.h"
#include "snes/cart_map.h"
#include "runner/runner_state_internal.h"

/* The comparison harness inspects the same bus state as the runtime tests.
 * Nothing in the game adapter needs access to these internal definitions. */
#ifdef FZERO_CHECK_PROMOTED
#include "snesrecomp/game/promoted.h"
static unsigned pruned, promoted, changed_marker, changed_cache;
#endif
extern SrEventMask g_sr_runner_event_mask;
static Snes snes;
static Cart cart;
static uint8 rom[0x80000];
static int use_hle, allowed, hits;
typedef bool (*Guard)(CpuState *);
static bool predicate(CpuState *cpu, Guard guard)
{
    /* A grouped entry calls other guarded routines in its reference
     * execution. Always run those nested calls as generated code. */
    if (hits++) return false;
    allowed = guard(cpu);
    if (!allowed || !use_hle) return false;
    /* Probe the actual activation before allowing the fast path. */
    CpuState before = *cpu;
    CpuReturnScope *scope = g_cpu_return_scope;
    bool refused = true;
    cpu->_flag_D = 1;
    refused &= !guard(cpu);
    cpu->_flag_D = 0;
    cpu->emulation = 1;
    refused &= !guard(cpu);
    cpu->emulation = 0;
    cpu->D = 0x1f4f;
    refused &= !guard(cpu);
    cpu->D = before.D;
    g_cpu_return_scope = NULL;
    refused &= !guard(cpu);
    g_cpu_return_scope = scope;
    cpu->ram[cpu->S + 1] ^= 1;
    refused &= !guard(cpu);
    cpu->ram[cpu->S + 1] ^= 1;
    g_sr_runner_event_mask = SR_EVENT_MASK_REGISTER_ACCESS;
    refused &= !guard(cpu);
    g_sr_runner_event_mask = SR_EVENT_MASK_MEMORY_WRITE;
    refused &= !guard(cpu);
    g_sr_runner_event_mask = 0;
    if (!refused) {
        fputs("HLE guard accepted an unsafe call\n", stderr);
        exit(1);
    }
    return true;
}
#define CHECK_GUARD(name)                                                                          \
    extern bool FZero##name##Ready(CpuState *);                                                    \
    bool Test##name##Ready(CpuState *cpu)                                                          \
    {                                                                                              \
        return predicate(cpu, FZero##name##Ready);                                                 \
    }
CHECK_GUARD(Map)
CHECK_GUARD(Course)
CHECK_GUARD(Velocity)
CHECK_GUARD(Project)
CHECK_GUARD(Driver)
CHECK_GUARD(Accel)
CHECK_GUARD(Octant)
CHECK_GUARD(Field)
CHECK_GUARD(Opponent)
CHECK_GUARD(Height)
CHECK_GUARD(Hover)
CHECK_GUARD(Opponents)

/* Deterministic synthetic WRAM and LoROM. The lookup values and CPU
 * inputs come from this generator, independently of the replay. */
static uint32 seed = 1;
static uint32 next(void)
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
}
static uint8 initial[kSnesWramSize], reference[kSnesWramSize];
static void put(uint8 *p, unsigned v)
{
    p[0] = v;
    p[1] = v >> 8;
}

static void run(uint32 address, unsigned n)
{
    const DispatchEntry *route = NULL;
    for (unsigned i = 0; i < g_dispatch_table_count; ++i)
        if (g_dispatch_table[i].pc24 == address) route = g_dispatch_table + i;
    if (!route) abort();
    int vehicle = address < 0x010000 && address != 0x00a1e5;
    unsigned mx = vehicle ? (address == 0x00dbc4 || address == 0x00e7a8 ? 1 : 3) : n % 4;
    if (address == 0x009144) mx = n % 4;
    if (address == 0x00dadc) mx = n & 2 ? 1 : 3;
    SrRowCallSite site = {route, (address & 0xff0000) | 0x8000u | (mx >> 1) << 24 | (mx & 1) << 25};
    for (size_t i = 0; i < sizeof initial; ++i)
        initial[i] = next();
    cpu_state_init(&g_cpu, g_ram);
    g_cpu.emulation = 0;
    g_cpu.PB = address >> 16;
    g_cpu.DB = vehicle ? (n & 0xbf) : next();
    g_cpu.P = (next() & 0xc7) | (mx << 4);
    cpu_p_to_mirrors(&g_cpu);
    /* Some generated ALU operations only update the live mirrors. */
    if (n & 2) g_cpu.P ^= 0xc3;
    g_cpu.S = 0x1ff;
    g_cpu.A = next();
    g_cpu.X = next() & (g_cpu.x_flag ? 255 : 65535);
    g_cpu.Y = next() & (g_cpu.x_flag ? 255 : 65535);
    g_cpu.D = vehicle ? 0 : (n & 4) ? 0x1f4e : (n & 8) ? 0x233 : 0;
    uint8 *dp = initial + g_cpu.D;
    if (!vehicle) {
        put(dp + 0x16, next() & 31);
        put(dp + 0x18, next() & 511);
        switch ((n / 16) % 4) {
        case 1:
            put(dp + 0xb0, 0xffff);
            memset(initial + 0x15000, 255, 0x2000);
            break;
        case 2:
            for (unsigned i = 0; i < 0x2000; i += 2)
                put(initial + 0x15000 + i, 0x4000);
            for (unsigned i = 0; i < 32; i += 2)
                put(initial + 0x14000 + i, (address == 0x03939e ? 0x4a00 : 0x4b00) + i);
            break;
        case 3:
            put(dp + 0x12, 0xffff);
            put(dp + 0x14, 0xffff);
            put(dp + 0x16, 31);
            put(dp + 0x18, 511);
            break;
        }
    }
    if (vehicle && n % 3 == 0) g_cpu.X = 0;
    if (address == 0x0095e7) {
        dp[0x11] = n;
        if (!(n % 8)) put(dp + 0x0e, 0);
        if (n % 8 == 7) put(dp + 0x0e, 0xffff);
        rom[0x46d20 + dp[0x11]] = n < 256 ? 0 : 255;
        fzero_load_tables();
    }
    if (address == 0x00938d) {
        dp[0xcc0 + g_cpu.X] &= 31;
        dp[0xb10 + g_cpu.X] |= 128;
        dp[0xd51] &= 127;
        put(dp + 2, 65535);
        if (n & 1) {
            dp[0xb10 + g_cpu.X] &= 0xbf;
            dp[0xd51] &= 0xf7;
            dp[0x1d] = 2;
        }
    }
    if (address == 0x009589 && n % 4) {
        put(dp + 0xd20 + g_cpu.X, 0);
        dp[0xb10 + g_cpu.X] |= 1;
    }
    if (address == 0x0096f2 && !g_cpu.X) {
        dp[0xd51] &= ~0x28;
        if (n & 1) {
            put(dp + 8, 9);
            put(dp + 12, 0xfff7);
        }
    }
    if (address == 0x00e7a8) {
        if (n & 1) memcpy(dp + 0x24, dp + 0x28, 2);
        if (n & 2) memcpy(dp + 0x26, dp + 0x2a, 2);
        if (n % 8 == 0) {
            put(dp + 0x24, 0);
            put(dp + 0x26, 0x8000);
            put(dp + 0x28, 0x4000);
            put(dp + 0x2a, 0x4000);
        }
    }
    if (address == 0x00e85e && n % 2) dp[0x17] = 0;
    if (address == 0x00dbc4 && (n % 2)) {
        g_cpu.X = 2;
        put(dp + 0xb70, 0x300);
        put(dp + 0xb90, 0x200);
        put(dp + 0xb72, next() % 0x600);
        put(dp + 0xb92, next() % 0x400);
        dp[0x15] = dp[0x17] = 0;
    }
    if (address == 0x00dbc4 && (n % 8 == 2)) {
        /* Both signs of the half-period tie. */
        g_cpu.X = 2;
        put(dp + 0xb70, n & 8 ? 0x1000 : 0);
        put(dp + 0xb72, n & 8 ? 0 : 0x1000);
        put(dp + 0xb90, n & 16 ? 0x800 : 0);
        put(dp + 0xb92, n & 16 ? 0 : 0x800);
    }
    if (address == 0x0091bc || address == 0x009b4f || address == 0x009d42) {
        if (!g_cpu.X) g_cpu.X = 2;
        uint8 *car = dp + g_cpu.X;
        if (address == 0x009b4f) {
            car[0xd51] &= 127;
            dp[0xdc8] |= 32;
            if (n % 4 == 0) car[0xd90] = 0;
            if (n % 4 == 1) car[0xb21] = 0;
        }
        if (address == 0x009d42) {
            car[0xb00] &= ~0x10;
            car[0xbc1] &= 127;
        }
    }
    if (address == 0x00dadc && (n & 1)) {
        put(dp + 0xb70, 0x300);
        put(dp + 0xb90, 0x200);
        for (unsigned x = 2; x <= 10; x += 2) {
            dp[0xb00 + x] |= 128;
            put(dp + 0xb70 + x, 0x300 + next() % 512 - 256);
            put(dp + 0xb90 + x, 0x200 + next() % 512 - 256);
        }
    }
    if (address == 0x009144) {
        dp[0xb00] = 0;
        dp[0xdc8] = 20;
        for (unsigned x = 2; x <= 10; x += 2) {
            uint8 *car = dp + x;
            car[0xb00] = 0x80;
            car[0xd50] &= 0xc3;
            car[0xd51] &= 15;
            car[0xcc0] &= 3;
            put(car + 0xc20, 0);
            if (n & 1) car[0xd20] = 0;
            if (n & 2) car[0xb10] |= 0x80;
            if (n & 16) {
                car[0xd20] = 0;
                car[0xb10] = 0x20 | (car[0xb10] & 31);
            }
            if (n & 4) put(car + 0xb20, next() & 0x7ff);
            if (n & 8) {
                put(car + 0xb20, 0);
                car[0xb10] = 0;
                car[0xb71] = dp[0xae] & 31;
                car[0xb91] = dp[0xaf] & 15;
                dp[0xae] &= 31;
                dp[0xaf] &= 15;
            }
        }
        if (n & 16) dp[0xb04] = 0x90;
        if (n & 32) dp[0xb0a] = 0;
        if (n & 64) {
            /* Continue in the middle of the field at a spin. */
            put(dp + 0xc26, n & 1 ? 0x100 : 0xff00);
        }
        if (n & 128) {
            /* Run through normal player control after the native prefix. */
            dp[0xb00] = 0x80;
            dp[0xd50] = dp[0xd51] = dp[0xcc0] = 0;
            dp[0xc3] = dp[0xee6] = 1;
            dp[0xd20] = 0;
            dp[0xb10] = 0x80;
            put(dp + 0xc20, 0);
        }
        if (n >= 512) {
            /* Only slot 10 brakes. Sweep every 8-bit ROM index twice,
             * including the carry out of ASL and both ends of each bin. */
            for (unsigned x = 0; x < 10; x += 2) dp[0xb00 + x] = 0;
            dp[0xb0a] = 0x80;
            dp[0xd2a] = 0;
            dp[0xb1a] = 0x20 | (n & 31);
            put(dp + 0xb2a, ((n - 512) << 7) | (n & 256 ? 127 : 0));
        }
    }
#ifdef FZERO_CHECK_PROMOTED
    /* Preserve the random input sequence even for omitted widths. */
    if (!route->variant[mx]) {
        ++pruned;
        return;
    }
    memset(g_sr_promoted_counts, 0, sizeof g_sr_promoted_counts);
    uint8 raw_status = 0;
#endif
    unsigned latch = 0, product = 0, block = 0;
    uint64_t cycles = 0;
    CpuState original = g_cpu, expected;
    for (use_hle = 0; use_hle <= 1; ++use_hle) {
        memcpy(g_ram, initial, sizeof initial);
        g_cpu = original;
        hits = allowed = 0;
        snes.multiplyA = 0x37;
        snes.multiplyResult = 0x1234;
        g_main_cpu_cycles_estimate = 0;
        g_sr_current_guest_block = 0;
        int result = sr_call_row(&g_cpu, g_cpu.S, "check", &site);
        if (result != -1 || !allowed || hits < 1 || g_recomp_stack_top || g_cpu_return_scope ||
            (use_hle && address != 0x009144 && hits != 1)) {
            fprintf(stderr, "%06x case %u call %d allow %d hits %d top %d\n", address, n, result,
                    allowed, hits, g_recomp_stack_top);
            exit(1);
        }
#ifdef FZERO_CHECK_PROMOTED
        /* Promoted exits can leave P cached until consumed and mark the
         * return instruction instead of the start of its block. Record
         * both diagnostics separately and compare all live flags. The
         * ordinary-code test compares both raw fields exactly. */
        if (!use_hle) {
            raw_status = g_cpu.P;
            for (unsigned i = 0; i < SNESRECOMP_PROMOTED_COUNTS; ++i)
                if (g_sr_promoted_counts[i].count && g_sr_promoted_counts[i].key == (address | mx << 24))
                    ++promoted;
        } else {
            changed_cache += raw_status != g_cpu.P;
            changed_marker += block != g_sr_current_guest_block;
        }
        cpu_mirrors_to_p(&g_cpu);
#endif
        if (!use_hle) {
            memcpy(reference, g_ram, sizeof reference);
            expected = g_cpu;
            latch = snes.multiplyA;
            product = snes.multiplyResult;
            cycles = g_main_cpu_cycles_estimate;
            block = g_sr_current_guest_block;
        } else if (latch != snes.multiplyA || product != snes.multiplyResult ||
                   cycles != g_main_cpu_cycles_estimate ||
#ifndef FZERO_CHECK_PROMOTED
                   block != g_sr_current_guest_block ||
#endif
                   memcmp(reference, g_ram, sizeof reference) ||
                   memcmp(&expected, &g_cpu, sizeof expected)) {
            fprintf(stderr, "%06x case %u\n", address, n);
            fprintf(stderr, "mult %02x %04x != %02x %04x cycles %u != %u block %06x != %06x\n",
                    latch, product, snes.multiplyA, snes.multiplyResult, (unsigned)cycles,
                    (unsigned)g_main_cpu_cycles_estimate, block, g_sr_current_guest_block);
            for (unsigned i = 0; i < sizeof expected; ++i)
                if (((uint8 *)&expected)[i] != ((uint8 *)&g_cpu)[i])
                    fprintf(stderr, "cpu +%u %02x != %02x\n", i, ((uint8 *)&expected)[i],
                            ((uint8 *)&g_cpu)[i]);
            for (unsigned i = 0; i < sizeof reference; ++i)
                if (reference[i] != g_ram[i]) {
                    fprintf(stderr, "ram +%05x %02x != %02x\n", i, reference[i], g_ram[i]);
                    break;
                }
            exit(1);
        }
    }
}
int main(void)
{
    for (unsigned i = 0; i < sizeof rom; ++i)
        rom[i] = next();
    g_snes = &snes;
    g_rom = rom;
    fzero_load_tables();
    snes.cart = &cart;
    cart.type = SR_CART_MAPPING_LOROM;
    cart.romSize = sizeof rom;
    const uint32 entries[] = {
        0x00938d, 0x009503, 0x009589, 0x0096f2, 0x009753, 0x00de57, 0x00e7a8, 0x00e85e, 0x0095e7,

        0x009144, 0x0091bc, 0x009b4f, 0x009d42, 0x00dadc, 0x00dbc4, 0x00a1e5, 0x03939e, 0x039417,
    };
    unsigned comparisons = 0;
    for (unsigned i = 0; i < 512; ++i) {
        for (unsigned j = 0; j < sizeof entries / sizeof *entries; ++j) {
            run(entries[j], i);
            ++comparisons;
        }
    }
    for (unsigned i = 512; i < 1024; ++i) {
        run(0x009144, i);
        ++comparisons;
    }
#ifdef FZERO_CHECK_PROMOTED
    if (!promoted) {
        fputs("No promoted routine entered by the host comparisons\n", stderr);
        return 1;
    }
    printf("PASS  %u cartridge-source checks, %u entered promoted code, %u pruned width cases skipped\n",
           comparisons - pruned, promoted, pruned);
    printf("      Differences in diagnostic block PC: %u, cached P before packing: %u\n",
           changed_marker, changed_cache);
#else
    printf("PASS  %u ordinary course and vehicle comparisons with guard checks\n", comparisons);
#endif
    return 0;
}
