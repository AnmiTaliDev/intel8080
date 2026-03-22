#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef struct Memory Memory;
typedef struct IO     IO;

#define FLAG_S   0x80u
#define FLAG_Z   0x40u
#define FLAG_AC  0x10u
#define FLAG_P   0x04u
#define FLAG_1   0x02u
#define FLAG_CY  0x01u

typedef struct {
    uint8_t  a;
    uint8_t  b, c;
    uint8_t  d, e;
    uint8_t  h, l;
    uint8_t  f;
    uint16_t sp;
    uint16_t pc;

    bool halted;
    bool iff;
    bool interrupt_pending;
    uint8_t interrupt_vector;

    Memory *mem;
    IO     *io;
} CPU8080;

void    cpu_init(CPU8080 *cpu, Memory *mem, IO *io);
void    cpu_reset(CPU8080 *cpu);
int     cpu_step(CPU8080 *cpu);
void    cpu_interrupt(CPU8080 *cpu, uint8_t rst_vector);
void    cpu_dump(const CPU8080 *cpu);
