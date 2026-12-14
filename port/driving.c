/* US revision 0. The vehicle step uses 16-bit positions and headings,
 * with 8-bit array indices. Keep the register results at each JSR boundary
 * so each routine also works independently of the surrounding loop. */
#include "hle.h"
#include "tables.h"

/* One hot guard shared by all vehicle callbacks. */
#if defined(__arm__) && defined(__GNUC__)
__attribute__((section(".itcm.fzero_driver"), noinline))
#endif
bool fzero_driver(CpuState *cpu, unsigned math)
{
    /* Zero-based direct page, low RAM and multiplier in the data bank.
     * Keep the stack clear of both scratch and the vehicle arrays. */
    return cpu->x_flag && cpu->X <= 255 && cpu->D == 0 && !(cpu->DB & 0x40) &&
           cpu->S >= 0x100 && cpu->S < 0xafe && fzero_jsr(cpu, math);
}

bool FZeroDriverReady(CpuState *cpu)
{
    return cpu->m_flag && fzero_driver(cpu, 0);
}

/* Preserve signed overflow through the subsequent loads and compares. */
static inline uint16 add(CpuState *cpu, unsigned a, unsigned b)
{
    uint16 result = a + b;
    cpu->_flag_V = (~(a ^ b) & (a ^ result) & 0x8000) != 0;
    cpu->_flag_C = a + b > 0xffff;
    return result;
}

static inline uint16 sub(CpuState *cpu, unsigned a, unsigned b)
{
    uint16 result = a - b;
    cpu->_flag_V = ((a ^ b) & (a ^ result) & 0x8000) != 0;
    cpu->_flag_C = a >= b;
    return result;
}

/* Each of these exits sets M after the final 16-bit operation. */
static inline RecompReturn result16(CpuState *cpu, uint16 value, uint32 pc)
{
    cpu->A = value;
    cpu->_flag_Z = value == 0;
    cpu->_flag_N = value >> 15;
    cpu_mirrors_to_p(cpu);
    cpu_trace_block(cpu, pc);
    return RECOMP_RETURN_NORMAL;
}

/* $9503. One turn is $C000. Preserve the original 16-bit wrap before
 * applying the angular wrap, even on unusually large inputs. */
FZERO_THUMB RecompReturn FZeroTurn(CpuState *cpu)
{
    uint8 *r = cpu->ram;
    unsigned x = cpu->X;
    uint16 angle = word(r + 0xbd0 + x);
    unsigned turn = r[0xb10 + x];
    unsigned step = word(r + 4);
    if (turn & 1) {
        angle = add(cpu, angle, step);
        cpu->_flag_C = angle >= 0xc000;
        if (cpu->_flag_C) angle = sub(cpu, angle, 0xc000);
    } else if (turn & 2) {
        angle = sub(cpu, angle, step);
        if (!cpu->_flag_C) angle = add(cpu, angle, 0xc000);
    } else {
        cpu->_flag_C = 0;
    }
    put(r + 0xbd0 + x, angle);
    put(r + 0x12, angle);
    /* When the addition needs no wrap, CMP supplied N and Z. */
    result16(cpu, (turn & 1) && !cpu->_flag_C ? angle - 0xc000 : angle, 0x009532);
    cpu->A = angle;
    return RECOMP_RETURN_NORMAL;
}

static inline bool backward(CpuState *cpu, unsigned target, unsigned angle)
{
    uint16 diff = sub(cpu, target, angle);
    if (!cpu->_flag_C) diff = add(cpu, diff, 0xc000);
    cpu->_flag_C = diff >= 0x6000;
    return cpu->_flag_C;
}

