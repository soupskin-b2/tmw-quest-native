#!/usr/bin/env python3
"""exe_names.py <rva> [<rva> ...] | --tsv <functions.tsv> [--top N]
Hints at what an exe function is (no PDB): disassembles it (capstone, x86-64), lists the strings it
references through RIP-relative operands (ASCII and UTF-16, i.e. UE TEXT()), the functions it calls, and
its size. Function bounds come from .pdata (see fexprof.pdata)."""
import bisect, collections, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fexprof
import capstone

EXE = fexprof.EXE_DEFAULT
BASE = 0x140000000


class Image:
    def __init__(self, path):
        self.f = open(path, "rb")
        self.ranges, self.secs = fexprof.pdata(path)
        self.rstarts = [r[0] for r in self.ranges]
        # function root -> (lo, hi) over all chained pieces
        self.fn = {}
        for b, e, root in self.ranges:
            lo, hi = self.fn.get(root, (root, root))
            self.fn[root] = (min(lo, b), max(hi, e))
        self.pieces = collections.defaultdict(list)
        for b, e, root in self.ranges: self.pieces[root].append((b, e))
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); self.md.detail = True

    def read(self, rva, n):
        for va, sz, raw, _ in self.secs:
            if va <= rva < va + sz:
                self.f.seek(raw + rva - va); return self.f.read(min(n, va + sz - rva))
        return b""

    def sec(self, rva):
        for va, sz, raw, name in self.secs:
            if va <= rva < va + sz: return name
        return None

    def root(self, rva):
        j = bisect.bisect_right(self.rstarts, rva) - 1
        if j >= 0 and rva < self.ranges[j][1]: return self.ranges[j][2]
        return None

    def string(self, rva):
        b = self.read(rva, 512)
        if len(b) >= 4 and b[1] == 0 and b[3] == 0 and 32 <= b[0] < 127:
            s = b.decode("utf-16-le", "replace").split("\0")[0]
            if len(s) >= 3 and all(31 < ord(c) < 0x3000 for c in s): return "L\"" + s[:120] + "\""
        s = b.split(b"\0")[0]
        if len(s) >= 4 and all(32 <= c < 127 or c in (9, 10) for c in s): return "\"" + s[:120].decode() + "\""
        return None

    def describe(self, rva, depth=0):
        root = self.root(rva) or rva
        strs = []; calls = collections.Counter(); ninsn = 0; size = 0
        for b, e in sorted(self.pieces.get(root, [(root, root + 0x200)])):
            size += e - b
            code = self.read(b, e - b)
            for ins in self.md.disasm(code, BASE + b):
                ninsn += 1
                for op in ins.operands:
                    if op.type == capstone.x86.X86_OP_MEM and op.mem.base == capstone.x86.X86_REG_RIP:
                        t = ins.address + ins.size + op.mem.disp - BASE
                        s = self.string(t) if self.sec(t) in (".rdata", ".data") else None
                        if s and s not in strs: strs.append(s)
                if ins.mnemonic == "call" and ins.operands and ins.operands[0].type == capstone.x86.X86_OP_IMM:
                    calls[ins.operands[0].imm - BASE] += 1
        return root, size, ninsn, strs, calls

    def report(self, rva, callee_strings=True):
        root, size, ninsn, strs, calls = self.describe(rva)
        out = [f"exe:{root:#x}  ({size} B, {ninsn} insns, {len(calls)} distinct callees)"]
        for s in strs[:12]: out.append(f"    str {s}")
        if callee_strings and not strs:
            for c, k in calls.most_common(6):
                _, csz, _, cs, _ = self.describe(c)
                out.append(f"    calls {c:#x} x{k} ({csz} B){'  ' + ' | '.join(cs[:3]) if cs else ''}")
        return "\n".join(out)


def main():
    im = Image(EXE); a = sys.argv[1:]
    if a and a[0] == "--tsv":
        top = int(a[a.index("--top") + 1]) if "--top" in a else 30
        tot = collections.Counter()
        for l in open(a[1]):
            tg, k, v = l.rstrip("\n").split("\t")
            if k.startswith("exe:"): tot[k] += int(v)
        n = sum(int(l.rsplit("\t", 1)[1]) for l in open(a[1]))
        for k, v in tot.most_common(top):
            print(f"{100 * v / n:5.2f}%  " + im.report(int(k[4:], 16)))
    else:
        for x in a: print(im.report(int(x, 16)))


if __name__ == "__main__":
    main()
