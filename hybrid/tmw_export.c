/* tmw_export.c - Branch B in-process exporter (injected into TheMidnightWalk-Win64-Shipping.exe by tmw_launch.exe).
 *
 * Bring-up (Stage 1a): locate FNamePool + GUObjectArray from data invariants (same method as the Python probe),
 * find the live UGameEngine object, swap its vtable's Tick slot (slot 95, rva 0x2fbdc90) for PreTick/PostTick
 * hooks, count ticks and log. Snapshot writing (tmw_contract.h) is added on top of this in Stage 1b.
 *
 * Env:
 *   TMW_EXPORT_LOG=<file>       log path (default: <dll dir>\tmw_export.log)
 *   TMW_SNAP_FRAME=<n>          frame n (1-based tick after hook install): log a one-line state summary
 *   TMW_EXPORT_HOOK_TICK=0      do not install the Tick hook (reflection check only)
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <io.h>
#include <math.h>
#include <setjmp.h>

#include "../contract/tmw_contract.h"

#define EXPORT __declspec(dllexport)
#define RVA_UGAMEENGINE_TICK 0x2fbdc90u   /* UGameEngine::Tick */
#define UGE_TICK_SLOT 95u                  /* slot index of Tick in the UGameEngine vtable (live-verified) */
#define VTBL_COPY_ENTRIES 0x400u

static HMODULE g_self;
static uint8_t *g_base;
static size_t g_mod_size;
static FILE *g_log;
static HANDLE g_log_fd;
static volatile LONG g_inited;

/* ------------------------------------------------------------------ logging */
static double g_logf_ms, g_logf_qpf;   /* time spent inside logf_ (file write + fflush), reported per snapshot */
static void logf_(const char *fmt, ...) {
    if (!g_log) return;
    LARGE_INTEGER t0, t1; QueryPerformanceCounter(&t0);
    va_list ap; va_start(ap, fmt);
    vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
    QueryPerformanceCounter(&t1);
    if (!g_logf_qpf) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_logf_qpf = (double)f.QuadPart; }
    g_logf_ms += 1000.0 * (double)(t1.QuadPart - t0.QuadPart) / g_logf_qpf;
}

static void open_log(void) {
    wchar_t path[MAX_PATH * 2]; wchar_t env[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(L"TMW_EXPORT_LOG", env, MAX_PATH * 2);
    if (n > 0 && n < MAX_PATH * 2) wcscpy(path, env);
    else {
        GetModuleFileNameW(g_self, path, MAX_PATH * 2);
        wchar_t *s = wcsrchr(path, L'\\'); if (s) *(s + 1) = 0;
        wcscat(path, L"tmw_export.log");
    }
    g_log = _wfopen(path, L"w");
    if (g_log) g_log_fd = (HANDLE)_get_osfhandle(_fileno(g_log));
}

/* ------------------------------------------------------------------ readable-range guard
 * The exporter reads memory owned by the game; pointers found in objects can be stale (GC / async loading), which the
 * Python probe never noticed because ReadProcessMemory just fails. In-process every dereference is checked against a
 * cached list of committed readable ranges so garbage pointers are skipped instead of faulting. */
typedef struct { uint64_t lo, hi; } RdRange;
#define RD_MAX 4096
static RdRange g_rd[RD_MAX]; static int g_nrd; static uint64_t g_rd_stamp; static int g_rd_last;
static void rd_rebuild(void) {
    g_nrd = 0; uint8_t *p = (uint8_t *)(uintptr_t)0x10000; const uintptr_t limit = 0x7FFFFFFF0000ull;
    while ((uintptr_t)p < limit && g_nrd < RD_MAX) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(p, &mbi, sizeof(mbi))) { p += 0x10000; continue; }
        uint8_t *rb = (uint8_t *)mbi.BaseAddress, *re = rb + mbi.RegionSize;
        DWORD prot = mbi.Protect;
        int readable = (prot & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) && !(prot & PAGE_GUARD) && !(prot & PAGE_NOACCESS);
        if (mbi.State == MEM_COMMIT && readable) {
            if (g_nrd && g_rd[g_nrd - 1].hi == (uint64_t)(uintptr_t)rb) g_rd[g_nrd - 1].hi = (uint64_t)(uintptr_t)re;
            else { g_rd[g_nrd].lo = (uint64_t)(uintptr_t)rb; g_rd[g_nrd].hi = (uint64_t)(uintptr_t)re; g_nrd++; }
        }
        if ((uintptr_t)re <= (uintptr_t)p) break;
        p = re;
    }
    g_rd_stamp = GetTickCount64();
}
static int rd_ok(uint64_t a, size_t n) {
    if (!a) return 0;
    uint64_t end = a + (n ? n : 1);
    if (end < a) return 0;
    if ((unsigned)g_rd_last < (unsigned)g_nrd && a >= g_rd[g_rd_last].lo && end <= g_rd[g_rd_last].hi) return 1;   /* last-hit region first (objects are clustered); same result as the search below */
    for (int attempt = 0; attempt < 2; attempt++) {
        int lo = 0, hi = g_nrd - 1;
        while (lo <= hi) {
            int m = (lo + hi) / 2;
            if (end <= g_rd[m].lo) hi = m - 1;
            else if (a >= g_rd[m].hi) lo = m + 1;
            else { int ok = end <= g_rd[m].hi; if (ok) g_rd_last = m; return ok; }
        }
        if (attempt == 0 && (g_nrd == 0 || GetTickCount64() - g_rd_stamp > 200)) { rd_rebuild(); continue; }
        return 0;
    }
    return 0;
}
static int valid_addr(uint64_t a) { return rd_ok(a, 1); }
static int rd_mem(uint64_t a, void *dst, size_t n) { if (!rd_ok(a, n)) return 0; memcpy(dst, (void *)(uintptr_t)a, n); return 1; }

/* ------------------------------------------------------------------ FNamePool / GUObjectArray */
#define CHUNK_SIZE 65536u
#define OBJ_ITEM   24u

static uint64_t g_name_blocks;   /* address of FNamePool::Entries.Blocks[0] */
static uint64_t g_objects_struct; /* address of FObjectArray (FChunkedFixedUObjectArray) */
static uint64_t g_objects_chunks; /* Objects pointer */
static int32_t g_max_elements, g_num_elements;

struct name_cache_slot { uint32_t ci; char *s; };
static struct name_cache_slot *g_name_cache;   /* 1<<17 slots */

