#!/usr/bin/env bash
set -eu

cli=$1
game=$2
output=$3

if [[ -z "$game" || ! -f "$game/r6/cache/final.redscripts" ]]; then
    printf 'Set -Dgame_dir to a game installation containing r6/cache/final.redscripts.\n' >&2
    exit 1
fi

codeware=$(find "$game/red4ext/plugins/Codeware" -maxdepth 1 -type d -iname scripts -print -quit)
tweakxl=$(find "$game/red4ext/plugins/TweakXL" -maxdepth 1 -type d -iname scripts -print -quit)
if [[ -z "$codeware" || -z "$tweakxl" ]]; then
    printf 'Codeware and TweakXL script directories are required.\n' >&2
    exit 1
fi

mkdir -p "$(dirname "$output")"
stage=$(mktemp -d "$(dirname "$output")/.deps.XXXXXX")
trap 'rm -rf "$stage"' EXIT

"$cli" compile -s "$codeware" -s "$tweakxl" -b "$game/r6/cache/final.redscripts" -o "$stage/bundle.redscripts"
test -s "$stage/bundle.redscripts"
mv -f "$stage/bundle.redscripts" "$output"
