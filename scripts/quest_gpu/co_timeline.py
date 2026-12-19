import re, collections, sys, glob
def analyse(tag):
    L = open("captures/quest/%s/logcat.txt" % tag, encoding="utf-8", errors="replace").read().splitlines()
    def sec(ts):
        h,m,s = ts.split(":"); return int(h)*3600+int(m)*60+float(s)
    perf, st, vr = [], [], []
    for l in L:
        m = re.search(r"(\d\d:\d\d:\d\d\.\d+).*TMW_QUEST_PERF:.*fps=(\d+).*dc=(\d+).*proc_ms=([\d.]+).*rcpu_ms=([\d.]+)", l)
        if m: perf.append((sec(m.group(1)), int(m.group(2)), int(m.group(3)), float(m.group(4)), float(m.group(5))))
        m = re.search(r"(\d\d:\d\d:\d\d\.\d+).*TMW_STATE frame=(\d+)", l)
        if m: st.append((sec(m.group(1)), int(m.group(2))))
        m = re.search(r"(\d\d:\d\d:\d\d\.\d+).*VrApi\s+\(\s*(\d+)\).*FPS=(\d+)/72,Prd=(\d+)ms.*?Early=(\d+),Stale=(\d+),.*?TW=([\d.]+)ms,App=([\d.]+)ms", l)
        if m: vr.append((sec(m.group(1)), m.group(2), int(m.group(3)), int(m.group(4)), int(m.group(5)), int(m.group(6)), float(m.group(7)), float(m.group(8))))
    t0 = perf[0][0]
    print("== %s perf n=%d  state n=%d  first %.1f last %.1f (frame %d, rate %.1f Hz)" % (tag, len(perf), len(st), st[0][0]-t0, st[-1][0]-t0, st[-1][1], (st[-1][1]-st[0][1])/max(1e-6,(st[-1][0]-st[0][0]))))
    B = collections.defaultdict(lambda: [0,[],[],[]])
    for t,f,dc,p,r in perf:
        k=int((t-t0)//10)*10; B[k][0]+=1; B[k][1].append(f); B[k][2].append(p); B[k][3].append(r)
    S = collections.Counter(int((t-t0)//10)*10 for t,_ in st)
    for k in sorted(B):
        n,fs,ps,rs = B[k]; ps.sort(); rs.sort()
        print("t=%3d-%3d fps avg/min=%2.0f/%2d proc med=%5.1f max=%6.1f rcpu med=%4.1f state=%3d" % (k,k+10,sum(fs)/len(fs),min(fs),ps[len(ps)//2],max(ps),rs[len(rs)//2],S.get(k,0)))
    pid = collections.Counter(v[1] for v in vr).most_common(1)[0][0]
    a=[v for v in vr if v[1]==pid]; V=collections.defaultdict(list)
    for v in a: V[int((v[0]-t0)//10)*10].append(v)
    for k in sorted(V):
        xs=V[k]; print("  vr t=%3d-%3d n=%2d fps=%.0f min=%d TW=%.2f App=%.2f max=%.2f Stale=%.1f" % (k,k+10,len(xs),sum(x[2] for x in xs)/len(xs),min(x[2] for x in xs),sum(x[6] for x in xs)/len(xs),sum(x[7] for x in xs)/len(xs),max(x[7] for x in xs),sum(x[5] for x in xs)/len(xs)))
for t in sys.argv[1:]: analyse(t)
