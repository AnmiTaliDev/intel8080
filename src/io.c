#include "io.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    io_read_fn  rd;
    io_write_fn wr;
    void       *userdata;
} IOSlot;

struct IO {
    IOSlot slots[256];
};

static uint8_t default_read(uint8_t port, void *userdata)
{
    (void)port;
    (void)userdata;
    return 0xFF;
}

static void default_write(uint8_t port, uint8_t val, void *userdata)
{
    (void)port;
    (void)val;
    (void)userdata;
}

IO *io_create(void)
{
    IO *io = calloc(1, sizeof(*io));
    if (!io)
        return NULL;

    for (int i = 0; i < 256; i++) {
        io->slots[i].rd       = default_read;
        io->slots[i].wr       = default_write;
        io->slots[i].userdata = NULL;
    }

    return io;
}

void io_destroy(IO *io)
{
    free(io);
}

void io_register(IO *io, uint8_t port, io_read_fn rd, io_write_fn wr, void *userdata)
{
    io->slots[port].rd       = rd ? rd : default_read;
    io->slots[port].wr       = wr ? wr : default_write;
    io->slots[port].userdata = userdata;
}

uint8_t io_read(const IO *io, uint8_t port)
{
    return io->slots[port].rd(port, io->slots[port].userdata);
}

void io_write(const IO *io, uint8_t port, uint8_t val)
{
    io->slots[port].wr(port, val, io->slots[port].userdata);
}
