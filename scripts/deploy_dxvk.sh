#!/usr/bin/env bash
# Swap a dxvk CI run's ARM64EC DLLs into the installed Amphora runtime (originals kept as *.amphora).
#   deploy_dxvk.sh [run-id]      deploy_dxvk.sh --restore
set -euo pipefail
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; WIN_ROOT="$(cd "$ROOT" && pwd -W)"
DIR='files/amphora/runtimes/amphora-wine-*/lib/wine/dxvk/aarch64-windows'
DLLS="d3d8 d3d9 d3d10core d3d11 dxgi"
if [ "${1:-}" = "--restore" ]; then
  adb -s "$S" shell "run-as app.amphora sh -c 'cd $DIR && chmod u+w . && for d in $DLLS; do [ -f \$d.dll.amphora ] && cp \$d.dll.amphora \$d.dll; done; chmod u-w .'"
  echo restored; exit 0
fi
if [ "${1:-}" = "--local" ]; then
  # local build tree (scripts/build_dxvk.sh with WORK=work, or a manual ninja build there)
  B="$ROOT/work/dxvk/build-arm64ec/src"; run=local
  rm -rf "$ROOT/out/dxvk"; mkdir -p "$ROOT/out/dxvk/aarch64-windows"
  for d in d3d8 d3d9 d3d11 dxgi; do cp "$B/$d/$d.dll" "$ROOT/out/dxvk/aarch64-windows/"; done
  cp "$B/d3d10/d3d10core.dll" "$ROOT/out/dxvk/aarch64-windows/"
else
run="${1:-$(gh run list -R soupskin-b2/tmw-quest-native -w dxvk -s success -L 1 --json databaseId -q '.[0].databaseId')}"
rm -rf "$ROOT/out/dxvk"
gh run download "$run" -R soupskin-b2/tmw-quest-native -n dxvk-arm64ec -D "$WIN_ROOT/out/dxvk"
fi
adb -s "$S" shell mkdir -p /data/local/tmp/dxvk
for d in $DLLS; do adb -s "$S" push "$WIN_ROOT/out/dxvk/aarch64-windows/$d.dll" /data/local/tmp/dxvk/ >/dev/null; done
adb -s "$S" shell chmod 644 /data/local/tmp/dxvk/*.dll
adb -s "$S" shell "run-as app.amphora sh -c 'cd $DIR && chmod u+w . && for d in $DLLS; do [ -f \$d.dll.amphora ] || cp \$d.dll \$d.dll.amphora; rm -f \$d.dll; cp /data/local/tmp/dxvk/\$d.dll \$d.dll; chmod 500 \$d.dll; done; chmod u-w . && sha256sum d3d11.dll dxgi.dll'"
( cd "$ROOT/out/dxvk/aarch64-windows" && sha256sum d3d11.dll dxgi.dll )
echo "deployed dxvk run $run"
