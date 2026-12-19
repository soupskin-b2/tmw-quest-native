#!/usr/bin/env bash
# Sequential app-alone runs at sp100+fov2 (Potboy Valley default spot=0): $1 = list file, lines "tag|extra APP_ARGS".
# Run through the shared QuestQueue (see agents/HANDOFF_ADVISOR.md):
#   cd ~/questqueue && python quest.py run --owner <owner> --timeout 1500 --no-wait \
#     --cwd "C:/Users/sussy/Documents/mod dev/tmw_quest_native" -- \
#     "C:/Program Files/Git/bin/bash.exe" scripts/quest_gpu/runseq.sh .oak/tmp/gpu/seq_x.txt
# Output: captures/quest/<tag>/ (logcat.txt, samples.txt, start_app.txt) + .oak/tmp/gpu/<tag>.out
export MSYS_NO_PATHCONV=1
OUT="${QUEST_OUT:-.oak/tmp/gpu}"; mkdir -p "$OUT"
HERE="$(dirname "$0")"
while IFS='|' read -r tag args; do
  [ -z "$tag" ] && continue
  echo "=== $tag : $args"
  PKG=com.local.tmwhybrid APP_ARGS="--hybrid --spot=0 --hide-companions --no-msaa --ue-screen-percentage=100 --xr-foveation=2 $args" \
    bash scripts/h1_coexist.sh "$tag" 100 0 40 > "$OUT/$tag.out" 2>&1 < /dev/null
  python "$HERE/ggpu_sum.py" "$tag" 2>&1 | tail -1
done < "$1"
echo "ALL DONE"