/* $9589 and $95D9. Turn towards the desired heading without crossing it. */
FZERO_THUMB RecompReturn FZeroHeading(CpuState *cpu)
{
    uint8 *r = cpu->ram;
    unsigned x = cpu->X;
    uint16 angle = word(r + 0xbe0 + x);
    uint16 target = word(r + 0x12);
    put(r + 0x10, angle);
    if (!word(r + 0x0e)) {
        angle = target;
    } else {
        if (!(r[0xb10 + x] & 0xc3)) return result16(cpu, 0, 0x0095d6);
        unsigned timer = word(r + 0xd20 + x);
        if (timer) return result16(cpu, timer, 0x0095d6);
        bool reverse = backward(cpu, target, angle);
        unsigned step = word(r + 0x17);
        if (reverse) {
            angle = angle < step ? angle - step + 0xc000 : angle - step;
        } else {
            angle += step;
            if (angle >= 0xc000) angle -= 0xc000;
        }
        /* The second JSR overwrites the first one's return word. */
        put(r + cpu->S - 1, reverse ? 0x95ca : 0x95b7);
        if (backward(cpu, target, angle) != reverse) angle = target;
    }
    put(r + 0x10, angle);
    put(r + 0xbe0 + x, angle);
    return result16(cpu, angle, 0x0095d6);
}

/* $96F2. The positive clamp clears the fraction at exactly +9. At -9
 * the original comparison keeps the fraction. */
static inline void limit(CpuState *cpu, uint8 *p)
{
    unsigned high = word(p + 2);
    if (high & 0x8000) {
        cpu->_flag_C = high >= 0xfff7;
        if (cpu->_flag_C) return;
        high = 0xfff7;
    } else {
        cpu->_flag_C = high >= 9;
        if (!cpu->_flag_C) return;
        high = 9;
    }
    put(p, 0);
    put(p + 2, high);
}

FZERO_THUMB RecompReturn FZeroLimit(CpuState *cpu)
{
    uint8 *r = cpu->ram;
    unsigned x = cpu->X;
    cpu->_flag_C = 1;
    if (!x && !(r[0xd51] & 0x28)) {
        limit(cpu, r + 6);
        limit(cpu, r + 10);
    }
    put(r + 0xb40 + x, word(r + 6));
    put(r + 0xb30 + x, word(r + 8));
    put(r + 0xb60 + x, word(r + 10));
    put(r + 0xb50 + x, word(r + 12));
    return result16(cpu, word(r + 12), 0x00973c);
}

/* $9753. Fractional carries feed the high word before map wrapping. */
FZERO_THUMB RecompReturn FZeroMove(CpuState *cpu)
{
    uint8 *r = cpu->ram;
    uint8 *car = r + cpu->X;
    unsigned xlow = word(car + 0xb80) + word(r + 6);
    unsigned ylow = word(car + 0xba0) + word(r + 10);
    put(car + 0xb80, xlow);
    put(car + 0xb70, (word(car + 0xb70) + word(r + 8) + (xlow >> 16)) & 0x1fff);
    put(car + 0xba0, ylow);
    unsigned a = word(car + 0xb90), b = word(r + 12);
    unsigned sum = a + b + (ylow >> 16);
    cpu->_flag_V = (~(a ^ b) & (a ^ sum) & 0x8000) != 0;
    cpu->_flag_C = sum >> 16;
    put(car + 0xb90, sum & 0xfff);
    return result16(cpu, sum & 0xfff, 0x009753);
}

/* $938D. Only the normal acceleration branch. Leave braking, coasting,
 * special states and the player's startup timer to the generated code. */
bool FZeroAccelReady(CpuState *cpu)
{
    if (!cpu->m_flag || !fzero_driver(cpu, 1)) return false;
    const uint8 *r = cpu->ram, *car = r + cpu->X;
    return !(car[0xcc0] & 0xe0) && (car[0xb10] & 0xc0) &&
           word(r + 2) >= word(car + 0xb20) && (cpu->X || !(r[0xd51] & 0x80));
}

