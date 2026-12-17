#!/usr/bin/env bash
# make_hybrid_copy.sh -- one-off: snapshot the Godot remake (the_midnight_walk working tree, incl. its uncommitted state)
# into godot_hybrid/ (session 07, [quick]). Idempotent (robocopy only copies what differs).
#  - copies source + Godot import cache (project/.godot) + android export template + extension binaries + native/thirdparty
#  - does NOT copy: .git, .oak, __pycache__/*.pyc, project/builds (9.6 GB packs), tools/captures (22 GB), tools/cache (17 GB),
#    the two Windows-Defender-flagged PC launch helpers (tools/ue_hidden_game.py, tools/hidden_desktop.py)
#  - project/assets (44 GB extracted game data) is a directory JUNCTION to the remake's, never copied
export MSYS_NO_PATHCONV=1
SRC="C:/Users/sussy/Documents/mod dev/the_midnight_walk"
DST="C:/Users/sussy/Documents/mod dev/tmw_quest_native/godot_hybrid"
RC() { robocopy.exe "$@" /NFL /NDL /NJH /NP /NS /NC /R:1 /W:1; rc=$?; [ $rc -lt 8 ] || { echo "robocopy failed rc=$rc: $*"; exit 1; }; }
mkdir -p "$DST"
echo "== project"; RC "$SRC/project" "$DST/project" /E /XD builds assets __pycache__ /XF "*.pyc" "*.TMP" "~*"
echo "== native";  RC "$SRC/native"  "$DST/native"  /E /XD __pycache__ /XF "*.pyc" "*.TMP"
echo "== tools";   RC "$SRC/tools"   "$DST/tools"   /E /XD captures cache __pycache__ /XF "*.pyc" ue_hidden_game.py hidden_desktop.py
echo "== docs";    RC "$SRC/docs"    "$DST/docs"    /E
for f in README.md HANDOFF.md NEXT_AGENT_HANDOFF.md REPORT.md REPORT_AWS_Quick.md; do cp "$SRC/$f" "$DST/" 2>/dev/null; done
cp "$SRC/.gitignore" "$DST/.gitignore"
echo "== assets junction"
WDST="$(cd "$DST/project" && pwd -W | sed 's#/#\\#g')"
WSRC="$(cd "$SRC/project/assets" && pwd -W | sed 's#/#\\#g')"
[ -e "$DST/project/assets" ] || cmd.exe /c mklink /J "$WDST\\assets" "$WSRC"
git -C "$SRC" rev-parse HEAD > "$DST/ORIGIN_COMMIT.txt"
git -C "$SRC" status --short > "$DST/ORIGIN_DIRTY_FILES.txt"
echo "COPY DONE"
