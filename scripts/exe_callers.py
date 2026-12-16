"""exe_callers.py <rva> ...: direct callers (call/jmp rel32) of an exe function, 4 levels up, with the strings each caller references. Run from repo root."""
import sys, collections
import numpy as np
sys.path.insert(0, "scripts")
import exe_names as en
im = en.Image(en.EXE)
va, sz, raw, _ = im.secs[0]
im.f.seek(raw); text = np.frombuffer(im.f.read(sz), dtype=np.uint8)
def rel32(idx):
    r = (text[idx+1].astype(np.int64) | (text[idx+2].astype(np.int64)<<8) | (text[idx+3].astype(np.int64)<<16) | (text[idx+4].astype(np.int64)<<24))
    return np.where(r >= 1<<31, r - (1<<32), r)
e8 = np.nonzero(text[:-5] == 0xE8)[0]; t8 = e8 + 5 + rel32(e8) + va
e9 = np.nonzero(text[:-5] == 0xE9)[0]; t9 = e9 + 5 + rel32(e9) + va
# also pointers in .rdata/.data (vtables) to the function
def ptr_refs(t):
    out = []
    for name in (".rdata", ".data"):
        s = next(x for x in im.secs if x[3] == name)
        im.f.seek(s[2]); d = np.frombuffer(im.f.read(s[1] // 8 * 8), dtype=np.uint64)
        hits = np.nonzero(d == en.BASE + t)[0]
        out += [(name, int(s[0] + 8 * h)) for h in hits[:5]]
    return out
def up(t, depth, maxd, seen):
    src = [int(s) + va for s in e8[t8 == t]] + [int(s) + va for s in e9[t9 == t]]
    roots = collections.Counter(im.root(s) for s in src)
    if not roots:
        print("  " * depth + f"   (no direct callers; data refs {ptr_refs(t)})")
    for r, k in roots.most_common(6):
        if r is None or r in seen: continue
        seen.add(r)
        _, size, n, strs, calls = im.describe(r)
        print("  " * depth + f"<- {r:#x} x{k} ({size} B) " + " | ".join(strs[:5]))
        if depth + 1 < maxd: up(r, depth + 1, maxd, seen)
for a in sys.argv[1:]:
    t = int(a, 16); _, size, n, strs, calls = im.describe(t)
    print(f"== {t:#x} ({size} B) " + " | ".join(strs[:6]))
    print("   calls: " + ", ".join(f"{c:#x}" for c in calls))
    up(t, 0, 4, set())
