# Runs INSIDE qrenderdoc: pixel-shader sampler + SRV state at given events (generic PipeState API).
# env TMW_RD_CAP, TMW_RD_OUT, TMW_RD_EIDS="5977"  ->  <out>/samplers.json
import json, os, traceback
import renderdoc as rd
cap = os.environ["TMW_RD_CAP"]; out = os.environ["TMW_RD_OUT"]
res = {"log": [], "events": {}}
try:
    f = rd.OpenCaptureFile(); f.OpenFile(cap, "", None)
    st, ctl = f.OpenCapture(rd.ReplayOptions(), None)
    texs = {int(t.resourceId): t for t in ctl.GetTextures()}
    for eid in [int(x) for x in os.environ["TMW_RD_EIDS"].split(",")]:
        ctl.SetFrameEvent(eid, True)
        ps = ctl.GetPipelineState()
        ev = {"samplers": [], "srvs": []}
        for u in ps.GetSamplers(rd.ShaderStage.Pixel, False):
            s = u.sampler
            ev["samplers"].append({"reg": u.access.index, "filter": str(s.filter.minify) + "/" + str(s.filter.magnify) + "/" + str(s.filter.mip),
                                   "func": str(s.filter.filter), "maxAniso": s.maxAnisotropy, "minLOD": s.minLOD,
                                   "maxLOD": s.maxLOD, "bias": s.mipBias,
                                   "addr": [str(s.addressU), str(s.addressV)]})
        for u in ps.GetReadOnlyResources(rd.ShaderStage.Pixel, False):
            d = u.descriptor
            t = texs.get(int(d.resource))
            ev["srvs"].append({"reg": u.access.index, "res": int(d.resource), "firstMip": d.firstMip, "numMips": d.numMips,
                               "texMips": t.mips if t else None, "w": t.width if t else None, "h": t.height if t else None})
        res["events"][str(eid)] = ev
    ctl.Shutdown(); f.Shutdown()
except Exception:
    res["log"].append(traceback.format_exc())
json.dump(res, open(os.path.join(out, "samplers.json"), "w"), indent=1)
os._exit(0)
