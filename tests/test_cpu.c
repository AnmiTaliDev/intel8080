#include "cpu.h"
#include "memory.h"
#include "io.h"
#include "kvm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

static int g_pass = 0;
static int g_fail = 0;

#define EXPECT(cond, msg) \
    do { \
        if (cond) { \
            g_pass++; \
        } else { \
            fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
            g_fail++; \
        } \
    } while (0)

typedef struct {
    KVMachine *kvm;
    Memory    *mem;
    IO        *io;
    CPU8080    cpu;
} Fixture;

static Fixture *fixture_create(void)
{
    Fixture *f = calloc(1, sizeof(*f));
    f->kvm = kvm_open();
    f->mem = memory_create(kvm_guest_mem(f->kvm), I8080_MEM_SIZE);
    f->io  = io_create();
    cpu_init(&f->cpu, f->mem, f->io);
    return f;
}

static void fixture_destroy(Fixture *f)
{
    io_destroy(f->io);
    memory_destroy(f->mem);
    kvm_close(f->kvm);
    free(f);
}

static void fixture_load(Fixture *f, uint16_t addr, const uint8_t *prog, size_t len)
{
    memory_load(f->mem, addr, prog, len);
    cpu_reset(&f->cpu);
    f->cpu.pc = addr;
}

static void fixture_run(Fixture *f, int steps)
{
    for (int i = 0; i < steps; i++) {
        if (f->cpu.halted)
            break;
        cpu_step(&f->cpu);
    }
}

static void test_nop(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = { 0x00, 0x76 };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 2);

    EXPECT(f->cpu.pc == 0x0102, "NOP advances PC by 1");
    EXPECT(f->cpu.halted, "HLT halts CPU");

    fixture_destroy(f);
}

static void test_mvi_mov(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0x42,   // MVI A, 0x42
        0x47,         // MOV B, A
        0x48,         // MOV C, B
        0x76,         // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 4);

    EXPECT(f->cpu.a == 0x42, "MVI A loads immediate");
    EXPECT(f->cpu.b == 0x42, "MOV B,A copies A to B");
    EXPECT(f->cpu.c == 0x42, "MOV C,B copies B to C");

    fixture_destroy(f);
}

static void test_lxi(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x01, 0x34, 0x12,  // LXI B, 0x1234
        0x11, 0x78, 0x56,  // LXI D, 0x5678
        0x21, 0xCD, 0xAB,  // LXI H, 0xABCD
        0x31, 0xFF, 0x01,  // LXI SP, 0x01FF
        0x76,              // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 5);

    EXPECT(f->cpu.b == 0x12 && f->cpu.c == 0x34, "LXI B");
    EXPECT(f->cpu.d == 0x56 && f->cpu.e == 0x78, "LXI D");
    EXPECT(f->cpu.h == 0xAB && f->cpu.l == 0xCD, "LXI H");
    EXPECT(f->cpu.sp == 0x01FF, "LXI SP");

    fixture_destroy(f);
}

static void test_add_flags(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0x7F,  // MVI A, 0x7F
        0x06, 0x01,  // MVI B, 0x01
        0x80,        // ADD B
        0x76,        // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 4);

    EXPECT(f->cpu.a == 0x80,            "ADD result 0x7F+1=0x80");
    EXPECT(f->cpu.f & FLAG_S,           "ADD sets S flag");
    EXPECT(!(f->cpu.f & FLAG_Z),        "ADD clears Z flag");
    EXPECT(f->cpu.f & FLAG_AC,          "ADD sets AC flag (0xF+1)");
    EXPECT(!(f->cpu.f & FLAG_CY),       "ADD clears CY flag");

    fixture_destroy(f);
}

static void test_add_carry(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0xFF,  // MVI A, 0xFF
        0x06, 0x01,  // MVI B, 0x01
        0x80,        // ADD B
        0x76,        // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 4);

    EXPECT(f->cpu.a == 0x00,      "ADD overflow wraps to 0");
    EXPECT(f->cpu.f & FLAG_Z,     "ADD overflow sets Z");
    EXPECT(f->cpu.f & FLAG_CY,    "ADD overflow sets CY");

    fixture_destroy(f);
}

static void test_sub(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0x10,  // MVI A, 0x10
        0x06, 0x01,  // MVI B, 0x01
        0x90,        // SUB B
        0x76,        // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 4);

    EXPECT(f->cpu.a == 0x0F,       "SUB result");
    EXPECT(!(f->cpu.f & FLAG_CY),  "SUB no borrow");

    fixture_destroy(f);
}

static void test_inr_dcr(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0xFF,  // MVI A, 0xFF
        0x3C,        // INR A
        0x3D,        // DCR A
        0x76,        // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 4);

    EXPECT(f->cpu.a == 0xFF, "INR + DCR round trip");

    fixture_destroy(f);
}

static void test_inr_zero_flag(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0xFF,  // MVI A, 0xFF
        0x3C,        // INR A  → A=0, Z=1, CY unchanged
        0x76,        // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 3);

    EXPECT(f->cpu.a == 0x00,   "INR 0xFF wraps to 0");
    EXPECT(f->cpu.f & FLAG_Z,  "INR sets Z on zero result");

    fixture_destroy(f);
}

