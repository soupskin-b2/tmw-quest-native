#!/usr/bin/env bash
# Build DXVK (ARM64EC, for x86-64 games under Wine ARM64EC + FEX) the way amphora-engine's
# scripts/d3d.sh does (Proton flags, buildtype plain, stripped), with patches/dxvk applied.
# Output: out/dxvk/aarch64-windows/{d3d8,d3d9,d3d10core,d3d11,dxgi}.dll
set -euo pipefail
DXVK_COMMIT="${DXVK_COMMIT:-9e57fa0b2c5b495ba1c890017d659935e5f1df65}"
DXVK_DESCRIBE="${DXVK_DESCRIBE:-v3.1.1-240-g9e57fa0b2c5b495}"
: "${LLVM_MINGW_ROOT:?}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/work}"
OUT="$ROOT/out/dxvk"
export PATH="$LLVM_MINGW_ROOT/bin:$PATH"
mkdir -p "$WORK" "$OUT"
cd "$WORK"
if [ ! -d dxvk ]; then
  git clone -q https://github.com/doitsujin/dxvk dxvk
  git -C dxvk checkout -q "$DXVK_COMMIT"
  git -C dxvk submodule update --init --recursive -q
fi
cd dxvk
if [ ! -f .tmw-patched ]; then
  for p in "$ROOT"/patches/dxvk/*.patch; do echo "== applying $(basename "$p")"; patch -p1 --forward < "$p"; done
  # Version string = DXVK's own cache key: tag it with the patch set, so a changed shader
  # translation discards caches built by stock or older patched DXVK.
  PH="$(cat "$ROOT"/patches/dxvk/*.patch | sha256sum | cut -c1-8)"
  sed -i "s/@VCS_TAG@/@VCS_TAG@-tmw$PH/" version.h.in
  echo "== version suffix -tmw$PH"
  touch .tmw-patched
fi
cflags="'-march=armv8.2-a', '-mtune=cortex-x3', '-O2', '-fwrapv', '-fno-strict-aliasing', '-ffunction-sections', '-fdata-sections', '-fno-omit-frame-pointer'"
cat > cross-arm64ec.txt <<CROSS
[binaries]
c = 'arm64ec-w64-mingw32-clang'
cpp = 'arm64ec-w64-mingw32-clang++'
ar = 'arm64ec-w64-mingw32-ar'
strip = 'arm64ec-w64-mingw32-strip'
windres = 'arm64ec-w64-mingw32-windres'
widl = 'arm64ec-w64-mingw32-widl'
[built-in options]
c_args = [$cflags]
cpp_args = [$cflags]
c_link_args = ['-Wl,--gc-sections']
cpp_link_args = ['-Wl,--gc-sections']
[properties]
needs_exe_wrapper = true
[host_machine]
system = 'windows'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'
CROSS
meson setup build-arm64ec . --prefix=/dxvk --bindir=aarch64-windows --libdir=aarch64-windows \
  --buildtype=plain --cross-file=cross-arm64ec.txt --strip
ninja -C build-arm64ec
rm -rf "$OUT/aarch64-windows"; DESTDIR="$OUT/stage" meson install -C build-arm64ec --no-rebuild
mkdir -p "$OUT/aarch64-windows"; cp "$OUT"/stage/dxvk/aarch64-windows/*.dll "$OUT/aarch64-windows/"; rm -rf "$OUT/stage"
for f in "$OUT"/aarch64-windows/*.dll; do
  fmt="$(llvm-objdump -h "$f" | sed -n 's/.*file format //p')"; echo "$(basename "$f"): $fmt"
  [ "$fmt" = coff-arm64ec ] || { echo "not ARM64EC" >&2; exit 1; }
done
( cd "$ROOT/patches/dxvk" && sha256sum *.patch ) > "$OUT/patches.sha256"
ls -la "$OUT/aarch64-windows"
