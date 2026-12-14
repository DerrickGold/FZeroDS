/* F-Zero (North America, revision 0). The DS host owns presentation,
 * input and audio. This file owns only the cartridge's execution schedule. */
#include <stdio.h>
#include <stdlib.h>

#include "snesds.h"
#include "snesds_shared.h"
#include "snesds_replay.h"
#include "snesrecomp/game/bootstrap.h"
#include "snesrecomp/game/cpu.h"
#include "snesrecomp/game/generated_support.h"
#include "snesrecomp/game/runtime.h"
#include "snesrecomp/game_runtime.h"
#include "snesrecomp/runner.h"
#include "snesrecomp/platform_hooks.h"
#include "funcs.h"
#include "rom_hash.h"
#include "save.h"
#include "tables.h"
#include <fat.h>

static const SnesRunnerApi *api;
static void *game_sp, *host_sp;
static char path[kSnesDsLaunchPathCapacity];
#ifdef SNESDS_REPLAY_CHECKPOINT
static SnesDsReplay replay;
#else
static bool saving;
#endif
extern bool g_fail;

enum { kWait = 0x803a, kNmi = 0x80d9, kIrq = 0x8601 };

/* Stable counters for the headless smoke test, including the failed edge. */
volatile struct {
    uint32_t nmi, irq, failure, source, target;
} g_fzero;

#include "upload.h"

static _Noreturn void fail(unsigned reason)
{
    g_fzero.failure = reason;
    printf("FZ error %u, %06lx -> %06lx\n", reason,
           (unsigned long)g_fzero.source, (unsigned long)g_fzero.target);
    abort();
}

static void observe(void *context, SrRunnerHandle *runner, const SrRunnerEvent *event)
{
    if (event->type != SR_EVENT_ERROR) return;
    g_fzero.source = event->source_pc24;
    g_fzero.target = event->pc24;
    fail(1);
}

static void reset(void)
{
    CpuReturnScope scope;
    cpu_reset_scope_begin(&scope, &g_cpu);
    RecompReturn result = I_RESET_M1X1(&g_cpu);
    if (result == RECOMP_RETURN_TAILCALL)
        cpu_dispatch_pc_from(&g_cpu, g_tailcall_pc24, g_tailcall_miss_s, g_tailcall_src24);
    cpu_return_scope_end(&scope);
    fail(2);  /* The reset loop never returns. */
}

static void suspend(void *unused)
{
    SnesDs_CoroutineSwitch(&game_sp, host_sp);
}

/* The main loop clears $40 and polls it until NMI decrements it at $80EF.
 * Only yield at that exact wait. All other polls retain their guest behavior. */
static void wait_for_frame(CpuState *cpu, uint32_t pc, uint32_t address, uint32_t width)
{
    if (pc != kWait || address != 0x40 || width != 1) return;
    if (cpu != &g_cpu || cpu->emulation || g_fail) fail(3);
    cpu_yield_execution(suspend, NULL);
}

static void interrupt(uint32_t vector)
{
    /* Both vectors interrupt the same suspended mainline. RTI restores P,
     * and the generated handlers preserve the registers they use. */
    cpu_mirrors_to_p(&g_cpu);
    const uint16_t stack = g_cpu.S;
    const uint8_t bank = g_cpu.PB;
    const unsigned hint = g_cpu.host_return_valid;
    cpu_push_interrupt_frame(&g_cpu);
    cpu_write16(&g_cpu, 0, (uint16_t)(g_cpu.S + 2), kWait);
    g_cpu.PB = 0;
    g_cpu.host_return_valid = 0;
    g_cpu.P = (g_cpu.P | CPU_P_I) & ~CPU_P_D;
    cpu_p_to_mirrors(&g_cpu);
    RecompReturn result = cpu_dispatch_pc_from(&g_cpu, vector, stack, kWait);
    g_cpu.PB = bank;
    g_cpu.host_return_valid = hint;
    cpu_mirrors_to_p(&g_cpu);
    if (result != RECOMP_RETURN_NORMAL || g_cpu.S != stack || g_fail) fail(4);
}

static void run_frame(void)
{
    SnesDs_CoroutineSwitch(&host_sp, game_sp);
    if (RtlGameFrameBegin() < 0) fail(5);
    int flags = RtlGameFrameComplete(RTL_GAME_FRAME_DISPATCH_NMI_IF_ENABLED);
    if (flags < 0 || !(flags & RTL_GAME_FRAME_NMI_ENTERED)) fail(6);
    interrupt(kNmi);
    ++g_fzero.nmi;
}

static void raster(void *context, uint32_t line)
{
    if (!g_cpu._flag_I) {
        interrupt(kIrq);
        ++g_fzero.irq;
    }
}

static void draw_frame(void)
{
    SrRunnerHandle *runner = RtlGameRunner();
    SrGenerationSnapshot gen = { .struct_size = SR_GENERATION_SNAPSHOT_V2_SIZE };
    const SrPpuFramePolicy policy = { .struct_size = SR_PPU_FRAME_POLICY_V2_SIZE };
    if (api->query_generations(runner, &gen) != SR_RESULT_OK ||
        RtlGameApplyPpuFramePolicy(&policy) != SR_RESULT_OK) fail(7);

    const SrPpuScanoutRequest request = {
        .struct_size = SR_PPU_SCANOUT_REQUEST_V2_SIZE,
        .lifetime_generation = gen.lifetime_generation,
        .irq_callback = raster,
    };
    SrPpuScanoutResult result = { .struct_size = SR_PPU_SCANOUT_RESULT_V2_SIZE };
    if (api->run_ppu_scanout(runner, &request, &result) != SR_RESULT_OK) fail(8);
}

