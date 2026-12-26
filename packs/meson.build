custom_target('scp',
  output: 'SkinShaker-SCP.zip',
  command: [bash, archive_script, '-t', '@OUTPUT@',
    '-a', (meson.current_source_dir() / 'scp') + ':.'],
  depend_files: archive_script,
  build_always_stale: true,
  build_by_default: false)

foreach pack : ['sss', 'ssm']
  install_tree = meson.current_build_dir() / (pack + '-install')
  generator = meson.current_source_dir() / pack / 'generate.py'
  generator_args = pack == 'sss' ? ['--config', meson.current_source_dir() / pack / 'presets.yaml'] : ['--models', 'all']

  generated = custom_target('generate-' + pack,
    output: pack + '-generated.stamp',
    command: [bash, '-c', 'stamp=$1; shift; "$@" && touch "$stamp"',
      '_', '@OUTPUT@', python, generator,
      '--game', game_dir, '--cli', wolvenkit, '--output', install_tree, generator_args],
    build_always_stale: true,
    build_by_default: false)

  custom_target(pack,
    output: 'SkinShaker-' + pack.to_upper() + '.zip',
    command: [bash, archive_script, '-t', '@OUTPUT@', '-a', install_tree + ':.'],
    input: generated,
    depend_files: archive_script,
    build_by_default: false)
endforeach
