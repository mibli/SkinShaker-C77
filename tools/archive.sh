#!/usr/bin/env bash
set -eu

fail() {
    printf '%s\n' "$*" >&2
    exit 1
}

output=
entries=()

while getopts ':t:a:' option; do
    case "$option" in
        t) output=$OPTARG ;;
        a) entries+=("$OPTARG") ;;
        *) fail 'Usage: archive.sh -t output.zip -a source:destination[+mode] ...' ;;
    esac
done
shift "$((OPTIND - 1))"

[[ -n "$output" && ${#entries[@]} -gt 0 && $# -eq 0 ]] ||
    fail 'Usage: archive.sh -t output.zip -a source:destination[+mode] ...'

output=$(realpath -m -- "$output")
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT

for entry in "${entries[@]}"; do
    source=${entry%%:*}
    destination=${entry#*:}
    mode=

    [[ "$entry" == *:* && -n "$source" ]] || fail "Invalid archive entry: $entry"

    if [[ "$destination" == *+* ]]; then
        mode=${destination##*+}
        destination=${destination%+*}
        [[ "$mode" =~ ^[0-7]{3,4}$ ]] || fail "Invalid permissions: $entry"
    fi

    [[ -n "$destination" && "$destination" != /* && "/$destination/" != */../* ]] ||
        fail "Destination must be relative to the archive: $entry"

    target="$stage/$destination"

    if [[ -d "$source" ]]; then
        [[ -z "$mode" ]] || fail "Explicit permissions are supported only for files: $entry"
        mkdir -p -- "$target"
        cp -a -- "$source"/. "$target"/
    elif [[ -f "$source" ]]; then
        mkdir -p -- "$(dirname -- "$target")"
        if [[ -n "$mode" ]]; then
            install -m "$mode" -- "$source" "$target"
        else
            cp -a -- "$source" "$target"
        fi
    else
        fail "Missing archive source: $source"
    fi
done

mkdir -p -- "$(dirname -- "$output")"
rm -f -- "$output"
(cd "$stage" && zip -qr "$output" .)