/* Read a NUL-terminated-ish string name from FNamePool into buf (at most cap-1 chars). */
static const char *ue_name_into(char *buf, size_t cap, uint32_t ci, uint32_t number) {
    uint32_t block = ci >> 16, off = (ci & 0xFFFFu) * 2u;
    uint64_t bp = 0;
    memcpy(&bp, (void *)(uintptr_t)(g_name_blocks + 8ull * block), 8);
    if (!bp || !rd_ok(bp + off, 2)) { snprintf(buf, cap, "?"); return buf; }
    uint16_t hdr = 0; memcpy(&hdr, (void *)(uintptr_t)(bp + off), 2);
    int wide = hdr & 1; uint32_t len = hdr >> 6;
    if (len > 1023) len = 1023;
    if (!rd_ok(bp + off + 2, wide ? (uint64_t)len * 2 : (uint64_t)len)) { snprintf(buf, cap, "?"); return buf; }
    size_t o = 0;
    if (wide) {
        const uint16_t *w = (const uint16_t *)(uintptr_t)(bp + off + 2);
        for (uint32_t i = 0; i < len && o + 2 < cap; i++) buf[o++] = (w[i] < 0x80) ? (char)w[i] : '?';
    } else {
        const char *c = (const char *)(uintptr_t)(bp + off + 2);
        for (uint32_t i = 0; i < len && o + 1 < cap; i++) buf[o++] = c[i];
    }
    buf[o] = 0;
    if (number > 0) { size_t l = o; snprintf(buf + l, cap - l, "_%u", number - 1); }
    return buf;
}

static const char *ue_name(uint32_t ci, uint32_t number) {
    static _Thread_local char tbuf[4][1100]; static _Thread_local int ti;
    char *out = tbuf[ti = (ti + 1) & 3];
    if (number == 0 && g_name_cache) {
        uint32_t h = (ci * 2654435761u) >> 15 & ((1u << 17) - 1u);
        for (int p = 0; p < 64; p++) {
            struct name_cache_slot *sl = &g_name_cache[(h + p) & ((1u << 17) - 1u)];
            if (sl->ci == ci + 1 && sl->s) return sl->s;
            if (!sl->s) {
                char tmp[1100]; ue_name_into(tmp, sizeof(tmp), ci, 0);
                sl->ci = ci + 1; sl->s = _strdup(tmp);
                return sl->s;
            }
        }
    }
    return ue_name_into(out, 1100, ci, number);
}

static void fname_str(uint64_t fname_ptr, char *buf, size_t cap, uint32_t *ci_out, uint32_t *num_out) {
    if (!rd_ok(fname_ptr, 8)) { if (ci_out) *ci_out = 0; if (num_out) *num_out = 0; snprintf(buf, cap, "?"); return; }
    uint32_t ci = 0, num = 0;
    memcpy(&ci, (void *)(uintptr_t)fname_ptr, 4);
    memcpy(&num, (void *)(uintptr_t)(fname_ptr + 4), 4);
    if (ci_out) *ci_out = ci;
    if (num_out) *num_out = num;
    int n = snprintf(buf, cap, "%s", ue_name(ci, num));
    (void)n;
}

/* scan helper: is [a, a+n) readable? (VirtualQuery walk) */
struct region { uint8_t *base; size_t size; DWORD prot; };

static int scan_module_for_block0(uint8_t **pat_addr_out) {
    /* FNamePool block 0 lives on the process heap (allocated at engine start, not in the image): scan readable
       committed regions. Layout: <hdr2>None<hdr2>ByteProperty<hdr2>IntProperty ... */
    uint8_t *p = (uint8_t *)(uintptr_t)0x10000;
    const uintptr_t limit = 0x7FFFFFFF0000ull;
    while ((uintptr_t)p < limit) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(p, &mbi, sizeof(mbi))) { p += 0x10000; continue; }
        uint8_t *rb = (uint8_t *)mbi.BaseAddress, *re = rb + mbi.RegionSize;
        DWORD prot = mbi.Protect;
        int readable = (prot & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) && !(prot & PAGE_GUARD) && !(prot & PAGE_NOACCESS);
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && readable && mbi.RegionSize >= 64) {
            uint8_t *q = rb + 8;
            while (q + 26 < re) {
                uint8_t *b = (uint8_t *)memchr(q, 'B', (size_t)(re - q - 26));
                if (!b) break;
                if (memcmp(b, "ByteProperty", 12) == 0 && memcmp(b - 6, "None", 4) == 0 && memcmp(b + 14, "IntProperty", 11) == 0) {
                    *pat_addr_out = b - 8; return 1;
                }
                q = b + 1;
            }
        }
        if ((uintptr_t)re <= (uintptr_t)p) break;
        p = re;
    }
    return 0;
}

static int find_name_pool(void) {
    uint8_t *pat = NULL;
    if (!scan_module_for_block0(&pat)) { static int once; if (!once++) logf_("name pool: block0 pattern not found"); return 0; }
    uint64_t block0 = (uint64_t)(uintptr_t)pat;
    /* search module writable regions for the pointer value block0, 8-byte aligned */
    uint8_t *p = g_base, *end = g_base + g_mod_size;
    while (p < end) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(p, &mbi, sizeof(mbi))) break;
        uint8_t *rb = (uint8_t *)mbi.BaseAddress, *re = rb + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_IMAGE && (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) && !(mbi.Protect & PAGE_GUARD)) {
            for (uint8_t *q = rb; q + 8 <= re; q += 8) {
                uint64_t v; memcpy(&v, q, 8);
                if (v == block0) { g_name_blocks = (uint64_t)(uintptr_t)q; return 1; }
            }
        }
        p = re;
    }
    { static int once; if (!once++) logf_("name pool: Blocks[0] pointer to %llx not found", (unsigned long long)block0); }
    return 0;
}

static int find_guobjectarray(void) {
    uint8_t *p = g_base, *end = g_base + g_mod_size;
    while (p < end) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(p, &mbi, sizeof(mbi))) break;
        uint8_t *rb = (uint8_t *)mbi.BaseAddress, *re = rb + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_IMAGE && (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) && !(mbi.Protect & PAGE_GUARD)) {
            for (uint8_t *q = rb; q + 32 <= re; q += 8) {
                const int32_t *a = (const int32_t *)q;
                int32_t mx = a[4], num = a[5], mxc = a[6], nc = a[7];
                if (mx >= 100000 && mx <= (8 << 20) && num >= 10000 && num <= mx &&
                    mxc == (mx + (int32_t)CHUNK_SIZE - 1) / (int32_t)CHUNK_SIZE && nc == (num + (int32_t)CHUNK_SIZE - 1) / (int32_t)CHUNK_SIZE) {
                    uint64_t objs; memcpy(&objs, q, 8);
                    if (objs < 0x10000) continue;
                    g_objects_struct = (uint64_t)(uintptr_t)q; g_objects_chunks = objs;
                    g_max_elements = mx; g_num_elements = num;
                    return 1;
                }
            }
        }
        p = re;
    }
    { static int once; if (!once++) logf_("guobjectarray pattern not found"); }
    return 0;
}

