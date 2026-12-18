#!/usr/bin/env bash
# bench_vr.sh <tag> <sg level 0-4> [warmup_s=60] [window_s=20] [amphora k=v ...]
# VR benchmark of the title scene through the headless OpenXR runtime (out/xr/tmwxr.dll): the game runs
# its real stereo path (-vr, 2 x 1680x1760 from the runtime). Reads the runtime's STATS lines (CPU fps,
# GPU ms/frame from D3D11 timestamps) plus kgsl GPU busy/clock, RSS, GPU memory.
# env CVARS="r.Foo=1;r.Bar=0" -> Engine.ini [SystemSettings]; env TMWXR_EXTRA="NAME=v\nNAME=v" -> runtime env.
# Result line -> captures/bench_vr.tsv; runtime log + left-eye dumps -> captures/bench/<tag>/.
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; WIN_ROOT="$(cd "$ROOT" && pwd -W)"
tag="$1"; sg="$2"; warm="${3:-60}"; win="${4:-20}"; shift 4 2>/dev/null || shift $#
EXTRA_SET=("$@")
E='/sdcard/Games/The Midnight Walk/TheMidnightWalk/Binaries/Win64/TheMidnightWalk-Win64-Shipping.exe'
CFG='files/amphora/prefixes/10b7b3cacdbb/drive_c/users/steamuser/AppData/Local/TheMidnightWalk/Saved/Config/Windows'
XRD=/sdcard/Download/amphora-test/tmwxr; XRW='D:\Download\amphora-test\tmwxr'
O="$ROOT/captures/bench/$tag"; mkdir -p "$O"; OW="$WIN_ROOT/captures/bench/$tag"
Q() { adb -s "$S" "$@"; }
wait_s() { local t=$(date +%s); until [ $(( $(date +%s) - t )) -ge "$1" ]; do sleep 1; done; }
bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1
# runtime files
Q shell "mkdir -p $XRD && rm -f $XRD/*.log $XRD/*.ppm"
Q push "$WIN_ROOT/out/xr/tmwxr.dll" "$XRD/tmwxr.dll" >/dev/null
Q push "$WIN_ROOT/out/xr/tmwxr.json" "$XRD/tmwxr.json" >/dev/null
# game settings (preset, vsync off) + Engine.ini cvars
cat > "$O/GameUserSettings.ini" <<INI
[ScalabilityGroups]
sg.ResolutionQuality=100
sg.ViewDistanceQuality=$sg
sg.AntiAliasingQuality=$sg
sg.ShadowQuality=$sg
sg.GlobalIlluminationQuality=$sg
sg.ReflectionQuality=$sg
sg.PostProcessQuality=$sg
sg.TextureQuality=$sg
sg.EffectsQuality=$sg
sg.FoliageQuality=$sg
sg.ShadingQuality=$sg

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
FrameRateLimit=0.000000
INI
BASE="$ROOT/captures/bench/Engine.base.ini"
[ -s "$BASE" ] || Q exec-out "run-as app.amphora cat $CFG/Engine.ini" > "$BASE"
cp "$BASE" "$O/Engine.ini"
if [ -n "$CVARS" ]; then printf '\n[SystemSettings]\n' >> "$O/Engine.ini"; echo "$CVARS" | tr ';' '\n' >> "$O/Engine.ini"; fi
for f in GameUserSettings.ini Engine.ini; do
  Q push "$WIN_ROOT/captures/bench/$tag/$f" /data/local/tmp/$f >/dev/null; Q shell chmod 644 /data/local/tmp/$f
  Q shell "run-as app.amphora sh -c 'mkdir -p $CFG && cp /data/local/tmp/$f $CFG/$f'"
done
# env SCALABILITY_INI=<host file> -> user-layer Saved/Config/Windows/Scalability.ini (overrides the
# game's Default/WindowsScalability.ini @N sections); when unset the pushed override is removed.
if [ -n "$SCALABILITY_INI" ]; then
  cp "$SCALABILITY_INI" "$O/Scalability.ini"
  Q push "$OW/Scalability.ini" /data/local/tmp/Scalability.ini >/dev/null; Q shell chmod 644 /data/local/tmp/Scalability.ini
  Q shell "run-as app.amphora sh -c 'cp /data/local/tmp/Scalability.ini $CFG/Scalability.ini'"
else
  Q shell "run-as app.amphora sh -c 'rm -f $CFG/Scalability.ini'"
fi
Q shell 'setprop debug.oculus.gpuLevel 5; setprop debug.oculus.cpuLevel 4'
XENV="XR_RUNTIME_JSON=$XRW\\tmwxr.json
TMWXR_LOG=$XRW\\tmwxr.log
TMWXR_DUMP_DIR=$XRW
TMWXR_DUMP_EVERY=${TMWXR_DUMP_EVERY:-150}
TMWXR_STATS_EVERY=${TMWXR_STATS_EVERY:-10}"
[ -n "$TMWXR_EXTRA" ] && XENV="$XENV
$(printf '%b' "$TMWXR_EXTRA")"
# extra wine.env entries passed as an Amphora setting are merged here (only one wine.env may be given)
for kv in "${EXTRA_SET[@]}"; do case "$kv" in wine.env=*) XENV="$XENV
${kv#wine.env=}";; esac; done
REST=(); for kv in "${EXTRA_SET[@]}"; do case "$kv" in wine.env=*) ;; *) REST+=("$kv");; esac; done
bash "$ROOT/scripts/q.sh" start "$E" "TheMidnightWalk -dx11 -vr XRSystem -windowed -ResX=1280 -ResY=720 -nosplash" \
  'wine.sync=wineserver' "wine.env=$XENV" "${REST[@]}" >/dev/null || { echo "[$tag] start failed"; exit 1; }
