#include "machine.h"
#include "kvm.h"
#include "memory.h"
#include "io.h"
#include "cpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>

#define BDOS_ADDR   0x0005u
#define WBOOT_ADDR  0x0000u
#define SENTINEL_OP 0x76u

typedef struct {
    bool output_ready;
} TTYState;

static uint8_t tty_status_read(uint8_t port, void *ud)
{
    (void)port;
    (void)ud;
    return 0xFF;
}

static uint8_t tty_data_read(uint8_t port, void *ud)
{
    (void)port;
    (void)ud;
    return 0;
}

static void tty_data_write(uint8_t port, uint8_t val, void *ud)
{
    (void)port;
    (void)ud;
    putchar(val);
    fflush(stdout);
}

static void install_cpm_stubs(Memory *mem)
{
    uint8_t wboot_stub[] = { SENTINEL_OP };
    uint8_t bdos_stub[]  = { SENTINEL_OP };

    memory_load(mem, WBOOT_ADDR, wboot_stub, sizeof(wboot_stub));
    memory_load(mem, BDOS_ADDR,  bdos_stub,  sizeof(bdos_stub));
}

static uint16_t pop16(CPU8080 *cpu)
{
    uint16_t val = memory_read16(cpu->mem, cpu->sp);
    cpu->sp += 2;
    return val;
}

static bool handle_bdos(CPU8080 *cpu)
{
    uint8_t func = cpu->c;

    switch (func) {
    case 0:
        return false;

    case 1: {
        int ch = getchar();
        cpu->a = (ch == EOF) ? 0 : (uint8_t)ch;
        break;
    }

    case 2:
        putchar(cpu->e);
        fflush(stdout);
        break;

    case 9: {
        uint16_t addr = (uint16_t)(cpu->d << 8 | cpu->e);
        uint8_t  ch;
        while ((ch = memory_read8(cpu->mem, addr++)) != '$')
            putchar(ch);
        fflush(stdout);
        break;
    }

    case 10: {
        uint16_t addr = (uint16_t)(cpu->d << 8 | cpu->e);
        uint8_t  max  = memory_read8(cpu->mem, addr);
        uint8_t  i    = 0;
        int      ch;
        while (i < max - 1 && (ch = getchar()) != '\n' && ch != EOF)
            memory_write8(cpu->mem, (uint16_t)(addr + 2 + i++), (uint8_t)ch);
        memory_write8(cpu->mem, (uint16_t)(addr + 1), i);
        break;
    }

    case 11:
        cpu->a = 0;
        break;

    default:
        fprintf(stderr, "bdos: unimplemented function %d\n", func);
        break;
    }

    cpu->pc = pop16(cpu);
    return true;
}


struct Machine {
    KVMachine *kvm;
    Memory    *mem;
    IO        *io;
    CPU8080    cpu;
    TTYState   tty;
    double     freq_mhz;
    bool       running;
};

Machine *machine_create(const char *rom_path, uint16_t load_addr, double freq_mhz)
{
    Machine *m = calloc(1, sizeof(*m));
    if (!m)
        return NULL;

    m->kvm = kvm_open();
    if (!m->kvm) {
        fprintf(stderr, "machine: failed to allocate guest memory\n");
        free(m);
        return NULL;
    }

    fprintf(stderr, "machine: memory backend: %s\n",
            kvm_is_hardware_backed(m->kvm) ? "KVM (hardware)" : "mmap (software)");

    m->mem = memory_create(kvm_guest_mem(m->kvm), I8080_MEM_SIZE);
    if (!m->mem)
        goto err_kvm;

    m->io = io_create();
    if (!m->io)
        goto err_mem;

    io_register(m->io, 0x00, tty_status_read, NULL,           &m->tty);
    io_register(m->io, 0x01, tty_data_read,   tty_data_write, &m->tty);

    FILE *f = fopen(rom_path, "rb");
    if (!f) {
        fprintf(stderr, "machine: cannot open '%s': %s\n", rom_path, strerror(errno));
        goto err_io;
    }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);

    if (sz <= 0 || sz > I8080_MEM_SIZE - load_addr) {
        fprintf(stderr, "machine: ROM too large (%ld bytes)\n", sz);
        fclose(f);
        goto err_io;
    }

    uint8_t *buf = malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        goto err_io;
    }

    if ((long)fread(buf, 1, (size_t)sz, f) != sz) {
        fprintf(stderr, "machine: short read\n");
        free(buf);
        fclose(f);
        goto err_io;
    }
    fclose(f);

    memory_load(m->mem, load_addr, buf, (size_t)sz);
    free(buf);

    install_cpm_stubs(m->mem);

    m->freq_mhz = freq_mhz > 0 ? freq_mhz : 2.0;
    m->running  = true;

    cpu_init(&m->cpu, m->mem, m->io);
    m->cpu.pc = load_addr;

    fprintf(stderr, "machine: loaded '%s' at 0x%04X, %.2f MHz\n",
            rom_path, load_addr, m->freq_mhz);

    return m;

err_io:
    io_destroy(m->io);
err_mem:
    memory_destroy(m->mem);
err_kvm:
    kvm_close(m->kvm);
    free(m);
    return NULL;
}

void machine_destroy(Machine *m)
{
    if (!m)
        return;

    io_destroy(m->io);
    memory_destroy(m->mem);
    kvm_close(m->kvm);
    free(m);
}

static void handle_halt(Machine *m)
{
    CPU8080 *cpu    = &m->cpu;
    uint16_t pc_hlt = (uint16_t)(cpu->pc - 1);

    cpu->halted = false;

    if (pc_hlt == BDOS_ADDR) {
        if (!handle_bdos(cpu))
            m->running = false;
        return;
    }

    if (pc_hlt == WBOOT_ADDR) {
        fprintf(stderr, "machine: warm boot — exiting\n");
        m->running = false;
        return;
    }

    fprintf(stderr, "machine: HLT at 0x%04X\n", pc_hlt);
    cpu_dump(cpu);
    m->running = false;
}

void machine_step(Machine *m)
{
    if (m->cpu.halted) {
        handle_halt(m);
        return;
    }

    cpu_step(&m->cpu);

    if (m->cpu.halted)
        handle_halt(m);
}

void machine_run(Machine *m)
{
    uint64_t cycles_per_ms = (uint64_t)(m->freq_mhz * 1000.0);
    uint64_t cycle_budget  = 0;
    struct timespec last, now;

    clock_gettime(CLOCK_MONOTONIC, &last);

    while (m->running) {
        clock_gettime(CLOCK_MONOTONIC, &now);
        uint64_t elapsed_ns = (uint64_t)(now.tv_sec - last.tv_sec) * 1000000000ULL
                            + (uint64_t)(now.tv_nsec - last.tv_nsec);
        last = now;

        cycle_budget += elapsed_ns * cycles_per_ms / 1000000ULL;
        if (cycle_budget > cycles_per_ms * 100)
            cycle_budget = cycles_per_ms * 100;

        while (cycle_budget > 0 && m->running) {
            int cyc = cpu_step(&m->cpu);
            cycle_budget = (cycle_budget > (uint64_t)cyc) ? cycle_budget - cyc : 0;

            if (m->cpu.halted)
                handle_halt(m);
        }

        struct timespec sleep_ts = { .tv_sec = 0, .tv_nsec = 500000 };
        nanosleep(&sleep_ts, NULL);
    }
}

bool machine_is_running(const Machine *m)
{
    return m->running;
}
