#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
APP_DIR="$ROOT/android-app"
SDK_DIR="$ROOT/reference/fifaworldcup14android/rexglue-sdk"
GAME_BUILD="$ROOT/game/out/android-arm64"
SDK_LIBS="$SDK_DIR/out/linux-arm64"

if [[ -n "${ANDROID_SDK_ROOT:-}" ]]; then
  ANDROID_SDK="$ANDROID_SDK_ROOT"
elif [[ -d "/opt/homebrew/share/android-commandlinetools" ]]; then
  ANDROID_SDK="/opt/homebrew/share/android-commandlinetools"
elif [[ -d "$HOME/Library/Android/sdk" ]]; then
  ANDROID_SDK="$HOME/Library/Android/sdk"
else
  echo "Android SDK not found." >&2
  exit 1
fi

NDK_DIR="${ANDROID_NDK_HOME:-$(ls -d "$ANDROID_SDK"/ndk/* 2>/dev/null | sort -V | tail -n 1)}"
ANDROID_JAR="$ANDROID_SDK/platforms/android-35/android.jar"
BUILD_TOOLS="$ANDROID_SDK/build-tools/35.0.0"
AAPT="$BUILD_TOOLS/aapt"
D8="$BUILD_TOOLS/d8"
ZIPALIGN="$BUILD_TOOLS/zipalign"
APKSIGNER="$BUILD_TOOLS/apksigner"
LLVM_STRIP="$NDK_DIR/toolchains/llvm/prebuilt/darwin-x86_64/bin/llvm-strip"
CXX_SHARED="$NDK_DIR/toolchains/llvm/prebuilt/darwin-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"

SDL_JAVA="$SDK_DIR/thirdparty/sdl3/android-project/app/src/main/java"
OUTPUT="$APP_DIR/build"
mkdir -p "$OUTPUT"

WORK="$(mktemp -d "${TMPDIR:-/tmp}/fifa14-apk.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/classes" "$WORK/dex" "$WORK/lib/arm64-v8a"

echo "[1/5] Compiling Java (SDL3 + FIFA 14 activities)..."
find "$SDL_JAVA" "$APP_DIR/src" -name '*.java' > "$WORK/sources.list"
javac --release 8 -nowarn -Xlint:none -classpath "$ANDROID_JAR" -d "$WORK/classes" @"$WORK/sources.list"

echo "[2/5] Building classes.dex..."
find "$WORK/classes" -name '*.class' > "$WORK/classes.list"
"$D8" --release --min-api 33 --lib "$ANDROID_JAR" --output "$WORK/dex" @"$WORK/classes.list"

echo "[3/5] Packaging resources and manifest..."
"$AAPT" package -f -M "$APP_DIR/AndroidManifest.xml" -S "$APP_DIR/res" -I "$ANDROID_JAR" -F "$WORK/unsigned.apk"
zip -q -j "$WORK/unsigned.apk" "$WORK/dex/classes.dex"

echo "[4/5] Copying and stripping ARM64 native libraries..."
cp "$SDK_LIBS/librexruntime.so" "$WORK/lib/arm64-v8a/"
cp "$SDK_LIBS/librexgpu-xenos.so" "$WORK/lib/arm64-v8a/"
cp "$GAME_BUILD"/libfifa14*.so "$WORK/lib/arm64-v8a/"
cp "$CXX_SHARED" "$WORK/lib/arm64-v8a/"
"$LLVM_STRIP" --strip-unneeded "$WORK"/lib/arm64-v8a/*.so
ls -lh "$WORK/lib/arm64-v8a/"

(cd "$WORK" && zip -q -r -1 unsigned.apk lib)

echo "[5/5] Aligning and signing APK..."
"$ZIPALIGN" -f -p 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"

KEYSTORE="${ANDROID_DEBUG_KEYSTORE:-$HOME/.android/debug.keystore}"
if [[ ! -f "$KEYSTORE" ]]; then
  mkdir -p "$(dirname "$KEYSTORE")"
  keytool -genkeypair -keystore "$KEYSTORE" -storepass android \
    -alias androiddebugkey -keypass android \
    -dname "CN=Android Debug,O=Android,C=US" \
    -keyalg RSA -keysize 2048 -validity 10000 >/dev/null
fi

APK="$OUTPUT/fifa14-android-debug.apk"
"$APKSIGNER" sign --ks "$KEYSTORE" --ks-key-alias androiddebugkey \
  --ks-pass pass:android --key-pass pass:android \
  --min-sdk-version 33 --out "$APK" "$WORK/aligned.apk"
"$APKSIGNER" verify "$APK"
ls -lh "$APK"
echo "APK ready: $APK"
