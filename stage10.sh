#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE RECOMP - Stage 10: first Android ARM64 build of the ReXGlue runtime (discovery)
ROOT=/workspaces/MAXPAYNE3_MOBILE_RECOMP
cd "$ROOT"; mkdir -p logs diag tools
: > logs/stage10.log
exec > >(tee -a logs/stage10.log) 2>&1
push_log() { cd "$ROOT"; cp logs/stage10.log diag/stage10_log.txt; git add diag; git commit -qm "Stage 10 results" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"; git pull -q --rebase origin main; git push -q && echo "✓ pushed results"; }
trap 'push_log' EXIT
SDK=$ROOT/tools/rexglue-sdk
BUILD=$SDK/out/build/android-arm64
echo "===== MP3 STAGE 10: ReXGlue runtime -> Android ARM64 (discovery build) ====="

echo "--- 0. disc listings ---"
for f in $(find /workspaces -maxdepth 3 -name 'disc*_list.txt' 2>/dev/null); do cp "$f" diag/ && echo "found $f"; done
ls diag/disc*_list.txt 2>/dev/null || echo "no disc listings found in /workspaces"

echo "--- 1. Android NDK r29 ---"
NDK=""
for v in r29 r29b r28c; do
  if [ -f "$ROOT/tools/android-ndk-$v/build/cmake/android.toolchain.cmake" ]; then NDK=$ROOT/tools/android-ndk-$v; break; fi
  if curl -sfL -o /tmp/ndk.zip "https://dl.google.com/android/repository/android-ndk-$v-linux.zip"; then
    unzip -q /tmp/ndk.zip -d tools/ && rm -f /tmp/ndk.zip && NDK=$ROOT/tools/android-ndk-$v && break
  fi
done
[ -n "$NDK" ] || { echo "✗ no NDK r29/r28 available"; exit 1; }
echo "NDK: $NDK"; cat $NDK/source.properties | grep Revision
rm -rf $ROOT/tools/android-ndk-r27c   # old NDK from stage 7, frees ~2 GB

echo "--- 2. configuring SDK for Android ---"
rm -rf $BUILD
cmake -S $SDK -B $BUILD -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared \
  -DCMAKE_C_FLAGS="-march=armv8.2-a -fno-emulated-tls" -DCMAKE_CXX_FLAGS="-march=armv8.2-a -fno-emulated-tls" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF > logs/android_configure.log 2>&1
CRC=$?
echo "configure exit: $CRC"
grep -E "CMake Error|Could NOT|not found|FATAL" -A3 logs/android_configure.log | head -40

BRC=-1; ERRS=0
if [ $CRC -eq 0 ]; then
  echo "--- 3. building (keeps going past errors) ---"
  START=$(date +%s)
  cmake --build $BUILD -j"$(nproc)" -- -k 0 > logs/android_build.log 2>&1
  BRC=$?
  echo "build exit: $BRC  time: $(( ($(date +%s)-START)/60 )) min"
  ERRS=$(grep -c " error: " logs/android_build.log)
  echo "errors: $ERRS"
  ls $BUILD/**/*.so $BUILD/*.so 2>/dev/null | head -20
  find $BUILD -name "*.so" -newer logs/android_configure.log | head -20
fi

{
  echo "NDK: $(basename $NDK)"
  echo "configure exit: $CRC   build exit: $BRC   errors: $ERRS"
  echo "---- configure problems ----"
  grep -E "CMake Error|Could NOT|not found|FATAL" -A4 logs/android_configure.log | head -60
  echo "---- built .so ----"
  find $BUILD -name "*.so" 2>/dev/null | sed "s#$BUILD/##" | head -30
  echo "---- failing files ----"
  grep "^FAILED:" logs/android_build.log 2>/dev/null | sed -E 's#.*/src/#src/#' | sort | uniq | head -60
  echo "---- error types ----"
  grep " error: " logs/android_build.log 2>/dev/null | sed -E 's/.*error: //' | sort | uniq -c | sort -rn | head -50
  echo "---- errors with location (first 80) ----"
  grep " error: " logs/android_build.log 2>/dev/null | sed -E "s#$SDK/##" | sort -u | head -80
} > diag/stage10_summary.txt
tail -60 logs/android_configure.log > diag/android_configure_tail.txt
echo "===== STAGE 10 DONE ====="
