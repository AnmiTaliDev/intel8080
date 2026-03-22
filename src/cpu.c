#include "cpu.h"
#include "memory.h"
#include "io.h"

#include <stdio.h>
#include <stdlib.h>

static uint8_t parity8(uint8_t v)
{
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return (~v) & 1u;
}

static void set_szp(CPU8080 *cpu, uint8_t r)
{
    cpu->f = (cpu->f & (FLAG_CY | FLAG_AC | FLAG_1))
           | (r & 0x80u ? FLAG_S : 0u)
           | (r == 0    ? FLAG_Z : 0u)
           | (parity8(r) ? FLAG_P : 0u);
}

static uint8_t fetch8(CPU8080 *cpu)
{
    return memory_read8(cpu->mem, cpu->pc++);
}

static uint16_t fetch16(CPU8080 *cpu)
{
    uint8_t lo = fetch8(cpu);
    uint8_t hi = fetch8(cpu);
    return (uint16_t)(lo | (hi << 8));
}

static void push16(CPU8080 *cpu, uint16_t val)
{
    cpu->sp -= 2;
    memory_write16(cpu->mem, cpu->sp, val);
}

static uint16_t pop16(CPU8080 *cpu)
{
    uint16_t val = memory_read16(cpu->mem, cpu->sp);
    cpu->sp += 2;
    return val;
}

static uint16_t get_pair(const CPU8080 *cpu, int rp)
{
    switch (rp) {
    case 0: return (uint16_t)(cpu->b << 8 | cpu->c);
    case 1: return (uint16_t)(cpu->d << 8 | cpu->e);
    case 2: return (uint16_t)(cpu->h << 8 | cpu->l);
    case 3: return cpu->sp;
    }
    return 0;
}

static void set_pair(CPU8080 *cpu, int rp, uint16_t val)
{
    switch (rp) {
    case 0: cpu->b = val >> 8; cpu->c = val & 0xFF; break;
    case 1: cpu->d = val >> 8; cpu->e = val & 0xFF; break;
    case 2: cpu->h = val >> 8; cpu->l = val & 0xFF; break;
    case 3: cpu->sp = val; break;
    }
}

static uint16_t hl(const CPU8080 *cpu)
{
    return (uint16_t)(cpu->h << 8 | cpu->l);
}

static uint8_t get_reg(const CPU8080 *cpu, int r)
{
    switch (r) {
    case 0: return cpu->b;
    case 1: return cpu->c;
    case 2: return cpu->d;
    case 3: return cpu->e;
    case 4: return cpu->h;
    case 5: return cpu->l;
    case 6: return memory_read8(cpu->mem, hl(cpu));
    case 7: return cpu->a;
    }
    return 0;
}

static void set_reg(CPU8080 *cpu, int r, uint8_t v)
{
    switch (r) {
    case 0: cpu->b = v; break;
    case 1: cpu->c = v; break;
    case 2: cpu->d = v; break;
    case 3: cpu->e = v; break;
    case 4: cpu->h = v; break;
    case 5: cpu->l = v; break;
    case 6: memory_write8(cpu->mem, hl(cpu), v); break;
    case 7: cpu->a = v; break;
    }
}

static void op_add(CPU8080 *cpu, uint8_t operand, bool with_carry)
{
    uint8_t  cy  = with_carry ? (cpu->f & FLAG_CY ? 1u : 0u) : 0u;
    uint16_t res = (uint16_t)cpu->a + operand + cy;
    uint8_t  ac  = ((cpu->a & 0x0F) + (operand & 0x0F) + cy) > 0x0F;
    cpu->f = ((res > 0xFF) ? FLAG_CY : 0u)
           | (ac           ? FLAG_AC  : 0u)
           | FLAG_1;
    cpu->a = (uint8_t)res;
    set_szp(cpu, cpu->a);
}

static void op_sub(CPU8080 *cpu, uint8_t operand, bool with_borrow)
{
    uint8_t  cy  = with_borrow ? (cpu->f & FLAG_CY ? 1u : 0u) : 0u;
    uint16_t res = (uint16_t)cpu->a - operand - cy;
    uint8_t  ac  = ((cpu->a & 0x0F) < (operand & 0x0F) + cy);
    cpu->f = ((res > 0xFF) ? FLAG_CY : 0u)
           | (ac           ? FLAG_AC  : 0u)
           | FLAG_1;
    cpu->a = (uint8_t)res;
    set_szp(cpu, cpu->a);
}

