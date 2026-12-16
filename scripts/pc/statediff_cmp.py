#!/usr/bin/env python3
"""Compare statediff.py runs: python scripts/pc/statediff_cmp.py <ref tag> <tag> [<tag> ...]
Per run: which scene components / MIDs / skinned poses / FX change between the two dumps (= live), and against the
reference run: components present / missing, live in the reference but frozen here, FX active state.
Actor names are normalised (runtime-spawned actors get different _C_<n> suffixes per run)."""
import json, re, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2] / "captures" / "pc" / "statediff"
norm = lambda s: re.sub(r"_C_\d{6,}", "_C_#", s or "")


def load(tag):
    a = json.loads((ROOT / tag / "scene_a.json").read_text(encoding="utf-8"))
    b = json.loads((ROOT / tag / "scene_b.json").read_text(encoding="utf-8"))
    res = json.loads((ROOT / tag / "result.json").read_text(encoding="utf-8"))
    key = lambda c: (c["level"], norm(c["actor"]), c["comp"])
    ca = {key(c): c for c in a["components"]}; cb = {key(c): c for c in b["components"]}
    js = lambda x: json.dumps(x, sort_keys=True, default=str)
    live = {k for k in ca if k in cb and js(ca[k]) != js(cb[k])}
    mids = {norm(k) for k in a["mids"] if k in b["mids"] and js(a["mids"][k]) != js(b["mids"][k])}
    sk = {}
    for k, v in a["extra"]["skinned"].items():
        w = b["extra"]["skinned"].get(k, {})
        pa = {(o, n): h for o, n, h in (v.get("pose") or [])}; pb = {(o, n): h for o, n, h in (w.get("pose") or [])}
        sk[norm(k)] = {"tick_opt": v.get("VisibilityBasedAnimTickOption"), "recently_rendered": v.get("bRecentlyRendered"),
                       "arrays": len(pa), "arrays_changing": sum(1 for x in pa if x in pb and pa[x] != pb[x])}
    fx = {norm(k): v.get("bIsActive") for k, v in a["extra"]["fx"].items()}
    return dict(res=res, comps=set(ca), live=live, mids=(len(a["mids"]), mids), skinned=sk, fx=fx,
                widgets=len(a["extra"]["widgets"]), ca=ca)


tags = sys.argv[1:]
R = {t: load(t) for t in tags}
ref = R[tags[0]]
for t in tags:
    r = R[t]; s = r["res"]
    print(f"== {t}: mode {s['mode']}, scene {s.get('scene')}, GPU {s.get('gpu_util_pct')}%, CPU {s.get('cpu_cores')} cores, "
          f"RSS {s.get('rss_mb')} MB, top threads {s.get('top_threads_pct', [])[:4]}")
    print(f"   components {len(r['comps'])}, live {len(r['live'])}; MIDs {r['mids'][0]}, live {len(r['mids'][1])}; widgets {r['widgets']}")
    print(f"   FX active: {sum(1 for v in r['fx'].values() if v)}/{len(r['fx'])}")
    for k, v in r["skinned"].items():
        print(f"   skinned {k.split('.')[-2]}.{k.split('.')[-1]}: {v}")
    if t != tags[0]:
        miss = ref["comps"] - r["comps"]; extra = r["comps"] - ref["comps"]
        frozen = ref["live"] - r["live"]; newlive = r["live"] - ref["live"]
        print(f"   vs {tags[0]}: missing {len(miss)}, extra {len(extra)}, live there but frozen here {len(frozen)}, "
              f"live only here {len(newlive)}, MIDs live there not here {len(ref['mids'][1] - r['mids'][1])}")
        for k in sorted(frozen)[:12]:
            print(f"      frozen: {k[1]}.{k[2]} ({ref['ca'][k]['class']})")
        for k in sorted(miss)[:8]:
            print(f"      missing: {k[1]}.{k[2]}")
        fxd = {k: (ref["fx"].get(k), r["fx"].get(k)) for k in set(ref["fx"]) | set(r["fx"]) if ref["fx"].get(k) != r["fx"].get(k)}
        for k, v in fxd.items():
            print(f"      FX {k.split('.')[-2]}.{k.split('.')[-1]}: {v[0]} -> {v[1]}")
