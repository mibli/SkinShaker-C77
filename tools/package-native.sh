#!/usr/bin/env bash
set -eu

output=$(realpath -m "$1")
dll=$(realpath "$2")
sdk_license=$(realpath "$3")
spdlog_license=$(realpath "$4")
fmt_license=$(realpath "$5")
stage=$(mktemp -d "$(dirname "$output")/.native-package.XXXXXX")
trap 'rm -rf "$stage"' EXIT

plugin_dir="$stage/red4ext/plugins/SkinShaker"
install -Dm0644 "$dll" "$plugin_dir/SkinShaker.dll"
install -Dm0644 "$sdk_license" "$plugin_dir/licenses/RED4ext.SDK-LICENSE.md"
install -Dm0644 "$spdlog_license" "$plugin_dir/licenses/spdlog-LICENSE.txt"
install -Dm0644 "$fmt_license" "$plugin_dir/licenses/fmt.license.rst"

(cd "$stage" && zip -qr "$stage/package.zip" red4ext)
mv -f "$stage/package.zip" "$output"
