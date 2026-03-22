test_cpu = executable('test_cpu',
  sources: [
    'test_cpu.c',
    '../src/cpu.c',
    '../src/kvm.c',
    '../src/memory.c',
    '../src/io.c',
  ],
  c_args: ['-D_GNU_SOURCE'],
  include_directories: include_directories('../src'),
)

test('cpu_opcodes', test_cpu)