static void op_ana(CPU8080 *cpu, uint8_t operand)
{
    uint8_t ac = ((cpu->a | operand) & 0x08) != 0;
    cpu->a &= operand;
    cpu->f  = (ac ? FLAG_AC : 0u) | FLAG_1;
    set_szp(cpu, cpu->a);
}

static void op_xra(CPU8080 *cpu, uint8_t operand)
{
    cpu->a ^= operand;
    cpu->f  = FLAG_1;
    set_szp(cpu, cpu->a);
}

static void op_ora(CPU8080 *cpu, uint8_t operand)
{
    cpu->a |= operand;
    cpu->f  = FLAG_1;
    set_szp(cpu, cpu->a);
}

static void op_cmp(CPU8080 *cpu, uint8_t operand)
{
    uint8_t saved = cpu->a;
    op_sub(cpu, operand, false);
    cpu->a = saved;
}

static void op_inr(CPU8080 *cpu, int r)
{
    uint8_t v   = get_reg(cpu, r);
    uint8_t ac  = (v & 0x0F) == 0x0F;
    v++;
    cpu->f = (cpu->f & FLAG_CY)
           | (ac ? FLAG_AC : 0u)
           | FLAG_1;
    set_szp(cpu, v);
    set_reg(cpu, r, v);
}

static void op_dcr(CPU8080 *cpu, int r)
{
    uint8_t v   = get_reg(cpu, r);
    uint8_t ac  = (v & 0x0F) == 0;
    v--;
    cpu->f = (cpu->f & FLAG_CY)
           | (ac ? FLAG_AC : 0u)
           | FLAG_1;
    set_szp(cpu, v);
    set_reg(cpu, r, v);
}

static void op_dad(CPU8080 *cpu, uint16_t val)
{
    uint32_t res = (uint32_t)hl(cpu) + val;
    cpu->h = (uint8_t)(res >> 8);
    cpu->l = (uint8_t)(res & 0xFF);
    if (res & FLAG_CY)
        cpu->f |=  FLAG_CY;
    else
        cpu->f &= ~FLAG_CY;
}

static void op_daa(CPU8080 *cpu)
{
    uint8_t a   = cpu->a;
    uint8_t cy  = cpu->f & FLAG_CY;
    uint8_t ac  = cpu->f & FLAG_AC;
    uint8_t adj = 0;

    if (ac || (a & 0x0F) > 9)
        adj |= 0x06;
    if (cy || a > 0x99) {
        adj |= 0x60;
        cy = FLAG_CY;
    }

    op_add(cpu, adj, false);
    if (cy)
        cpu->f |= FLAG_CY;
    else
        cpu->f &= ~FLAG_CY;
}

static bool cond(const CPU8080 *cpu, int cc)
{
    switch (cc) {
    case 0: return !(cpu->f & FLAG_Z);
    case 1: return  (cpu->f & FLAG_Z) != 0;
    case 2: return !(cpu->f & FLAG_CY);
    case 3: return  (cpu->f & FLAG_CY) != 0;
    case 4: return !(cpu->f & FLAG_P);
    case 5: return  (cpu->f & FLAG_P) != 0;
    case 6: return !(cpu->f & FLAG_S);
    case 7: return  (cpu->f & FLAG_S) != 0;
    }
    return false;
}

