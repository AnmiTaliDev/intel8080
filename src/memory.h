#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef struct Memory Memory;

Memory  *memory_create(void *base, size_t size);
void     memory_destroy(Memory *mem);

uint8_t  memory_read8(const Memory *mem, uint16_t addr);
void     memory_write8(Memory *mem, uint16_t addr, uint8_t val);
uint16_t memory_read16(const Memory *mem, uint16_t addr);
void     memory_write16(Memory *mem, uint16_t addr, uint16_t val);

void     memory_set_rom(Memory *mem, uint16_t start, uint16_t end);
void     memory_load(Memory *mem, uint16_t addr, const uint8_t *data, size_t len);
uint8_t *memory_raw(Memory *mem);
