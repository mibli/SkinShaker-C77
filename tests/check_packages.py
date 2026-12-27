"""Extract and exercise each package without installing it on the build host."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def run(*cmd, **kwargs):
    return subprocess.check_output(cmd, **kwargs)


def manifest(root):
    return {path.relative_to(root): (path.readlink() if path.is_symlink() else
            (path.stat().st_mode & 0o777, path.read_bytes()))
            for path in root.rglob('*') if path.is_symlink() or path.is_file()}


def check(package, expected, version):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        if package.suffix == '.deb':
            data = next(n for n in run('bsdtar', 'tf', package).decode().splitlines()
                        if n.startswith('data.tar'))
            payload = run('bsdtar', 'xOf', package, data)
            run('bsdtar', 'xf', '-', '-C', root, input=payload)
        else:
            run('bsdtar', 'xf', package, '-C', root)
        actual = manifest(root / 'usr')
        mismatches = [p for p in actual.keys() | expected.keys() if actual.get(p) != expected.get(p)]
        if mismatches:
            raise RuntimeError(f'{package}: unexpected payload {mismatches}')
        program = root / 'usr/bin/obs-control'
        env = dict(os.environ, HOME=tmp, PATH=f'{Path(sys.executable).parent}:{os.defpath}')
        env.pop('PYTHONPATH', None)
        def invoke(arg):
            return run(program, arg, env=env, cwd=tmp, text=True).strip()

        if invoke('--version') != f'obs-control {version}':
            raise RuntimeError('Incorrect version')
        invoke('--init')
        settings = root / '.config/obs-control'
        config = settings / 'config.yaml'
        credentials = settings / 'credentials.env'
        if config.read_bytes() != Path('config.yaml').read_bytes() or credentials.stat().st_mode & 0o077:
            raise RuntimeError('Incorrect initial configuration or permissions')
        for path in (config, credentials):
            path.write_text('keep me')
        invoke('--init')
        if any(path.read_text() != 'keep me' for path in (config, credentials)):
            raise RuntimeError('Existing user settings were overwritten')
        print(f'{package}: payload, launcher and initialization OK')


if __name__ == '__main__':
    expected = manifest(Path('build/root/usr'))
    version = Path('VERSION').read_text().strip()
    for pattern in (f'*_{version}-*_*.deb', f'*-{version}-*.*.rpm', f'*-{version}-*.pkg.tar.zst'):
        package, = Path('dist').glob(pattern)
        check(package, expected, version)
