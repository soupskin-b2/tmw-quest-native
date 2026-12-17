/* tmw_launch.c - Branch B launcher: starts TheMidnightWalk-Win64-Shipping.exe suspended, applies the in-memory
 * nullrhi_render patches (identical to scripts/pc/statediff.py), injects tmw_export.dll, then resumes and waits.
 * Nothing on disk is modified (the exe is only verified, never written).
 *
 *   tmw_launch.exe [--no-patch] [--no-inject] [--inject <dll>] [--desktop <name>] <game exe> [game args...]
 *
 * Build: hybrid/build.sh (x86_64-w64-mingw32-gcc). Works natively on Windows and inside the Wine prefix on Quest.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define RVA_NULLRHI_FLAG   0x80059c8u  /* bHasNullRHIOnCommandline (FApp::CanEverRender static) */
#define RVA_NULLRHI_GUARD  0x80059ccu  /* thread-safe static guard for it */
#define RVA_MAXGROUPS      0x8202e88u  /* GRHIGlobals.MaxDispatchThreadGroupsPerDimension (3 x int32) */
#define RVA_RHIINIT_JE     0x23c13bbu  /* cmp byte[flag],0; je <real RHI> -> NOP = always InitNullRHI() */
#define RVA_FV_RENDERING   0x7e69630u  /* FViewport::bIsGameRenderingEnabled (exporter keeps this 0) */

static const unsigned char RHIINIT_JE_BYTES[6] = {0x0f, 0x84, 0x2a, 0x01, 0x00, 0x00};

typedef LONG (NTAPI *NtQueryInformationProcess_fn)(HANDLE, ULONG, PVOID, ULONG, PULONG);
typedef struct { PVOID reserved; PVOID peb; ULONG_PTR a, b, c; PVOID d; } PBI;   /* 48 bytes on x64 */

static int rva_to_off(const unsigned char *img, uint32_t rva, uint32_t *off) {
    uint32_t pe = *(const uint32_t *)(img + 0x3c);
    uint16_t nsec = *(const uint16_t *)(img + pe + 6);
    uint16_t optsz = *(const uint16_t *)(img + pe + 20);
    const unsigned char *sec = img + pe + 24 + optsz;
    for (uint16_t i = 0; i < nsec; i++, sec += 40) {
        uint32_t va = *(const uint32_t *)(sec + 12), vsz = *(const uint32_t *)(sec + 8);
        uint32_t rsz = *(const uint32_t *)(sec + 16), roff = *(const uint32_t *)(sec + 20);
        uint32_t sz = vsz > rsz ? vsz : rsz;
        if (rva >= va && rva < va + sz) { *off = roff + (rva - va); return 1; }
    }
    return 0;
}

static int write_mem(HANDLE h, uint64_t addr, const void *buf, size_t n) {
    SIZE_T done = 0;
    return WriteProcessMemory(h, (void *)(uintptr_t)addr, buf, n, &done) && done == n;
}
static int read_mem(HANDLE h, uint64_t addr, void *buf, size_t n) {
    SIZE_T done = 0;
    return ReadProcessMemory(h, (void *)(uintptr_t)addr, buf, n, &done) && done == n;
}

struct keep_args { HANDLE h; uint64_t addr; volatile LONG stop; };

static DWORD WINAPI keep_groups_thread(LPVOID p) {
    struct keep_args *k = (struct keep_args *)p;
    int32_t want[3] = {65535, 65535, 65535};
    for (int i = 0; i < 1200 && !k->stop; i++) {   /* 60 s */
        int32_t cur[3] = {0, 0, 0};
        if (!read_mem(k->h, k->addr, cur, sizeof(cur))) break;
        if (memcmp(cur, want, sizeof(want)) != 0) write_mem(k->h, k->addr, want, sizeof(want));
        Sleep(50);
    }
    return 0;
}

