project('intel8080', 'c',
  version: '0.1.0',
  license: 'GPL-3.0-only',
  default_options: [
    'c_std=c11',
    'warning_level=2',
    'buildtype=debugoptimized',
  ])

cc = meson.get_compiler('c')

if not cc.has_header('linux/kvm.h')
  error('linux/kvm.h not found — install linux-headers')
endif

executable('intel8080',
  files(
    'src/main.c',
    'src/cpu.c',
    'src/kvm.c',
    'src/memory.c',
    'src/io.c',
    'src/machine.c',
  ),
  c_args: ['-D_GNU_SOURCE'],
  install: true,
)

subdir('tests')
