project('uvc-kvm-viewer', 'c',
  version: '0.1.0',
  meson_version: '>= 1.4.0',
  default_options: [
    'c_std=c23',
    'warning_level=2', # -Wall -Wextra
    'buildtype=debugoptimized',
    'b_ndebug=if-release',
  ],
)

app_id = 'xyz.jpsystems.uvc-kvm-viewer'

cc = meson.get_compiler('c')
# Not a project argument, so it does not apply to vendored code. -Werror is left to
# -Dwerror=true, so a new warning from a future compiler does not break distro builds.
app_c_args = cc.get_supported_arguments('-Wconversion')

sdl3_dep = dependency('sdl3', version: '>= 3.2.0')
sdl3_ttf_dep = dependency('sdl3-ttf', version: '>= 3.2.0')
turbojpeg_dep = dependency('libturbojpeg', version: '>= 3.0')
inih_dep = dependency('inih')
threads_dep = dependency('threads')
m_dep = cc.find_library('m', required: false)

subdir('third_party/microui')

fs = import('fs')
font_path = get_option('font_path')
if not fs.is_file(font_path)
  warning('Inter font not found at @0@; set -Dfont_path to its location on the target system'.format(font_path))
endif

conf = configuration_data()
conf.set_quoted('APP_NAME', 'UVC KVM Viewer') # as in the .desktop file
conf.set_quoted('APP_ID', app_id)
conf.set_quoted('APP_VERSION', meson.project_version())
conf.set_quoted('FONT_PATH', font_path)
configure_file(output: 'build_config.h', configuration: conf)

src_inc = include_directories('src', 'src/dev', 'src/input', 'src/ui')

executable(meson.project_name(),
  'src/main.c',
  'src/app.c',
  'src/actions.c',
  'src/util.c',
  'src/inidoc.c',
  'src/config.c',
  'src/input/grab.c',
  'src/input/input.c',
  'src/input/keymap.c',
  'src/input/paste.c',
  'src/ui/ui.c',
  'src/ui/widgets.c',
  'src/ui/notify.c',
  'src/ui/dialogs.c',
  'src/ui/connect.c',
  'src/ui/toolbar.c',
  'src/ui/settings.c',
  'src/ui/extra_keys.c',
  'src/ui/info.c',
  'src/ui/shortcuts.c',
  'src/dev/audio.c',
  'src/dev/capture.c',
  'src/dev/ch9329.c',
  'src/dev/ch9329_proto.c',
  'src/dev/decode.c',
  'src/dev/devscan.c',
  'src/dev/format.c',
  'src/dev/serial.c',
  c_args: app_c_args,
  include_directories: src_inc,
  dependencies: [sdl3_dep, sdl3_ttf_dep, turbojpeg_dep, inih_dep, threads_dep, m_dep, microui_dep],
  install: true,
)

subdir('tests')

desktop_file = files('data' / app_id + '.desktop')
install_data(desktop_file, install_dir: get_option('datadir') / 'applications')

desktop_file_validate = find_program('desktop-file-validate', required: false)
if desktop_file_validate.found()
  test('desktop-file', desktop_file_validate, args: desktop_file)
endif
