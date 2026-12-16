#!/usr/bin/env bash
# Build the headless OpenXR runtime (x86-64 Windows DLL; runs in the game process natively or under Wine+FEX).
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../out/xr
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -Wno-unused-parameter -shared -static-libgcc -Iinclude \
  -o ../out/xr/tmwxr.dll tmwxr.c -ld3d11 -ldxgi -ldxguid -Wl,--kill-at
cp tmwxr.json ../out/xr/
objdump -p ../out/xr/tmwxr.dll | grep -E 'xrNegotiate|DLL Name' | head
ls -la ../out/xr
