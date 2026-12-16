#!/usr/bin/env python3
"""Run the real PC game on the hidden desktop with the headless OpenXR runtime (out/xr/tmwxr.dll) as the
active runtime (XR_RUNTIME_JSON, so the system's registered runtime is untouched).

    python scripts/pc/run_xr.py <tag> [seconds=60] [extra game args...]
Output: captures/pc/xr_<tag>/{tmwxr.log, game.log, frame_*.ppm -> .png}
"""
import os, shutil, sys, time
from pathlib import Path

TMW = Path(r"C:\Users\sussy\Documents\mod dev\the_midnight_walk")
sys.path.insert(0, str(TMW / "tools"))
import capture_pc_truth as cpt  # noqa: E402
import hidden_desktop as hd  # noqa: E402
from ue_hidden_game import SHIPPING, kill_game  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
tag = sys.argv[1]
secs = float(sys.argv[2]) if len(sys.argv) > 2 else 60.0
extra = sys.argv[3:]
od = ROOT / "captures" / "pc" / f"xr_{tag}"
if od.exists():
    shutil.rmtree(od)
od.mkdir(parents=True)
os.environ["XR_RUNTIME_JSON"] = str(ROOT / "out" / "xr" / "tmwxr.json")
os.environ["TMWXR_LOG"] = str(od / "tmwxr.log")
os.environ["TMWXR_DUMP_DIR"] = str(od)
os.environ.setdefault("TMWXR_DUMP_EVERY", "600")
shutil.copy2(cpt.BAK_PATH, cpt.SAVE_PATH)
kill_game()
cmd = [str(SHIPPING), "TheMidnightWalk", "-dx11", "-nosplash", *extra]
p = hd.HiddenProcess(cmd, od / "game.log")
t0 = time.time()
while time.time() - t0 < secs:
    if p.wait(1.0) is not None:
        print(f"[RUNXR] game exited after {time.time() - t0:.0f}s", flush=True)
        break
p.kill()
kill_game()
try:
    from PIL import Image
    for f in sorted(od.glob("frame_*.ppm")):
        Image.open(f).save(f.with_suffix(".png")); f.unlink()
except Exception as e:  # noqa: BLE001
    print("[RUNXR] ppm->png failed:", e)
print(f"[RUNXR] {od}", flush=True)
