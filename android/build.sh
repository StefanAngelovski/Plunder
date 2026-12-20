#!/usr/bin/env bash
# Builds build/android/Plunder.apk. Runs inside the plunder-android image:
#   docker build -t plunder-android -f android/Dockerfile .
#   docker run --rm -v "$PWD":/app plunder-android android/build.sh
# Release signing: set PLUNDER_KEYSTORE (+ PLUNDER_KEYSTORE_PASSWORD, and
# optionally PLUNDER_KEY_ALIAS / PLUNDER_KEY_PASSWORD); otherwise the APK is
# signed with a debug key.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
app="$root/android/app"
deps=${PLUNDER_DEPS:-/deps}

# --- Files the app reads at runtime, unpacked on the device by Platform::Init ---
assets="$app/build/plunder-assets"
rm -rf "$assets" "$app/build/plunder-res"
mkdir -p "$assets/res" "$app/build/plunder-res/raw"
# Intro video, played by PlunderActivity at start (res/raw/intro).
cp "$root/src/videos/Intro.mp4" "$app/build/plunder-res/raw/intro.mp4"
cp "$root/res/blacklist.txt" "$root"/res/PlusJakartaSans-*.ttf "$root/res/PlusJakartaSans-LICENSE.txt" "$root/res/MaterialIconsRound-Regular.otf" "$root/res/MaterialIcons-LICENSE.txt" "$root/res/download-stage.html" "$root/res/logo.png" "$assets/res/"
cp "$deps/cacert.pem" "$assets/res/cacert.pem"
cp -r "$root/src/images" "$root/src/sounds" "$assets/"
# assets.list: a build id, then every file. A new build id makes the app unpack again.
{
    echo "build $(date -u +%Y%m%d%H%M%S)-$(git -C "$root" rev-parse --short HEAD 2>/dev/null || echo local)"
    (cd "$assets" && find . -type f ! -name assets.list | sed 's|^\./||' | sort)
} > "$assets/assets.list"

# --- Gradle -----------------------------------------------------------------------
cd "$root/android"
export GRADLE_USER_HOME=${GRADLE_USER_HOME:-$root/build/android/gradle-home}
./gradlew --no-daemon -q assembleRelease
mkdir -p "$root/build/android"
cp "$app/build/outputs/apk/release/app-release.apk" "$root/build/android/Plunder.apk"
ls -la "$root/build/android/Plunder.apk"
