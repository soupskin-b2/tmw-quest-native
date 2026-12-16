#!/usr/bin/env bash
# Build Mesa Turnip (Adreno Vulkan, KGSL) as an Android HAL module for Quest 3.
# Based on amphora-engine's scripts/turnip.sh (Apache-2.0), plus the Quest 3 KGSL
# allocator patch. Output: out/turnip/libvulkan_freedreno.so
set -euo pipefail
MESA_VERSION="${MESA_VERSION:-26.3.1}"
API="${API:-31}"
NDK="${ANDROID_NDK_HOME:?}"
TARGET="aarch64-linux-android$API"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/work}"
OUT="$ROOT/out/turnip"
NDK_BIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
mkdir -p "$WORK" "$OUT"
cd "$WORK"
[ -d "mesa-$MESA_VERSION" ] || { curl -fsSL "https://archive.mesa3d.org/mesa-$MESA_VERSION.tar.xz" | tar -xJ; }
cd "mesa-$MESA_VERSION"
if [ ! -f .tmw-patched ]; then
  for p in "$ROOT"/patches/mesa/*.patch; do
    echo "== applying $(basename "$p")"
    patch -p1 --forward --no-backup-if-mismatch < "$p"
  done
  touch .tmw-patched
fi
cat > cross.txt <<CROSS
[binaries]
c = '$NDK_BIN/$TARGET-clang'
cpp = '$NDK_BIN/$TARGET-clang++'
ar = '$NDK_BIN/llvm-ar'
strip = '$NDK_BIN/llvm-strip'
pkg-config = 'pkg-config'
[built-in options]
cpp_link_args = ['-static-libstdc++']
[properties]
needs_exe_wrapper = true
[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'armv8'
endian = 'little'
CROSS
mkdir -p no-pkgconfig
PKG_CONFIG_LIBDIR="$PWD/no-pkgconfig" meson setup build --cross-file cross.txt \
  --buildtype=release --wrap-mode=nodownload -Db_ndebug=true \
  -Dplatforms=android -Dplatform-sdk-version="$API" -Dandroid-stub=true -Dandroid-strict=false \
  -Dandroid-libbacktrace=disabled -Dvulkan-drivers=freedreno -Dfreedreno-kmds=kgsl \
  -Dgallium-drivers= -Dopengl=false -Degl=disabled -Dgles1=disabled -Dgles2=disabled \
  -Dglx=disabled -Dgbm=disabled -Dllvm=disabled -Dshared-llvm=disabled -Dxmlconfig=disabled \
  -Dzstd=disabled -Dvalgrind=disabled -Dlibunwind=disabled -Dlmsensors=disabled \
  -Dperfetto=false -Dvideo-codecs= -Dbuild-tests=false
ninja -C build
so="build/src/freedreno/vulkan/libvulkan_freedreno.so"
"$NDK_BIN/llvm-readelf" --dyn-syms -W "$so" | grep -q ' HMI$'
"$NDK_BIN/llvm-readelf" -dW "$so" | grep NEEDED
cp "$so" "$OUT/libvulkan_freedreno.so"
"$NDK_BIN/llvm-strip" -o "$OUT/libvulkan_freedreno.stripped.so" "$so"
( cd "$ROOT/patches/mesa" && sha256sum *.patch ) > "$OUT/patches.sha256"
ls -la "$OUT"
