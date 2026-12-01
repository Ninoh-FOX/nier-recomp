#!/usr/bin/env bash
# Builds third_party/turnip/libvulkan_rp5pr.so: Mesa 26.2.8's Turnip (KGSL only) with tools/patches/turnip/*.patch.
# Needs NDK 29.0.14206865, meson (the release used 1.7.0), ninja, bison, flex and python3-mako/packaging/yaml. Linux.
# Compila el driver Turnip que lleva la APK.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}}"
NDK="${NDK_DIR:-$SDK/ndk/29.0.14206865}"
BIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
SRC="$ROOT/third_party/mesa"
OUT="$ROOT/build/turnip"
MESA_COMMIT=36cc09f44f7b267b27c399e039265c21bc98e691

if [ ! -d "$SRC" ]; then
  git clone -q --depth 1 --branch mesa-26.2.8 https://gitlab.freedesktop.org/mesa/mesa.git "$SRC"
  [ "$(git -C "$SRC" rev-parse HEAD)" = "$MESA_COMMIT" ] || { echo "unexpected Mesa commit" >&2; exit 1; }
  for patch in "$ROOT"/tools/patches/turnip/*.patch; do git -C "$SRC" apply "$patch"; done
fi

mkdir -p "$OUT" "$ROOT/third_party/turnip"
MAP="'-ffile-prefix-map=$ROOT=.', '-ffile-prefix-map=$NDK=ndk'"
cat > "$OUT/cross.ini" <<EOF
[binaries]
ar = '$BIN/llvm-ar'
c = ['$BIN/aarch64-linux-android30-clang', '-w', $MAP]
cpp = ['$BIN/aarch64-linux-android30-clang++', '-fno-exceptions', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables', '-static-libstdc++', '-Wno-c++11-narrowing', '-Wno-error', '-w', $MAP]
c_ld = 'lld'
cpp_ld = 'lld'
strip = '$BIN/llvm-strip'
pkg-config = ['env', 'PKG_CONFIG_LIBDIR=/nonexistent', '/usr/bin/pkg-config']
[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'armv8'
endian = 'little'
EOF
[ -f "$OUT/mesa/build.ninja" ] || meson setup "$OUT/mesa" "$SRC" --cross-file "$OUT/cross.ini" \
  -Dbuildtype=release -Dstrip=false -Dplatforms=android -Dplatform-sdk-version=30 -Dandroid-stub=true \
  -Dgallium-drivers= -Dvulkan-drivers=freedreno -Dfreedreno-kmds=kgsl -Degl=disabled -Dgbm=disabled -Dglx=disabled \
  -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Dllvm=disabled -Dshared-llvm=disabled -Dzstd=disabled \
  -Dlibunwind=disabled -Dandroid-libbacktrace=disabled -Dxmlconfig=disabled -Dvideo-codecs= -Dbuild-tests=false \
  -Dc_args=-gline-tables-only -Dcpp_args=-gline-tables-only
ninja -C "$OUT/mesa" src/freedreno/vulkan/libvulkan_freedreno.so
"$BIN/llvm-strip" --strip-unneeded -o "$ROOT/third_party/turnip/libvulkan_rp5pr.so" \
  "$OUT/mesa/src/freedreno/vulkan/libvulkan_freedreno.so"
echo "$ROOT/third_party/turnip/libvulkan_rp5pr.so"
