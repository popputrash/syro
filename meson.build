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
wld_dep = dependency('wld')
wayland_server_dep = dependency('wayland-server')
wayland_client_dep = dependency('wayland-client')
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
    'src/wm/visual.c',
    'src/wm/input.c',
    'src/wm/anim.c',
    'src/wm/ipc.c',
  ),
  include_directories : src_inc,
  link_with : syro_core_lib,
  dependencies : [swc_dep, wld_dep, wayland_server_dep, libinput_dep, xkbcommon_dep, m_dep],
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

wayland_scanner = find_program('wayland-scanner')

xdg_shell_client_h = custom_target(
  'xdg-shell-client-protocol.h',
  input : files('protocol/xdg-shell.xml'),
  output : 'xdg-shell-client-protocol.h',
  command : [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
)

xdg_shell_proto_c = custom_target(
  'xdg-shell-protocol.c',
  input : files('protocol/xdg-shell.xml'),
  output : 'xdg-shell-protocol.c',
  command : [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
)

layer_shell_client_h = custom_target(
  'wlr-layer-shell-unstable-v1-client-protocol.h',
  input : files('protocol/wlr-layer-shell-unstable-v1.xml'),
  output : 'wlr-layer-shell-unstable-v1-client-protocol.h',
  command : [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
)

layer_shell_proto_c = custom_target(
  'wlr-layer-shell-unstable-v1-protocol.c',
  input : files('protocol/wlr-layer-shell-unstable-v1.xml'),
  output : 'wlr-layer-shell-unstable-v1-protocol.c',
  command : [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
)

executable(
  'syro-bg',
  [
    files('tools/syro-bg.c'),
    xdg_shell_client_h,
    xdg_shell_proto_c,
    layer_shell_client_h,
    layer_shell_proto_c,
  ],
  include_directories : src_inc,
  link_with : syro_core_lib,
  dependencies : [wld_dep, wayland_client_dep, m_dep],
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
