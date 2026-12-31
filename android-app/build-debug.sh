#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
if [[ -n "${ANDROID_SDK_ROOT:-}" ]]; then
  SDK_ROOT="$ANDROID_SDK_ROOT"
elif [[ -n "${ANDROID_HOME:-}" ]]; then
  SDK_ROOT="$ANDROID_HOME"
elif [[ -d "$HOME/Library/Android/sdk" ]]; then
  SDK_ROOT="$HOME/Library/Android/sdk"
elif [[ -d "/opt/homebrew/share/android-commandlinetools" ]]; then
  SDK_ROOT="/opt/homebrew/share/android-commandlinetools"
else
  echo "Set ANDROID_SDK_ROOT to an installed Android SDK." >&2
  exit 1
fi

ANDROID_API="${ANDROID_API:-35}"
BUILD_TOOLS_VERSION="${ANDROID_BUILD_TOOLS_VERSION:-35.0.0}"
PLATFORM="$SDK_ROOT/platforms/android-$ANDROID_API"
BUILD_TOOLS="$SDK_ROOT/build-tools/$BUILD_TOOLS_VERSION"
ANDROID_JAR="$PLATFORM/android.jar"
AAPT="$BUILD_TOOLS/aapt"
D8="$BUILD_TOOLS/d8"
ZIPALIGN="$BUILD_TOOLS/zipalign"
APKSIGNER="$BUILD_TOOLS/apksigner"

for tool in "$ANDROID_JAR" "$AAPT" "$D8" "$ZIPALIGN" "$APKSIGNER"; do
  if [[ ! -e "$tool" ]]; then
    echo "Required Android SDK component is missing: $tool" >&2
    exit 1
  fi
done
for tool in javac jar keytool zip; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "Required build tool is missing from PATH: $tool" >&2
    exit 1
  fi
done

OUTPUT="$ROOT/build"
mkdir -p "$OUTPUT"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/fifa14-android.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/classes" "$WORK/dex"

javac --release 8 -classpath "$ANDROID_JAR" -d "$WORK/classes" \
  "$ROOT/src/com/fifa14/recompiled/MainActivity.java"
jar --create --file "$WORK/classes.jar" -C "$WORK/classes" .
"$D8" --release --min-api 33 --lib "$ANDROID_JAR" \
  --output "$WORK/dex" "$WORK/classes.jar"

"$AAPT" package -f -M "$ROOT/AndroidManifest.xml" \
  -S "$ROOT/res" -I "$ANDROID_JAR" -F "$WORK/unsigned.apk"
zip -q -j "$WORK/unsigned.apk" "$WORK/dex/classes.dex"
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
  --out "$APK" "$WORK/aligned.apk"
"$APKSIGNER" verify "$APK"
"$AAPT" dump badging "$APK" | sed -n '1,4p'
echo "Debug APK: $APK"
