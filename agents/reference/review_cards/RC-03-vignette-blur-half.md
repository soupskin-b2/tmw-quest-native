# RC-03 - Android default: half-resolution vignette blur
status: pending
where: `godot_hybrid/project/ui/boot_controller.gd` (flag `--no-vblur-half`; searched as `vblur`).
the change (one sentence): the vignette blur post pass runs at half resolution on Android instead of full resolution.
affected: post chain (`R-post` probe: vignette alone on a flat/known input). Lossy (blur detail).
numeric loss: TBD (`R-post` radial profile deviation + dE vs the full-resolution pass).
gain: TBD (re-measure on the hybrid: full-res fused tonemap+blur cost from the remake perf notes).
switch to turn it off: `--no-vblur-half`.
