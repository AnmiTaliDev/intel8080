#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef struct Machine Machine;

Machine *machine_create(const char *rom_path, uint16_t load_addr, double freq_mhz);
void     machine_destroy(Machine *m);
void     machine_run(Machine *m);
void     machine_step(Machine *m);
bool     machine_is_running(const Machine *m);
