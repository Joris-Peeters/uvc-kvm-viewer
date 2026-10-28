# One executable per pure module. Each one compiles the module's sources directly.
unit_tests = {
  'ch9329_proto': ['../src/dev/ch9329_proto.c'],
}

foreach name, sources : unit_tests
  exe = executable('test_' + name, name + '.c', sources,
    c_args: app_c_args,
    include_directories: src_inc,
    dependencies: [m_dep],
  )
  test(name, exe)
endforeach
