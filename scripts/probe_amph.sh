#!/system/bin/sh
# runs as app.amphora (run-as): per-process memory split + scheduling state for every process of this uid
for d in /proc/[0-9]*; do
  r=$(grep -E "^(Rss|Pss|Pss_Anon|Pss_File|Pss_Shmem|Swap):" $d/smaps_rollup 2>/dev/null | tr -s ' ' | tr '\n' ' ')
  [ -z "$r" ] && continue
  n=$(tr '\0' ' ' < $d/cmdline 2>/dev/null | cut -c1-48)
  echo "${d#/proc/} [$n] $r adj=$(cat $d/oom_score_adj 2>/dev/null) st=$(grep -m1 State $d/status 2>/dev/null | cut -c8-9) cg=$(cat $d/cgroup 2>/dev/null | grep -E 'cpuset|freezer|cpu:' | tr '\n' ' ' | cut -c1-90)"
done
