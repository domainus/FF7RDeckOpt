#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
x86_64-w64-mingw32-g++ -O3 -std=c++20 -shared \
    -static -static-libgcc -static-libstdc++ \
    -Isrc -DWIN32_LEAN_AND_MEAN -DNOMINMAX \
    -Wl,--enable-stdcall-fixup \
    src/d3d12_opt.cpp src/d3d12.def \
    -o build/d3d12.dll \
    -luser32 -lkernel32 -luuid
ls -lh build/d3d12.dll
objdump -p build/d3d12.dll | grep -A 25 "Export Table" || true
