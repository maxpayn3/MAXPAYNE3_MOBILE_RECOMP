#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE RECOMP - Stage 7: compile recompiled game code for Android ARM64
ROOT=/workspaces/MAXPAYNE3_MOBILE_RECOMP
cd "$ROOT"; mkdir -p logs diag tools
exec > >(tee -a logs/stage7.log) 2>&1
NDK_VER=r27c
NDK=$ROOT/tools/android-ndk-$NDK_VER
echo "===== MP3 STAGE 7: ARM64 compile of recompiled code ====="
df -h /workspaces | tail -1

echo "--- 1. Android NDK $NDK_VER ---"
if [ ! -f "$NDK/build/cmake/android.toolchain.cmake" ]; then
  sudo apt-get install -y unzip >/dev/null
  curl -L --fail -o /tmp/ndk.zip https://dl.google.com/android/repository/android-ndk-$NDK_VER-linux.zip || { echo "✗ NDK download failed"; exit 1; }
  unzip -q /tmp/ndk.zip -d tools/ && rm /tmp/ndk.zip
fi
ls "$NDK/build/cmake/android.toolchain.cmake" && echo "✓ NDK ready"

echo "--- 2. configuring ---"
rm -rf build-android
cmake -S android/ppclib -B build-android -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DCMAKE_BUILD_TYPE=Release \
  -DPPC_DIR=$ROOT/out/ppc -DSIMDE_DIR=$ROOT/tools/XenonRecomp/thirdparty/simde || { echo "✗ configure failed"; exit 1; }

echo "--- 3. compiling $(ls out/ppc/*.cpp | wc -l) files (long step) ---"
START=$(date +%s)
cmake --build build-android -j"$(nproc)" -- -k 0 > logs/arm64_build.log 2>&1
RC=$?
END=$(date +%s)
ERRS=$(grep -c " error: " logs/arm64_build.log)
LIB=build-android/libmp3_ppc.a
echo "build exit: $RC  time: $(( (END-START)/60 )) min  errors: $ERRS"
ls -la $LIB 2>/dev/null && echo "✓ libmp3_ppc.a built"

{
  echo "arm64 build exit: $RC  time: $(( (END-START)/60 )) min"
  echo "errors: $ERRS"
  ls -la $LIB 2>/dev/null || echo "library: NOT BUILT"
  echo "---- error types ----"
  grep " error: " logs/arm64_build.log | sed -E 's/.*error: //; s/[0-9]+/N/g' | sort | uniq -c | sort -rn | head -30
  echo "---- first 30 errors with location ----"
  grep -B2 " error: " logs/arm64_build.log | head -90
  echo "---- last 20 lines ----"
  tail -20 logs/arm64_build.log
} > diag/stage7_summary.txt

echo "--- 4. pushing summary ---"
git add diag stage7.sh android
git commit -q -m "Stage 7: ARM64 compile of recompiled code" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>" && git push -q && echo "✓ pushed diag/stage7_summary.txt"
echo "===== STAGE 7 DONE ====="
