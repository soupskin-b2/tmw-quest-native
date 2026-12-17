#!/usr/bin/env bash
# Build the Branch B hybrid pieces (x86-64 Windows PE; run natively on Windows and inside Wine+FEX on Quest).
#   out/hybrid/tmw_launch.exe  launcher (suspended start, nullrhi_render patches, DLL injection)
#   out/hybrid/tmw_export.dll  in-process exporter (built when hybrid/tmw_export.c exists)
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../out/hybrid
CC=${CC:-x86_64-w64-mingw32-gcc}
CFLAGS="-O2 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Icontract"
$CC $CFLAGS -municode -o ../out/hybrid/tmw_launch.exe tmw_launch.c -static
if [ -f tmw_export.c ]; then
  $CC $CFLAGS -shared -static -static-libgcc -o ../out/hybrid/tmw_export.dll tmw_export.c -lpsapi -lws2_32
fi
ls -la ../out/hybrid
