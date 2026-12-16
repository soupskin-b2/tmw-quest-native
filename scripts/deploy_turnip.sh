#!/usr/bin/env bash
# Download a turnip CI run's artifact (default: latest successful) and swap it into the
# installed Amphora runtime on the Quest (original kept as libvulkan_freedreno.so.amphora).
#   deploy_turnip.sh [run-id]      deploy_turnip.sh --restore
set -euo pipefail
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WIN_ROOT="$(cd "$ROOT" && pwd -W)"
LIB='files/amphora/runtimes/amphora-wine-*/lib'
if [ "${1:-}" = "--restore" ]; then
  adb -s "$S" shell "run-as app.amphora sh -c 'cd $LIB && chmod u+w . && cp libvulkan_freedreno.so.amphora libvulkan_freedreno.so && chmod u-w .'"
  echo restored; exit 0
fi
run="${1:-$(gh run list -R soupskin-b2/tmw-quest-native -w turnip -s success -L 1 --json databaseId -q '.[0].databaseId')}"
rm -rf "$ROOT/out/turnip"
gh run download "$run" -R soupskin-b2/tmw-quest-native -n turnip-quest3 -D "$WIN_ROOT/out/turnip"
adb -s "$S" push "$WIN_ROOT/out/turnip/libvulkan_freedreno.stripped.so" /data/local/tmp/libvulkan_freedreno.so >/dev/null
adb -s "$S" shell chmod 644 /data/local/tmp/libvulkan_freedreno.so
adb -s "$S" shell "run-as app.amphora sh -c 'cd $LIB && chmod u+w . && { [ -f libvulkan_freedreno.so.amphora ] || cp libvulkan_freedreno.so libvulkan_freedreno.so.amphora; } && rm -f libvulkan_freedreno.so && cp /data/local/tmp/libvulkan_freedreno.so libvulkan_freedreno.so && chmod 500 libvulkan_freedreno.so && chmod u-w . && sha256sum libvulkan_freedreno.so'"
sha256sum "$ROOT/out/turnip/libvulkan_freedreno.stripped.so"
echo "deployed run $run"
