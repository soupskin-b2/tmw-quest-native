#!/usr/bin/env bash
# headless_quest.sh <tag> [cpu levels="4 6"] [secs=15] [extra wine.env lines...]
# Runs the game on the Quest with -nullrhi (no rendering at all; game thread, audio, workers only), flat,
# capped to 72 fps (env MAXFPS, default 72; 0 = uncapped) so a game thread that keeps up idles between frames.
# NOTE the cap must be GameUserSettings.ini FrameRateLimit: t.MaxFPS in Engine.ini is overridden at startup by
# the game's ApplySettings -> SetMaxFPS(frame rate limit from GameUserSettings), which is 0 if that file says 0.
# Samples per-thread CPU for each debug.oculus.cpuLevel in turn (switched live). Game thread busy % x 13.9 ms
# ~= its on-CPU time per 72 Hz frame (work + limiter spin; ~100% = it can't keep up).
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; WIN_ROOT="$(cd "$ROOT" && pwd -W)"
tag="$1"; levels="${2:-4 6}"; secs="${3:-15}"; shift 3 2>/dev/null || shift $#
E='/sdcard/Games/The Midnight Walk/TheMidnightWalk/Binaries/Win64/TheMidnightWalk-Win64-Shipping.exe'
CFG='files/amphora/prefixes/10b7b3cacdbb/drive_c/users/steamuser/AppData/Local/TheMidnightWalk/Saved/Config/Windows'
O="$ROOT/captures/bench/$tag"; mkdir -p "$O"
Q() { adb -s "$S" "$@"; }
bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1
cp "$ROOT/captures/bench/Engine.base.ini" "$O/Engine.ini"
printf '\n[SystemSettings]\nt.MaxFPS=72\n' >> "$O/Engine.ini"
Q push "$WIN_ROOT/captures/bench/$tag/Engine.ini" /data/local/tmp/Engine.ini >/dev/null; Q shell chmod 644 /data/local/tmp/Engine.ini
cat > "$O/GameUserSettings.ini" <<INI
[ScalabilityGroups]
sg.ResolutionQuality=100
sg.ViewDistanceQuality=0
sg.AntiAliasingQuality=0
sg.ShadowQuality=0
sg.GlobalIlluminationQuality=0
sg.ReflectionQuality=0
sg.PostProcessQuality=0
sg.TextureQuality=0
sg.EffectsQuality=0
sg.FoliageQuality=0
sg.ShadingQuality=0

[/Script/TheMidnightWalk.MWGameUserSettings]
bDLSS=False
SuperResolution=0
AmdFidelityFX=False
bUseVSync=False
bUseDynamicResolution=False
ResolutionSizeX=1280
ResolutionSizeY=720
LastUserConfirmedResolutionSizeX=1280
LastUserConfirmedResolutionSizeY=720
FullscreenMode=2
LastConfirmedFullscreenMode=2
PreferredFullscreenMode=2
FrameRateLimit=$(printf '%.6f' "${MAXFPS:-72}")
INI
Q push "$WIN_ROOT/captures/bench/$tag/GameUserSettings.ini" /data/local/tmp/GameUserSettings.ini >/dev/null; Q shell chmod 644 /data/local/tmp/GameUserSettings.ini
Q shell "run-as app.amphora sh -c 'cp /data/local/tmp/Engine.ini $CFG/Engine.ini; cp /data/local/tmp/GameUserSettings.ini $CFG/GameUserSettings.ini; rm -f $CFG/Scalability.ini'"
XENV="XR_RUNTIME_JSON=Z:\\nonexistent.json"
for kv in "$@"; do XENV="$XENV
$kv"; done
bash "$ROOT/scripts/q.sh" start "$E" "TheMidnightWalk -dx11 -nullrhi -windowed -ResX=1280 -ResY=720 -nosplash" \
  'wine.sync=wineserver' "wine.env=$XENV" >/dev/null || { echo "start failed"; exit 1; }
sleep 70
for l in $levels; do
  Q shell "setprop debug.oculus.cpuLevel $l"; sleep 4
  f=$(Q shell cat /sys/devices/system/cpu/cpu2/cpufreq/scaling_cur_freq | tr -d '\r')
  echo "== cpuLevel $l (big cores $((f/1000)) MHz)"
  bash "$ROOT/scripts/threads.sh" "$secs" | head -9
done | tee "$O/threads.txt"
Q shell "setprop debug.oculus.cpuLevel 4"
bash "$ROOT/scripts/q.sh" pull "$O/session.log"
bash "$ROOT/scripts/q.sh" end >/dev/null
