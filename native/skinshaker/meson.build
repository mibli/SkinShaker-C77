execution_files = [
  'src/ExecutionHost.hpp',
  'src/ExecutionHost.cpp',
]
plugin_files = [
  'src/Diagnostics.hpp',
  'src/Diagnostics.cpp',
  'src/Plugin.cpp',
  'src/RecordProbe.hpp',
  'src/RecordProbe.cpp',
  'src/EngineNotificationProbe.hpp',
  'src/EngineNotificationProbe.cpp',
  'src/MaterialApplicationProbe.hpp',
  'src/MaterialApplicationProbe.cpp',
]

foreach file : execution_files + plugin_files
  cpp_format_files += [meson.current_source_dir() / file]
endforeach

if build_plugin or build_tests
  execution_inc = include_directories('src')
  execution = static_library('SkinShakerExecution', files(execution_files),
    include_directories: execution_inc, dependencies: ironfixer_dep,
    cpp_args: project_warnings, install: false)
  skinshaker_execution_dep = declare_dependency(link_with: execution,
    include_directories: execution_inc, dependencies: ironfixer_dep)
  foreach file : execution_files
    if file.endswith('.cpp')
      cpp_lint_files += [meson.current_source_dir() / file]
    endif
  endforeach
endif

subdir('tests')

if build_plugin
  plugin = shared_module('SkinShaker', files(plugin_files),
    dependencies: [skinshaker_execution_dep, ironfixer_dep, red4ext_dep, spdlog_dep],
    cpp_args: project_warnings + windows_defines,
    name_prefix: '',
    install: true, install_dir: 'red4ext/plugins/SkinShaker')
  foreach file : plugin_files
    if file.endswith('.cpp')
      cpp_lint_files += [meson.current_source_dir() / file]
    endif
  endforeach
  install_data(red4ext_license, install_dir: 'red4ext/plugins/SkinShaker/licenses',
    rename: ['RED4ext.SDK-LICENSE.md'])
  install_data(spdlog_license, install_dir: 'red4ext/plugins/SkinShaker/licenses',
    rename: ['spdlog-LICENSE.txt'])
  install_data(fmt_license, install_dir: 'red4ext/plugins/SkinShaker/licenses')

  alias_target('native', plugin)
  native_package = custom_target('native-package',
    input: [plugin] + red4ext_license + spdlog_license + fmt_license,
    output: 'SkinShaker-native.zip',
    command: [bash, archive_script, '-t', '@OUTPUT@',
      '-a', '@INPUT0@:red4ext/plugins/SkinShaker/SkinShaker.dll+0644',
      '-a', '@INPUT1@:red4ext/plugins/SkinShaker/licenses/RED4ext.SDK-LICENSE.md+0644',
      '-a', '@INPUT2@:red4ext/plugins/SkinShaker/licenses/spdlog-LICENSE.txt+0644',
      '-a', '@INPUT3@:red4ext/plugins/SkinShaker/licenses/fmt.license.rst+0644'],
    depend_files: archive_script,
    build_by_default: false)
  custom_target('runtime', input: native_package, output: 'SkinShaker.zip',
    command: [find_program('cp', native: true), '@INPUT@', '@OUTPUT@'],
    build_by_default: false)
endif
