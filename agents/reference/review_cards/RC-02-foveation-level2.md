# RC-02 - Quest default: XR fixed foveation level 2
status: approved 2026-12-18 (user: "I'm ok with fov 2 already")

where: `godot_hybrid/project/rendering/ue_globals.gd` `xr_foveation_level()` (Android default 2, max 2);
`boot_controller.gd` `_apply_xr_foveation`.
the change (one sentence): on Android the OpenXR runtime applies fixed foveated rendering level 2 (lower fragment
shading rate in the lens periphery); foveation makes the peripheral shading rate dynamic-free (not dynamic unless
`--xr-foveation-dynamic`).
affected: fragment shading cost in the periphery only; centre of the lens unchanged. Lossy (peripheral shading rate).
numeric loss: TBD by L2/L3 probe (`R-post`-style: captured as in game with the centre vs periphery inputs); the effect
is the runtime's fragment density map, not a shader change.
gain: lower GPU fragment cost on Quest (the reason it was set as the default; exact hybrid numbers not re-measured).
switch to turn it off: `--xr-foveation=0` (0 = off, 1 low, 2 medium, 3 high), verified in `xr_foveation_level()`.
