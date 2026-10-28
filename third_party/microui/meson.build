# Vendored, unmodified upstream code: built without our warning flags.
microui_lib = static_library('microui', 'microui.c',
  override_options: ['warning_level=0'],
)

microui_dep = declare_dependency(
  link_with: microui_lib,
  include_directories: include_directories('.', is_system: true),
)
