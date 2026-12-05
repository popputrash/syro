project(
  'syro',
  'c',
  version : '0.0.1',
  meson_version : '>=0.60.0',
  default_options : [
    'c_std=c11',
    'warning_level=2',
    'werror=true',
  ],
)

cc = meson.get_compiler('c')
m_dep = cc.find_library('m', required : false)

swc_dep = dependency('swc')
wayland_server_dep = dependency('wayland-server')
libinput_dep = dependency('libinput')
xkbcommon_dep = dependency('xkbcommon')

src_inc = include_directories('src')

syro_core_lib = static_library(
  'syro_core',
  files(
    'src/core/core.c',
    'src/core/canvas.c',
    'src/core/config.c',
    'src/core/grid.c',
    'src/core/ipc_proto.c',
    'src/core/physics.c',
    'src/core/spatial.c',
    'src/core/window_model.c',
  ),
  include_directories : src_inc,
  dependencies : [m_dep],
)

executable(
  'syro',
  files(
    'src/wm/main.c',
    'src/wm/view.c',
    'src/wm/input.c',
    'src/wm/anim.c',
    'src/wm/ipc.c',
  ),
  include_directories : src_inc,
  link_with : syro_core_lib,
  dependencies : [swc_dep, wayland_server_dep, libinput_dep, xkbcommon_dep, m_dep],
  c_args : ['-D_POSIX_C_SOURCE=200809L'],
  install : true,
)

executable(
  'syroctl',
  files(
    'src/ctl/syroctl.c',
  ),
  include_directories : src_inc,
  link_with : syro_core_lib,
  dependencies : [m_dep],
  c_args : ['-D_POSIX_C_SOURCE=200809L'],
  install : true,
)

test_exe = executable(
  'syro_tests',
  files(
    'tests/test_main.c',
    'tests/test_canvas.c',
    'tests/test_config.c',
    'tests/test_grid.c',
    'tests/test_ipc_proto.c',
    'tests/test_physics.c',
    'tests/test_spatial.c',
    'tests/test_window_model.c',
  ),
  include_directories : src_inc,
  link_with : syro_core_lib,
  dependencies : [m_dep],
)

test('syro_core_tests', test_exe)
