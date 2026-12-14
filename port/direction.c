/* US revision 0. Opponent steering and relative direction tests. */
#include "hle.h"
#include "tables.h"

static inline RecompReturn result8(CpuState *cpu, uint8 a, uint32 pc)
{
    cpu->A = (cpu->A & 0xff00) | a;
    cpu->_flag_N = a >> 7;
    cpu->_flag_Z = a == 0;
    cpu_mirrors_to_p(cpu);
    cpu_trace_block(cpu, pc);
    return RECOMP_RETURN_NORMAL;
}

/* $DE57. The two sides use slightly different turn dead zones. */
FZERO_THUMB RecompReturn FZeroSteer(CpuState *cpu)
{
    uint8 *car = cpu->ram + cpu->X;
    if (car[0xb00] & 0x20) {
        car[0xb10] = 0x30;
        return result8(cpu, 0x30, 0x00de60);
    }
    unsigned target = car[0x1190], current = car[0xbd1];
    uint8 diff = target - current;
    bool overflow = ((target ^ current) & (target ^ diff) & 0x80) != 0;
    unsigned control = car[0xb10] & 0xfc;
    if (target >= current) {
        if (diff >= 2 && diff < 0xbe) control |= diff < 0x60 ? 1 : 2;
    } else if (diff >= 0x42 && diff < 0xfe) {
        control |= diff < 0xa0 ? 1 : 2;
    }
    bool accelerate = word(car + 0x1e00) >= word(car + 0xb20);
    cpu->_flag_C = accelerate;
    car[0xb10] = accelerate ? (control & 0xcf) | 0x80 : (control & 0x7f) | 0x20;
    /* Match both forms of status in the compact path. SEP packed V,
     * SEC packed C and the last LDA packed N/Z. The intervening SBC,
     * CMP and final AND/ORA only changed the live mirrors. */
    result8(cpu, car[0xb10], accelerate ? 0x00dead : 0x00dec0);
    cpu->P = (cpu->P & ~0x82) | (control & 0x80) | (control == 0 ? 2 : 0) | CPU_P_C;
    cpu->_flag_V = overflow;
    return RECOMP_RETURN_NORMAL;
}

bool FZeroOctantReady(CpuState *cpu)
{
    return !cpu->m_flag && fzero_driver(cpu, 0);
}

static inline unsigned distance(CpuState *cpu, unsigned a, unsigned b)
{
    uint16 d = a - b;
    cpu->_flag_V = ((a ^ b) & (a ^ d) & 0x8000) != 0;
    if (a < b) {
        put(cpu->ram + cpu->S - 1, d);  /* PHA before taking absolute value */
        return b - a;
    }
    return d;
}

/* $E7A8. Classify a vector, keeping the axis and diagonal cases separate.
 * The low byte is the octant. The high byte selects the axis mask table. */
FZERO_THUMB RecompReturn FZeroOctant(CpuState *cpu)
{
    uint8 *r = cpu->ram;
    unsigned x = word(r + 0x24), y = word(r + 0x26);
    unsigned x0 = word(r + 0x28), y0 = word(r + 0x2a);
    unsigned sector = (x < x0) | ((y < y0) << 1);
    unsigned hi = 0;
    if (y == y0) {
        cpu->_flag_V = ((x ^ x0) & (x ^ (x - x0)) & 0x8000) != 0;
        if (x == x0) {
            put(r + 0x16, 0);
            cpu->A = 0;
            cpu->m_flag = cpu->_flag_C = 1;
            return result8(cpu, 0, 0x00e844);
        }
        hi = x < x0 ? 0x87 : 0x85;
        cpu->A = hi << 8;
    } else {
        unsigned dy = distance(cpu, y, y0);
        put(r + 0x12, dy);
        unsigned dx = distance(cpu, x, x0);
        cpu->A = 0;
        if (!dx) {
            hi = 0x84 | sector;
        } else {
            put(r + 0x10, dx);
            cpu->_flag_V = ((dx ^ dy) & (dx ^ (dx - dy)) & 0x8000) != 0;
            if (dx == dy) {
                hi = 0x80 | sector;
            } else if (dx > dy) {
                put(r + 0x14, dx - dy);
                put(r + 0x1a, dy);
                sector |= 4;
            } else {
                put(r + 0x14, dy - dx);
                put(r + 0x1a, dx);
                cpu->A = dx;
            }
        }
    }
    r[0x16] = sector;
    r[0x17] = hi;
    cpu->m_flag = 1;
    cpu->Y = r[0x2c];
    unsigned mask = direction_byte(cpu, hi ? 0xe846 + (hi & 127) : 0xe84e + sector);
    mask &= direction_byte(cpu, (hi ? 0xe84e : 0xe856) + cpu->Y);
    cpu->_flag_C = mask != 0;
    result8(cpu, mask, mask ? 0x00e844 : 0x00e835);
    /* The compact AND updates the mirrors only. Packed N/Z still
     * describe the LDY that selected the second table entry. */
    cpu->P = (cpu->P & ~0x82) | (cpu->Y & 0x80) | (cpu->Y == 0 ? 2 : 0);
    return RECOMP_RETURN_NORMAL;
}

/* $E85E. The original subtracts the shorter component up to three
 * times to choose one of three angular buckets within an octant. */
FZERO_THUMB RecompReturn FZeroDirection(CpuState *cpu)
{
    uint8 *r = cpu->ram;
    unsigned table, packed = cpu->P;
    if (r[0x17]) {
        cpu->Y = r[0x17] & 3;
        table = (r[0x17] & 4) ? 0xe8b1 : 0xe8b5;
    } else {
        unsigned delta = word(r + 0x14), short_side = word(r + 0x1a);
        unsigned bucket = delta < short_side ? 2 : delta < 3 * short_side ? 1 : 0;
        /* SEP samples V from the final 16-bit subtraction. The later CLC
         * clears packed C and the two ADCs only update the live mirrors. */
        unsigned last = delta < short_side ? delta :
                        delta < 2 * short_side ? delta - short_side : delta - 2 * short_side;
        packed = ((last ^ short_side) & (last ^ (last - short_side)) & 0x8000) ? CPU_P_V : 0;
        put(r + 0x18, bucket);
        unsigned triple = (r[0x16] & 127) * 2 + r[0x16];
        unsigned index = (triple & 255) + (triple >> 8) + bucket;
        cpu->_flag_C = index >> 8;
        cpu->_flag_V = (~(triple ^ bucket) & (triple ^ index) & 0x80) != 0;
        cpu->A = bucket ? 0 : (uint16)(delta - 3 * short_side);
        cpu->Y = r[0x16] = index;
        table = 0xe8b9;
    }
    r[0x1c] = direction_byte(cpu, table + cpu->Y);
    result8(cpu, r[0x1c], 0x00e8ae);
    unsigned cv = CPU_P_C | CPU_P_V;
    cpu->P = (cpu->P & ~cv) | (packed & cv);
    return RECOMP_RETURN_NORMAL;
}