static void test_rlc_rrc(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0x81,  // MVI A, 0x81
        0x07,        // RLC
        0x76,        // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 3);

    EXPECT(f->cpu.a == 0x03,       "RLC result");
    EXPECT(f->cpu.f & FLAG_CY,     "RLC sets CY from bit 7");

    fixture_destroy(f);
}

static void test_jmp_jnz(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0x01,        // 0100: MVI A, 1
        0xC3, 0x08, 0x01,  // 0102: JMP 0x0108
        0x76,              // 0105: HLT (should not execute)
        0x00, 0x00,        // 0106-0107: NOP padding
        0x3C,              // 0108: INR A
        0x76,              // 0109: HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 10);

    EXPECT(f->cpu.a == 0x02, "JMP skips to target, INR executes");

    fixture_destroy(f);
}

static void test_call_ret(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0xCD, 0x06, 0x01,  // 0100: CALL 0x0106
        0x3C,              // 0103: INR A  (after return)
        0x76,              // 0104: HLT
        0x00,              // 0105: padding
        0x3E, 0x10,        // 0106: MVI A, 0x10
        0xC9,              // 0108: RET
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    f->cpu.sp = 0x01FF;
    fixture_run(f, 10);

    EXPECT(f->cpu.a == 0x11, "CALL+RET: subroutine sets A=0x10, INR makes 0x11");
    EXPECT(f->cpu.sp == 0x01FF, "SP restored after CALL/RET");

    fixture_destroy(f);
}

static void test_push_pop(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x01, 0x34, 0x12,  // LXI B, 0x1234
        0xC5,              // PUSH B
        0x01, 0x00, 0x00,  // LXI B, 0
        0xC1,              // POP B
        0x76,              // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    f->cpu.sp = 0x01FF;
    fixture_run(f, 5);

    EXPECT(f->cpu.b == 0x12 && f->cpu.c == 0x34, "PUSH/POP B round trip");
    EXPECT(f->cpu.sp == 0x01FF, "SP restored after PUSH/POP");

    fixture_destroy(f);
}

static void test_dad(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x21, 0x00, 0x10,  // LXI H, 0x1000
        0x01, 0x00, 0x01,  // LXI B, 0x0100
        0x09,              // DAD B
        0x76,              // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 4);

    EXPECT(f->cpu.h == 0x11 && f->cpu.l == 0x00, "DAD B: HL=0x1000+0x0100=0x1100");
    EXPECT(!(f->cpu.f & FLAG_CY), "DAD no carry");

    fixture_destroy(f);
}

static void test_ana_xra_ora(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0xFF,  // MVI A, 0xFF
        0x06, 0x0F,  // MVI B, 0x0F
        0xA0,        // ANA B  → A = 0x0F
        0xAF,        // XRA A  → A = 0x00, Z=1
        0x76,        // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 5);

    EXPECT(f->cpu.a == 0x00,   "XRA A zeroes A");
    EXPECT(f->cpu.f & FLAG_Z,  "XRA A sets Z");

    fixture_destroy(f);
}

static void test_sta_lda(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0xAB,        // MVI A, 0xAB
        0x32, 0x00, 0x02,  // STA 0x0200
        0x3E, 0x00,        // MVI A, 0x00
        0x3A, 0x00, 0x02,  // LDA 0x0200
        0x76,              // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 5);

    EXPECT(f->cpu.a == 0xAB, "STA/LDA round trip");

    fixture_destroy(f);
}

static void test_xchg(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x11, 0x34, 0x12,  // LXI D, 0x1234
        0x21, 0x78, 0x56,  // LXI H, 0x5678
        0xEB,              // XCHG
        0x76,              // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 4);

    EXPECT(f->cpu.h == 0x12 && f->cpu.l == 0x34, "XCHG swaps HL with DE");
    EXPECT(f->cpu.d == 0x56 && f->cpu.e == 0x78, "XCHG swaps DE with HL");

    fixture_destroy(f);
}

static void test_daa(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0x09,  // MVI A, 9
        0x06, 0x01,  // MVI B, 1
        0x80,        // ADD B  → A = 0x0A
        0x27,        // DAA    → A = 0x10 (BCD)
        0x76,        // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 5);

    EXPECT(f->cpu.a == 0x10, "DAA: 9+1 BCD = 0x10");

    fixture_destroy(f);
}

static void test_parity_flag(void)
{
    Fixture *f = fixture_create();
    uint8_t prog[] = {
        0x3E, 0x00,  // MVI A, 0 (parity even → P=1)
        0x3C,        // INR A → A=1 (parity odd → P=0)
        0x76,        // HLT
    };
    fixture_load(f, 0x0100, prog, sizeof(prog));
    fixture_run(f, 3);

    EXPECT(!(f->cpu.f & FLAG_P), "INR A=1: odd parity, P=0");

    fixture_destroy(f);
}

int main(void)
{
    test_nop();
    test_mvi_mov();
    test_lxi();
    test_add_flags();
    test_add_carry();
    test_sub();
    test_inr_dcr();
    test_inr_zero_flag();
    test_rlc_rrc();
    test_jmp_jnz();
    test_call_ret();
    test_push_pop();
    test_dad();
    test_ana_xra_ora();
    test_sta_lda();
    test_xchg();
    test_daa();
    test_parity_flag();

    printf("Results: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
