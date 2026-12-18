# Review cards - lossy changes awaiting / holding user approval (D-011, PARITY_FRAMEWORK.md section 7)

One file per change: `RC-NN-<short-name>.md`. Only the user approves or rejects. Status values: `pending`, `approved
<date>`, `rejected <date>`. Every card names the exact switch that turns the change off and the numeric loss.

| card | change | status |
|---|---|---|
| RC-01 | `--hybrid` default: occlusion culling OFF | pending |
| RC-02 | Quest default: XR fixed foveation level 2 | approved 2026-12-18 |
| RC-03 | Android default: half-resolution vignette blur | pending |
| RC-04 | Android default: occlusion rays per thread 1024 (only with occlusion culling on) | pending |
| RC-05 | `--occ-max-tris=1000000` occluder cap (only with `--occ-exact`) | pending |

## Template

```
# RC-NN - <one-line change>
status: pending | approved <date> | rejected <date>
commits / where: ...
the change (one sentence): ...
affected: <sections / probes; lossless-in-image or lossy-in-image>
numeric loss: <L2/L3/L4 numbers: dE / SSIM per tile / profile deviation>
gain: <GPU ms, CPU ms, MB>
switch to turn it off: <flag, verified in build>
verification pending: <what probe proves it>
```
