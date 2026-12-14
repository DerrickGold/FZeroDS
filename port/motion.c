/* US revision 0. Fixed-point motion and view transforms. Inputs come from the
 * game's immutable rotation and projection tables. Keep the scratch words, stack
 * residue, final multiplier latches and timing visible to the caller. */
#include "hle.h"
#include "tables.h"

bool FZeroVelocityReady(CpuState *cpu)
{
    return cpu->m_flag && fzero_driver(cpu, 1);
}

bool FZeroProjectReady(CpuState *cpu)
{
    return !cpu->m_flag && fzero_driver(cpu, 1);
}

static inline void store32(uint8 *p, unsigned value)
{
    put(p, value);
    put(p + 2, value >> 16);
}

/* $95E7. Resolve speed into two signed components. For the second
 * component the sign flag also selects which arithmetic flags survive. */
FZERO_THUMB RecompReturn FZeroVelocity(CpuState *cpu)
{
    uint8 *r = cpu->ram;
    unsigned angle = r[0x11], speed = word(r + 0x0e);
    r[cpu->S] = cpu->X;
    unsigned cosine = fzero_tables.rotation[angle];
    unsigned dx = speed * cosine * 2;
    if (fzero_tables.rotation[0xf0 + angle]) dx = 0u - dx;
    store32(r + 6, dx);

    unsigned sine = fzero_tables.rotation[0x30 + angle];
    unsigned dy = speed * sine * 2;
    unsigned high_product = (speed >> 8) * sine;
    sr_commit_multiply(sine, high_product, 10);
    unsigned sign = fzero_tables.rotation[0x120 + angle];
    if (!sign) {
        dy = 0u - dy;
        cpu->A = dy >> 16;
        cpu->_flag_C = dy == 0;
        cpu->_flag_V = 0;
    } else {
        /* The last ROL of the positive magnitude cannot carry out.
         * V is from adding the high byte of the first partial product. */
        cpu->A = sign;
        cpu->_flag_C = 0;
        cpu->_flag_V = high_product < 0x8000 && (dy >> 9) >= 0x8000;
    }
    store32(r + 10, dy);
    cpu->Y = speed >> 8;
    cpu->_flag_N = cpu->X >> 7;
    cpu->_flag_Z = cpu->X == 0;
    cpu_mirrors_to_p(cpu);
    cpu_trace_block(cpu, 0x00966e);
    return RECOMP_RETURN_NORMAL;
}

/* The two half-period ties have opposite signs. Use the original unsigned
 * borrow and compare tests even for coordinates outside the normal range. */
static inline uint16 delta(unsigned value, unsigned origin, unsigned period, uint8 *sign)
{
    unsigned d = (uint16)(value - origin);
    *sign = 0;
    if (value < origin) {
        if (d < 0x10000u - period / 2) return d + period;
    } else {
        if (d < period / 2) return d;
        d -= period;
    }
    *sign = 255;
    return 0u - d;
}

static inline uint16 product(unsigned value, unsigned scale, unsigned negative)
{
    unsigned magnitude = (value * scale) >> 7;
    return negative ? 0u - magnitude : magnitude;
}

/* Store the swapped, shifted low partial product and the byte added
 * to the high partial product by the original multiply sequence. */
static inline void partial(uint8 *r, unsigned value, unsigned scale, unsigned shifts)
{
    unsigned low = (value & 255) * scale;
    put(r + 8, ((low << 8) | (low >> 8)) << shifts);
    put(r + 10, low >> 8);
}

static inline RecompReturn clip(CpuState *cpu, unsigned a, unsigned bias,
                                unsigned limit, unsigned outside, uint32 pc)
{
    /* ADC #bias followed by CMP #limit. SEP or CLC overrides CMP carry. */
    uint16 sum = a + bias;
    uint16 diff = sum - limit;
    cpu->A = sum;
    cpu->_flag_C = outside;
    cpu->_flag_N = diff >> 15;
    cpu->_flag_Z = diff == 0;
    cpu->_flag_V = !(a & 0x8000) && (sum & 0x8000);
    cpu_mirrors_to_p(cpu);
    cpu_trace_block(cpu, pc);
    return RECOMP_RETURN_NORMAL;
}

/* $DBC4, including the four calls to $DCD9/$DCE3. Coordinates wrap
 * independently, rotate, then optionally go through the depth tables. */
