#pragma once

#include "snesrecomp/game/cpu.h"
#include "snesrecomp/game/generated_support.h"
#include "snesrecomp/game/trace.h"

#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
#define FZERO_ARM __attribute__((target("arm"), optimize("O2")))
#define FZERO_THUMB __attribute__((target("thumb"), optimize("O2")))
#else
#define FZERO_ARM
#define FZERO_THUMB
#endif

static inline unsigned word(const uint8 *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}

static inline void put(uint8 *p, unsigned v)
{
    p[0] = v;
    p[1] = v >> 8;
}

/* Only bypass a synchronous, unobserved native JSR. Check the live
 * return address too, since a tail transfer can reuse a caller's scope. */
static inline bool fzero_jsr(CpuState *cpu, unsigned math)
{
#if SNESRECOMP_TRACE || SNESRECOMP_TRACE_RECORDER || SNESRECOMP_WATCHDOG || \
    SNESRECOMP_COUNT_WATCHDOG_HEADERS || SNESRECOMP_BLOCK_TRACE_MODE != SNESRECOMP_BLOCK_TRACE_LATEST
    return false;
#endif
    const CpuReturnScope *scope = g_cpu_return_scope;
    const int top = g_recomp_stack_top;
    if (!cpu->ram || cpu->emulation || cpu->_flag_D || !cpu->host_return_valid ||
        !scope || scope->cpu != cpu || scope->entry_stack != cpu->S ||
        scope->frame_bytes != 2 || scope->adjusted_return ||
        top <= 0 || top >= kRuntimeRecompStackCapacity - 2 ||
        !g_cpu_entry_hrv[top - 1] || g_cpu_entry_s[top - 1] != cpu->S ||
        cpu->S < 3 || cpu->S > 0x1ffd || !sr_unobserved_wram(math)) return false;
    unsigned resume = (word(cpu->ram + cpu->S + 1) + 1u) & 0xffffu;
    return scope->continuation == (((unsigned)cpu->PB << 16) | resume);
}

bool fzero_driver(CpuState *cpu, unsigned math);
RecompReturn FZeroVelocity(CpuState *cpu);
