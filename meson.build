project('SkinShaker', 'cpp',
  meson_version: '>=1.3.0',
  default_options: ['cpp_std=c++20', 'buildtype=release', 'b_ndebug=if-release'],
)

cpp = meson.get_compiler('cpp')
plugin_option = get_option('build_plugin')
build_plugin = plugin_option.enabled() or (plugin_option.auto() and host_machine.system() == 'windows')
build_tests = get_option('build_tests')

if build_plugin and (host_machine.system() != 'windows' or host_machine.cpu_family() != 'x86_64' or cpp.get_argument_syntax() != 'msvc')
  error('SkinShaker requires Windows x86-64 and the Microsoft C++ ABI. Use meson/windows-msvc.ini on Linux.')
endif
if build_tests and meson.is_cross_build()
  error('Run the SDK-independent tests in a native host build.')
endif

project_warnings = cpp.get_argument_syntax() == 'msvc' ? ['/W4', '/WX'] : ['-Wall', '-Wextra', '-Wpedantic', '-Werror']
windows_defines = ['-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX']
threads = dependency('threads')
bash = find_program('bash', native: true)
fs = import('fs')
source_root = meson.project_source_root()
build_root = meson.project_build_root()
archive_script = source_root / 'tools/archive.sh'

version_file = vcs_tag(
  input: 'tools/version.txt.in',
  output: 'version.txt',
  command: [bash, source_root / 'tools/git-version.sh', source_root],
  fallback: 'dev-unknown')
alias_target('version', version_file)

if build_plugin
  sdk = subproject('red4ext-sdk')
  red4ext_dep = sdk.get_variable('red4ext_dep')
  red4ext_license = sdk.get_variable('red4ext_license')
  logging = subproject('spdlog')
  spdlog_dep = logging.get_variable('spdlog_dep')
  spdlog_license = logging.get_variable('spdlog_license')
  fmt_license = logging.get_variable('fmt_license')
endif
if build_tests
  gtest_dep = dependency('gtest_main', method: 'pkg-config', required: false)
  if not gtest_dep.found()
    gtest_dep = subproject('googletest').get_variable('gtest_main_dep')
  endif
endif

cpp_format_files = []
cpp_lint_files = []
cpp_test_files = []
subdir('native/ironfixer')
subdir('native/skinshaker')
subdir('tools')
subdir('packs')

summary({'Windows plugin': build_plugin, 'Host tests': build_tests,
         'Target system': host_machine.system(), 'CPU': host_machine.cpu_family()}, section: 'SkinShaker')