/* $9470. Y supplies the extra high byte for the speed increment. */
static inline unsigned acceleration(CpuState *cpu, unsigned speed)
{
    uint8 *r = cpu->ram, *car = r + cpu->X;
    if ((r[0x16] & 0x40) || (!cpu->X && (r[0xd51] & 8))) {
        cpu->Y = 1;
        return 0;
    }
    if (!cpu->X && (r[0xb10] & 3) && speed >= 0x600 && r[0x1d] >= 5) {
        cpu->Y = 255;
        return 0xff00;
    }
    unsigned index = ((speed >> 7) + (speed >> 15) + car[0xd71]) & 255;
    unsigned factor = fzero_tables.acceleration[index];
    unsigned angle = r[0x1d];
    bool negative = fzero_tables.rotation[0x120 + angle] != 0;
    if (negative) {
        factor = 16;
        put(r + cpu->S - 3, 0x94e9);
    }
    unsigned value = factor * fzero_tables.rotation[0x30 + angle];
    sr_commit_multiply(factor, value, negative ? 4 : 3);
    cpu->Y = negative ? 255 : 0;
    return negative ? (uint16)(0u - (value >> 1)) : value >> 1;
}

FZERO_THUMB RecompReturn FZeroAccelerate(CpuState *cpu)
{
    uint8 *r = cpu->ram, *car = r + cpu->X;
    unsigned speed = word(car + 0xb20);
    r[0x16] = car[0xb10];
    put(r + cpu->S - 1, 0x93d9);
    unsigned step = acceleration(cpu, speed);
    unsigned fraction = (step & 255) + car[0xd60];
    car[0xd60] = fraction;
    unsigned increment = (cpu->Y << 8) | (step >> 8);
    uint16 next = speed + increment + (fraction >> 8);
    cpu->_flag_V = (~(speed ^ increment) & (speed ^ next) & 0x8000) != 0;
    if (next & 0x8000) {
        put(car + 0xbe0, word(car + 0xbd0));
        put(car + 0xd60, 0);
        next = 0;
    }
    put(car + 0xb20, next);
    put(r + 0x0e, next);
    cpu->_flag_C = 1;
    unsigned turn = next ? word(car + 0xc10) : 0;
    if (next && !cpu->X && !(r[0xd51] & 0xc0)) {
        cpu->Y = r[0xd50];
        if (cpu->Y & 0x80) {
            cpu->_flag_C = turn & 1;
            turn >>= 1;
        }
    }
    put(r + 4, turn);
    return result16(cpu, turn, 0x00946b);
}

/* $91BC. The player's cap depends on the vehicle's energy table. */
bool FZeroOpponentReady(CpuState *cpu)
{
    return cpu->m_flag && cpu->X && fzero_driver(cpu, 0);
}

static inline void load8(CpuState *cpu, uint8 a)
{
    cpu->A = (cpu->A & 0xff00) | a;
    cpu->_flag_N = a >> 7;
    cpu->_flag_Z = a == 0;
    cpu->P = (cpu->P & ~(CPU_P_N | CPU_P_Z)) | (a & CPU_P_N) | (a ? 0 : CPU_P_Z);
}

FZERO_THUMB RecompReturn FZeroSpeedCap(CpuState *cpu)
{
    uint8 *r = cpu->ram, *car = r + cpu->X;
    if (car[0xd20]) car[0xb10] &= 0x5c;
    unsigned control = car[0xb10];
    unsigned cap = 9, pc = 0x009239;
    cpu->_flag_C = control >> 7;
    if (control & 0x40) {
        cap = 14;
        pc = 0x009252;
    } else if (!(car[0xd51] & 0x80)) {
        cpu->_flag_C = 1;
        if (car[0xd50] & 0x80) {
            cap = 3;
            pc = 0x00924f;
        }
    }
    put(r + 2, cap << 8);
    load8(cpu, cap);
    cpu_trace_block(cpu, pc);
    return RECOMP_RETURN_NORMAL;
}

/* $9B4F. Keep the player and special terrain effects on the original path. */
bool FZeroHoverReady(CpuState *cpu)
{
    if (!FZeroOpponentReady(cpu)) return false;
    const uint8 *car = cpu->ram + cpu->X;
    return !(car[0xd51] & 0x80) && (!(car[0xd50] & 0x40) || cpu->ram[0xdc8] >= 20);
}

