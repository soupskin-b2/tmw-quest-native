# Session 09 — [deepseek 1214], DeepSeek V4.1 Flash 1214 — started 2026-12-18

User message (12-18): parity feedback (numeric per item, shader checks, isolated VFX/vignette/LOD views, full-frame SSIM
only as a gate) + decisions: (1) lossless default stays, (2) foveation 2 ok, review cards yes, (3) tick-behind "has to
be", (4) order: VR-mode path first, then UE tick/G2, then flat-mode finishing, (5) start the parity framework. Asked for
a full plan to the final goal and to consult the advisor.

## Done so far
- `reference/PARITY_FRAMEWORK.md` rewritten to v0.2: layers L0-L4 (per-section numeric tables incl. T1 tape-to-tape and
  T2 statediff; L2 shader numeric probes; L3 isolated renders R-geo / R-lit / R-lod / R-vfx / R-post; L4 frame gate),
  report format, review cards (foveation 2 approved), build order.
- `reference/PLAN_BRANCH_B.md`: "Order of work from now" replaced by the roadmap to the final goal with phases
  B (VR-mode path: B1 MainMenu -> gameplay, B2 UE VR without real RHI, B3 XR feedback live, B4 input drives gameplay,
  B5 frame contract) -> C (UE GameThread / Gate G2 on Quest, Branch C fallback) -> A (rendering gaps 1-9) -> P (parity
  framework, parallel) -> gates (G1 failed, G2 unassessed) + discrepancy -> closure table.
- `DECISIONS.md`: D-011 update (v0.2 direction), D-014 (user decisions 12-18), D-015 (parity layers L0-L4).
- Advisor: prompt in `.oak/tmp/temp9/prompt9.txt` sent to chat 6ff762dd86cb6196 (users 10 -> 11); reply polled by
  `.oak/tmp/temp9/poll9.py` -> `.oak/tmp/temp9/gemini_resp9.txt` (copy to `advisor_resp9.txt` when in).
- Framework build:
  - `scripts/pc/parity_truth.py` (L1 checkers, 13 sections; `--selftest`; identity PASS + different-scene FAIL smoke);
  - `scripts/pc/tmwsnap_dump.py` extended: skeleton poses, MID/MPC tables, decals, widgets, ISM, captures, custom prim;
  - `agents/reference/review_cards/`: README + RC-01 occlusion culling off (pending), RC-02 foveation 2 (approved 12-18),
    RC-03 vignette blur half, RC-04 occ rays 1024, RC-05 occ cap 1M (pending).
- Commits: 4604376 (decisions, parity spec v0.2, roadmap, parity_truth.py), 13e3ac4 (review cards), 22bd6b5 (L1 decode +
  checkers for the remaining sections).
- Advisor: first send (session 09 prompt) failed after ~15 min with "Can't reach Gemini (1185)"; Retry clicked; the
  second attempt completed (16,580 chars) -> `advisor_resp9.txt` (copy of `.oak/tmp/temp9/gemini_resp9.txt`). Takeaways:
  insert sp100 + foveation 2 GPU gate right after B2; measure C in VR mode; B2 probe = real -dx11 -vr + tmwxr
  (TMWXR_RES=64x64) + bIsGameRenderingEnabled=0 (UE 5.3 XR fails on -nullrhi); B6 lifecycle (BIND_IMPORTANT, sleep ->
  TMW_FLAG_PAUSED, TCP reconnect both orders); G2 fail > 12.5 ms GT alone at cpuLevel 6; Branch C order exporter ->
  spins -> AngelScript VM; parity: RenderDoc GBuffer extraction + EngineShowFlags (viewmode Exec compiled out in
  shipping), SPIR-V pair probes, tolerances, VFX/LOD/post metrics; unlisted discrepancies (hand lag at 24 Hz, blink
  gameplay, stereo specifics, morphs/WPO/mirrored transforms, sequencer cameras, audio listener/latency). Folded into
  PLAN_BRANCH_B.md (gates, B1-B6, C, A10, table), PARITY_FRAMEWORK.md, DECISIONS D-016, STATUS.