static uint32_t obj_num_now(void);
static uint64_t obj_at(uint32_t idx) {
    if (idx >= (uint32_t)g_max_elements) return 0;
    if (idx >= obj_num_now()) return 0;
    uint64_t chunk = 0;
    memcpy(&chunk, (void *)(uintptr_t)(g_objects_chunks + 8ull * (idx / CHUNK_SIZE)), 8);
    if (!chunk) return 0;
    uint64_t o = 0; if (!rd_mem(chunk + (uint64_t)OBJ_ITEM * (idx % CHUNK_SIZE), &o, 8)) return 0;
    return valid_addr(o) ? o : 0;
}
static uint32_t obj_num_now(void) { int32_t n = 0; memcpy(&n, (void *)(uintptr_t)(g_objects_struct + 20), 4); return (uint32_t)n; }
static uint32_t obj_flags(uint64_t o) { uint32_t f = 0; if (!rd_ok(o + 0x08, 4)) return 0; memcpy(&f, (void *)(uintptr_t)(o + 0x08), 4); return f; }
static uint64_t obj_class(uint64_t o) { uint64_t c = 0; if (!rd_mem(o + 0x10, &c, 8) || !valid_addr(c)) return 0; return c; }
static uint64_t obj_outer(uint64_t o) { uint64_t c = 0; if (!rd_mem(o + 0x20, &c, 8) || !valid_addr(c)) return 0; return c; }
static const char *obj_name(uint64_t o) {
    char b[1100]; if (rd_ok(o + 0x18, 8)) fname_str(o + 0x18, b, sizeof(b), NULL, NULL); else strcpy(b, "?");
    static _Thread_local char t[4][1100]; static _Thread_local int ti;
    char *out = t[ti = (ti + 1) & 3]; strcpy(out, b); return out;
}
static const char *class_name_of_obj(uint64_t o) { return obj_name(obj_class(o)); }
/* class pointer -> name cache: is_a / class checks run tens of thousands of times per walk, obj_name (FName lookup) is slow */
static struct { uint64_t cls; char *name; } *g_cn; static uint32_t g_cn_cap, g_cn_n;
static const char *cls_name_c(uint64_t cls) {
    if (!g_cn_cap) { g_cn_cap = 2048; g_cn = (void *)calloc(g_cn_cap, sizeof(*g_cn)); }
    uint32_t m = g_cn_cap - 1, p = (uint32_t)(((cls >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m;
    while (g_cn[p].cls) { if (g_cn[p].cls == cls) return g_cn[p].name; p = (p + 1) & m; }
    if ((g_cn_n + 1) * 10 > g_cn_cap * 6) {
        uint32_t nc = g_cn_cap * 2; void *n2 = calloc(nc, sizeof(*g_cn));
        for (uint32_t i = 0; i < g_cn_cap; i++) if (g_cn[i].cls) { uint32_t q = (uint32_t)(((g_cn[i].cls >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & (nc - 1); while (((typeof(*g_cn) *)n2)[q].cls) q = (q + 1) & (nc - 1); ((typeof(*g_cn) *)n2)[q] = g_cn[i]; }
        free(g_cn); g_cn = (typeof(*g_cn) *)n2; g_cn_cap = nc;
        m = nc - 1; p = (uint32_t)(((cls >> 4) * 0x9E3779B97F4A7C15ull) >> 40) & m; while (g_cn[p].cls) p = (p + 1) & m;
    }
    char *nm = _strdup(obj_name(cls)); if (!nm) return "?";
    g_cn[p].cls = cls; g_cn[p].name = nm; g_cn_n++;
    return nm;
}
static int class_chain_has(uint64_t cls, const char *want, int maxd) {
    for (int d = 0; cls && d < maxd; d++) {
        if (!valid_addr(cls)) return 0;
        if (strcmp(cls_name_c(cls), want) == 0) return 1;
        uint64_t sup; memcpy(&sup, (void *)(uintptr_t)(cls + 0x40), 8); cls = sup;
    }
    return 0;
}
static int is_a(uint64_t o, const char *cls) { return class_chain_has(obj_class(o), cls, 64); }

static int reflection_init(void) {
    if (!find_name_pool()) return 0;
    if (!find_guobjectarray()) return 0;
    uint64_t o0 = obj_at(0);
    if (!o0) return 0;
    char b[1100]; fname_str(o0 + 0x18, b, sizeof(b), NULL, NULL);
    if (strcmp(b, "/Script/CoreUObject") != 0) return 0;
    return 1;
}

#include "tmw_snap.h"

/* ------------------------------------------------------------------ nullrhi_render support (patched mode) */
#define RVA_FVIEWPORT_IS_GAME_RENDERING 0x7e69630u
#define RVA_WORLD_UPDATE_LEVEL_STREAMING 0x36a3170u
static int g_patched;
static uint64_t g_world;           /* persistent UWorld (found via any PlayerCameraManager: actor -> ULevel -> UWorld) */
static uint64_t g_cam;   /* PlayerCameraManager object of the game world */
static uint64_t g_cam_found_world;
static uint64_t find_game_world(void) {
    uint32_t num = obj_num_now(); if (num > (uint32_t)g_max_elements) num = (uint32_t)g_max_elements;
    for (uint32_t i = 0; i < num; i++) {
        uint64_t o = obj_at(i); if (!o) continue;
        if (obj_flags(o) & 0x30) continue;
        uint64_t cls = obj_class(o); if (!cls) continue;
        if (!class_chain_has(cls, "PlayerCameraManager", 64)) continue;
        uint64_t lvl = obj_outer(o); uint64_t w = lvl ? obj_outer(lvl) : 0;
        if (w && class_chain_has(obj_class(w), "World", 16)) { g_cam = o; g_cam_found_world = w; return w; }
    }
    return 0;
}
/* The game world pointer must be live: a world chosen while the process is still on L_StartupLoading (slow FEX/Wine
 * startup on the Quest, fast on PC) is destroyed by the map transition and UpdateLevelStreaming on it faults. */
static int world_usable(uint64_t w) {
    if (!w || w != g_cam_found_world || !valid_addr(w)) return 0;
    if (obj_flags(w) & 0x30) return 0;                    /* pending kill / unreachable */
    const char *nm = obj_name(w);
    if (!nm || !nm[0] || strstr(nm, "Loading")) return 0; /* startup / transition maps */
    return 1;
}
static void dump_cvar_objs(void);
static void set_tickflush_cvars(void);
/* VR probe (phase B2, advisor 9): TMW_VR_NORENDER=1 in unpatched (VR) mode keeps FViewport::bIsGameRenderingEnabled = 0
 * every tick so UGameViewportClient::Draw / FDeferredShadingSceneRenderer are skipped while the real D3D11 RHI + the
 * OpenXR session (tmwxr) keep running; patched_pretick()'s UpdateLevelStreaming / ViewLocationsRenderedLastFrame fixes
 * apply as in flat mode. Niagara tick-flush cvars and the GPU stub stay patched-mode-only (real RHI renders normally). */
static int g_vr_nr = -1, g_vr_nr_logged, g_vr_nr_hits;
static int vr_norender(void) {
    if (g_vr_nr < 0) { wchar_t e[8]; g_vr_nr = (GetEnvironmentVariableW(L"TMW_VR_NORENDER", e, 8) > 0 && e[0] == L'1') ? 1 : 0; }
    return g_vr_nr;
}
static void patched_pretick(void) {
    *(volatile uint8_t *)(g_base + RVA_FVIEWPORT_IS_GAME_RENDERING) = 0;   /* keep FViewport::Draw on its headless branch */
    { wchar_t de[8]; if (GetEnvironmentVariableW(L"TMW_DEBUG_CVARS", de, 8) > 0 && de[0] == L'1') dump_cvar_objs(); else if (g_patched) set_tickflush_cvars(); }
    if (g_world && !world_usable(g_world)) {
        logf_("world %llx (%s) is loading / gone, re-resolving", (unsigned long long)g_world, obj_name(g_world));
        g_world = 0; g_cam = 0; g_snap_world = 0;
    }
    if (!g_world) {
        uint64_t nw = find_game_world();
        if (nw && world_usable(nw)) {
            g_world = nw; g_snap_world = nw;
            logf_("patched mode: world %llx (%s) found, calling UpdateLevelStreaming every tick", (unsigned long long)nw, obj_name(nw));
        } else { g_cam = 0; }
    }
    if (g_world) {
        typedef void (*upd_fn)(void *world);
        ((upd_fn)(void *)(g_base + RVA_WORLD_UPDATE_LEVEL_STREAMING))((void *)(uintptr_t)g_world);
    }
    if (g_cam) {   /* ViewLocationsRenderedLastFrame[0] = camera POV location (the skipped draw path used to fill it) */
        const TProp *cc = obj_prop(g_cam, "CameraCachePrivate");
        if (cc && cc->type == PT_STRUCT) {
            double loc[4] = {0, 0, 0, 0};
            if (p_nested(cc, g_cam, "POV", "Location", loc, 3) && (loc[0] != 0 || loc[1] != 0 || loc[2] != 0)) viewloc_fill(loc);
        }
    }
}

/* ------------------------------------------------------------------ Niagara GPU-sim stub (patched mode)
 * Under NullRHI with CanEverRender()==true the GPU-sim Niagara systems stay active on the GameThread (they are only
 * "Disabled" when fx.NiagaraAllowGPUParticles=0), but the render-side GPU dispatch crashes in null RHI. Stub the two
 * render-side entry points that do the GPU work (FNiagaraGpuComputeDispatch dispatch loop, UpdateDrawIndirectBuffers)
 * with a plain `ret` (0xC3): the GPU compute never runs, the GameThread tick (age/loop/complete) keeps running. */
static void stub_niagara_gpu(void) {
    static const uint32_t rvas[2] = { 0x4528d50u, 0x453a040u };
    /* Patched mode default = a (stub only 0x4528d50, the per-tick GPU dispatch setup): GPU-sim Niagara systems stay
       active/aging on the GameThread, GPU compute never runs, tick lifecycle intact -> flat RSS. Env TMW_NIAGARA_STUB
       overrides: a|b|ab (b = 0x453a040 UpdateDrawIndirectBuffers; stubbing it stalls tick release -> leak). */
    wchar_t sel[16]; int do0 = 0, do1 = 0;
    if (GetEnvironmentVariableW(L"TMW_NIAGARA_STUB", sel, 16) == 0) sel[0] = 0;
    if (sel[0]) {
        do0 = sel[0] == L'a' || sel[0] == L'1';
        do1 = sel[0] == L'b' || sel[0] == L'1' || (sel[0] == L'a' && sel[1] == L'b');
    }
    for (int i = 0; i < 2; i++) {
        if (i == 0 && !do0) continue;
        if (i == 1 && !do1) continue;
        uint8_t *p = g_base + rvas[i];
        DWORD oldp = 0;
        if (!VirtualProtect(p, 1, PAGE_EXECUTE_READWRITE, &oldp)) { logf_("niagara stub %x: VirtualProtect failed %lu", rvas[i], GetLastError()); continue; }
        uint8_t was = p[0]; p[0] = 0xC3;
        VirtualProtect(p, 1, oldp, &oldp);
        FlushInstructionCache(GetCurrentProcess(), p, 1);
        logf_("niagara stub: rva %x was %02x -> ret", rvas[i], was);
    }
}

/* ---- Niagara TickFlush cvars (engine's own built-in "kill pending GPU ticks" mode) ----
 * FX below sit in FNiagaraGpuComputeDispatch::ProcessPendingTicksFlush() Mode 1 (dummy view flush) under null RHI with
 * no scene render draining ticks: that path reads a half-initialised view/scene state and AVs (0x21fc481). Mode 2
 * ("kill pending ticks") plus MaxQueuedFrames=1 / MaxPendingTicks=1 discards+ frees queued GPU ticks every frame:
 * GPU-sim systems stay active on the GameThread, RSS stays flat, no crash (verified on PC, potboy + fireplace). */
static const uint32_t RVA_CVAR_PTRS[3] = { 0x82f1ad0u, 0x82f1ac0u, 0x82f1ae0u };   /* registered IConsoleVariable* globals: MaxPendingTicks, MaxQueuedFrames, Mode */
static int g_cvars_dumped;
static int g_tf_done;
static void set_tickflush_cvars(void) {
    /* Objects are FConsoleVariable<int32>-like: value at +0x50; globals RVA_CVAR_PTRS hold the registered pointers
       (set by the engine's lazy static-init thunks: MaxPendingTicks 0xac5490, MaxQueuedFrames 0xac5590, Mode 0xac5690). */
    static const int want[3] = { 1, 1, 2 };   /* MaxPendingTicks=1, MaxQueuedFrames=1, Mode=2 (kill pending ticks) */
    if (g_tf_done) return;
    for (int i = 0; i < 3; i++) {
        uint64_t ptr = 0; memcpy(&ptr, (void *)(g_base + RVA_CVAR_PTRS[i]), 8);
        if (!valid_addr(ptr)) return;   /* not registered yet */
    }
    for (int i = 0; i < 3; i++) {
        uint64_t ptr = 0; memcpy(&ptr, (void *)(g_base + RVA_CVAR_PTRS[i]), 8);
        uint64_t p48 = 0; memcpy(&p48, (void *)(uintptr_t)(ptr + 0x48), 8);
        int oldv = -1;
        if (valid_addr(p48)) { memcpy(&oldv, (void *)(uintptr_t)p48, 4); memcpy((void *)(uintptr_t)p48, &want[i], 4); }   /* bound variable (FAutoConsoleVariableRef) */
        memcpy((void *)(uintptr_t)(ptr + 0x50), &want[i], 4);
        logf_("tickflush cvar[%d] global=%x: %d -> %d (var %llx)", i, RVA_CVAR_PTRS[i], oldv, want[i], (unsigned long long)p48);
    }
    g_tf_done = 1;
}
static void dump_cvar_objs(void) {
    if (g_cvars_dumped) return; g_cvars_dumped = 1;
    for (int i = 0; i < 3; i++) {
        uint64_t ptr = 0; memcpy(&ptr, (void *)(g_base + RVA_CVAR_PTRS[i]), 8);
        if (!valid_addr(ptr)) { logf_("cvar[%d] global=%llx ptr=%llx (not valid)", i, (unsigned long long)RVA_CVAR_PTRS[i], (unsigned long long)ptr); continue; }
        uint8_t b[0x60]; if (!rd_mem(ptr, b, sizeof(b))) continue;
        char hx[0x60 * 2 + 1]; for (int k = 0; k < 0x60; k++) sprintf(hx + 2 * k, "%02x", b[k]);
        uint64_t p48 = 0; memcpy(&p48, b + 0x48, 8); int v48 = -1; if (valid_addr(p48)) memcpy(&v48, (void *)(uintptr_t)p48, 4);
        logf_("cvar[%d] global=%llx ptr=%llx vt=%llx p48=%llx v48=%d v50=%d", i, (unsigned long long)RVA_CVAR_PTRS[i], (unsigned long long)ptr, (unsigned long long)*(uint64_t *)b, (unsigned long long)p48, v48, *(int *)(b + 0x50)); (void)hx;
    }
}

/* ------------------------------------------------------------------ Tick hook */
typedef void (*tick_fn)(void *self, float dt, unsigned char idle);
static tick_fn g_orig_tick;
static void *g_engine_obj;
static void **g_vtable_copy;
static volatile uint64_t g_tick_no;
static uint64_t g_snap_frame;
static uint64_t g_snap_frames[32]; static int g_n_snap_frames;
static uint64_t g_snap_every; static int g_keyframe_every;   /* continuous mode: snapshot every N ticks; keyframe every M snapshots */
static int g_snap_always_kf;
static uint64_t g_snap_delay_ms; static int g_snap_at_ms_set;
static int g_want_sample;

static uint32_t world_every(void) { static uint32_t v; if (!v) { wchar_t b[32]; v = 5; if (GetEnvironmentVariableW(L"TMW_WORLD_EVERY", b, 32) > 0) { int k = _wtoi(b); if (k > 0) v = (uint32_t)k; } } return v; }
static void pretick(uint64_t n) {
    feedback_poll(); feedback_wait_ack(); feedback_apply();   /* feedback + xr bridge in both modes (VR path runs unpatched) */
    if (g_patched) { patched_pretick(); }
    else if (vr_norender()) {
        uint8_t *fv = (uint8_t *)(g_base + RVA_FVIEWPORT_IS_GAME_RENDERING);
        if (*fv) { if (g_vr_nr_hits < 12) logf_("vr norender: bIsGameRenderingEnabled was %u, clearing (hit %d)", (unsigned)*fv, g_vr_nr_hits); g_vr_nr_hits++; }
        if (!g_vr_nr_logged) { g_vr_nr_logged = 1; logf_("vr norender mode (TMW_VR_NORENDER=1): bIsGameRenderingEnabled kept 0 + UpdateLevelStreaming every tick, unpatched"); }
        patched_pretick();
    }
    else {
        if (!g_world && (n % world_every()) == 0) {
            uint64_t nw = find_game_world();
            if (nw && world_usable(nw)) { g_world = nw; g_snap_world = nw; logf_("world %llx (%s) found (tick %llu)", (unsigned long long)nw, obj_name(nw), (unsigned long long)n); }
        } else if (g_world && !world_usable(g_world)) { g_world = 0; g_snap_world = 0; }
    }
    if (g_snap_frame && n == g_snap_frame) logf_("pretick frame %llu", (unsigned long long)n);
    (void)n;
}

/* ---- game-thread stack sampler (diagnostic, env TMW_STACK_SAMPLE=1): samples the GameThread while the real Tick
 * runs and logs the most frequent (rip, 4 return addresses) tuples every 6 s, to locate functions not identifiable
 * from strings (e.g. Niagara GPU tick submission). */
static volatile DWORD g_game_tid;
static volatile LONG g_sampling_stop;
#define SS_RET 16
struct StackSample { uint32_t rip, ret[SS_RET]; int count; };
static struct StackSample g_ss[16384]; static int g_nss;
/* raw writer: the sampler thread must never call malloc/stdio while the game thread may be suspended inside the
   heap (that deadlocks), so it formats into a stack buffer and calls WriteFile on the log handle directly. */
static char *raw_hex32(char *p, uint32_t v) { static const char hx[] = "0123456789abcdef"; for (int i = 28; i >= 0; i -= 4) *p++ = hx[(v >> i) & 15]; return p; }
static char *raw_str(char *p, const char *s) { while (*s) *p++ = *s++; return p; }
static void raw_write(const char *s, size_t n) { DWORD w; if (g_log_fd) WriteFile(g_log_fd, s, (DWORD)n, &w, NULL); }
static void ss_dump(int reset) {
    for (int k = 0; k < 40; k++) {
        int best = -1;
        for (int i = 0; i < g_nss; i++) if (g_ss[i].count > 0 && (best < 0 || g_ss[i].count > g_ss[best].count)) best = i;
        if (best < 0) break;
        { char lb[400]; char *p = lb; p = raw_str(p, "SS2 rip="); p = raw_hex32(p, g_ss[best].rip); p = raw_str(p, " n="); p = raw_hex32(p, (uint32_t)g_ss[best].count); p = raw_str(p, " chain=");
          for (int q = 0; q < SS_RET; q++) { p = raw_hex32(p, g_ss[best].ret[q]); if (q < SS_RET - 1) *p++ = ','; }
          *p++ = '\n'; *p = 0; raw_write(lb, (size_t)(p - lb)); }
        g_ss[best].count = reset ? 0 : -1;
    }
    if (reset) { int w = 0; for (int i = 0; i < g_nss; i++) if (g_ss[i].count != 0) g_ss[w++] = g_ss[i]; g_nss = w; }
    else for (int i = 0; i < g_nss; i++) if (g_ss[i].count < 0) g_ss[i].count = 0;
}
static DWORD WINAPI sampler_thread(LPVOID p) {
    DWORD tid = (DWORD)(uintptr_t)p;
    if (!tid) { while (!(tid = g_game_tid) && !g_sampling_stop) Sleep(50); }
    HANDLE ht = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
    if (!ht) { logf_("sampler: OpenThread failed for tid %lu", (unsigned long)tid); return 0; }
    uint64_t base = (uint64_t)(uintptr_t)g_base, end = base + g_mod_size;
    uint64_t t_last = GetTickCount64(); int iter = 0, kept = 0;
    while (!g_sampling_stop) {
        if (SuspendThread(ht) != (DWORD)-1) {
            CONTEXT ctx; memset(&ctx, 0, sizeof(ctx)); ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
            if (GetThreadContext(ht, &ctx)) {
                uint64_t rip = (uint64_t)ctx.Rip;
                if (rip >= base && rip < end) {
                    uint32_t rs[SS_RET]; memset(rs, 0, sizeof(rs)); int k = 0;
                    uint64_t rsp = (uint64_t)ctx.Rsp;
                    for (int i = 0; i < 256 && k < SS_RET; i++) {
                        uint64_t v = 0; if (!rd_ok(rsp + 8 * i, 8)) break;
                        memcpy(&v, (void *)(uintptr_t)(rsp + 8 * i), 8);
                        if (v >= base && v < end) rs[k++] = (uint32_t)(v - base);
                    }
                    uint32_t kr = (uint32_t)(rip - base);
                    int interesting = (kr >= 0x4510000u && kr < 0x4550000u);
                    if (interesting) {
                        kept++;
                        int found = 0;
                        for (int s = 0; s < g_nss; s++) if (g_ss[s].rip == kr && !memcmp(g_ss[s].ret, rs, sizeof(rs))) { g_ss[s].count++; found = 1; break; }
                        if (!found && g_nss < 16384) { g_ss[g_nss].rip = kr; memcpy(g_ss[g_nss].ret, rs, sizeof(rs)); g_ss[g_nss].count = 1; g_nss++; }
                    }
                }
            }
            ResumeThread(ht);
        }
        iter++;
        (void)t_last; (void)kept;
        Sleep(0);
    }
    CloseHandle(ht);
    return 0;
}
static void sampler_start(DWORD tid) {
    g_game_tid = tid; g_sampling_stop = 0;
    HANDLE th = CreateThread(NULL, 0, sampler_thread, (LPVOID)(uintptr_t)tid, 0, NULL);
    if (th) CloseHandle(th);
}

static uint32_t g_snap_seq_act;
static uint64_t g_snap_ms, g_snap_next_ms;   /* TMW_SNAP_MS: wall-clock cadence (Quest ticks are not 72 Hz in nullrhi) */
static int g_snap_files = -1;   /* TMW_SNAP_FILES=1: keep writing a .tmwsnap file per snapshot in continuous mode */
/* Guarded snapshot: the exporter reads game memory that can be freed underneath it (level streaming / async loading).
 * rd_ok()'s cached readable-range table can be stale for up to one refresh, so a read can still fault; a vectored
 * handler then longjmps back here, the snapshot is skipped and the next one is forced to be a keyframe (resync). */
static jmp_buf g_guard_jb; static volatile DWORD g_guard_tid; static volatile int g_guard_on; static volatile uint64_t g_guard_rip;
static int g_guard_kf, g_guard_aborts;
static void snap_now(uint64_t n, uint32_t seq, int oneshot) {
    if (g_want_sample) { ss_dump(0); g_sampling_stop = 1; }
    if (g_snap_files < 0) { wchar_t fb[8]; g_snap_files = GetEnvironmentVariableW(L"TMW_SNAP_FILES", fb, 8) > 0 && fb[0] == L'1'; }
    wchar_t env[MAX_PATH * 2], path[MAX_PATH * 4];
    int have_path = GetEnvironmentVariableW(L"TMW_SNAP_PATH", env, MAX_PATH * 2) > 0;
    int continuous = (g_snap_every || g_snap_ms) && !oneshot;
    int transport = g_shm != NULL || g_tcp_listen != INVALID_SOCKET;
    if (continuous && transport && !g_snap_files) path[0] = 0;   /* continuous + transport: stream only (a file per snapshot on the device sdcard cost 9-19 ms) */
    else if (have_path) wcscpy(path, env);
    else if (g_snap_every && g_shm) path[0] = 0;   /* continuous mode + shared-memory slot: no files */
    else {
        GetModuleFileNameW(g_self, path, MAX_PATH * 2);
        wchar_t *s = wcsrchr(path, L'\\'); if (s) *(s + 1) = 0;
        wchar_t wn[64]; swprintf(wn, 64, L"frame_%llu.tmwsnap", (unsigned long long)n); wcscat(path, wn);
    }
    char an[MAX_PATH * 4]; an[0] = 0;
    if (path[0]) {
        wcstombs(an, path, sizeof(an));
        if (seq > 1 && have_path) {
            char *dot = strrchr(an, '.'); if (dot) snprintf(dot, 24, "_%u.tmwsnap", seq);
        }
    }
    int wk = g_snap_seq_act <= 1 || g_snap_always_kf || g_fb_req_keyframe || g_guard_kf || (g_keyframe_every && (g_snap_seq_act % (uint32_t)g_keyframe_every) == 0);
    g_guard_kf = 0;
    g_guard_tid = GetCurrentThreadId();
    if (setjmp(g_guard_jb) == 0) {
        g_guard_on = 1;
        snap_write(an, wk);
        g_guard_on = 0;
    } else {
        g_guard_on = 0;
        g_guard_kf = 1; g_guard_aborts++;
        rd_rebuild();   /* the readable-range table was stale; rebuild it so the keyframe snapshot reads a fresh one */
        logf_("guard: snapshot %u aborted on a read fault rva=%llx stage=%u; next snapshot will be a keyframe", (unsigned)seq, (unsigned long long)g_guard_rip, (unsigned)g_snap_stage);
    }
    g_fb_req_keyframe = 0;
    g_fb_last_sent = (uint64_t)g_cur_frame;
    if (g_log_snap) logf_("snapshot written at tick %llu (seq %u)", (unsigned long long)n, seq);
}
static uint64_t g_snap_at_ms; static int g_snap_done;
static void posttick(uint64_t n) {
    for (int k = 0; k < g_n_snap_frames; k++) if (n == g_snap_frames[k]) { g_snap_seq_act++; snap_now(n, g_snap_seq_act, 1); }
    if (g_snap_every && g_world && (n % g_snap_every) == 0) { g_snap_seq_act++; snap_now(n, g_snap_seq_act, 0); }   /* only once the live world is resolved (not L_StartupLoading) */
    if (g_snap_ms && g_world) { uint64_t now = GetTickCount64(); if (now >= g_snap_next_ms) { g_snap_next_ms = now + g_snap_ms; g_snap_seq_act++; snap_now(n, g_snap_seq_act, 0); } }
    if (g_snap_frame && n == g_snap_frame) { g_snap_seq_act++; snap_now(n, g_snap_seq_act, 1); g_snap_done = 1; }
    else if (!g_snap_done && g_snap_at_ms && GetTickCount64() >= g_snap_at_ms) { g_snap_seq_act++; snap_now(n, g_snap_seq_act, 1); g_snap_done = 1; if (g_n_snap_frames) g_snap_at_ms = 0; }
    if ((n % 600) == 0) logf_("tick %llu", (unsigned long long)n);
}

static void hook_tick(void *self, float dt, unsigned char idle) {
    uint64_t n = ++g_tick_no;
    pretick(n);
    g_orig_tick(self, dt, idle);
    posttick(n);
    if (n == 1) { g_game_tid = GetCurrentThreadId(); logf_("first tick ok tid=%lu", (unsigned long)g_game_tid); if (g_want_sample) sampler_start(g_game_tid); }
}

static void *find_game_engine(void) {
    uint32_t num = obj_num_now();
    if (num > (uint32_t)g_max_elements) num = (uint32_t)g_max_elements;
    for (uint32_t i = 0; i < num; i++) {
        uint64_t o = obj_at(i);
        if (!o) continue;
        uint32_t fl = obj_flags(o);
        if (fl & 0x30) continue;                       /* CDO / archetype */
        uint64_t cls = obj_class(o);
        if (!cls) continue;
        if (strcmp(obj_name(cls), "GameEngine") == 0) return (void *)(uintptr_t)o;
    }
    return NULL;
}

static int install_hook(void *engine) {
    void **vp = *(void ***)engine;
    if (!vp) return 0;
    tick_fn cur = (tick_fn)vp[UGE_TICK_SLOT];
    uint64_t rva = (uint64_t)(uintptr_t)cur - (uint64_t)(uintptr_t)g_base;
    logf_("engine %p vtable %p slot %u -> rva %llx", engine, (void *)vp, UGE_TICK_SLOT, (unsigned long long)rva);
    if (rva != RVA_UGAMEENGINE_TICK) { logf_("slot rva mismatch, aborting hook"); return 0; }
    g_vtable_copy = (void **)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, VTBL_COPY_ENTRIES * sizeof(void *));
    if (!g_vtable_copy) return 0;
    memcpy(g_vtable_copy, vp, VTBL_COPY_ENTRIES * sizeof(void *));
    g_orig_tick = cur;
    g_vtable_copy[UGE_TICK_SLOT] = (void *)hook_tick;
    *(void ***)engine = g_vtable_copy;
    g_engine_obj = engine;
    return 1;
}

static LONG WINAPI crash_filter(EXCEPTION_POINTERS *ep);
static LONG CALLBACK veh_handler(EXCEPTION_POINTERS *ep) {
    EXCEPTION_RECORD *er = ep->ExceptionRecord;
    uint64_t rip = (uint64_t)(uintptr_t)er->ExceptionAddress;
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && g_guard_on && GetCurrentThreadId() == g_guard_tid) {
        g_guard_rip = rip - (uint64_t)(uintptr_t)g_base; g_guard_on = 0;
        longjmp(g_guard_jb, 1);   /* snapshot read of memory freed underneath us: abort this snapshot, next one is a keyframe */
    }
    logf_("VEH code=%08lx rva=%llx snap_i=%u tid=%lu", (unsigned long)er->ExceptionCode, (unsigned long long)(rip - (uint64_t)(uintptr_t)g_base), (unsigned)g_snap_i, (unsigned long)GetCurrentThreadId());
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) crash_filter(ep);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void log_backtrace(CONTEXT *c0) {
    CONTEXT ctx = *c0; uint64_t base = (uint64_t)(uintptr_t)g_base, end = base + g_mod_size;
    for (int f = 0; f < 22; f++) {
        uint64_t rip = (uint64_t)ctx.Rip;
        if (rip < base || rip >= end) { logf_("BT %d: rip=%llx (out of exe) rsp=%llx", f, (unsigned long long)rip, (unsigned long long)ctx.Rsp); break; }
        logf_("BT %d: rva=%llx rsp=%llx", f, (unsigned long long)(rip - base), (unsigned long long)ctx.Rsp);
        DWORD64 ib = 0; PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(rip, &ib, NULL);
        if (!rf) { uint64_t ra = 0; if (!rd_ok(ctx.Rsp, 8)) break; memcpy(&ra, (void *)(uintptr_t)ctx.Rsp, 8); ctx.Rip = (DWORD64)ra; ctx.Rsp += 8; continue; }
        PVOID hd = NULL; DWORD64 est = 0; KNONVOLATILE_CONTEXT_POINTERS kcp; memset(&kcp, 0, sizeof(kcp));
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, ib, rip, rf, &ctx, &hd, &est, &kcp);
    }
}

static LONG WINAPI crash_filter(EXCEPTION_POINTERS *ep) {
    EXCEPTION_RECORD *er = ep->ExceptionRecord; CONTEXT *c = ep->ContextRecord;
    uint64_t base = (uint64_t)(uintptr_t)g_base, end = base + g_mod_size;
    uint64_t rip = (uint64_t)(uintptr_t)er->ExceptionAddress;
    wchar_t modp[MAX_PATH] = L"?"; HMODULE mh = NULL; wchar_t modn[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(uintptr_t)rip, &mh) && mh) {
        GetModuleFileNameW(mh, modp, MAX_PATH); wchar_t *sl = wcsrchr(modp, L'\\'); if (sl) wcscpy(modn, sl + 1);
    }
    char modn8[MAX_PATH]; wcstombs(modn8, modn, sizeof(modn8));
    logf_("CRASH code=%08lx rip=%llx rva=%llx mod=%s mod_rva=%llx snap_i=%u stage=%u tid=%lu", (unsigned long)er->ExceptionCode, (unsigned long long)rip,
          (unsigned long long)(rip - base), modn8, (unsigned long long)(rip - (uint64_t)(uintptr_t)mh), (unsigned)g_snap_i, (unsigned)g_snap_stage, (unsigned long)GetCurrentThreadId());
    uint64_t regs[6] = { (uint64_t)c->Rcx, (uint64_t)c->Rdx, (uint64_t)c->R8, (uint64_t)c->R9, (uint64_t)c->Rax, (uint64_t)c->Rbx };
    for (int i = 0; i < 6; i++) if (regs[i] >= base && regs[i] < end) logf_("  reg[%d] rva=%llx", i, (unsigned long long)(regs[i] - base));
    log_backtrace(c);
    uint64_t rsp = (uint64_t)c->Rsp;
    HMODULE exh = GetModuleHandleW(L"tmw_export.dll"); uint64_t hb8 = (uint64_t)(uintptr_t)exh;
    for (int i = 0; i < 96; i++) {
        uint64_t v = 0; if (IsBadReadPtr((void *)(uintptr_t)(rsp + 8 * i), 8)) break;
        memcpy(&v, (void *)(uintptr_t)(rsp + 8 * i), 8);
        if (v >= base && v < end) logf_("  stack[%d] rva=%llx", i, (unsigned long long)(v - base));
        if (hb8 && v >= hb8 && v < hb8 + 0x60000) logf_("  xstack[%d] rva=%llx", i, (unsigned long long)(v - hb8));
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static DWORD WINAPI init_thread(LPVOID param) {
    SetUnhandledExceptionFilter(crash_filter);
    { wchar_t nv[8]; if (!(GetEnvironmentVariableW(L"TMW_EXPORT_NO_VEH", nv, 8) > 0 && nv[0] == L'1')) AddVectoredExceptionHandler(1, veh_handler); }
    (void)param;
    wchar_t env[64];
    if (GetEnvironmentVariableW(L"TMW_SNAP_FRAME", env, 64) > 0) g_snap_frame = _wtoi64(env);
    { wchar_t ev[64]; if (GetEnvironmentVariableW(L"TMW_SNAP_MS", ev, 64) > 0) g_snap_ms = _wtoi64(ev); }
    { wchar_t ev[64]; if (GetEnvironmentVariableW(L"TMW_SNAP_EVERY", ev, 64) > 0) g_snap_every = _wtoi64(ev);
      if (GetEnvironmentVariableW(L"TMW_KEYFRAME_EVERY", ev, 64) > 0) g_keyframe_every = _wtoi(ev); }
    { wchar_t fl[512]; if (GetEnvironmentVariableW(L"TMW_SNAP_FRAMES", fl, 512) > 0) {
          wchar_t *c = fl; while (*c && g_n_snap_frames < 32) { wchar_t *e2 = c; while (*e2 && *e2 != L',') e2++; wchar_t sv = *e2; *e2 = 0; if (*c) g_snap_frames[g_n_snap_frames++] = _wtoi64(c); if (!sv) break; c = e2 + 1; } } }
    { wchar_t ke[8]; if (GetEnvironmentVariableW(L"TMW_SNAP_ALWAYS_KEYFRAME", ke, 8) > 0 && ke[0] == L'1') g_snap_always_kf = 1; }
    { wchar_t de[32]; if (GetEnvironmentVariableW(L"TMW_SNAP_DELAY_S", de, 32) > 0) { g_snap_at_ms_set = 1; g_snap_delay_ms = (uint64_t)_wtoi64(de) * 1000ull; } }
    int hook_ok = 1;
    if (GetEnvironmentVariableW(L"TMW_EXPORT_HOOK_TICK", env, 64) > 0 && env[0] == L'0') hook_ok = 0;
    if (GetEnvironmentVariableW(L"TMW_EXPORT_PATCHED", env, 64) > 0 && env[0] == L'1') g_patched = 1;
    { wchar_t fp[MAX_PATH * 2]; if (GetEnvironmentVariableW(L"TMW_FEEDBACK_FILE", fp, MAX_PATH * 2) > 0) feedback_set_path(fp); }
    feedback_open_shm();
    tcp_open();
    if (g_patched) { wchar_t se[8]; if (!(GetEnvironmentVariableW(L"TMW_SHM", se, 8) > 0 && se[0] == L'0')) shm_open(); }
    if (GetEnvironmentVariableW(L"TMW_STACK_SAMPLE", env, 64) > 0 && env[0] == L'1') g_want_sample = 1;
    if (GetEnvironmentVariableW(L"TMW_RDBENCH", env, 64) > 0) {
        LARGE_INTEGER bf, a, b; QueryPerformanceFrequency(&bf); QueryPerformanceCounter(&a);
        for (int i = 0; i < 100; i++) rd_rebuild();
        QueryPerformanceCounter(&b);
        logf_("rdbench: 100 rd_rebuild = %.3f ms avg (nrd=%d)", 1000.0 * (double)(b.QuadPart - a.QuadPart) / (double)bf.QuadPart / 100.0, g_nrd);
    }

    uint64_t t0 = GetTickCount64();
    while (!reflection_init()) {
        if (GetTickCount64() - t0 > 120000) { logf_("reflection init timeout"); return 0; }
        Sleep(500);
    }
    logf_("reflection ok: names_blocks=%llx objects=%llx num=%d base=%p", (unsigned long long)g_name_blocks,
          (unsigned long long)g_objects_struct, g_num_elements, g_base);
    if (!hook_ok) { logf_("hook disabled by env"); return 0; }
    void *engine = NULL;
    while (!engine) {
        if (GetTickCount64() - t0 > 120000) { logf_("GameEngine object not found"); return 0; }
        engine = find_game_engine();
        if (!engine) {
            static uint64_t last_log;
            if (GetTickCount64() - last_log > 5000) { last_log = GetTickCount64(); logf_("waiting for GameEngine: objs=%u", obj_num_now()); }
            Sleep(200);
        }
    }
    if (!install_hook(engine)) { logf_("hook install failed"); return 0; }
    if (g_snap_at_ms_set) g_snap_at_ms = GetTickCount64() + g_snap_delay_ms;
    { wchar_t ne[16]; if (g_patched && !(GetEnvironmentVariableW(L"TMW_NIAGARA_STUB", ne, 16) > 0 && ne[0] == L'0')) stub_niagara_gpu(); }   /* default a */
    logf_("hook installed at tick %llu (waiting for ticks)", (unsigned long long)g_tick_no);
    KillTimer(NULL, 0);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        g_base = (uint8_t *)GetModuleHandleW(NULL);
        {
            IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)g_base;
            IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(g_base + dos->e_lfanew);
            g_mod_size = nt->OptionalHeader.SizeOfImage;
        }
        { /* optional config file next to this DLL: NAME=VALUE lines (sets env vars not already set) */
          wchar_t cp[MAX_PATH * 2]; HMODULE hm = NULL; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(const void *)&open_log, &hm); DWORD n = GetModuleFileNameW(hm, cp, MAX_PATH * 2);
          if (n && n < MAX_PATH * 2) { while (n && cp[n - 1] != L'\\' && cp[n - 1] != '/') n--; wcscat(cp, L"tmw_export.cfg");
            FILE *cf = _wfopen(cp, L"r"); if (cf) { char ln[512]; while (fgets(ln, sizeof ln, cf)) { char *e = strchr(ln, '='); if (!e) continue; *e = 0; char *v = e + 1; size_t vl = strlen(v); while (vl && (v[vl - 1] == '\n' || v[vl - 1] == '\r' || v[vl - 1] == ' ')) v[--vl] = 0;
              if (*ln && !GetEnvironmentVariableA(ln, NULL, 0)) SetEnvironmentVariableA(ln, v); } fclose(cf); } }
        }
        open_log();
        logf_("tmw_export attached base=%p size=%zx", g_base, g_mod_size);
        { const wchar_t *cl = GetCommandLineW(); if (cl) logf_("cmdline: %ls", cl);
          static const wchar_t *dn[] = { L"XR_RUNTIME_JSON", L"TMWXR_LOG", L"TMW_EXPORT_LOG", L"TMW_TCP_PORT", L"TMW_SNAP_PATH", L"XR_TESTPROBE" };
          for (int k = 0; k < 6; k++) { wchar_t xv[600]; if (GetEnvironmentVariableW(dn[k], xv, 600) > 0) logf_("env %ls=%ls", dn[k], xv); else logf_("env %ls not set", dn[k]); } }
        HANDLE th = CreateThread(NULL, 0, init_thread, NULL, 0, NULL);
        if (th) CloseHandle(th);
    }
    return TRUE;
}
