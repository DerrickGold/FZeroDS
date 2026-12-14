#pragma once
#if SNESRECOMP_APU_IPL_BYTES
#include "snesrecomp/apu_packets.h"
#include "snesrecomp/platform_hooks.h"

/* The reset uploader waits at $F82E with the previous token in A.low and
 * the next payload byte in A.high. $F878 reads [$00],Y and advances Y,
 * moving to the next LoROM bank on wrap. Stop short of both a wrap and
 * the last byte. The generated code owns block headers and all other I/O. */
static bool upload(CpuState *cpu, uint32_t pc, uint16_t address, uint8_t width)
{
    if (pc != 0xf82e || address != 0x2140 || width != 1 || cpu != &g_cpu ||
        g_fzero.nmi || cpu->PB != 0 || cpu->D != 0 || cpu->emulation ||
        !cpu->m_flag || cpu->x_flag || !cpu->_flag_I ||
        cpu->Y < 0x8000 || cpu->X < 3 || cpu->ram[0] || cpu->ram[1])
        return false;
    const uint8_t bank = cpu->ram[2];
    if (bank != 1 && bank != 2) return false;
    unsigned count = cpu->X - 1u;
    if (count > 0xffffu - cpu->Y) count = 0xffffu - cpu->Y;
    if (count > SR_APU_PACKET_WORDS) count = SR_APU_PACKET_WORDS;
    if (count < 2) return false;

    uint16_t bytes[SR_APU_PACKET_WORDS + 1];
    bytes[0] = cpu->A >> 8;
    for (unsigned i = 0; i < count; ++i)
        bytes[i + 1] = cpu_read8(cpu, bank, (uint16_t)(cpu->Y + i));

    SrApuPacketReply reply;
    if (!RtlApuTransferIplBytes((uint8_t)cpu->A, bytes, count, &reply)) return false;
    if (reply.count) {
        const uint8_t token = (uint8_t)(cpu->A + reply.count);
        cpu->A = (uint16_t)(bytes[reply.count] << 8 | token);
        cpu->Y += reply.count;
        cpu->X -= reply.count;
        /* Last successful CMP set carry. XBA set N/Z from the token. */
        cpu->_flag_C = 1;
        cpu->_flag_N = token >> 7;
        cpu->_flag_Z = token == 0;
    }
    if (reply.tail_polls) {
        const uint8_t token = (uint8_t)cpu->A;
        cpu->_flag_C = token >= reply.last_reply;
        cpu->_flag_Z = token == reply.last_reply;
        cpu->_flag_N = (uint8_t)(token - reply.last_reply) >> 7;
    }
    cpu_mirrors_to_p(cpu);
    return true;
}
#endif