BW="${BEGIN_WAIT:-150}"; i=0; until Q shell "grep -q xrBeginSession $XRD/tmwxr.log 2>/dev/null" || [ $i -gt "$BW" ]; do sleep 1; i=$((i+1)); done
[ $i -gt "$BW" ] && echo "[$tag] no xrBeginSession after ${BW}s"
# pass the welcome card (same as the flat bench): gamepad A
wait_s 20
R='-n app.amphora/app.amphora.sdk.internal.session.DebugInputReceiver'
Q shell am broadcast $R --es cmd gp_connect --ei id 9001 --es name Testpad >/dev/null
wait_s 2
Q shell am broadcast $R --es cmd gp_state --ei id 9001 --ei buttons 1 >/dev/null
Q shell am broadcast $R --es cmd gp_state --ei id 9001 --ei buttons 0 >/dev/null
wait_s "$warm"
pid=$(Q shell "ps -A -o PID,ARGS | grep -i 'shipping.exe' | grep -v -e grep -e explorer" | awk '{print $1}' | head -1)
[ -z "$pid" ] && { echo "[$tag] game not running"; Q pull "$XRD/tmwxr.log" "$WIN_ROOT/captures/bench/$tag/tmwxr.log" >/dev/null 2>&1; exit 1; }
Q shell cat /sys/class/kgsl/kgsl-3d0/gpubusy >/dev/null
l0=$(Q shell "wc -l < $XRD/tmwxr.log" | tr -d '\r ')
c0=$(Q shell "awk '{print \$14+\$15}' /proc/$pid/stat" | tr -d '\r'); t0=$(date +%s%N)
wait_s "$win"
busy=$(Q shell cat /sys/class/kgsl/kgsl-3d0/gpubusy | tr -d '\r')
c1=$(Q shell "awk '{print \$14+\$15}' /proc/$pid/stat" | tr -d '\r'); t1=$(date +%s%N)
freq=$(Q shell cat /sys/class/kgsl/kgsl-3d0/devfreq/cur_freq | tr -d '\r')
rss=$(Q shell "grep VmRSS /proc/$pid/status" | awk '{print $2}')
gpum=$(Q shell "cat /sys/class/kgsl/kgsl/proc/$pid/gpumem_mapped /sys/class/kgsl/kgsl/proc/$pid/gpumem_unmapped" | tr -d '\r' | awk '{s+=$1} END {print int(s/1048576)}')
avail=$(Q shell "grep MemAvailable /proc/meminfo" | awk '{print int($2/1024)}')
Q pull "$XRD/tmwxr.log" "$WIN_ROOT/captures/bench/$tag/tmwxr.log" >/dev/null
python - "$tag" "$sg" "$freq" "$rss" "$gpum" "$avail" "$busy" "$c0" "$c1" "$t0" "$t1" "$l0" "$OW/tmwxr.log" <<'PY' | tee -a "$ROOT/captures/bench_vr.tsv"
import sys, re
tag, sg, freq, rss, gpum, avail, busy, c0, c1, t0, t1, l0, log = sys.argv[1:]
b, tot = map(int, busy.split()); secs = (int(t1) - int(t0)) / 1e9
lines = open(log, encoding="utf-8", errors="replace").read().splitlines()[int(l0):]
st = [tuple(float(x) for x in re.search(r"fps=([\d.]+) cpu_ms=([\d.]+) gpu_ms=([\d.]+) gpu_max=([\d.]+)", l).groups()) for l in lines if "STATS" in l]
fps = sum(s[0] for s in st) / len(st) if st else 0; gms = sum(s[2] for s in st) / len(st) if st else 0
gmax = max((s[3] for s in st), default=0)
print(f"{tag}\tsg={sg}\tvr2x1680x1760\tfps={fps:.2f}\tframe_ms={1000/fps if fps else 0:.1f}\tgpu_ms={gms:.1f}\tgpu_max={gmax:.1f}"
      f"\tgpu_busy={100*b/tot if tot else 0:.0f}%\tgpu_mhz={int(freq)//1000000}\tgame_cpu_cores={(int(c1)-int(c0))/100/secs:.2f}"
      f"\trss_mb={int(rss)//1024}\tgpumem_mb={gpum}\tsys_avail_mb={avail}\tstats_n={len(st)}")
PY
for f in $(Q shell "ls $XRD | grep ppm | tail -1" | tr -d '\r'); do Q pull "$XRD/$f" "$WIN_ROOT/captures/bench/$tag/$f" >/dev/null; python -c "import sys;from PIL import Image;p=sys.argv[1];Image.open(p).save(p[:-4]+'.png')" "$OW/$f" && rm -f "$O/$f"; done
bash "$ROOT/scripts/q.sh" pull "$O/session.log"
