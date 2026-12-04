#!/usr/bin/env bash
# Compiles the APK (start screen in Java + NativeActivity with libnier.so and libnnsdk.so) into build/nierport.apk.
# Needs: Android SDK with NDK 29.0.14206865, build-tools 36.0.0 and platform android-36; a JDK (11+); cmake; python3;
# zip. Run tools/setup.sh and tools/build_turnip.sh once first.
#
# Signing: by default the Android debug keystore (~/.android/debug.keystore, created if missing). For your own release
# key: KEYSTORE=<file> KS_PASS=<password> [KEY_ALIAS=<alias>] tools/build_apk.sh
# Compila la APK. Firma con la clave de depuración de Android salvo que se pase KEYSTORE.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Library/Android/sdk}}"
NDK="${NDK_DIR:-$SDK/ndk/29.0.14206865}"  # this exact NDK (ANDROID_NDK_HOME often points to another)
BT="$SDK/build-tools/36.0.0"
JAR="$SDK/platforms/android-36/android.jar"
BUILD="$ROOT/build/android"
STAGE="$ROOT/build/apk"
APK="$ROOT/build/nierport.apk"
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN 2> /dev/null || echo 4)}"

for need in "$NDK/build/cmake/android.toolchain.cmake" "$BT/aapt2" "$JAR"; do
  [ -e "$need" ] || { echo "missing: $need (see README: Building)" >&2; exit 1; }
done
[ -d "$ROOT/third_party/eden/src/shader_recompiler" ] || { echo "run tools/setup.sh first" >&2; exit 1; }

[ -f "$ROOT/third_party/turnip/libvulkan_rp5pr.so" ] || { echo "run tools/build_turnip.sh first" >&2; exit 1; }

mkdir -p "$BUILD"
# The machine's paths stay out of the libraries (debug info, __FILE__).
MAP="-ffile-prefix-map=$ROOT=. -ffile-prefix-map=$NDK=ndk -ffile-prefix-map=$HOME=~"
cmake -S "$ROOT/runtime" -B "$BUILD" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_NDK="$NDK" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30 -DANDROID_STL=c++_static \
  -DCMAKE_C_FLAGS="$MAP" -DCMAKE_CXX_FLAGS="$MAP" -DCMAKE_ASM_FLAGS="$MAP" > /dev/null
if ! cmake --build "$BUILD" -j"$JOBS" > "$BUILD/build.log" 2>&1; then
  grep -E "error" "$BUILD/build.log" >&2 || tail -40 "$BUILD/build.log" >&2
  echo "build failed (full log: $BUILD/build.log)" >&2
  exit 1
fi

rm -rf "$STAGE"
mkdir -p "$STAGE/lib/arm64-v8a" "$STAGE/classes"
# Start screen (SetupActivity: find the user's game files, then start): javac + d8 into classes.dex.
# Lists of files by NUL-separated arrays: paths with spaces stay whole.
mapfile -d '' JAVA_SOURCES < <(find "$ROOT/android/java" -name '*.java' -print0)
javac -Xlint:-options --release 11 -classpath "$JAR" -d "$STAGE/classes" "${JAVA_SOURCES[@]}"
mapfile -d '' CLASSES < <(find "$STAGE/classes" -name '*.class' -print0)
"$BT/d8" --release --min-api 30 --lib "$JAR" --output "$STAGE" "${CLASSES[@]}"
cp "$BUILD/libnier.so" "$BUILD/libnnsdk.so" "$STAGE/lib/arm64-v8a/"
find "$BUILD/adrenotools" -name "*.so" -exec sh -c 'd="$1"; shift; cp "$@" "$d"' sh "$STAGE/lib/arm64-v8a/" {} +
cp "$ROOT/third_party/turnip/libvulkan_rp5pr.so" "$STAGE/lib/arm64-v8a/"
"$BT/aapt2" compile --dir "$ROOT/android/res" -o "$STAGE/res.zip"
"$BT/aapt2" link --manifest "$ROOT/android/AndroidManifest.xml" -I "$JAR" -R "$STAGE/res.zip" --auto-add-overlay \
  --debug-mode -o "$STAGE/base.apk"
(cd "$STAGE" && zip -q -r base.apk lib classes.dex)
"$BT/zipalign" -f -p 4 "$STAGE/base.apk" "$STAGE/aligned.apk"

if [ -n "${KEYSTORE:-}" ]; then
  "$BT/apksigner" sign --ks "$KEYSTORE" --ks-pass env:KS_PASS ${KEY_ALIAS:+--ks-key-alias "$KEY_ALIAS"} \
    --out "$APK" "$STAGE/aligned.apk"
else
  DEBUG_KS="$HOME/.android/debug.keystore"
  if [ ! -f "$DEBUG_KS" ]; then
    mkdir -p "$(dirname "$DEBUG_KS")"
    keytool -genkeypair -keystore "$DEBUG_KS" -storepass android -keypass android -alias androiddebugkey \
      -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US" > /dev/null
  fi
  "$BT/apksigner" sign --ks "$DEBUG_KS" --ks-pass pass:android --key-pass pass:android --out "$APK" "$STAGE/aligned.apk"
fi
echo "$APK"
