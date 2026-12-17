#!/usr/bin/env python3
"""PC benchmark of the UE-side exporter (tmw_export.dll) in patched nullrhi_render mode on a private hidden desktop,
booting a checkpoint directly (same workload as the Quest runs).
usage: exp_bench.py <tag> [secs=100] [scene=potboy_valley] [KEY=VAL ...]     (KEY=VAL = extra TMW_* env for the exporter)
Env: EXP_DLL=<path> to test another build. Writes .oak/tmp/temp8/expb/<tag>.log and prints per-snapshot cost statistics.
Engine.ini / GameUserSettings.ini / Slot01.sav are patched like scripts test_cp_snap.py does and always restored."""
import os, re, shutil, subprocess, sys, time, statistics
from pathlib import Path
sys.dont_write_bytecode = True
TMW = Path(r"C:\Users\sussy\Documents\mod dev\the_midnight_walk")
sys.path.insert(0, str(TMW / "tools"))
import capture_pc_truth as cpt, hidden_desktop as hd, ue_hidden_game as uhg  # noqa: E402
ROOT = Path(r"C:\Users\sussy\Documents\mod dev\tmw_quest_native")
CFGD = Path(os.environ["LOCALAPPDATA"]) / "TheMidnightWalk" / "Saved" / "Config" / "Windows"
CFG, GUS = CFGD / "Engine.ini", CFGD / "GameUserSettings.ini"
ORIG, GUS_ORIG = ROOT / "captures/pc/Engine.ini.orig", ROOT / "captures/pc/GameUserSettings.ini.orig"

def main():
    a = sys.argv[1:]; tag = a[0]
    secs = int(a[1]) if len(a) > 1 and a[1].isdigit() else 100
    rest = [x for x in a[1:] if not x.isdigit()]
    scene = next((x for x in rest if "=" not in x), "potboy_valley")
    extra = [x for x in rest if "=" in x]
    dll = Path(os.environ.get("EXP_DLL", ROOT / "out/hybrid/tmw_export.dll")); launch = ROOT / "out/hybrid/tmw_launch.exe"
    out = Path(os.environ.get("EXP_OUT", ROOT / ".oak/tmp/temp9/expb")); out.mkdir(parents=True, exist_ok=True)
    log = out / (tag + ".log")
    for p in out.glob(tag + "*"): p.unlink()
    hd._ensure_desktop(); uhg.kill_game()
    try:
        shutil.copy2(ORIG, CFG)
        if GUS.exists() and GUS_ORIG.exists():
            t = GUS.read_text(encoding="utf-8", errors="replace")
            GUS.write_text(re.sub(r"(?mi)^FrameRateLimit=.*$", "FrameRateLimit=72.000000", t), encoding="utf-8")
        with open(CFG, "a", encoding="utf-8") as f:
            f.write("\n[/Script/EngineSettings.GameMapsSettings]\nGameDefaultMap=/Game/Levels/TMW_TheSpark_Persistent.TMW_TheSpark_Persistent\n")
            f.write("\n[SystemSettings]\nfx.NiagaraAllowGPUParticles=0\nfx.NiagaraAllowComputeShaders=0\n")
        if scene == "menu": shutil.copy2(cpt.BAK_PATH, cpt.SAVE_PATH)
        else: cpt.patch_save_tag(cpt.CHECKPOINTS[scene][0])
        env = dict(os.environ, TMW_EXPORT_LOG=str(log), TMW_SNAP_MS="33", TMW_SNAP_EVERY="0", TMW_SNAP_PATH=str(out / (tag + ".tmwsnap")), TMW_SNAP_LOG="1")
        for kv in extra:
            k, v = kv.split("=", 1); env[k] = v
        cmd = [str(launch), "--desktop", hd.DESKTOP_NAME, "--inject", str(dll), str(uhg.SHIPPING), "TheMidnightWalk", "-dx11",
               "-windowed", "-ResX=1280", "-ResY=720", "-nohmd", "-nosplash", "-nullrhi"]
        print("scene:", scene, "dll:", dll, "extra:", extra)
        p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env)
        t0 = time.time()
        while time.time() - t0 < secs: time.sleep(2)
        uhg.kill_game(); time.sleep(1)
        try: p.communicate(timeout=5)
        except Exception: p.terminate()
    finally:
        shutil.copy2(ORIG, CFG)
        if GUS_ORIG.exists(): shutil.copy2(GUS_ORIG, GUS)
        shutil.copy2(cpt.BAK_PATH, cpt.SAVE_PATH)
        uhg.kill_game()
    txt = log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
    tot = [(m.group(1), float(m.group(2))) for m in re.finditer(r"(KEYFRAME|delta) frame=\d+.*?total ([0-9.]+) ms", txt)]
    d = [t for k, t in tot if k == "delta"]; kf = [t for k, t in tot if k == "KEYFRAME"]
    print("snapshots: %d keyframes, %d deltas" % (len(kf), len(d)))
    if kf: print("keyframe ms:", [round(x) for x in kf[:3]])
    if d:
        d2 = d[len(d)//2:]   # second half = steady state
        print("delta ms (all): median %.1f mean %.1f max %.1f n=%d" % (statistics.median(d), statistics.mean(d), max(d), len(d)))
        print("delta ms (steady half): median %.1f mean %.1f" % (statistics.median(d2), statistics.mean(d2)))
    for l in [l for l in txt.splitlines() if "snap stages" in l][-2:]: print(l)
    for l in [l for l in txt.splitlines() if l.startswith("walk: list")][-1:]: print(l[:200])
    for l in [l for l in txt.splitlines() if "KEYFRAME" in l][-1:]: print(l[l.find("|"):][:260])

main()