int wmain(int argc, wchar_t **wargv) {
    /* Convert args to UTF-8 via the ANSI command line is lossy for non-ASCII paths; build wide cmdline instead. */
    int do_patch = 1, do_inject = 1;
    const wchar_t *desktop = NULL, *inject = NULL, *exe = NULL, *xr_json = NULL, *xr_log = NULL;
    int i = 1;
    for (; i < argc; i++) {
        if (!wcscmp(wargv[i], L"--no-patch")) do_patch = 0;
        else if (!wcscmp(wargv[i], L"--no-inject")) do_inject = 0;
        else if (!wcscmp(wargv[i], L"--inject") && i + 1 < argc) inject = wargv[++i];
        else if (!wcscmp(wargv[i], L"--desktop") && i + 1 < argc) desktop = wargv[++i];
        else if (!wcscmp(wargv[i], L"--xr-json") && i + 1 < argc) xr_json = wargv[++i];
        else if (!wcscmp(wargv[i], L"--xr-log") && i + 1 < argc) xr_log = wargv[++i];
        else if (!wcscmp(wargv[i], L"--")) { i++; break; }
        else break;
    }
    if (i >= argc) { fprintf(stderr, "usage: tmw_launch.exe [--no-patch] [--no-inject] [--inject dll] [--desktop name] <game exe> [args...]\n"); return 2; }
    exe = wargv[i];

    /* ---- verify the exe on disk (pe timestamp + RHIInit je bytes) ---- */
    HANDLE fh = CreateFileW(exe, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (fh == INVALID_HANDLE_VALUE) { fprintf(stderr, "tmw_launch: cannot open %ls (%lu)\n", exe, GetLastError()); return 2; }
    LARGE_INTEGER fsz; GetFileSizeEx(fh, &fsz);
    HANDLE map = CreateFileMappingW(fh, NULL, PAGE_READONLY, 0, 0, NULL);
    const unsigned char *img = map ? (const unsigned char *)MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0) : NULL;
    if (!img || fsz.QuadPart < 0x1000) { fprintf(stderr, "tmw_launch: cannot map exe\n"); return 2; }
    uint32_t pe = *(const uint32_t *)(img + 0x3c);
    uint32_t stamp = *(const uint32_t *)(img + pe + 8);
    uint32_t je_off = 0, fv_off = 0;
    if (!rva_to_off(img, RVA_RHIINIT_JE, &je_off) || memcmp(img + je_off, RHIINIT_JE_BYTES, 6) != 0) {
        fprintf(stderr, "tmw_launch: exe does not match the verified build (RHIInit je bytes differ, stamp %08x)\n", stamp);
        return 3;
    }
    if (do_patch) {
        if (!rva_to_off(img, RVA_FV_RENDERING, &fv_off)) { fprintf(stderr, "tmw_launch: section lookup failed\n"); return 3; }
        if (img[fv_off] != 1) fprintf(stderr, "tmw_launch: note: bIsGameRenderingEnabled file byte = %u\n", img[fv_off]);
    }
    UnmapViewOfFile(img); CloseHandle(map); CloseHandle(fh);
    printf("tmw_launch: exe stamp %08x ok, patch=%d inject=%d\n", stamp, do_patch, do_inject);
    { static const wchar_t *dn[] = { L"XR_RUNTIME_JSON", L"XR_TESTPROBE", L"TMW_EXPORT_LOG" }; for (int k = 0; k < 3; k++) { wchar_t xv[600]; if (GetEnvironmentVariableW(dn[k], xv, 600) > 0) printf("tmw_launch: env %ls=%ls\n", dn[k], xv); else printf("tmw_launch: env %ls not set\n", dn[k]); } fflush(stdout); }
    fflush(stdout);

    /* ---- build command line ---- */
    size_t cap = 1 << 16;
    wchar_t *cmd = (wchar_t *)calloc(cap, sizeof(wchar_t));
    size_t len = 0;
    cmd[len++] = L'"'; wcsncpy(cmd + len, exe, 1024); len += wcslen(cmd + len); cmd[len++] = L'"';
    for (int k = i + 1; k < argc && len + 2048 < cap; k++) { cmd[len++] = L' '; wcsncpy(cmd + len, wargv[k], 1024); len += wcslen(cmd + len); }
    cmd[len] = 0;

    if (do_patch) SetEnvironmentVariableW(L"TMW_EXPORT_PATCHED", L"1");   /* inherited by the exporter DLL */
    /* Wine/Amphora drops XR_* vars on the way through explorer; set them explicitly in our (inherited) environment block */
    if (xr_json) SetEnvironmentVariableW(L"XR_RUNTIME_JSON", xr_json);
    if (xr_log) SetEnvironmentVariableW(L"TMWXR_LOG", xr_log);
    STARTUPINFOW si; memset(&si, 0, sizeof(si)); si.cb = sizeof(si);
    if (desktop) si.lpDesktop = (LPWSTR)desktop;
    PROCESS_INFORMATION pi; memset(&pi, 0, sizeof(pi));
    wchar_t exedir[MAX_PATH * 2]; wcsncpy(exedir, exe, MAX_PATH * 2 - 1); exedir[MAX_PATH * 2 - 1] = 0;
    { wchar_t *sl = wcsrchr(exedir, L'\\'); wchar_t *sl2 = wcsrchr(exedir, L'/'); if (sl2 && (!sl || sl2 > sl)) sl = sl2; if (sl) *sl = 0; }
    if (!CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, exedir[0] ? exedir : NULL, &si, &pi)) {
        fprintf(stderr, "tmw_launch: CreateProcessW failed (%lu)\n", GetLastError());
        return 4;
    }

    int rc = 0;
    uint64_t base = 0;
    if (do_patch || do_inject) {
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        NtQueryInformationProcess_fn nq = (NtQueryInformationProcess_fn)GetProcAddress(nt, "NtQueryInformationProcess");
        PBI pbi; memset(&pbi, 0, sizeof(pbi));
        if (nq(pi.hProcess, 0, &pbi, sizeof(pbi), NULL) != 0 || !read_mem(pi.hProcess, (uint64_t)(uintptr_t)pbi.peb + 0x10, &base, 8) || !base) {
            fprintf(stderr, "tmw_launch: cannot read image base\n"); rc = 5; goto fail;
        }
        printf("tmw_launch: pid %lu base %llx\n", pi.dwProcessId, (unsigned long long)base); fflush(stdout);
    }
    if (do_patch) {
        unsigned char flag = 0; int32_t guard = (int32_t)0x80000000u;
        if (!read_mem(pi.hProcess, base + RVA_NULLRHI_FLAG, &flag, 1)) { rc = 5; goto fail; }
        unsigned char z = 0;
        if (!write_mem(pi.hProcess, base + RVA_NULLRHI_FLAG, &z, 1) || !write_mem(pi.hProcess, base + RVA_NULLRHI_GUARD, &guard, 4)) {
            fprintf(stderr, "tmw_launch: flag/guard write failed\n"); rc = 5; goto fail;
        }
        uint64_t site = base + RVA_RHIINIT_JE;
        unsigned char cur[6]; DWORD oldp = 0;
        if (!read_mem(pi.hProcess, site, cur, 6) || memcmp(cur, RHIINIT_JE_BYTES, 6) != 0) { fprintf(stderr, "tmw_launch: live je bytes differ\n"); rc = 5; goto fail; }
        if (!VirtualProtectEx(pi.hProcess, (void *)(uintptr_t)site, 6, PAGE_EXECUTE_READWRITE, &oldp)) { fprintf(stderr, "tmw_launch: VirtualProtectEx failed (%lu)\n", GetLastError()); rc = 5; goto fail; }
        unsigned char nops[6] = {0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
        write_mem(pi.hProcess, site, nops, 6);
        VirtualProtectEx(pi.hProcess, (void *)(uintptr_t)site, 6, oldp, &oldp);
        FlushInstructionCache(pi.hProcess, (void *)(uintptr_t)site, 6);
        int32_t want[3] = {65535, 65535, 65535};
        write_mem(pi.hProcess, base + RVA_MAXGROUPS, want, sizeof(want));
        unsigned char back[8];
        read_mem(pi.hProcess, base + RVA_NULLRHI_FLAG, back, 8);
        printf("tmw_launch: patched (flag/guard %02x %02x %02x %02x %02x %02x %02x %02x)\n", back[0], back[1], back[2], back[3], back[4], back[5], back[6], back[7]);
        fflush(stdout);
    }
    {
        struct keep_args *ka = (struct keep_args *)calloc(1, sizeof(*ka));
        ka->h = pi.hProcess; ka->addr = base + RVA_MAXGROUPS;
        if (do_patch) { HANDLE t = CreateThread(NULL, 0, keep_groups_thread, ka, 0, NULL); if (t) CloseHandle(t); }
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    /* Inject after the loader has initialised the process (injecting into a process suspended at its very first
       instruction crashes it: the remote LoadLibraryW runs before the loader has finished). */
    if (do_inject) {
        Sleep(600);
        wchar_t dllpath[MAX_PATH * 2];
        if (inject) wcscpy(dllpath, inject);
        else {
            wchar_t self[MAX_PATH * 2]; GetModuleFileNameW(NULL, self, MAX_PATH * 2);
            wchar_t *sl = wcsrchr(self, L'\\'); if (sl) *(sl + 1) = 0;
            swprintf(dllpath, MAX_PATH * 2, L"%stmw_export.dll", self);
            wchar_t envdll[MAX_PATH * 2]; DWORD n = GetEnvironmentVariableW(L"TMW_EXPORT_DLL", envdll, MAX_PATH * 2);
            if (n > 0 && n < MAX_PATH * 2) wcscpy(dllpath, envdll);
        }
        if (GetFileAttributesW(dllpath) == INVALID_FILE_ATTRIBUTES) {
            fprintf(stderr, "tmw_launch: export dll not found: %ls\n", dllpath); rc = 6; goto fail;
        }
        size_t bytes = (wcslen(dllpath) + 1) * sizeof(wchar_t);
        void *remote = VirtualAllocEx(pi.hProcess, NULL, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!remote || !write_mem(pi.hProcess, (uint64_t)(uintptr_t)remote, dllpath, bytes)) { fprintf(stderr, "tmw_launch: remote alloc failed\n"); rc = 6; goto fail; }
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        LPTHREAD_START_ROUTINE ll = (LPTHREAD_START_ROUTINE)GetProcAddress(k32, "LoadLibraryW");
        HANDLE th = CreateRemoteThread(pi.hProcess, NULL, 0, ll, remote, 0, NULL);
        if (!th) { fprintf(stderr, "tmw_launch: CreateRemoteThread failed (%lu)\n", GetLastError()); rc = 6; goto fail; }
        WaitForSingleObject(th, 15000);
        DWORD modh = 0; GetExitCodeThread(th, &modh); CloseHandle(th);
        VirtualFreeEx(pi.hProcess, remote, 0, MEM_RELEASE);
        printf("tmw_launch: injected %ls -> module %lx\n", dllpath, modh); fflush(stdout);
        if (!modh) { fprintf(stderr, "tmw_launch: LoadLibraryW in target failed (bad arch or missing deps?)\n"); rc = 6; goto fail; }
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0; GetExitCodeProcess(pi.hProcess, &code);
    printf("tmw_launch: game exited %lu\n", code);
    CloseHandle(pi.hProcess);
    return rc ? rc : (int)code;
fail:
    TerminateProcess(pi.hProcess, 1);
    return rc;
}
