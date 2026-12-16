#!/usr/bin/env bash
# bench_flat.sh <tag> <sg level 0-4> <W> <H> [warmup_s=45] [window_s=30] [amphora k=v ...]
# env CVARS="r.Foo=1;r.Bar=0" adds them to the game's Engine.ini [SystemSettings] (base restored otherwise).
# Flat (non-VR) benchmark of the title-screen scene: writes the game's scalability preset +
# resolution (vsync off), boots, passes the welcome card, warms up, then samples for window_s:
# GPU busy (kgsl gpubusy), GPU clock, presented fps (SurfaceFlinger FramesLatched of wine-vulkan),
# game CPU, RSS and GPU memory. Result line goes to captures/bench_flat.tsv.
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; WIN_ROOT="$(cd "$ROOT" && pwd -W)"
tag="$1"; sg="$2"; W="$3"; H="$4"; warm="${5:-45}"; win="${6:-30}"; shift 6 2>/dev/null || shift $#
EXTRA_SET=("$@")   # extra Amphora settings, e.g. 'wine.env=MESA_GPU_TRACES=print_csv'
E='/sdcard/Games/The Midnight Walk/TheMidnightWalk/Binaries/Win64/TheMidnightWalk-Win64-Shipping.exe'
CFG='files/amphora/prefixes/10b7b3cacdbb/drive_c/users/steamuser/AppData/Local/TheMidnightWalk/Saved/Config/Windows'
O="$ROOT/captures/bench/$tag"; mkdir -p "$O"
Q() { adb -s "$S" "$@"; }
wait_s() { local t=$(date +%s); until [ $(( $(date +%s) - t )) -ge "$1" ]; do sleep 1; done; }
bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1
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
ResolutionSizeX=$W
ResolutionSizeY=$H
LastUserConfirmedResolutionSizeX=$W
LastUserConfirmedResolutionSizeY=$H
FullscreenMode=2
LastConfirmedFullscreenMode=2
PreferredFullscreenMode=2
FrameRateLimit=0.000000
INI
Q push "$WIN_ROOT/captures/bench/$tag/GameUserSettings.ini" /data/local/tmp/GameUserSettings.ini >/dev/null
Q shell chmod 644 /data/local/tmp/GameUserSettings.ini
Q shell "run-as app.amphora sh -c 'mkdir -p $CFG && cp /data/local/tmp/GameUserSettings.ini $CFG/GameUserSettings.ini'"
# Engine.ini: base copy + optional console variables (CVARS="r.Foo=1;r.Bar=0") as [SystemSettings].
BASE="$ROOT/captures/bench/Engine.base.ini"
[ -s "$BASE" ] || Q exec-out "run-as app.amphora cat $CFG/Engine.ini" > "$BASE"
cp "$BASE" "$O/Engine.ini"
if [ -n "$CVARS" ]; then printf '\n[SystemSettings]\n' >> "$O/Engine.ini"; echo "$CVARS" | tr ';' '\n' >> "$O/Engine.ini"; fi
Q push "$WIN_ROOT/captures/bench/$tag/Engine.ini" /data/local/tmp/Engine.ini >/dev/null
Q shell chmod 644 /data/local/tmp/Engine.ini
Q shell "run-as app.amphora sh -c 'cp /data/local/tmp/Engine.ini $CFG/Engine.ini'"
Q shell 'setprop debug.oculus.gpuLevel 5; setprop debug.oculus.cpuLevel 4'
bash "$ROOT/scripts/q.sh" start "$E" "TheMidnightWalk -dx11 -nohmd -windowed -ResX=$W -ResY=$H -nosplash" \
  'wine.sync=wineserver' 'display.resolution=custom' "display.resolution.custom=${W}x${H}" "${EXTRA_SET[@]}" >/dev/null || { echo "[$tag] start failed"; exit 1; }