static const uint8_t cycles[256] = {
    4,10, 7, 5, 5, 5, 7, 4,  4,10, 7, 5, 5, 5, 7, 4,
    4,10, 7, 5, 5, 5, 7, 4,  4,10, 7, 5, 5, 5, 7, 4,
    4,10,16, 5, 5, 5, 7, 4,  4,10,16, 5, 5, 5, 7, 4,
    4,10,13, 5,10,10,10, 4,  4,10,13, 5, 5, 5, 7, 4,
    5, 5, 5, 5, 5, 5, 7, 5,  5, 5, 5, 5, 5, 5, 7, 5,
    5, 5, 5, 5, 5, 5, 7, 5,  5, 5, 5, 5, 5, 5, 7, 5,
    5, 5, 5, 5, 5, 5, 7, 5,  5, 5, 5, 5, 5, 5, 7, 5,
    7, 7, 7, 7, 7, 7, 7, 7,  5, 5, 5, 5, 5, 5, 7, 5,
    4, 4, 4, 4, 4, 4, 7, 4,  4, 4, 4, 4, 4, 4, 7, 4,
    4, 4, 4, 4, 4, 4, 7, 4,  4, 4, 4, 4, 4, 4, 7, 4,
    4, 4, 4, 4, 4, 4, 7, 4,  4, 4, 4, 4, 4, 4, 7, 4,
    4, 4, 4, 4, 4, 4, 7, 4,  4, 4, 4, 4, 4, 4, 7, 4,
    5,10,10,10,11,11, 7,11,  5,10,10,10,11,17, 7,11,
    5,10,10,10,11,11, 7,11,  5,10,10,10,11,10, 7,11,
    5,10,10,18,11,11, 7,11,  5, 5,10, 4,11,10, 7,11,
    5,10,10, 4,11,11, 7,11,  5, 5,10, 4,11,10, 7,11,
};

void cpu_init(CPU8080 *cpu, Memory *mem, IO *io)
{
    cpu->mem = mem;
    cpu->io  = io;
    cpu_reset(cpu);
}

void cpu_reset(CPU8080 *cpu)
{
    cpu->a  = 0;
    cpu->b  = cpu->c = 0;
    cpu->d  = cpu->e = 0;
    cpu->h  = cpu->l = 0;
    cpu->f  = FLAG_1;
    cpu->sp = 0;
    cpu->pc = 0;
    cpu->halted           = false;
    cpu->iff              = false;
    cpu->interrupt_pending = false;
    cpu->interrupt_vector  = 0;
}

