#!/usr/bin/env python3
"""Probe helpers for the hybrid (Branch B): locate the running UWorld's clock and approximate the renderer's
LastRenderTime writeback from outside the process.

`UWorld::TimeSeconds` is not a reflected UPROPERTY, so it is located by its layout signature: inside the UWorld
object, TimeSeconds / UnpausedTimeSeconds / RealTimeSeconds / AudioTimeSeconds are four consecutive doubles that
are nearly equal (within time dilation) and immediately followed by the two float frame deltas
DeltaRealTimeSeconds / DeltaTimeSeconds; the candidate must advance at wall-clock rate. The check is repeated
after 0.25 s so a coincidental match cannot pass.

The LRT approximation is for statediff.py only (the real fix is the exporter setting LastRenderTime on the
primitives the native renderer actually drew; probe-side we set it for every visible skinned component every
N ms). It writes UWorld::TimeSeconds as float into UPrimitiveComponent::LastRenderTime (+8 from BoundsScale)
and LastRenderTimeOnScreen (+12)."""
from __future__ import annotations

import ctypes
import ctypes.wintypes as wt
import struct
import threading
import time

import numpy as np

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
k32.WriteProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p]
k32.WriteProcessMemory.restype = wt.BOOL


def _scan_world(ue, o):
    raw = None
    for size in (0x2400, 0x1800, 0x1000, 0x800):
        try:
            raw = ue.r(o, size)
            break
        except MemoryError:
            continue
    if raw is None:
        return None
    for off in range(0, len(raw) - 48, 8):
        try:
            a, b, c, d, f0, f1 = struct.unpack_from("<4d2f", raw, off)
        except struct.error:
            break
        if not (0.25 < a < 1e8):
            continue
        if abs(a - b) > 0.5 or abs(b - c) > 0.5 or abs(c - d) > 0.5:
            continue
        if not (1e-5 < f0 < 2.0 and 1e-5 < f1 < 2.0):
            continue
        if off >= 8:
            prev = struct.unpack_from("<d", raw, off - 8)[0]
            if 0.25 < prev < 1e8 and abs(prev - a) < 0.5:
                continue
        return o + off
    return None


def find_world_time(ue, retries: int = 1):
    """Return (address_of_TimeSeconds, value) in the game process, or (None, None)."""
    RF_CDO = 0x10 | 0x20
    for attempt in range(retries):
        for _idx, o in ue.iter_objects():
            try:
                if ue.obj_flags(o) & RF_CDO:
                    continue
                ch = ue.class_chain(ue.obj_class(o))
                if not ch or ch[0] != "World":
                    continue
            except MemoryError:
                continue
            addr = _scan_world(ue, o)
            if not addr:
                continue
            try:
                t0 = struct.unpack("<d", ue.r(addr, 8))[0]
                w0 = time.time()
                time.sleep(0.25)
                t1 = struct.unpack("<d", ue.r(addr, 8))[0]
                w1 = time.time()
            except MemoryError:
                continue
            if t1 > t0 and abs((t1 - t0) - (w1 - w0)) < 0.15:
                return addr, t1
        time.sleep(0.5)
    return None, None


def lrt_offsets(ue, o):
    """Byte offsets (relative to the component) of LastRenderTime and LastRenderTimeOnScreen, or None.
    Layout: UPROPERTY BoundsScale (+0), LastSubmitTime (+4), LastRenderTime (+8), LastRenderTimeOnScreen (+12)."""
    try:
        pi = ue.props(ue.obj_class(o)).get("BoundsScale")
    except MemoryError:
        return None
    if not pi:
        return None
    return pi["offset"] + 8, pi["offset"] + 12


class LrtApprox:
    """Background thread that keeps LastRenderTime current for every visible skinned component.

    Probe-side approximation of what the real renderer (here: the native renderer feedback) provides."""

    def __init__(self, h, pid: int, interval_ms: float = 50.0, start_delay: float = 20.0):
        self.h = h
        self.pid = pid
        self.interval = max(1.0, float(interval_ms)) / 1000.0
        self.start_delay = start_delay
        self.stop_evt = threading.Event()
        self.info: dict = {}
        self.thread = threading.Thread(target=self._run, daemon=True)

    def start(self):
        self.thread.start()

    def stop(self):
        self.stop_evt.set()
        self.thread.join(timeout=3.0)

    def _run(self):
        if self.start_delay > 0:
            if self.stop_evt.wait(self.start_delay):
                return
        import ue_mem
        import ue_runtime
        try:
            self.ue = ue_runtime.UE(ue_mem.Proc(self.pid))
        except Exception as ex:  # noqa: BLE001
            self.info["error"] = f"open {type(ex).__name__}: {ex}"
            return
        addr, t = find_world_time(self.ue, retries=3)
        self.info["world_time_addr"] = hex(addr) if addr else None
        if not addr:
            self.info["error"] = "UWorld::TimeSeconds not found"
            return
        ue = self.ue
        targets = []
        for _i, o in ue.iter_objects():
            try:
                if ue.obj_flags(o) & 0x30:
                    continue
                ch = ue.class_chain(ue.obj_class(o))
                if not ch or "SkinnedMeshComponent" not in ch:
                    continue
                if not ue.get(o, "bVisible") or ue.get(o, "bHiddenInGame"):
                    continue
                actor = ue.obj_outer(o)
                if ue.get(actor, "bHidden"):
                    continue
                offs = lrt_offsets(ue, o)
                if not offs:
                    continue
                targets.append(o + offs[0])  # LastRenderTime, LastRenderTimeOnScreen follow contiguously
            except (MemoryError, KeyError):
                continue
        self.info["targets"] = len(targets)
        n = 0
        while not self.stop_evt.is_set():
            b = ue.p.read(addr, 8)
            if b:
                t = struct.unpack("<d", b)[0]
                v = struct.pack("<2f", t, t)
                for ta in targets:
                    k32.WriteProcessMemory(self.h, ta, v, 8, None)
                n += 1
            self.stop_evt.wait(self.interval)
        self.info["writes"] = n
