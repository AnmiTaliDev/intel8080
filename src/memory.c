#include "memory.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>

#define ROM_MAP_WORDS ((65536 + 63) / 64)

struct Memory {
    uint8_t *base;
    size_t   size;
    uint64_t rom_map[ROM_MAP_WORDS];
};

Memory *memory_create(void *base, size_t size)
{
    Memory *mem = calloc(1, sizeof(*mem));
    if (!mem)
        return NULL;

    mem->base = (uint8_t *)base;
    mem->size = size;
    return mem;
}

void memory_destroy(Memory *mem)
{
    free(mem);
}

uint8_t memory_read8(const Memory *mem, uint16_t addr)
{
    return mem->base[addr];
}

void memory_write8(Memory *mem, uint16_t addr, uint8_t val)
{
    unsigned word = addr / 64;
    unsigned bit  = addr % 64;

    if (mem->rom_map[word] & (1ULL << bit)) {
        fprintf(stderr, "mem: write to ROM at 0x%04X ignored\n", addr);
        return;
    }

    mem->base[addr] = val;
}

uint16_t memory_read16(const Memory *mem, uint16_t addr)
{
    uint8_t lo = mem->base[addr];
    uint8_t hi = mem->base[(uint16_t)(addr + 1)];
    return (uint16_t)(lo | (hi << 8));
}

void memory_write16(Memory *mem, uint16_t addr, uint16_t val)
{
    memory_write8(mem, addr,                  (uint8_t)(val & 0xFF));
    memory_write8(mem, (uint16_t)(addr + 1),  (uint8_t)(val >> 8));
}

void memory_set_rom(Memory *mem, uint16_t start, uint16_t end)
{
    for (uint32_t addr = start; addr <= end; addr++) {
        unsigned word = addr / 64;
        unsigned bit  = addr % 64;
        mem->rom_map[word] |= (1ULL << bit);
    }
}

void memory_load(Memory *mem, uint16_t addr, const uint8_t *data, size_t len)
{
    if ((size_t)addr + len > mem->size)
        len = mem->size - addr;
    memcpy(mem->base + addr, data, len);
}

uint8_t *memory_raw(Memory *mem)
{
    return mem->base;
}