FZERO_THUMB RecompReturn FZeroHover(CpuState *cpu)
{
    uint8 *r = cpu->ram, *car = r + cpu->X;
    r[0x28] = 6;
    r[0x29] = 0;
    r[0x2a] = 4;
    cpu->_flag_V = 0;
    cpu->P &= ~CPU_P_C;
    if ((car[0xd50] & 0x80) && car[0xb21]) {
        load8(cpu, 6 + ((r[0x51] >> 1) & 1));
        car[0xbc1] = cpu->A;
        cpu->_flag_C = 0;
        cpu_trace_block(cpu, 0x009bc9);
    } else {
        unsigned timer = car[0xd90];
        car[0xbc1] = timer ? (timer & 1 ? 5 : 7) : 6;
        cpu->_flag_C = timer == 0;
        load8(cpu, timer ? car[0xbc1] : 0);
        cpu->P |= timer & CPU_P_N;  /* packed N still describes the timer load */
        cpu_trace_block(cpu, 0x009bf9);
    }
    return RECOMP_RETURN_NORMAL;
}

/* $9D42. The common opponent path calls $03:907E via PHK/PER/JML.
 * Leave negative offsets to the original single-latch write. */
bool FZeroHeightReady(CpuState *cpu)
{
    if (!cpu->m_flag || cpu->PB || !cpu->X || !fzero_driver(cpu, 1)) return false;
    const uint8 *car = cpu->ram + cpu->X;
    return !(car[0xb00] & 0x10) && !(car[0xbc1] & 0x80);
}

FZERO_THUMB RecompReturn FZeroSpriteHeight(CpuState *cpu)
{
    uint8 *r = cpu->ram, *car = r + cpu->X;
    unsigned x = word(car + 0xc50);
    put(car + 0xc70, x);
    r[cpu->S] = 0;
    put(r + cpu->S - 2, 0x9d7d);
    cpu->Y = cpu->X;
    unsigned y = car[0xc60];
    unsigned scale = fzero_tables.rotation[0x1e0 + 255 - y];
    unsigned product = scale * (car[0xbc1] * 2);
    sr_commit_multiply(scale, product, 3);
    unsigned shift = product >> 8;
    uint8 result = y - shift;
    car[0xc80] = result;
    cpu->A = x;
    cpu->_flag_C = 1;
    cpu_mirrors_to_p(cpu);
    load8(cpu, shift);
    cpu->_flag_C = y >= shift;
    cpu->_flag_V = ((y ^ shift) & (y ^ result) & 0x80) != 0;
    cpu->_flag_N = result >> 7;
    cpu->_flag_Z = result == 0;
    cpu->A = (x & 0xff00) | result;
    cpu_trace_block(cpu, 0x009d7e);
    return RECOMP_RETURN_NORMAL;
}

/* $9144. Only fold the straight run of ordinary opponents. Stop before
 * touching a slot with a collision, jump, spin or a special control mode.
 * The generated loop handles that slot and all following slots. */
bool FZeroOpponentsReady(CpuState *cpu)
{
    return cpu->PB == 0 && cpu->D == 0 && !(cpu->DB & 0x40) &&
           cpu->S >= 0x100 && cpu->S < 0xafe && fzero_jsr(cpu, 1);
}

static bool ordinary_opponent(const uint8 *r, const uint8 *car)
{
    unsigned ground = car[0xd50];
    if ((car[0xd51] & 0xf0) || (ground & 0x1c) || (car[0xcc0] & 0xfc) ||
        word(car + 0xc20) || ((ground & 0x40) && r[0xdc8] < 20))
        return false;
    if ((car[0xb00] & 0xbe) == 0x88 && (ground & 0x20) && car[0xc60] >= 0x40)
        return false;
    return true;
}

/* $9968. The two columns of the timing line have different crossing
 * directions. The X != 0 test at $99C0 exits before any player effects. */
