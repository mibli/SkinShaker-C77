#!/usr/bin/env bash
set -eu

cli=$1
src=$2
baseline=$3

if [[ ! -f "$baseline" ]]; then
    printf 'REDscript dependency bundle missing: %s\nSet -Dredscript_baseline to the compiled vanilla + Codeware + TweakXL cache.\n' "$baseline" >&2
    exit 1
fi

log=$(mktemp)
trap 'rm -f "$log"' EXIT
status=0
"$cli" lint --src "$src" -b "$baseline" >"$log" 2>&1 || status=$?
cat "$log"

# The older lint CLI can return zero even when its diagnostic output reports failure.
if (( status != 0 )) || ! grep -Fq 'Lint successful' "$log"; then
    printf 'REDscript lint did not report success.\n' >&2
    exit 1
fi
