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

src_inc = include_directories('src')

syro_core_lib = static_library(
  'syro_core',
  files(
    'src/core/core.c',
    'src/core/canvas.c',
    'src/core/window_model.c',
  ),
  include_directories : src_inc,
  dependencies : [m_dep],
)

test_exe = executable(
  'syro_tests',
  files(
    'tests/test_main.c',
    'tests/test_canvas.c',
    'tests/test_window_model.c',
  ),
  include_directories : src_inc,
  link_with : syro_core_lib,
  dependencies : [m_dep],
)

test('syro_core_tests', test_exe)
