#!/usr/bin/env bash
set -eu
cd "$1"
shift
exec "$@"
