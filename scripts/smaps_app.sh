#!/system/bin/sh
# run-as <pkg> sh smaps_app.sh : aggregates /proc/<pid>/smaps of the app by mapping name; prints top owners by Pss (kB)
pid=$(pidof com.local.tmwhybrid)
[ -z "$pid" ] && { echo "no pid"; exit 1; }
awk '
/^[0-9a-f]+-[0-9a-f]+ / { name=$6; if (name=="") name="[anon]"; if (name ~ /^\/data\/app/) { n=split(name,a,"/"); name="app:" a[n] } ; if (name ~ /^\/sdcard|^\/storage/) { n=split(name,a,"/"); name="sd:" a[n] } ; if (name ~ /scudo|malloc/) name="[heap " name "]"; cur=name; next }
/^Pss:/ { pss[cur]+=$2 }
/^Rss:/ { rss[cur]+=$2 }
/^Swap:/ { sw[cur]+=$2 }
END { for (k in pss) printf "%8d %8d %8d  %s\n", pss[k], rss[k], sw[k], k }' /proc/$pid/smaps | sort -nr | head -${1:-28}
echo "--- totals"; grep -E '^(Rss|Pss|Swap|Pss_Anon|Pss_File)' /proc/$pid/smaps_rollup
