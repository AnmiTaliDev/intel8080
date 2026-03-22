# intel8080

Intel 8080 emulator written in C. Uses the Linux KVM API as a memory backend — the CPU's 64 KB address space is registered as a KVM user memory region, providing hardware-enforced memory isolation. CPU execution is software-emulated (KVM does not support the 8080 ISA natively), but the architecture is extensible toward full KVM-based device emulation.

The machine is CP/M-compatible: BDOS calls (functions 1, 2, 9, 10, 11) and warm boot are intercepted via stub trapping.

## Requirements

- Linux with KVM support (`/dev/kvm` readable by the current user)
- Linux kernel headers (`linux/kvm.h`)
- GCC or Clang with C11 support
- [Meson](https://mesonbuild.com/) ≥ 0.60 and Ninja

Without `/dev/kvm` access the emulator falls back to a plain `mmap` allocation transparently.

## Build

```sh
meson setup build
ninja -C build
```

Run tests:

```sh
meson test -C build
```

## Usage

```
intel8080 [-f freq_mhz] [-a load_addr] <rom_file>

  -f <mhz>   CPU frequency in MHz (default: 2.0)
  -a <addr>  Load address in hex (default: 0x0100 — CP/M TPA)
  -h         Show this help
```

### Examples

Run a CP/M `.COM` file:

```sh
./build/intel8080 program.com
```

Run a raw ROM image at address 0x0000 at 4 MHz:

```sh
./build/intel8080 -a 0000 -f 4.0 rom.bin
```

## Architecture

```
src/kvm.c      KVM VM setup, KVM_SET_USER_MEMORY_REGION, mmap fallback
src/memory.c   8-bit and 16-bit read/write over KVM-backed memory; ROM protection
src/io.c       256-port I/O bus with per-port function pointer dispatch
src/cpu.c      Full Intel 8080 instruction set, flag computation, cycle counts
src/machine.c  CP/M machine: BDOS trap at 0x0005, warm boot at 0x0000, TTY device
src/main.c     Argument parsing, emulator entry point
```

## CP/M compatibility

The emulator installs a `HLT` stub at address `0x0005` (BDOS entry) and `0x0000` (warm boot). When the CPU halts at either address the emulator handles the call in the host:

| BDOS function | Description |
|---|---|
| 1  | Console input |
| 2  | Console output (single char) |
| 9  | Print `$`-terminated string |
| 10 | Console input to buffer |
| 11 | Console status |

## License

GNU General Public License v3.0 — see [LICENSE](LICENSE).
