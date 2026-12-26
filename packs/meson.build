pack_script = source_root / 'tools/package-pack.sh'
foreach pack : ['scp', 'sss', 'ssm']
  custom_target(pack,
    output: 'SkinShaker-' + pack.to_upper() + '.zip',
    command: [bash, pack_script, '@OUTPUT@', meson.current_source_dir() / pack,
      pack, python, game_dir, wolvenkit],
    depend_files: pack_script,
    build_always_stale: true,
    build_by_default: false)
endforeach
