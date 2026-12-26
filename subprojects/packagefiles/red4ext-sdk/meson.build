project('red4ext-sdk', 'cpp', version: '1.1.0', default_options: ['cpp_std=c++20'])

# The pinned header-only SDK already ships Version.hpp. Keep the spelling
# workaround in the build tree rather than modifying the upstream checkout.
fs = import('fs')
if build_machine.system() == 'linux' and not fs.is_dir(meson.current_source_dir() / 'include/RED4ext/rtti')
  case_root = meson.current_build_dir() / 'include/RED4ext'
  run_command(find_program('mkdir', native: true), '-p', case_root, check: true)
  run_command(find_program('ln', native: true), '-sfn',
    meson.current_source_dir() / 'include/RED4ext/RTTI', case_root / 'rtti', check: true)
endif

red4ext_dep = declare_dependency(include_directories: include_directories('include', 'vendor/D3D12MemAlloc', is_system: true))
red4ext_license = files('LICENSE.md')
