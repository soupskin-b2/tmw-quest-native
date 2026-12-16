#!/usr/bin/env python3
"""RenderDoc capture of the PC game running in VR mode with tmwxr (headless OpenXR), on the hidden desktop.
    python scripts/pc/rd_xr.py <tag> [wait_s=28]
Output: captures/pc/<tag>/{rdc/cap_frame*.rdc, tmwxr.log, game.log}
Needs wait_s >= ~25: the XR session starts ~22 s after launch, earlier captures only see a UI/mirror frame.
The PC Saved Engine.ini is used as-is (restore it from captures/pc/Engine.ini.orig after experiments).
Replay the .rdc with the_midnight_walk/tools/rd_run.py + tools/rd/dump_capture.py (TMW_RD_CAP, TMW_RD_OUT).
"""
import os, sys, time, shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TMW = ROOT.parent / "the_midnight_walk"
sys.path.insert(0, str(TMW / "tools"))
import capture_pc_truth as cpt  # noqa: E402
import hidden_desktop as hd  # noqa: E402
from ue_hidden_game import SHIPPING, kill_game, find_hidden_hwnd, RENDERDOCCMD, RDTRIG_DLL, GAME_DIR, inject_dll  # noqa: E402
import ue_mem  # noqa: E402

tag = sys.argv[1]
wait_s = float(sys.argv[2]) if len(sys.argv) > 2 else 28.0
od = ROOT / "captures" / "pc" / tag
if od.exists():
    shutil.rmtree(od)
od.mkdir(parents=True)
os.environ["XR_RUNTIME_JSON"] = str(ROOT / "out" / "xr" / "tmwxr.json")
os.environ["TMWXR_LOG"] = str(od / "tmwxr.log")
os.environ["TMWXR_DUMP_DIR"] = str(od)
os.environ["TMWXR_UNTHROTTLED"] = "1"
shutil.copy2(cpt.BAK_PATH, cpt.SAVE_PATH)
kill_game()
capdir = od / "rdc"
capdir.mkdir()
cmd = [str(RENDERDOCCMD), "capture", "-w", "-c", str(capdir / "tmw"), "-d",
       str(GAME_DIR / "TheMidnightWalk" / "Binaries" / "Win64"),
       str(SHIPPING), "TheMidnightWalk", "-dx11", "-nosplash", "-vr"]
p = hd.HiddenProcess(cmd, od / "game.log")
try:
    hwnd = 0
    for i in range(240):
        time.sleep(1.0)
        hwnd = find_hidden_hwnd()
        if hwnd:
            break
    print("[RDXR] hwnd", hex(hwnd) if hwnd else 0, "after", i + 1, "s", flush=True)
    time.sleep(wait_s)
    pid = ue_mem.find_pid()
    print("[RDXR] pid", pid, flush=True)
    d = RDTRIG_DLL.parent
    outp = d / "rdtrig_out.txt"
    outp.unlink(missing_ok=True)
    inject_dll(pid, RDTRIG_DLL)
    t0 = time.time()
    while time.time() - t0 < 60 and not (outp.exists() and "READY" in outp.read_text()):
        time.sleep(0.5)
    print("[RDXR] rdtrig:", (outp.read_text() if outp.exists() else "none").strip(), flush=True)
    (d / "rdtrig_cmd.txt").write_text(f"capture 1 {capdir / 'cap'}\n")
    path = None
    t0 = time.time()
    while time.time() - t0 < 240 and not path:
        if outp.exists():
            for ln in outp.read_text().splitlines():
                if ln[:1].isdigit():
                    path = ln.split(" ", 1)[1]
                    break
        time.sleep(0.5)
    print("[RDXR] captured:", path, flush=True)
    time.sleep(1.0)
finally:
    try:
        p.kill()
    finally:
        kill_game()
print("[RDXR] done", flush=True)
