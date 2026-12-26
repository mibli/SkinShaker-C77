project('googletest', 'cpp', version: '1.15.2', default_options: ['cpp_std=c++20'])

gtest_inc = include_directories('googletest/include', is_system: true)
gtest_threads = dependency('threads')
gtest_main_lib = static_library('gtest_main',
  files('googletest/src/gtest-all.cc', 'googletest/src/gtest_main.cc'),
  include_directories: [gtest_inc, include_directories('googletest')],
  dependencies: gtest_threads,
  install: false,
)
gtest_main_dep = declare_dependency(link_with: gtest_main_lib,
  include_directories: gtest_inc, dependencies: gtest_threads)
