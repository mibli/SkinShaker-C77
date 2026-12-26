project('spdlog', 'cpp', version: '1.17.0', default_options: ['cpp_std=c++20'])

# Match our existing private static spdlog build with bundled fmt.
spdlog_inc = include_directories('include', is_system: true)
spdlog_threads = dependency('threads')
spdlog_defines = ['-DSPDLOG_COMPILED_LIB', '-DSPDLOG_DISABLE_DEFAULT_LOGGER', '-DSPDLOG_WCHAR_FILENAMES']
spdlog_lib = static_library('spdlog', files(
    'src/spdlog.cpp', 'src/stdout_sinks.cpp', 'src/color_sinks.cpp',
    'src/file_sinks.cpp', 'src/async.cpp', 'src/cfg.cpp',
    'src/bundled_fmtlib_format.cpp'),
  include_directories: spdlog_inc,
  dependencies: spdlog_threads,
  cpp_args: spdlog_defines,
  install: false,
)
spdlog_dep = declare_dependency(link_with: spdlog_lib,
  include_directories: spdlog_inc, dependencies: spdlog_threads,
  compile_args: spdlog_defines)
spdlog_license = files('LICENSE')
fmt_license = files('include/spdlog/fmt/bundled/fmt.license.rst')
