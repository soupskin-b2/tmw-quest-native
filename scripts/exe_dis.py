"""exe_dis.py <rva> ...: disassemble the game exe from each rva to the first ret/int3, with RIP-relative
constants shown. Run from the repo root."""
import sys, os, collections
sys.path.insert(0, "scripts")
import exe_names as en
im = en.Image(en.EXE)
for a in sys.argv[1:]:
    f = int(a, 16)
    print(f"==== {f:#x} root={im.root(f)} pieces={im.pieces.get(im.root(f) or -1)}")
    code = im.read(f, 0x400)
    for ins in im.md.disasm(code, en.BASE + f):
        extra = ""
        for op in ins.operands:
            if op.type == en.capstone.x86.X86_OP_MEM and op.mem.base == en.capstone.x86.X86_REG_RIP:
                t = ins.address + ins.size + op.mem.disp - en.BASE
                b = im.read(t, 32)
                extra = f"   ; [{t:#x}] " + b.hex()
        print(f"{ins.address - en.BASE:#09x}  {ins.mnemonic:10s} {ins.op_str}{extra}")
        if ins.mnemonic in ("ret", "int3"): break
