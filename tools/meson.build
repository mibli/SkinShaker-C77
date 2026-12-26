# Look up build-machine tools independently of the Windows toolchain.
# Missing optional tools should not prevent unrelated targets from building.
tool_names = ['ruff', 'stylua', 'lua-language-server', 'clang-format', 'clang-tidy', 'python3', 'wolvenkit-cli']
tool_paths = {}
foreach name : tool_names
  program = find_program(name, native: true, required: false)
  tool_paths += {name: program.found() ? program.full_path() : name}
endforeach
ruff = tool_paths['ruff']
stylua = tool_paths['stylua']
lua_ls = tool_paths['lua-language-server']
clang_format = tool_paths['clang-format']
clang_tidy = tool_paths['clang-tidy']
python = tool_paths['python3']
wolvenkit = tool_paths['wolvenkit-cli']

lint_cli = find_program('redscript_lint', 'redscript-cli-0.5.32', 'redscript-cli',
  dirs: [source_root / '.tools/bin'], native: true, required: false)
format_cli = find_program('redscript_format', 'redscript-cli',
  dirs: [source_root / '.tools/bin'], native: true, required: false)
redscript_lint = lint_cli.found() ? lint_cli.full_path() : 'redscript-cli'
redscript_format = format_cli.found() ? format_cli.full_path() : 'redscript-cli'

redscript_baseline = get_option('redscript_baseline')
if redscript_baseline == ''
  redscript_baseline = source_root / '.tools/bin/skinshaker-deps-0.5.32.redscripts'
elif not fs.is_absolute(redscript_baseline)
  redscript_baseline = source_root / redscript_baseline
endif
game_dir = get_option('game_dir')
if game_dir != '' and not fs.is_absolute(game_dir)
  game_dir = source_root / game_dir
endif

runner = files('run-in-dir.sh')
runtime_dir = source_root / 'runtime'
reds_dir = runtime_dir / 'r6/scripts'
lua_dir = runtime_dir / 'bin/x64/plugins/cyber_engine_tweaks/mods'
python_dirs = ['packs', 'tools']

lint_python = run_target('lint-python', command: [bash, runner, source_root,
  ruff, 'check', python_dirs])
check_python = run_target('check-python', command: [bash, runner, source_root,
  ruff, 'format', '--check', python_dirs])
format_python = run_target('format-python', command: [bash, runner, source_root,
  bash, '-c', '"$1" check --select I --fix packs tools && "$1" format packs tools', '_', ruff])
run_target('fix-python', command: [bash, runner, source_root, ruff, 'check', '--fix', python_dirs])
run_target('fix-python-unsafe', command: [bash, runner, source_root, ruff, 'check', '--fix', '--unsafe-fixes', python_dirs])

lint_lua = run_target('lint-lua', command: [bash, runner, source_root, lua_ls,
  '--check', lua_dir, '--checklevel=Warning'])
check_lua = run_target('check-lua', command: [bash, runner, source_root, stylua, '--check', lua_dir])
format_lua = run_target('format-lua', command: [bash, runner, source_root, stylua, lua_dir])

lint_reds = run_target('lint-reds', command: [bash, runner, runtime_dir,
  bash, source_root / 'tools/lint-redscript.sh', redscript_lint, reds_dir, redscript_baseline])
check_reds = run_target('check-reds', command: [bash, runner, runtime_dir,
  redscript_format, 'format', '--check', '--src', reds_dir])
format_reds = run_target('format-reds', command: [bash, runner, runtime_dir,
  redscript_format, 'format', '--src', reds_dir, '--save'])

# Explicit maintenance target. Normal lint never writes the shared game or tool cache.
run_target('dependency-cache', command: [bash, runner, source_root,
  bash, source_root / 'tools/build-redscript-cache.sh', redscript_lint, game_dir, redscript_baseline])

lint_cpp = run_target('lint-cpp', command: [bash, runner, source_root, clang_tidy,
  '-p', build_root, cpp_lint_files])
check_cpp = run_target('check-cpp', command: [bash, runner, source_root, clang_format,
  '--dry-run', '--Werror', cpp_format_files])
format_cpp = run_target('format-cpp', command: [bash, runner, source_root, clang_format,
  '-i', cpp_format_files])
if build_tests
  run_target('lint-cpp-tests', command: [bash, runner, source_root, clang_tidy,
    '-p', build_root, cpp_test_files])
endif

alias_target('lint', lint_python, lint_lua, lint_reds, lint_cpp)
alias_target('check', check_python, check_lua, check_reds, check_cpp)
alias_target('format', format_python, format_lua, format_reds, format_cpp)
