#!/usr/bin/env bash
set -euo pipefail
if [ "$#" -ne 1 ]; then
    echo "Usage: $0 /path/to/smart_clock_v6_3" >&2
    exit 2
fi
old="$(realpath "$1")"
cd "$(dirname "$0")"
root="$(realpath ../..)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
includes=(-I "$root/tests/host/stubs" -I "$root/main" -I "$root/main/core" -I "$root/main/services")

g++ -std=c++17 "${includes[@]}" -Dapp_task=baseline_app_task -c "$old/main/core/app_fsm.cpp" -o "$out/old.o"
g++ -std=c++17 "${includes[@]}" -c "$root/main/core/app_fsm.cpp" -o "$out/new.o"
g++ -std=c++17 "${includes[@]}" fsm_differential.cpp "$out/old.o" "$out/new.o" -o "$out/compare"
"$out/compare"
