#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE - build the game (recompiled code + ReXGlue runtime) as Android libmain.so
# usage: bash game_android_build.sh <stage-name>
STAGE=${1:-game_android}
ROOT=${MP3_ROOT:-/workspaces/MAXPAYNE3_MOBILE_RECOMP}
cd "$ROOT"; mkdir -p logs diag
: > logs/$STAGE.log
exec > >(tee -a logs/$STAGE.log) 2>&1
push_log() { [ -n "$GITHUB_ACTIONS" ] && return; cd "$ROOT"; cp logs/$STAGE.log diag/${STAGE}_log.txt; git add -f diag; git commit -qm "$STAGE results" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"; git pull -q --rebase origin main; git push -q && echo "✓ pushed results"; }
trap 'push_log' EXIT
SDK=$ROOT/tools/rexglue-sdk
NDK=$(ls -d $ROOT/tools/android-ndk-r2[89]* 2>/dev/null | sort | tail -1)
HOST_REX=$(find $SDK/out -type f -name rexglue -exec sh -c 'file "$1" | grep -q "ELF.*x86-64"' _ {} \; -print | head -1)
BUILD=$ROOT/mp3rex/out/android
echo "===== MP3 $STAGE: game -> libmain.so (Android ARM64) ====="
echo "NDK: $NDK"; echo "host rexglue: $HOST_REX"
[ -n "$HOST_REX" ] || { echo "✗ host rexglue tool missing (run stage9.sh)"; exit 1; }
[ -f mp3rex/assets/default.xex ] || cp game/default.xex mp3rex/assets/

echo "--- 1. Android patch on SDK ---"
git -C $SDK checkout -q -- . && git -C $SDK clean -qfd -e out
git -C $SDK apply --whitespace=nowarn "$ROOT/patches/rexglue-android.patch" && echo "✓ patch applied" || { echo "✗ patch failed"; exit 1; }

echo "--- 2. configure ---"
LAUNCH=""; PCHFLAG=""
if command -v ccache >/dev/null; then
  LAUNCH="-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
  PCHFLAG="-Xclang -fno-pch-timestamp"
  export CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime
  export CCACHE_COMPILERCHECK=content
  ccache -z >/dev/null; echo "ccache: on ($(ccache -s | grep -i 'cache size' | head -1))"
fi
cmake -S mp3rex -B $BUILD -G Ninja $LAUNCH \
  -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared \
  -DCMAKE_C_FLAGS="-march=armv8.2-a -fno-emulated-tls" -DCMAKE_CXX_FLAGS="-march=armv8.2-a -fno-emulated-tls $PCHFLAG" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DREXSDK_DIR=$SDK -DREXGLUE_HOST_TOOL=$HOST_REX \
  -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF > logs/game_configure.log 2>&1
CRC=$?; echo "configure exit: $CRC"; [ $CRC -eq 0 ] || grep -A6 "CMake Error" logs/game_configure.log | head -40

BRC=-1; ERRS=0
if [ $CRC -eq 0 ]; then
  echo "--- 3. build (recompiled game code is large - this is the long step) ---"
  START=$(date +%s)
  cmake --build $BUILD -j"$(nproc)" -- -k 0 > logs/game_build.log 2>&1
  BRC=$?
  ERRS=$(grep -c " error: " logs/game_build.log)
  echo "build exit: $BRC  time: $(( ($(date +%s)-START)/60 )) min  errors: $ERRS"
  command -v ccache >/dev/null && ccache -s | grep -iE "hits|misses|cache size" | head -6
fi
LIB=$(find $BUILD -name libmain.so | head -1)

{
  echo "stage: $STAGE"
  echo "configure exit: $CRC   build exit: $BRC   errors: $ERRS"
  [ -n "$LIB" ] && ls -la "$LIB" && $NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm -D --defined-only "$LIB" | grep -E " SDL_main$" && \
    echo "---- libmain.so needs ----" && $NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf -d "$LIB" | grep NEEDED
  echo "---- all .so in build ----"
  find $BUILD -name "*.so" | sed "s#$BUILD/##" | head -40
  echo "---- configure errors ----"
  grep -A6 "CMake Error" logs/game_configure.log | head -40
  echo "---- failing targets ----"
  grep "^FAILED:" logs/game_build.log 2>/dev/null | sed -E 's#.*/(src|generated)/#\1/#' | sort -u | head -40
  echo "---- error types ----"
  grep " error: " logs/game_build.log 2>/dev/null | sed -E 's/.*error: //' | sort | uniq -c | sort -rn | head -40
  echo "---- errors with location ----"
  grep " error: " logs/game_build.log 2>/dev/null | sed -E "s#$ROOT/##" | sort -u | head -80
} > diag/game_android_summary.txt
echo "===== $STAGE DONE ====="
