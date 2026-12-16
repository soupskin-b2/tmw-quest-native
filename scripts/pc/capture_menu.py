#!/usr/bin/env python3
"""RenderDoc capture of the real PC game's title scene, same setup as the Quest flat bench (-dx11, given size).
Reuses the_midnight_walk's hidden-desktop + RenderDoc tooling.

    python scripts/pc/capture_menu.py <tag> [W H] [extra game args...]
Output: captures/pc/<tag>/{capture.rdc, frame.png}
"""
import shutil, sys, time
from pathlib import Path

TMW = Path(r"C:\Users\sussy\Documents\mod dev\the_midnight_walk")
sys.path.insert(0, str(TMW / "tools"))
import capture_pc_truth as cpt  # noqa: E402
from capture_ue_frame import wait_menu  # noqa: E402
from ue_hidden_game import HiddenGame  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
tag = sys.argv[1]
W, H = (int(sys.argv[2]), int(sys.argv[3])) if len(sys.argv) > 3 else (3360, 1760)
extra = sys.argv[4:]
od = ROOT / "captures" / "pc" / tag
od.mkdir(parents=True, exist_ok=True)
shutil.copy2(cpt.BAK_PATH, cpt.SAVE_PATH)  # same title-scene state as the existing mainmenu reference
g = HiddenGame(renderdoc=True, extra_args=["-dx11", "-nosplash", *extra], res=(W, H))
try:
    wait_menu(g, od / "_tmp.png")
    time.sleep(8.0)
    rdc = g.rd_capture(1, tag)
    g.grab(od / "frame.png")
    dst = od / "capture.rdc"
    dst.unlink(missing_ok=True)
    shutil.move(str(rdc[0]), str(dst))
    (od / "_tmp.png").unlink(missing_ok=True)
    print(f"[PCCAP] {tag}: {dst} ({dst.stat().st_size >> 20} MB)", flush=True)
finally:
    g.close()