int cpu_step(CPU8080 *cpu)
{
    if (cpu->halted) {
        if (cpu->interrupt_pending && cpu->iff) {
            cpu->halted = false;
        } else {
            return 4;
        }
    }

    if (cpu->interrupt_pending && cpu->iff) {
        cpu->iff              = false;
        cpu->interrupt_pending = false;
        push16(cpu, cpu->pc);
        cpu->pc = (uint16_t)(cpu->interrupt_vector & 0x38u);
        return 11;
    }

    uint8_t op  = fetch8(cpu);
    int     cyc = cycles[op];

    int dst = (op >> 3) & 7;
    int src = op & 7;
    int rp  = (op >> 4) & 3;

    switch (op) {
    case 0x00: case 0x08: case 0x10: case 0x18:
    case 0x20: case 0x28: case 0x30: case 0x38:
        break;

    case 0x01: case 0x11: case 0x21: case 0x31:
        set_pair(cpu, rp, fetch16(cpu));
        break;

    case 0x02: memory_write8(cpu->mem, get_pair(cpu, 0), cpu->a); break;
    case 0x12: memory_write8(cpu->mem, get_pair(cpu, 1), cpu->a); break;

    case 0x0A: cpu->a = memory_read8(cpu->mem, get_pair(cpu, 0)); break;
    case 0x1A: cpu->a = memory_read8(cpu->mem, get_pair(cpu, 1)); break;

    case 0x03: case 0x13: case 0x23: case 0x33:
        set_pair(cpu, rp, get_pair(cpu, rp) + 1);
        break;

    case 0x0B: case 0x1B: case 0x2B: case 0x3B:
        set_pair(cpu, rp, get_pair(cpu, rp) - 1);
        break;

    case 0x09: case 0x19: case 0x29: case 0x39:
        op_dad(cpu, get_pair(cpu, rp));
        break;

    case 0x04: case 0x0C: case 0x14: case 0x1C:
    case 0x24: case 0x2C: case 0x34: case 0x3C:
        op_inr(cpu, dst);
        break;

    case 0x05: case 0x0D: case 0x15: case 0x1D:
    case 0x25: case 0x2D: case 0x35: case 0x3D:
        op_dcr(cpu, dst);
        break;

    case 0x06: case 0x0E: case 0x16: case 0x1E:
    case 0x26: case 0x2E: case 0x36: case 0x3E:
        set_reg(cpu, dst, fetch8(cpu));
        break;

    case 0x07:
        cpu->f = (cpu->f & ~(FLAG_CY | FLAG_AC))
               | ((cpu->a & 0x80) ? FLAG_CY : 0u);
        cpu->a = (uint8_t)((cpu->a << 1) | (cpu->a >> 7));
        break;

    case 0x0F:
        cpu->f = (cpu->f & ~(FLAG_CY | FLAG_AC))
               | ((cpu->a & 0x01) ? FLAG_CY : 0u);
        cpu->a = (uint8_t)((cpu->a >> 1) | (cpu->a << 7));
        break;

    case 0x17: {
        uint8_t old_cy = (cpu->f & FLAG_CY) ? 1u : 0u;
        cpu->f = (cpu->f & ~(FLAG_CY | FLAG_AC))
               | ((cpu->a & 0x80) ? FLAG_CY : 0u);
        cpu->a = (uint8_t)((cpu->a << 1) | old_cy);
        break;
    }

    case 0x1F: {
        uint8_t old_cy = (cpu->f & FLAG_CY) ? 0x80u : 0u;
        cpu->f = (cpu->f & ~(FLAG_CY | FLAG_AC))
               | ((cpu->a & 0x01) ? FLAG_CY : 0u);
        cpu->a = (uint8_t)((cpu->a >> 1) | old_cy);
        break;
    }

    case 0x22: {
        uint16_t addr = fetch16(cpu);
        memory_write8(cpu->mem, addr,               cpu->l);
        memory_write8(cpu->mem, (uint16_t)(addr+1), cpu->h);
        break;
    }

    case 0x2A: {
        uint16_t addr = fetch16(cpu);
        cpu->l = memory_read8(cpu->mem, addr);
        cpu->h = memory_read8(cpu->mem, (uint16_t)(addr+1));
        break;
    }

    case 0x27: op_daa(cpu); break;

    case 0x2F: cpu->a = ~cpu->a; break;

    case 0x32: memory_write8(cpu->mem, fetch16(cpu), cpu->a); break;

    case 0x37: cpu->f = (cpu->f & ~FLAG_AC) | FLAG_CY; break;

    case 0x3A: cpu->a = memory_read8(cpu->mem, fetch16(cpu)); break;

    case 0x3F:
        if (cpu->f & FLAG_CY)
            cpu->f &= ~FLAG_CY;
        else
            cpu->f |= FLAG_CY;
        cpu->f &= ~FLAG_AC;
        break;

    case 0x76: cpu->halted = true; break;

    default:
        if (op >= 0x40 && op <= 0x7F) {
            set_reg(cpu, dst, get_reg(cpu, src));
            break;
        }

        if (op >= 0x80 && op <= 0xBF) {
            uint8_t operand = get_reg(cpu, src);
            int     alu_op  = (op >> 3) & 7;
            switch (alu_op) {
            case 0: op_add(cpu, operand, false); break;
            case 1: op_add(cpu, operand, true);  break;
            case 2: op_sub(cpu, operand, false); break;
            case 3: op_sub(cpu, operand, true);  break;
            case 4: op_ana(cpu, operand);        break;
            case 5: op_xra(cpu, operand);        break;
            case 6: op_ora(cpu, operand);        break;
            case 7: op_cmp(cpu, operand);        break;
            }
            break;
        }

        if ((op & 0xC7) == 0xC7) {
            push16(cpu, cpu->pc);
            cpu->pc = (uint16_t)(op & 0x38u);
            break;
        }

        if ((op & 0xCF) == 0xC1) {
            int pair_id = (op >> 4) & 3;
            uint16_t val = pop16(cpu);
            if (pair_id == 3) {
                cpu->a = val >> 8;
                cpu->f = (val & 0xD7u) | FLAG_1;
            } else {
                set_pair(cpu, pair_id, val);
            }
            break;
        }

        if ((op & 0xCF) == 0xC5) {
            int pair_id = (op >> 4) & 3;
            uint16_t val;
            if (pair_id == 3) {
                val = (uint16_t)(cpu->a << 8) | (cpu->f & 0xD7u) | FLAG_1;
            } else {
                val = get_pair(cpu, pair_id);
            }
            push16(cpu, val);
            break;
        }

        if ((op & 0xC7) == 0xC2) {
            uint16_t addr = fetch16(cpu);
            if (cond(cpu, (op >> 3) & 7))
                cpu->pc = addr;
            break;
        }

        if ((op & 0xC7) == 0xC4) {
            uint16_t addr = fetch16(cpu);
            if (cond(cpu, (op >> 3) & 7)) {
                push16(cpu, cpu->pc);
                cpu->pc = addr;
                cyc = 17;
            } else {
                cyc = 11;
            }
            break;
        }

        if ((op & 0xC7) == 0xC0) {
            if (cond(cpu, (op >> 3) & 7)) {
                cpu->pc = pop16(cpu);
                cyc = 11;
            } else {
                cyc = 5;
            }
            break;
        }

        switch (op) {
        case 0xC3: case 0xCB:
            cpu->pc = fetch16(cpu);
            break;

        case 0xCD: case 0xDD: case 0xED: case 0xFD:
            push16(cpu, (uint16_t)(cpu->pc + 2));
            cpu->pc = fetch16(cpu);
            break;

        case 0xC9: case 0xD9:
            cpu->pc = pop16(cpu);
            break;

        case 0xC6: op_add(cpu, fetch8(cpu), false); break;
        case 0xCE: op_add(cpu, fetch8(cpu), true);  break;
        case 0xD6: op_sub(cpu, fetch8(cpu), false); break;
        case 0xDE: op_sub(cpu, fetch8(cpu), true);  break;
        case 0xE6: op_ana(cpu, fetch8(cpu));        break;
        case 0xEE: op_xra(cpu, fetch8(cpu));        break;
        case 0xF6: op_ora(cpu, fetch8(cpu));        break;
        case 0xFE: op_cmp(cpu, fetch8(cpu));        break;

        case 0xD3: io_write(cpu->io, fetch8(cpu), cpu->a); break;
        case 0xDB: cpu->a = io_read(cpu->io, fetch8(cpu)); break;

        case 0xE3: {
            uint16_t tmp = memory_read16(cpu->mem, cpu->sp);
            memory_write8(cpu->mem, cpu->sp,               cpu->l);
            memory_write8(cpu->mem, (uint16_t)(cpu->sp+1), cpu->h);
            cpu->h = tmp >> 8;
            cpu->l = tmp & 0xFF;
            break;
        }

        case 0xEB: {
            uint8_t tmp;
            tmp = cpu->d; cpu->d = cpu->h; cpu->h = tmp;
            tmp = cpu->e; cpu->e = cpu->l; cpu->l = tmp;
            break;
        }

        case 0xE9: cpu->pc = hl(cpu); break;
        case 0xF9: cpu->sp = hl(cpu); break;

        case 0xF3: cpu->iff = false; break;
        case 0xFB: cpu->iff = true;  break;

        default:
            break;
        }
        break;
    }

    return cyc;
}

void cpu_interrupt(CPU8080 *cpu, uint8_t rst_vector)
{
    cpu->interrupt_pending = true;
    cpu->interrupt_vector  = rst_vector;
}

void cpu_dump(const CPU8080 *cpu)
{
    fprintf(stderr,
            "A=%02X F=%02X BC=%02X%02X DE=%02X%02X HL=%02X%02X SP=%04X PC=%04X "
            "S=%d Z=%d AC=%d P=%d CY=%d IFF=%d\n",
            cpu->a, cpu->f,
            cpu->b, cpu->c,
            cpu->d, cpu->e,
            cpu->h, cpu->l,
            cpu->sp, cpu->pc,
            (cpu->f & FLAG_S)  ? 1 : 0,
            (cpu->f & FLAG_Z)  ? 1 : 0,
            (cpu->f & FLAG_AC) ? 1 : 0,
            (cpu->f & FLAG_P)  ? 1 : 0,
            (cpu->f & FLAG_CY) ? 1 : 0,
            cpu->iff ? 1 : 0);
}
