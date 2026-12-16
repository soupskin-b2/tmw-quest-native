# Runs INSIDE qrenderdoc: pixel-stage read-write (UAV) bindings + their resources at given events -> <out>/uavs.json
import json, os, traceback
import renderdoc as rd
cap = os.environ["TMW_RD_CAP"]; out = os.environ["TMW_RD_OUT"]
res = {"log": [], "events": {}}
try:
    f = rd.OpenCaptureFile(); f.OpenFile(cap, "", None)
    st, ctl = f.OpenCapture(rd.ReplayOptions(), None)
    names = {int(r.resourceId): r.name for r in ctl.GetResources()}
    bufs = {int(b.resourceId): b for b in ctl.GetBuffers()}
    texs = {int(t.resourceId): t for t in ctl.GetTextures()}
    for eid in [int(x) for x in os.environ["TMW_RD_EIDS"].split(",")]:
        ctl.SetFrameEvent(eid, True)
        ps = ctl.GetPipelineState()
        ev = []
        for stage in (rd.ShaderStage.Pixel, rd.ShaderStage.Vertex):
            for u in ps.GetReadWriteResources(stage, False):
                rid = int(u.descriptor.resource)
                if not rid:
                    continue
                b = bufs.get(rid); t = texs.get(rid)
                ev.append({"stage": str(stage), "reg": u.access.index, "res": rid, "name": names.get(rid, ""),
                           "buf_bytes": b.length if b else None,
                           "tex": [t.width, t.height, t.format.Name()] if t else None})
        refl = ps.GetShaderReflection(rd.ShaderStage.Pixel)
        ev.append({"ps_rw_decl": [(r.name, r.fixedBindNumber) for r in refl.readWriteResources] if refl else []})
        res["events"][str(eid)] = ev
    ctl.Shutdown(); f.Shutdown()
except Exception:
    res["log"].append(traceback.format_exc())
json.dump(res, open(os.path.join(out, "uavs.json"), "w"), indent=1)
os._exit(0)
