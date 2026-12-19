#!/usr/bin/env bash
# Queued snapshot pull: qpull.sh <name.png> [...] pulls /sdcard/Download/amphora-test/tmw/<name> into .oak/tmp/gpu/<name>.
# Only pass bare file names: a /sdcard argument handed to bash.exe by QuestQueue is MSYS-path-converted.
#   quest.py run ... -- "C:/Program Files/Git/bin/bash.exe" scripts/quest_gpu/qpull.sh snap_x.png
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
D=/sdcard/Download/amphora-test/tmw
OUT="${QUEST_OUT:-.oak/tmp/gpu}"; mkdir -p "$OUT"
for b in "$@"; do
  adb -s "$S" exec-out "cat $D/$b" > "$OUT/$b"
  echo "$b $(stat -c %s "$OUT/$b")"
done