static void opponent_lap(CpuState *cpu, uint8 *car)
{
    uint8 *r = cpu->ram;
    if (car[0xb71] != r[0xae] || (uint8)(car[0xb91] - r[0xaf]) > 1) {
        car[0xd41] = 0;
    } else if (car[0xb70] < 0x80) {
        if (car[0xd41] & 0x80) return;
        if (car[0xd41]) --car[0xd40];
        car[0xd41] = 0x80;
    } else {
        if (car[0xd41]) {
            if (!(car[0xd41] & 0x80)) return;
            if (!cpu->_flag_V) car[0xf80] = ++car[0xd40];
            put(r + cpu->S - 1, 0x99b5);
        }
        car[0xd41] = 0x40;
    }
}

/* The 17 calls at $916B..$919B all use the same JSR frame. For the
 * ordinary path no child reads its return word. Keep the last return
 * word, nested stack writes and multiplier accesses. */
static void opponent_step(CpuState *cpu, uint8 *car)
{
    uint8 *r = cpu->ram;
    uint8 angle = car[0xbd1] - car[0xbe1];
    if (car[0xbd1] < car[0xbe1]) angle += 0xc0;
    r[0x1d] = angle < 0x60 ? angle : 0xc0 - angle;
    r[0] = car[0xcc0];
    cpu->S -= 2;
    FZeroSpeedCap(cpu);
    put(r + 0x17, 0x280);
    put(r + 0x2e, 0x20);
    FZeroHover(cpu);
    unsigned speed = word(car + 0xb20);
    unsigned control = r[0x16] = car[0xb10];
    if ((control & 0xc0) && speed <= word(r + 2)) {
        FZeroAccelerate(cpu);
    } else {
        unsigned loss;
        if ((control & 0xe0) == 0x20) {
            /* $9407 doubles the word, swaps bytes and uses an 8-bit X.
             * The long ROM read is masked to one byte. TXY also leaves
             * the slot number in Y. This branch precedes the cap test. */
            cpu->Y = cpu->X;
            loss = fzero_tables.acceleration[0x5f + ((speed >> 7) & 255)];
            put(r, loss);
        } else {
            loss = (control & 0x10) && !(control & 0xc0) ? 32 :
                   speed > word(r + 2) ? 24 : 4;
        }
        speed = speed > loss ? speed - loss : 0;
        put(car + 0xb20, speed);
        put(r + 0x0e, speed);
        put(r + 4, speed ? word(car + 0xc10) : 0);
    }
    FZeroTurn(cpu);
    FZeroHeading(cpu);
    FZeroVelocity(cpu);
    FZeroLimit(cpu);
    FZeroMove(cpu);
    opponent_lap(cpu, car);
    cpu->S += 2;
    put(r + cpu->S - 1, 0x919d);
    if (car[0xd20]) --car[0xd20];
}

FZERO_THUMB RecompReturn FZeroOpponents(CpuState *cpu)
{
    uint8 *r = cpu->ram;
    cpu_mirrors_to_p(cpu);
    r[cpu->S--] = cpu->P;
    cpu->P |= CPU_P_M | CPU_P_X;
    cpu_p_to_mirrors(cpu);
    r[0x2d] = 255;
    put(r + 0x19, 4);
    put(r + 0x1b, 24);
    put(r + 0x14, 24);
    load8(cpu, 24);
    for (cpu->X = 10; cpu->X; cpu->X -= 2) {
        uint8 *car = r + cpu->X;
        if (!(car[0xb00] & 0x80)) continue;
        if ((car[0xb00] & 0x10) || !ordinary_opponent(r, car)) break;
        opponent_step(cpu, car);
    }
    /* $915D reloads A and N/Z. The player's own control, collisions,
     * camera and PLP/RTS all execute in the original continuation. */
    cpu->_flag_Z = cpu->X == 0;
    cpu->_flag_N = 0;
    cpu_hle_tailcall_request(0x00915d, cpu->X == 10 ? 0x00915b : 0x0091a8);
    return RECOMP_RETURN_TAILCALL;
}
