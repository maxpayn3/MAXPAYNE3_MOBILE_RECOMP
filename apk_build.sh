#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE - package the APK from the Android build (run game_android_build.sh first)
# usage: bash apk_build.sh <stage-name>
STAGE=${1:-apk}
ROOT=${MP3_ROOT:-/workspaces/MAXPAYNE3_MOBILE_RECOMP}
cd "$ROOT"; mkdir -p logs diag out tools
: > logs/$STAGE.log
exec > >(tee -a logs/$STAGE.log) 2>&1
push_log() { [ -n "$GITHUB_ACTIONS" ] && return; cd "$ROOT"; cp logs/$STAGE.log diag/${STAGE}_log.txt; git add -f diag; git commit -qm "$STAGE results" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"; git pull -q --rebase origin main; git push -q && echo "✓ pushed results"; }
trap 'push_log' EXIT
SDK=$ROOT/tools/rexglue-sdk
NDK=$(ls -d $ROOT/tools/android-ndk-r2[89]* 2>/dev/null | sort | tail -1)
NBIN=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin
GAME_BUILD=$ROOT/mp3rex/out/android
APP=$ROOT/android/app
export ANDROID_HOME=$ROOT/tools/android-sdk
echo "===== MP3 $STAGE: APK ====="

echo "--- 1. JDK 17 + Android SDK + Gradle ---"
command -v javac >/dev/null && javac -version 2>&1 | grep -q " 17" || sudo apt-get install -y openjdk-17-jdk-headless >/dev/null
export JAVA_HOME=$(dirname $(dirname $(readlink -f $(command -v javac))))
java -version 2>&1 | head -1
if [ ! -x $ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager ]; then
  curl -sfL -o /tmp/cmdtools.zip https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip || { echo "✗ cmdline-tools download failed"; exit 1; }
  mkdir -p $ANDROID_HOME/cmdline-tools && unzip -q /tmp/cmdtools.zip -d $ANDROID_HOME/cmdline-tools && mv $ANDROID_HOME/cmdline-tools/cmdline-tools $ANDROID_HOME/cmdline-tools/latest && rm /tmp/cmdtools.zip
fi
yes | $ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager --licenses >/dev/null 2>&1
$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager "platforms;android-35" "build-tools;35.0.0" "platform-tools" >/dev/null || { echo "✗ sdkmanager failed"; exit 1; }
GRADLE=$ROOT/tools/gradle-8.12/bin/gradle
if [ ! -x $GRADLE ]; then
  curl -sfL -o /tmp/gradle.zip https://services.gradle.org/distributions/gradle-8.12-bin.zip || { echo "✗ gradle download failed"; exit 1; }
  unzip -q /tmp/gradle.zip -d tools/ && rm /tmp/gradle.zip
fi
echo "sdk.dir=$ANDROID_HOME" > android/local.properties

echo "--- 2. SDL Java glue ---"
rm -rf $APP/sdljava && mkdir -p $APP/sdljava/org/libsdl/app
cp $SDK/thirdparty/sdl3/android-project/app/src/main/java/org/libsdl/app/*.java $APP/sdljava/org/libsdl/app/
ls $APP/sdljava/org/libsdl/app | wc -l

echo "--- 3. native libraries (stripped) ---"
LIBS=$APP/libs/arm64-v8a
rm -rf $APP/libs && mkdir -p $LIBS
for so in $(find $GAME_BUILD -name "*.so" -not -path "*/CMakeFiles/*"); do
  $NBIN/llvm-strip --strip-unneeded -o $LIBS/$(basename $so) $so
done
cp $NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so $LIBS/
ls -la $LIBS; du -sh $LIBS
# every DT_NEEDED must be packaged or be an Android system library
MISSING=0
for so in $LIBS/*.so; do
  for need in $($NBIN/llvm-readelf -d $so | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p'); do
    case "$need" in libc.so|libm.so|libdl.so|liblog.so|libandroid.so|libvulkan.so|libEGL.so|libGLESv2.so|libGLESv3.so|libOpenSLES.so|libaaudio.so|libz.so|libmediandk.so|libnativewindow.so) ;;
      *) [ -f $LIBS/$need ] || { echo "✗ $(basename $so) needs $need (not packaged)"; MISSING=1; } ;; esac
  done
done
[ $MISSING -eq 0 ] && echo "✓ all library dependencies packaged"

echo "--- 4. gradle assembleDebug ---"
cd $ROOT/android
for attempt in 1 2 3; do   # Maven Central sometimes answers 429 (rate limit): wait and retry
  $GRADLE --no-daemon -q assembleDebug > $ROOT/logs/gradle.log 2>&1
  GRC=$?
  [ $GRC -eq 0 ] && break
  grep -q "429" $ROOT/logs/gradle.log || break
  echo "gradle: rate limited, retry $attempt in 60s"; sleep 60
done
cd $ROOT
APK=$APP/build/outputs/apk/debug/app-debug.apk
if [ $GRC -eq 0 ] && [ -f $APK ]; then
  cp $APK out/MaxPayne3Mobile-debug.apk
  echo "✓ APK: out/MaxPayne3Mobile-debug.apk  $(du -h out/MaxPayne3Mobile-debug.apk | cut -f1)"
else
  echo "✗ gradle failed ($GRC)"; grep -iE "error|FAILED|What went wrong" -A3 logs/gradle.log | head -40
fi
{
  echo "stage: $STAGE  gradle exit: $GRC"
  ls -la out/MaxPayne3Mobile-debug.apk 2>/dev/null || echo "APK: NOT BUILT"
  du -sh $LIBS
  ls -la $LIBS
  echo "---- gradle errors ----"
  grep -iE "error|FAILED|What went wrong" -A4 logs/gradle.log | head -60
} > diag/apk_summary.txt
echo "===== $STAGE DONE ====="
