#!/usr/bin/env bash
set -eu

output=$(realpath -m "$1")
pack_dir=$(realpath "$2")
mode=$3
python=$4
game=$5
wolvenkit=$6

if [[ "$mode" != scp ]]; then
    if [[ -z "$game" || ! -d "$game" ]]; then
        printf 'Set -Dgame_dir to a game installation for pack generation.\n' >&2
        exit 1
    fi

    cd "$(dirname "$(dirname "$pack_dir")")"
    case "$mode" in
        sss) "$python" "$pack_dir/generate.py" --game "$game" --cli "$wolvenkit" --config "$pack_dir/presets.yaml" ;;
        ssm) "$python" "$pack_dir/generate.py" --game "$game" --cli "$wolvenkit" --models all ;;
        *) exit 1 ;;
    esac
    pack_dir="$pack_dir/build"
fi

stage=$(mktemp -d "$(dirname "$output")/.pack.XXXXXX")
trap 'rm -rf "$stage"' EXIT
(cd "$pack_dir" && zip -qr "$stage/package.zip" .)
mv -f "$stage/package.zip" "$output"
