#pragma once

#include <stdint.h>

typedef uint8_t (*io_read_fn)(uint8_t port, void *userdata);
typedef void    (*io_write_fn)(uint8_t port, uint8_t val, void *userdata);

typedef struct IO IO;

IO     *io_create(void);
void    io_destroy(IO *io);
void    io_register(IO *io, uint8_t port, io_read_fn rd, io_write_fn wr, void *userdata);
uint8_t io_read(const IO *io, uint8_t port);
void    io_write(const IO *io, uint8_t port, uint8_t val);
