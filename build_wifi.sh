#!/bin/sh
set -e
cd "$(dirname "$0")"
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$PWD/tooling/jieli/toolchain}"
export AC79_SDK="${AC79_SDK:-$PWD/tooling/ac79-sdk}"
PY="${PYTHON:-python3}"
exec "$PY" tools/build_wifi.py app "$@"