# wait for the game window to present
i=0; until Q shell 'dumpsys SurfaceFlinger --list' | grep -q wine-vulkan || [ $i -gt 90 ]; do sleep 1; i=$((i+1)); done
wait_s 25
R='-n app.amphora/app.amphora.sdk.internal.session.DebugInputReceiver'
Q shell am broadcast $R --es cmd gp_connect --ei id 9001 --es name Testpad >/dev/null
wait_s 2
Q shell am broadcast $R --es cmd gp_state --ei id 9001 --ei buttons 1 >/dev/null
Q shell am broadcast $R --es cmd gp_state --ei id 9001 --ei buttons 0 >/dev/null
wait_s "$warm"
pid=$(Q shell "ps -A -o PID,ARGS | grep -i 'shipping.exe' | grep -v -e grep -e explorer" | awk '{print $1}' | head -1)
[ -z "$pid" ] && { echo "[$tag] game not running"; exit 1; }
L=$(Q shell 'dumpsys SurfaceFlinger --list' | grep wine-vulkan | tail -1 | tr -d '\r')
snap() { Q shell "cat /sys/class/kgsl/kgsl-3d0/gpubusy; dumpsys SurfaceFlinger | grep -m1 '^$L FramesLatched' | grep -o -E '[0-9]+\$'; awk '{print \$14+\$15}' /proc/$pid/stat; date +%s%N" | tr -d '\r'; }
a=($(snap)); wait_s "$win"; b=($(snap))
freq=$(Q shell cat /sys/class/kgsl/kgsl-3d0/devfreq/cur_freq | tr -d '\r')
rss=$(Q shell "grep VmRSS /proc/$pid/status" | awk '{print $2}')
gpum=$(Q shell "cat /sys/class/kgsl/kgsl/proc/$pid/gpumem_mapped /sys/class/kgsl/kgsl/proc/$pid/gpumem_unmapped" | tr -d '\r' | awk '{s+=$1} END {print int(s/1048576)}')
avail=$(Q shell "grep MemAvailable /proc/meminfo" | awk '{print int($2/1024)}')
python - "$tag" "$sg" "$W" "$H" "$freq" "$rss" "$gpum" "$avail" "${a[*]}" "${b[*]}" <<'PY' | tee -a "$ROOT/captures/bench_flat.tsv"
import sys
tag,sg,W,H,freq,rss,gpum,avail,a,b=sys.argv[1:]
a=list(map(int,a.split())); b=list(map(int,b.split()))
busy,total=b[0],b[1]            # kgsl gpubusy resets on read: b covers the window
frames=b[2]-a[2]; secs=(b[4]-a[4])/1e9; cpu=(b[3]-a[3])/100.0
fps=frames/secs if secs else 0
gpu_frac=busy/total if total else 0
gpu_ms=(gpu_frac*secs*1000/frames) if frames else 0
print(f"{tag}\tsg={sg}\t{W}x{H}\tfps={fps:.1f}\tframe_ms={1000/fps if fps else 0:.1f}\tgpu_busy={gpu_frac*100:.0f}%\tgpu_ms/frame={gpu_ms:.1f}\tgpu_mhz={int(freq)//1000000}\tgame_cpu_cores={cpu/secs:.2f}\trss_mb={int(rss)//1024}\tgpumem_mb={gpum}\tsys_avail_mb={avail}")
PY
n=$(Q shell 'ls /sdcard/Oculus/Screenshots | wc -l'); Q shell am startservice -n com.oculus.metacam/.capture.CaptureService -a TAKE_SCREENSHOT >/dev/null
i=0; until [ "$(Q shell 'ls /sdcard/Oculus/Screenshots | wc -l')" -gt "$n" ] || [ $i -gt 10 ]; do sleep 1; i=$((i+1)); done
f=$(Q shell 'ls -t /sdcard/Oculus/Screenshots | head -1' | tr -d '\r'); Q pull "/sdcard/Oculus/Screenshots/$f" "$WIN_ROOT/captures/bench/$tag/shot.jpg" >/dev/null
bash "$ROOT/scripts/q.sh" pull "$O/session.log"
