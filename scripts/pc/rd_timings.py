# Runs INSIDE qrenderdoc (via the_midnight_walk/tools/rd_run.py): per-event GPU duration of a capture.
# env TMW_RD_CAP=<.rdc>, TMW_RD_OUT=<dir>  ->  <dir>/timings.json  {eid: seconds}, averaged over TMW_RD_REPS replays
import json, os, traceback
import renderdoc as rd

cap = os.environ["TMW_RD_CAP"]; out = os.environ["TMW_RD_OUT"]; reps = int(os.environ.get("TMW_RD_REPS", "3"))
os.makedirs(out, exist_ok=True)
res = {"log": []}
try:
    f = rd.OpenCaptureFile()
    if f.OpenFile(cap, "", None) != rd.ResultCode.Succeeded:
        raise RuntimeError("open file")
    st, ctl = f.OpenCapture(rd.ReplayOptions(), None)
    if st != rd.ResultCode.Succeeded:
        raise RuntimeError("open capture: %s" % st)
    acc = {}
    for i in range(reps):
        for r in ctl.FetchCounters([rd.GPUCounter.EventGPUDuration]):
            acc.setdefault(r.eventId, []).append(r.value.d)
    res["timings"] = {str(k): sorted(v)[len(v) // 2] for k, v in acc.items()}
    res["total_s"] = sum(res["timings"].values())
    ctl.Shutdown(); f.Shutdown()
except Exception:
    res["log"].append(traceback.format_exc())
json.dump(res, open(os.path.join(out, "timings.json"), "w"))
os._exit(0)
