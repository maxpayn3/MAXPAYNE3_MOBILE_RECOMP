#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE - Gradle step for the native renderer build (ci/build_native.sh stages android/app/libs, sdljava
# and assets first). Same JDK / Android SDK / Gradle setup as apk_build.sh. Output: out/MaxPayne3Mobile-debug.apk
set -Eeuo pipefail
ROOT=${MP3_ROOT:-$GITHUB_WORKSPACE}
cd "$ROOT"; mkdir -p logs out tools
export ANDROID_HOME=$ROOT/tools/android-sdk
command -v javac >/dev/null && javac -version 2>&1 | grep -q " 17" || sudo apt-get install -y -qq openjdk-17-jdk-headless >/dev/null
export JAVA_HOME=$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")
if [ ! -x "$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" ]; then
  curl -sfL -o /tmp/cmdtools.zip https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip
  mkdir -p "$ANDROID_HOME/cmdline-tools" && unzip -q /tmp/cmdtools.zip -d "$ANDROID_HOME/cmdline-tools"
  mv "$ANDROID_HOME/cmdline-tools/cmdline-tools" "$ANDROID_HOME/cmdline-tools/latest" && rm /tmp/cmdtools.zip
fi
yes | "$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" --licenses >/dev/null 2>&1 || true
"$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" "platforms;android-35" "build-tools;35.0.0" "platform-tools" >/dev/null
GRADLE=$ROOT/tools/gradle-8.12/bin/gradle
if [ ! -x "$GRADLE" ]; then
  curl -sfL -o /tmp/gradle.zip https://services.gradle.org/distributions/gradle-8.12-bin.zip
  unzip -q /tmp/gradle.zip -d tools/ && rm /tmp/gradle.zip
fi
echo "sdk.dir=$ANDROID_HOME" > android/local.properties
cd android
GRC=1
for attempt in 1 2 3; do   # Maven Central sometimes answers 429 (rate limit): wait and retry
  if "$GRADLE" --no-daemon -q assembleDebug ${MP3_GRADLE_ARGS:-} > "$ROOT/logs/gradle_native.log" 2>&1; then GRC=0; break; fi
  grep -q "429" "$ROOT/logs/gradle_native.log" || break
  echo "gradle: rate limited, retry $attempt in 60s"; sleep 60
done
cd "$ROOT"
if [ $GRC -ne 0 ]; then grep -iE "error|FAILED|What went wrong" -A4 logs/gradle_native.log | head -60; exit 1; fi
cp android/app/build/outputs/apk/debug/app-debug.apk out/MaxPayne3Mobile-debug.apk
echo "APK: $(du -h out/MaxPayne3Mobile-debug.apk | cut -f1)"
