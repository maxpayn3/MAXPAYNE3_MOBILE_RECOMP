#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE RECOMP - repeatable Android build of the ReXGlue runtime.
# Resets the SDK, applies patches/rexglue-android.patch, builds (keeps going past errors),
# writes diag/android_summary.txt and pushes it.  usage: bash android_build.sh <stage-name>
STAGE=${1:-android}
ROOT=${MP3_ROOT:-/workspaces/MAXPAYNE3_MOBILE_RECOMP}
cd "$ROOT"; mkdir -p logs diag
: > logs/$STAGE.log
exec > >(tee -a logs/$STAGE.log) 2>&1
push_log() { [ -n "$GITHUB_ACTIONS" ] && return; cd "$ROOT"; cp logs/$STAGE.log diag/${STAGE}_log.txt; git add -f diag; git commit -qm "$STAGE results" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"; git pull -q --rebase origin main; git push -q && echo "✓ pushed results"; }
trap 'push_log' EXIT
SDK=$ROOT/tools/rexglue-sdk
BUILD=$SDK/out/build/android-arm64
NDK=$(ls -d $ROOT/tools/android-ndk-r2[89]* 2>/dev/null | sort | tail -1)
echo "===== MP3 $STAGE: ReXGlue runtime -> Android ARM64 ====="
echo "NDK: $NDK"

for f in $(find /workspaces /home/codespace -maxdepth 4 -name 'disc*_list.txt' 2>/dev/null); do cp -n "$f" diag/ 2>/dev/null && echo "disc list: $f"; done
git status --short diag | head
echo "--- 1. applying Android patch to the SDK ---"
git -C $SDK checkout -q -- . && git -C $SDK clean -qfd -e out
git -C $SDK apply --whitespace=nowarn "$ROOT/patches/rexglue-android.patch" && echo "✓ patch applied" || { echo "✗ patch failed"; exit 1; }

echo "--- 2. configure ---"
cmake -S $SDK -B $BUILD -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared \
  -DCMAKE_C_FLAGS="-march=armv8.2-a -fno-emulated-tls" -DCMAKE_CXX_FLAGS="-march=armv8.2-a -fno-emulated-tls" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF > logs/android_configure.log 2>&1
CRC=$?; echo "configure exit: $CRC"

BRC=-1; ERRS=0
if [ $CRC -eq 0 ]; then
  echo "--- 3. build ---"
  START=$(date +%s)
  cmake --build $BUILD -j"$(nproc)" -- -k 0 > logs/android_build.log 2>&1
  BRC=$?
  ERRS=$(grep -c " error: " logs/android_build.log)
  echo "build exit: $BRC  time: $(( ($(date +%s)-START)/60 )) min  errors: $ERRS"
fi

{
  echo "stage: $STAGE   NDK: $(basename "$NDK")"
  echo "configure exit: $CRC   build exit: $BRC   errors: $ERRS"
  echo "---- configure errors ----"
  grep -E "CMake Error" -A6 logs/android_configure.log | head -60
  echo "---- built .so / executables ----"
  find $SDK/out/linux-arm64 -maxdepth 1 -name "*.so" 2>/dev/null | xargs -r ls -la | head -40
  echo "---- failing targets ----"
  grep "^FAILED:" logs/android_build.log 2>/dev/null | sed -E 's#.*/src/#src/#' | sort -u | head -80
  echo "---- error types ----"
  grep " error: " logs/android_build.log 2>/dev/null | sed -E 's/.*error: //' | sort | uniq -c | sort -rn | head -60
  echo "---- errors with location ----"
  grep " error: " logs/android_build.log 2>/dev/null | sed -E "s#$SDK/##" | sort -u | head -150
  echo "---- linker errors ----"
  grep -E "undefined symbol|ld.lld: error" logs/android_build.log 2>/dev/null | sort | uniq -c | sort -rn | head -60
} > diag/android_summary.txt
echo "===== $STAGE DONE ====="
