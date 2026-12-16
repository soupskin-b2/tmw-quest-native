# TMW on Quest 3: original exe, own Wine + FEX + DXVK stack

Goal: run the unmodified `TheMidnightWalk-Win64-Shipping.exe` (UE 5.3, x86-64) on Quest 3 (no root),
then an own OpenXR bridge, then perf work to 72 Hz at 1680x1760/eye, no AppSW
(order: lossless -> conservative lossy -> game presets).

## Facts
- Game: `C:/Users/sussy/Documents/.games/The-Midnight-Walk/The Midnight Walk/`. Pak 17.9 GB.
- Exe RHIs: D3D12 (default), D3D11, Vulkan, GL. Cooked shaders: PCD3D_SM5 + PCD3D_SM6 only
  (no Vulkan / mobile) -> run `-dx11` through DXVK (or DX12 through vkd3d-proton).
- OpenXR plugin present (XR_KHR_D3D11/D3D12/vulkan_enable).
- Quest 3: Adreno 740, Vulkan 1.3.295, BC textures supported, no mutable_descriptor_type /
  graphics_pipeline_library / mesh shaders. 7.9 GB RAM, ~5.75 GiB per-app PSS cap. 4K pages.
- Quest-capable Turnip (no root): github.com/Jbbrack03/Quest-3-Turnip-Driver (KGSL GPUOBJ alloc,
  gralloc linear fallback).

## Architecture (Phase 0)
Single Android app process, no X server, no proot:
- Wine built for Android/bionic aarch64 (unix side) + ARM64EC PE side (wineandroid.drv windows).
- x86-64 game code -> FEX ARM64EC JIT (`libarm64ecfex.dll`); Wine's own DLLs and DXVK run native ARM64EC.
- DXVK (ARM64EC build) -> winevulkan -> Turnip (dlopen'd from the APK) -> KGSL.
- Phase 1: Windows-side OpenXR runtime DLL inside Wine forwarding to Meta's native OpenXR (Vulkan
  interop), like Proton's wineopenxr.

## Phase 0 deliverable
Exe boots flat on Quest; measure GPU ms (ovrgpuprofiler), CPU ms, memory, at 3360x1760,
Low vs Epic presets.
