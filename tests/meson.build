# One executable per pure module. Each one compiles the module's sources directly.
unit_tests = {
  'ch9329_proto': ['../src/dev/ch9329_proto.c'],
  'inidoc': ['../src/inidoc.c', '../src/util.c'],
  'config': ['../src/config.c', '../src/inidoc.c', '../src/util.c', '../src/input/keymap.c'],
  'format': ['../src/dev/format.c'],
  'keymap': ['../src/input/keymap.c'],
  'grab': ['../src/input/grab.c', '../src/config.c', '../src/inidoc.c', '../src/util.c', '../src/input/keymap.c'],
  'input': ['../src/input/input.c', '../src/dev/ch9329.c', '../src/dev/ch9329_proto.c', '../src/dev/serial.c'],
}

foreach name, sources : unit_tests
  exe = executable('test_' + name, name + '.c', sources,
    c_args: app_c_args,
    include_directories: src_inc,
    dependencies: [m_dep, inih_dep, sdl3_dep, threads_dep],
  )
  test(name, exe)
endforeach
