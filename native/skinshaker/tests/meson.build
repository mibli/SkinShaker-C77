test_files = [
  'ExecutionHostTests.cpp',
]
foreach file : test_files
  cpp_format_files += [meson.current_source_dir() / file]
  cpp_test_files += [meson.current_source_dir() / file]
endforeach
if build_tests
  suite = executable('SkinShakerTests', files(test_files),
    dependencies: [skinshaker_execution_dep, gtest_dep],
    cpp_args: project_warnings, install: false)
  test('SkinShakerTests', suite, timeout: 20)
endif