static bool boot(void)
{
    api = sr_runner_get_api(SR_RUNNER_ABI_VERSION);
    if (!api) return false;
#if SNESRECOMP_ROM_PAGING && SNESDS_STOCK_RAM
    /* The verified US cartridge fits the two existing cache reservations.
     * Warm them in file order so sprite DMA cannot stall on a first read.
     * Smaller layouts retain on-demand paging. */
    enum { cartridge_size = 512u * 1024u };
    if (SNESDS_STOCK_ROM_CACHE_SIZE + SNESDS_STOCK_ROM_CACHE2_SIZE >= cartridge_size) {
        for (unsigned offset = 0; offset < cartridge_size; offset += SNESDS_ROM_PAGE_BYTES)
            (void)sr_platform_rom_read8(offset);
    }
#endif
    fzero_load_tables();
    RtlReset(1);
    cpu_state_init(&g_cpu, g_ram);
    const SrEventSubscription events = {
        .struct_size = SR_EVENT_SUBSCRIPTION_V2_SIZE,
        .event_mask = SR_EVENT_MASK_ERROR,
        .callback = observe,
    };
    uint64_t token;
    if (api->subscribe_events(RtlGameRunner(), &events, &token) != SR_RESULT_OK) return false;
#ifdef SNESDS_REPLAY_CHECKPOINT
    SnesDs_ReplayOpen(&replay, "nitro:/replay.rec", SNESDS_REPLAY_DENSE);
#else
    saving = g_sram && g_sram_size == kSaveBytes && fatInit(2, false) &&
             save_open(path[0] ? path : NULL, g_sram);
    if (!saving) printf("SRAM saves unavailable\n");
#endif
    game_sp = SnesDs_CoroutinePrepare((void *)SNESDS_STOCK_GAME_STACK_ADDR,
                                      SNESDS_STOCK_GAME_STACK_SIZE, reset);
    return game_sp != NULL;
}

#ifdef SNESDS_REPLAY_CHECKPOINT
static uint32_t pad(uint32_t live, uint32_t frame)
{
    return SnesDs_ReplayPad(&replay, frame, live);
}

#else
static void flush_save(void)
{
    if (saving && !save_tick(g_sram)) {
        saving = false;
        printf("SRAM save failed\n");
    }
}
#endif

static const RtlGameIdentity identity = {
    .struct_size = RTL_GAME_IDENTITY_V1_SIZE,
    .game_id = "fzero",
    .display_name = "F-Zero",
    .save_name_prefix = "fzero",
};
static const RtlGameExecutionApi execution = {
    .struct_size = RTL_GAME_EXECUTION_API_V4_SIZE,
    .run_frame = run_frame,
    .draw_ppu_frame = draw_frame,
    .poll_wait = wait_for_frame,
};
static const RtlGameModule module = {
    .abi_version = RTL_GAME_MODULE_ABI_VERSION,
    .struct_size = RTL_GAME_MODULE_V2_SIZE,
    .capabilities = RTL_GAME_MODULE_CAP_IDENTITY | RTL_GAME_MODULE_CAP_EXECUTION,
    .identity = &identity,
    .execution = &execution,
};

int main(int argc, char **argv)
{
    static SnesDsGame game = {
#if SNESDS_M7_CAPTURE_AB
        .title = "FZ M7+AB",
#elif SNESDS_M7_CAPTURE && !SNESDS_VIDEO_M7_KEEP_PRIORITY
        .title = "FZ M7+P9C",
#elif SNESDS_M7_CAPTURE
        .title = "FZ M7+CAP",
#elif !SNESDS_VIDEO_M7_KEEP_PRIORITY
        .title = "FZ M7+P9",
#elif SNESDS_VIDEO_M7_STEP_DMA
        .title = "FZ M7+BRR",
#elif SNESDS_ARM7_LOCAL_IRQ && SNESDS_VIDEO_M7_AUTO_STEP && SNESDS_VIDEO_M7_VRAM_G
        .title = "FZ M7+VRG",
#elif SNESDS_ARM7_LOCAL_IRQ && SNESDS_VIDEO_M7_AUTO_STEP
        .title = "FZ M7+IRQ",
#else
        .title = "F-Zero DS",
#endif
        .module = &module,
        .boot = boot,
        .crop_top = 16,
#ifdef SNESDS_REPLAY_CHECKPOINT
        .pad = pad,
#else
        .frame_end = flush_save,
#endif
        .spc_live_ports = true,
#if SNESRECOMP_APU_IPL_BYTES
        .spc_packet_wait = upload,
#endif
        .external_rom = "fat:/f-zero.sfc",
        .external_rom_sha256 = FZERO_ROM_SHA256,
    };
    if (argc > 0 && SnesDs_ResolveLaunchPath(argv[0], path, sizeof path))
        game.launch_path = path;
    return SnesDs_Run(&game);
}
