import re, sys, statistics as st
for tag in sys.argv[1:]:
    try:
        t = open("captures/quest/%s/logcat.txt" % tag, "rb").read().decode("utf-8", "ignore")
    except Exception as e:
        print(tag, "missing", e); continue
    apps = [float(m) for m in re.findall(r"App=([\d.]+)ms", t)]
    fps = [int(m) for m in re.findall(r"FPS=(\d+)/72", t)]
    gpu = [float(m) for m in re.findall(r"GPU%=([\d.]+)", t)]
    perf = re.findall(r"TMW_QUEST_PERF: [^\n]*", t)
    def med(a): return round(st.median(a[-30:]), 2) if a else None
    last = perf[-1] if perf else ""
    m = re.search(r"fps=(\d+) dc=(\d+) tris=(\d+) vram_mb=([\d.]+) proc_ms=([\d.]+).*rcpu_ms=([\d.]+)", last)
    print("%-22s App med=%s min=%s | FPS med=%s | GPU%% med=%s | perf=%s" % (tag, med(apps), min(apps[-30:]) if apps else None, med(fps), med(gpu), m.groups() if m else None))
