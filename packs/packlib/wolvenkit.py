"""Extract game resources and compile generated assets with WolvenKit CLI."""

import hashlib
import json
import shlex
import shutil
import struct
import subprocess
import tempfile
from collections import Counter
from pathlib import Path

from .redjson import depot, read_json, require, root

CLI_CALLS = Counter()


def fnv(path):
    """Return the game's FNV-1a resource ID for a depot path."""
    h = 14695981039346656037
    for byte in depot(path).encode("utf-8"):
        h = ((h ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def run(cli, *args):
    """Log and run a WolvenKit subcommand, raising on failure."""
    cmd = [cli, *map(str, args)]
    CLI_CALLS[" ".join(map(str, args[:2] if args[0] == "convert" else args[:1]))] += 1
    print("+", shlex.join(cmd), flush=True)
    subprocess.run(cmd, check=True)


class Assets:
    """Extract only requested files; cache keyed by installed archive metadata."""

    def __init__(self, game, cli, cache, exports=None, refresh=False):
        """Use an installed game with a versioned cache, or pre-exported JSON if supplied."""
        self.game, self.cli, self.exports = game, cli, exports
        self.archives = sorted(
            archive_path
            for sub in ("content", "ep1")
            for archive_path in (game / "archive/pc" / sub).glob("*.archive")
        )
        if exports is None:
            require(self.archives, f"No game archives found in {game / 'archive/pc'}")
        fingerprint = [
            (str(p.resolve()), p.stat().st_size, p.stat().st_mtime_ns) for p in self.archives
        ]
        key = hashlib.sha256(json.dumps(fingerprint).encode()).hexdigest()[:16]
        self.cache = cache / key
        if refresh and self.cache.exists():
            shutil.rmtree(self.cache)
        self.index = None

    def build_index(self):
        """Index the installed archives by resource ID on first use."""
        # RDAR index: 56-byte file entries. Read only the index, not compressed assets.
        self.index = {}
        for arc in self.archives:
            with arc.open("rb") as f:
                h = f.read(40)
                require(h[:4] == b"RDAR", f"Not a game archive: {arc}")
                offset, size = struct.unpack_from("<QI", h, 8)
                f.seek(offset)
                table = f.read(28)
                require(len(table) == 28, f"Truncated RDAR index: {arc}")
                count = struct.unpack_from("<I", table, 16)[0]
                require(28 + count * 56 <= size, f"Unsupported archive index: {arc}")
                entries = f.read(count * 56)
                require(len(entries) == count * 56, f"Truncated RDAR entries: {arc}")
                for rid, _, _, _, _, _, _, digest in struct.iter_unpack("<QqIIIII20s", entries):
                    self.index.setdefault(rid, []).append((arc, digest))

    def has(self, path):
        """Check whether the requested depot path is available."""
        if self.exports:
            try:
                self.export_path(path)
                return True
            except FileNotFoundError:
                return False
        if self.index is None:
            self.build_index()
        return fnv(path) in self.index

    def export_path(self, path):
        """Find a depot-matched or uniquely named JSON export."""
        found = self.exports / Path(str(path) + ".json")
        if found.is_file():
            return found
        hits = list(self.exports.rglob(path.name + ".json"))
        if not hits:
            raise FileNotFoundError(path)
        require(len(hits) == 1, f"Ambiguous export: {path}")
        return hits[0]

    def prefetch(self, paths):
        """Populate the existing JSON cache in dependency waves.

        Hash list extraction is supported by WolvenKit CLI, but different
        versions may emit known depot paths or numeric filenames. Never guess
        by basename in a multi-file extraction. Unidentified files fall back
        to get(), which has the proven one-hash path.
        """
        if self.exports:
            return
        if self.index is None:
            self.build_index()
        groups = {}
        for path in dict.fromkeys(paths):
            dest = self.cache / Path(str(path) + ".json")
            hits = self.index.get(fnv(path), [])
            if dest.is_file() or not hits or len({digest for _, digest in hits}) != 1:
                continue
            groups.setdefault(hits[0][0], []).append(path)
        if not groups:
            return
        with tempfile.TemporaryDirectory(prefix="pack-prefetch-") as work:
            folder = Path(work)
            named = folder / "named"
            named.mkdir()
            inputs = []
            for arc_index, (arc, members) in enumerate(groups.items()):
                extracted = folder / str(arc_index)
                extracted.mkdir()
                hashes = extracted / "hashes.txt"
                hashes.write_text("".join(f"{fnv(path)}\n" for path in members), encoding="utf-8")
                raw_dir = extracted / "raw"
                raw_dir.mkdir()
                try:
                    selector = fnv(members[0]) if len(members) == 1 else hashes
                    run(self.cli, "unbundle", arc, "--hash", selector, "-o", raw_dir)
                except subprocess.CalledProcessError:
                    print(
                        f"Batch extraction unavailable for {arc.name}; using individual fallback",
                        flush=True,
                    )
                    continue
                files = [p for p in raw_dir.rglob("*") if is_cr2w(p)]
                for path in members:
                    hash_name = str(fnv(path))
                    matches = [
                        f
                        for f in files
                        if f.relative_to(raw_dir).parts[-len(path.parts) :] == path.parts
                        or f.name == hash_name
                        or f.stem == hash_name
                    ]
                    if len(members) == 1 and len(files) == 1:
                        matches = files
                    if len(matches) != 1:
                        continue
                    raw = named / f"{len(inputs):04d}_{path.name}"
                    shutil.copyfile(matches[0], raw)
                    inputs.append((raw, path))
            for group in chunks(inputs):
                output = folder / "json"
                output.mkdir(exist_ok=True)
                try:
                    run(self.cli, "convert", "serialize", *(f for f, _ in group), "-o", output)
                except subprocess.CalledProcessError:
                    print(
                        "Batch JSON conversion unavailable; using individual fallback", flush=True
                    )
                for raw, path in group:
                    exported = output / (raw.name + ".json")
                    if not exported.is_file():
                        continue
                    try:
                        doc = read_json(exported)
                        root(doc)
                    except (ValueError, KeyError, TypeError):
                        continue
                    dest = self.cache / Path(str(path) + ".json")
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    dest.write_text(json.dumps(doc), encoding="utf-8")

    def get(self, path):
        """Load a resource document, extracting and caching it if necessary."""
        if self.exports:
            return read_json(self.export_path(path))
        dest = self.cache / Path(str(path) + ".json")
        if dest.is_file():
            return read_json(dest)
        if self.index is None:
            self.build_index()
        hits = self.index.get(fnv(path), [])
        require(hits, f"Game resource not found: {path}")
        require(
            len({digest for _, digest in hits}) == 1,
            f"Different archive versions of {path}; use --exports to select the correct one",
        )
        arc = hits[0][0]
        dest.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="pack-extract-") as work:
            folder = Path(work)
            run(self.cli, "unbundle", arc, "--hash", fnv(path), "-o", folder)
            files = [p for p in folder.rglob("*") if is_cr2w(p)]
            require(len(files) == 1, f"Expected one CR2W for {path}, got {len(files)}")
            raw = folder / "named" / path.name
            raw.parent.mkdir()
            shutil.copyfile(files[0], raw)
            out = folder / "json"
            out.mkdir()
            run(self.cli, "convert", "serialize", raw, "-o", out)
            exported = out / (path.name + ".json")
            require(exported.is_file(), f"Missing JSON export {path}")
            doc = read_json(exported)
            dest.write_text(json.dumps(doc), encoding="utf-8")
        return doc


def is_cr2w(path):
    """Check that the file exists and starts with the CR2W binary signature."""
    if not path.is_file():
        return False
    with path.open("rb") as stream:
        return stream.read(4) == b"CR2W"


def chunks(items, size=48):
    """Bound command-line length for both Linux and Windows."""
    for start in range(0, len(items), size):
        yield items[start : start + size]


def compile_sources(cli, sources, source, staging):
    """Batch across depot directories using unique temporary file names.

    JSON headers and references retain their real depot paths. Only temporary
    filenames change; compiled binaries are restored to the exact paths
    expected by ArchiveXL before packing. Fall back to the proven directory
    batches when a CLI version cannot emit the expected flat outputs.
    """
    pairs = [(f, staging / f.relative_to(source).with_suffix("")) for f in sources]
    with tempfile.TemporaryDirectory(prefix="pack-compile-") as work:
        work = Path(work)
        for group in chunks(pairs):
            incoming = work / "input"
            outgoing = work / "output"
            incoming.mkdir()
            outgoing.mkdir()
            inputs = []
            for i, (src, dst) in enumerate(group):
                temporary = incoming / f"{i:04d}_{src.name}"
                shutil.copyfile(src, temporary)
                inputs.append((temporary, dst))
            try:
                run(cli, "convert", "deserialize", *(f for f, _ in inputs), "-o", outgoing)
            except subprocess.CalledProcessError:
                print("Flat conversion batch failed; using directory fallback", flush=True)
            for temporary, dst in inputs:
                compiled = outgoing / temporary.with_suffix("").name
                if is_cr2w(compiled):
                    dst.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(compiled, dst)
            shutil.rmtree(incoming)
            shutil.rmtree(outgoing)

    missing = {}
    for src, dst in pairs:
        if not is_cr2w(dst):
            missing.setdefault(dst.parent, []).append((src, dst))
    for folder, group in missing.items():
        folder.mkdir(parents=True, exist_ok=True)
        try:
            run(cli, "convert", "deserialize", *(f for f, _ in group), "-o", folder)
        except subprocess.CalledProcessError:
            if len(group) == 1:
                raise
            print(f"Directory conversion failed for {folder}; retrying individually", flush=True)
        for src, dst in group:
            if not is_cr2w(dst) and len(group) > 1:
                run(cli, "convert", "deserialize", src, "-o", folder)
            require(is_cr2w(dst), f"Missing compiled resource: {dst}")


def build_archive(cli, sources, source, staging, install):
    """Compile the selected JSON resources and return the archive in the install tree."""
    require(
        sources
        and all(
            path.name.endswith(
                (
                    ".mi.json",
                    ".mt.json",
                    ".mlsetup.json",
                    ".mltemplate.json",
                    ".mesh.json",
                    ".app.json",
                    ".csv.json",
                )
            )
            for path in sources
        ),
        "Unexpected or empty resource list",
    )
    compile_sources(cli, sources, source, staging)
    mod = install / "archive/pc/mod"
    run(cli, "pack", staging, "-o", mod)
    archive = mod / f"{staging.name}.archive"
    require(archive.is_file(), f"Missing packed archive: {archive}")

    with archive.open("rb") as stream:
        require(stream.read(4) == b"RDAR", f"Invalid packed archive: {archive}")

    return archive


def stage_install(install, output, *, obsolete=()):
    """Copy the generated tree after packing, removing only named obsolete files."""
    require(install.resolve() != output.resolve(), "Choose a separate staging destination")

    for path in sorted(install.rglob("*")):
        if path.is_file():
            target = output / path.relative_to(install)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)

    for path in obsolete:
        if not (install / path).is_file():
            (output / path).unlink(missing_ok=True)
