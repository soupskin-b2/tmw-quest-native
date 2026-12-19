#!/usr/bin/env bash
# Coexist run (Godot app sp100+fov2 + UE game via tmwxr, UE no-render) through QuestQueue:
#   quest.py run ... -- "C:/Program Files/Git/bin/bash.exe" scripts/quest_gpu/qco.sh <tag> "<extra APP_ARGS or ->" [secs=150]
# secs = UE wait window (quest_hybrid.sh wait_s = secs+20); use >=300 to give the UE time to load at sp100.
tag="$1"; extra="$2"; secs="${3:-150}"
[ "$extra" = "-" ] && extra=""
export MSYS_NO_PATHCONV=1
OUT="${QUEST_OUT:-.oak/tmp/gpu}"; mkdir -p "$OUT"
PKG=com.local.tmwhybrid \
APP_ARGS="--hybrid --spot=0 --hide-companions --no-msaa --ue-screen-percentage=100 --xr-foveation=2 --state-log --state-tcp=47100 --state-feedback $extra" \
VR=1 TMWXR_RES=320x336 LINGER_S=640 SNAP_MS=100 UE_EXTRA="TMW_VR_NORENDER=1" \
bash scripts/h1_coexist.sh "$tag" 100 1 "$secs" > "$OUT/$tag.out" 2>&1 < /dev/null
python scripts/quest_gpu/co_timeline.py "$tag" 2>&1 | tail -60
echo "COEXIST DONE $tag"