FZERO_THUMB RecompReturn FZeroProject(CpuState *cpu)
{
    uint8 *r = cpu->ram;
    unsigned x = cpu->X;
    unsigned dx = delta(word(r + 0xb70 + x), word(r + 0xb70), 0x2000, r + 0x26);
    unsigned dy = delta(word(r + 0xb90 + x), word(r + 0xb90), 0x1000, r + 0x28);
    unsigned sx = r[0x26], sy = r[0x28];
    unsigned c = r[0x14], s = r[0x16];
    uint16 lateral = product(dx, s, sx ^ r[0x17]) - product(dy, c, sy ^ r[0x15]);
    uint16 first = product(dx, c, sx ^ r[0x15]);
    uint16 depth = first + product(dy, s, sy ^ r[0x17]);
    put(r + 0x2a, dx);
    put(r + 0x2c, dy);
    put(r + 0x2e, lateral);
    put(r + 0x30, first);
    put(r + 0x1170 + x, lateral);
    put(r + 0x1180 + x, depth);
    r[cpu->S] = x;                  /* PHX */
    put(r + cpu->S - 2, 0xdc4c);    /* final nested JSR */
    put(r, dy);
    r[2] = sy;

    unsigned index = (uint16)(depth + 0x27f);
    if (index >= 0x292) {
        put(r + 4, word(r + 0x16));
        partial(r, dy, s, 1);
        cpu->Y = sy ^ r[0x17];
        sr_commit_multiply(s, (dy >> 8) * s, 20);
        return clip(cpu, depth, 0x27f, 0x292, 1, 0x00dc5f);
    }
    unsigned z = fzero_tables.depth[0x100 + index];
    put(r + 0x2c, z);
    cpu->X = 255 - z;
    unsigned scale = word(fzero_tables.depth + cpu->X);
    put(r + 4, scale);
    unsigned neg = lateral >> 15;
    unsigned magnitude = neg ? (uint16)(0u - lateral) : lateral;
    put(r, magnitude);
    cpu->Y = r[2] = neg ? 255 : 0;
    scale &= 255;
    partial(r, magnitude, scale, 2);
    sr_commit_multiply(magnitude >> 8, (magnitude >> 8) * scale, 26);
    unsigned projected = (magnitude * scale) >> 6;
    if (neg) projected = 0u - projected;
    uint16 screen = projected + 128;
    unsigned outside = screen >= 0x120 && screen < 0xffe0;
    if (!outside) put(r + 0x2a, screen);
    return clip(cpu, projected, 128, screen >= 0xffe0 ? 0xffe0 : 0x120,
                outside, outside ? 0x00dcd0 : 0x00dcd3);
}

/* $DADC always selects 8-bit indices before using the five car slots. */
bool FZeroFieldReady(CpuState *cpu)
{
    return fzero_driver(cpu, 1);
}

/* $D952. Off-screen cars use the squared distance in eighths of a unit.
 * Each successful square touches two multiplier bytes and one word.
 * Preserve the last stack writes even if a coordinate overflows early. */
static inline unsigned distance_key(CpuState *cpu, uint8 *car)
{
    uint8 *r = cpu->ram;
    unsigned sum = 0;
    put(r + cpu->S - 2, 0xdb5e);
    for (unsigned i = 0; i < 2; ++i) {
        unsigned a = word(car + 0x1170 + i * 16);
        if (a & 0x8000) a = 0x10000 - a;
        a >>= 3;
        if (a >= 256) {
            put(r + cpu->S - 4, i ? 0xd966 : 0xd959);
            return 65535;
        }
        put(r + cpu->S - 4, i ? 0xd96b : 0xd95e);
        sr_commit_multiply(a, a * a, 3);
        sum += a * a;
        if (!i) put(r + 8, sum);
    }
    return sum > 65535 ? 65535 : sum;
}

static inline unsigned offscreen(CpuState *cpu, uint8 *car)
{
    unsigned key = distance_key(cpu, car);
    put(car + 0x11a0, key);
    unsigned hi = key & 0xff00;
    car[0xc31] = 8;
    unsigned flags = car[0xb00];
    if (!(flags & 8)) return hi | flags;
    if (flags & 0x10) {
        if (car[0xd51] & 0x80) return hi | car[0xd51];
        flags &= 0xe5;
    } else if ((car[0xd51] & 0x80) && car[0xc60] >= 0xc0) {
        car[0xb00] = flags | 0x18;
        car[0xc60] = 255;
        return hi | 255;
    }
    car[0xcb0] = 0x83;
    car[0xcb1] = 0xfc;
    car[0xb00] = (flags & 2) ? (flags | 0x24) & 0xf4 : flags & 0xe7;
    car[0xb01] &= 0xf7;
    return hi | car[0xb01];
}

FZERO_THUMB RecompReturn FZeroProjectField(CpuState *cpu)
{
    uint8 *r = cpu->ram;
    cpu_mirrors_to_p(cpu);
    uint8 saved = r[cpu->S] = cpu->P;
    unsigned angle = r[0xac];
    r[0x14] = fzero_tables.rotation[angle];
    r[0x15] = fzero_tables.rotation[0xf0 + angle];
    r[0x16] = fzero_tables.rotation[0x30 + angle];
    r[0x17] = fzero_tables.rotation[0x120 + angle];
    r[0x1053] = 0;
    for (unsigned x = 2; x <= 10; x += 2) {
        uint8 *car = r + x;
        unsigned flags = car[0xb00];
        if (!(flags & 0x80)) {
            put(car + 0x11a0, 65535);
            cpu->A |= 255;
            continue;
        }
        r[cpu->S - 1] = cpu->X = x;
        put(r + cpu->S - 3, 0xdb14);
        cpu->S -= 4;
        cpu->m_flag = 0;
        FZeroProject(cpu);
        cpu->S += 4;
        if (cpu->_flag_C) {
            cpu->A = offscreen(cpu, car);
            continue;
        }
        put(car + 0xc50, word(r + 0x2a));
        put(car + 0xc60, word(r + 0x2c));
        put(car + 0x11a0, 65535);
        cpu->A = 0xff00 | flags;
        if ((flags & 0x18) == 8) continue;
        if (flags & 8) flags &= 0xef;
        car[0xb00] = flags | 8;
        car[0xb01] |= 8;
        car[0x1140] = 255;
        car[0x11b0] = 0;
        cpu->A = 0xff00 | r[0x1053];
        if (!r[0x1053]) r[0x1053] = x;
    }
    cpu->X = 12;
    cpu->P = saved;
    cpu_p_to_mirrors(cpu);
    cpu_trace_block(cpu, 0x00db5a);
    return RECOMP_RETURN_NORMAL;
}
