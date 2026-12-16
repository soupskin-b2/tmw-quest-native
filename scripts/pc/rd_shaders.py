# Runs INSIDE qrenderdoc: save DXBC + disassembly of the shaders used at given events.
# env TMW_RD_CAP, TMW_RD_OUT, TMW_RD_EIDS="5977,5580"  ->  <out>/shaders/e<eid>_<stage>_<id>.{dxbc,txt}
import os, traceback
import renderdoc as rd
cap = os.environ["TMW_RD_CAP"]; out = os.path.join(os.environ["TMW_RD_OUT"], "shaders")
os.makedirs(out, exist_ok=True)
log = open(os.path.join(out, "_log.txt"), "w")
try:
    f = rd.OpenCaptureFile(); f.OpenFile(cap, "", None)
    st, ctl = f.OpenCapture(rd.ReplayOptions(), None)
    for eid in [int(x) for x in os.environ["TMW_RD_EIDS"].split(",")]:
        ctl.SetFrameEvent(eid, True)
        ps = ctl.GetPipelineState()
        for stage, key in ((rd.ShaderStage.Vertex, "vs"), (rd.ShaderStage.Pixel, "ps"), (rd.ShaderStage.Compute, "cs")):
            sid = ps.GetShader(stage)
            if sid == rd.ResourceId.Null():
                continue
            refl = ps.GetShaderReflection(stage)
            base = os.path.join(out, "e%d_%s_%d" % (eid, key, int(sid)))
            open(base + ".dxbc", "wb").write(bytes(refl.rawBytes))
            pipe = ps.GetComputePipelineObject() if key == "cs" else ps.GetGraphicsPipelineObject()
            tgt = ctl.GetDisassemblyTargets(True)[0]
            open(base + ".txt", "w").write(ctl.DisassembleShader(pipe, refl, tgt))
            log.write("%s ok\n" % base)
    ctl.Shutdown(); f.Shutdown()
except Exception:
    log.write(traceback.format_exc())
log.close()
os._exit(0)
