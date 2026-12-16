# Runs INSIDE qrenderdoc: API call names for every action in [TMW_RD_FROM, TMW_RD_TO] -> <out>/api_calls.txt
import os, traceback
import renderdoc as rd
cap = os.environ["TMW_RD_CAP"]; out = os.environ["TMW_RD_OUT"]
lo, hi = int(os.environ["TMW_RD_FROM"]), int(os.environ["TMW_RD_TO"])
lines = []
try:
    f = rd.OpenCaptureFile(); f.OpenFile(cap, "", None)
    st, ctl = f.OpenCapture(rd.ReplayOptions(), None)
    sf = ctl.GetStructuredFile()
    def walk(a):
        for e in a.events:
            if lo <= e.eventId <= hi:
                ch = sf.chunks[e.chunkIndex]
                args = []
                for i in range(min(ch.NumChildren(), 4)):
                    c = ch.GetChild(i)
                    try:
                        v = c.AsString() if c.type.basetype == rd.SDBasic.String else (c.AsInt() if c.type.basetype in (rd.SDBasic.UnsignedInteger, rd.SDBasic.SignedInteger, rd.SDBasic.Enum) else "")
                    except Exception:
                        v = ""
                    args.append("%s=%s" % (c.name, v))
                lines.append("%d %s %s" % (e.eventId, ch.name, " ".join(args)))
        for c in a.children:
            walk(c)
    for a in ctl.GetRootActions():
        walk(a)
    ctl.Shutdown(); f.Shutdown()
except Exception:
    lines.append(traceback.format_exc())
open(os.path.join(out, "api_calls.txt"), "w").write("\n".join(lines))
os._exit(0)
