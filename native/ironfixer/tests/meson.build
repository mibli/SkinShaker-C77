test_files = [
  'PipelineTests.cpp',
  'ExecutionQueueTests.cpp',
  'NativeExecutionBoundaryTests.cpp',
  'NativeFlightRegistryTests.cpp',
  'AppearanceReconciliationTests.cpp',
]
foreach file : test_files
  cpp_format_files += [meson.current_source_dir() / file]
  cpp_test_files += [meson.current_source_dir() / file]
endforeach
if build_tests
  suite = executable('IronFixerTests', files(test_files),
    dependencies: [ironfixer_dep, gtest_dep],
    cpp_args: project_warnings, install: false)
  test('IronFixerTests', suite, timeout: 30)
endif
