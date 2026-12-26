#!/usr/bin/env bash
set -euo pipefail

repo=${1:-$(dirname "$0")/..}
day=$(git -C "$repo" show -s --format=%cs HEAD)
count=$(git -C "$repo" log --first-parent --format=%cs HEAD | grep -Fxc "$day")

printf 'd%s.%s\n' "${day//-/.}" "$count"
