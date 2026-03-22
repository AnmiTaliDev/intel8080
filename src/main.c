#include "machine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>

static void usage(const char *prog)
{
    fprintf(stderr,
            "Usage: %s [-f freq_mhz] [-a load_addr] <rom_file>\n"
            "\n"
            "  -f <mhz>   CPU frequency in MHz (default: 2.0)\n"
            "  -a <addr>  Load address in hex (default: 0x0100 for CP/M TPA)\n"
            "\n"
            "intel8080 emulator — KVM-backed memory, full 8080 instruction set\n",
            prog);
}

int main(int argc, char *argv[])
{
    double   freq_mhz  = 2.0;
    uint16_t load_addr = 0x0100;
    int      opt;

    while ((opt = getopt(argc, argv, "f:a:h")) != -1) {
        switch (opt) {
        case 'f':
            freq_mhz = atof(optarg);
            if (freq_mhz <= 0 || freq_mhz > 100) {
                fprintf(stderr, "error: invalid frequency '%s'\n", optarg);
                return 1;
            }
            break;
        case 'a': {
            char *end;
            unsigned long addr = strtoul(optarg, &end, 16);
            if (*end || addr > 0xFFFF) {
                fprintf(stderr, "error: invalid address '%s'\n", optarg);
                return 1;
            }
            load_addr = (uint16_t)addr;
            break;
        }
        case 'h':
            usage(argv[0]);
            return 0;
        default:
            usage(argv[0]);
            return 1;
        }
    }

    if (optind >= argc) {
        usage(argv[0]);
        return 1;
    }

    const char *rom_path = argv[optind];

    Machine *m = machine_create(rom_path, load_addr, freq_mhz);
    if (!m)
        return 1;

    machine_run(m);
    machine_destroy(m);

    return 0;
}
