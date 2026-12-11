#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE - native renderer build (GitHub Actions: .github/workflows/android_native.yml).
#
#   1  ReXGlue v0.10.0 (c94f5eb) + the WWE 2K14 port's SDK patches (Jarrod Feng, BSD-3, pinned) + patches/k14-sdk
#   2  host code generator (0.10)
#   3  Max Payne 3 recompiled with it -> generated_k14/
#   4  the SDK for Android arm64 (installed package: librexruntime.so, librexgpu-xenos.so)
#   5  the game (native/CMakeLists.txt) -> libmain.so
#   6  APK (same launcher and package as the classic build, SDL's Java from the 0.10 SDK, assets/sdk.txt = k14)
#
# The classic build (ci/build_all.sh, ReXGlue 0.13.1) is not touched.
set -Eeuo pipefail
ROOT=${MP3_ROOT:-$GITHUB_WORKSPACE}
cd "$ROOT"
mkdir -p logs diag out game
trap 'echo "::error::FAILED at line $LINENO: $BASH_COMMAND"' ERR
export CCACHE_DIR=${CCACHE_DIR:-/mnt/mp3/ccache-native}
export CCACHE_MAXSIZE=6G CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime CCACHE_COMPILERCHECK=content

REX_COMMIT=c94f5ebdcb3c9d1a460ca48e04f9758448f8d518     # ReXGlue v0.10.0
K14_COMMIT=3cb801ef9d37241db75877136693877b3c0beb82     # wwe2k14-recomp, 2026-12-08 (123 SDK patches)
T=/mnt/mp3/tools
SDK=$T/rexglue-k14
K14=$T/wwe2k14-recomp
HOST_BUILD=$T/build-k14-host
NDK=$T/android-ndk-r29
SDK_BUILD=/mnt/mp3/build-k14-android-sdk
SDK_INSTALL=$T/k14-android-sdk
GAME_BUILD=/mnt/mp3/build-k14-android-game
API=29
FLAGS="-march=armv8.2-a -g0"
group() { echo "::group::$*"; }
end() { echo "::endgroup::"; }

group "Build deps"
sudo apt-get update -qq
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq ccache ninja-build clang-18 libvulkan-dev libgtk-3-dev \
  libx11-xcb-dev libxss-dev libxrandr-dev libxcursor-dev libxi-dev libxinerama-dev libxtst-dev >/dev/null
clang-18 --version | head -1; cmake --version | head -1
if [ -n "${MP3_KEYSTORE_B64:-}" ]; then
  echo "$MP3_KEYSTORE_B64" | base64 -d > /mnt/mp3/mp3.keystore && export MP3_KEYSTORE=/mnt/mp3/mp3.keystore && echo "CATONIX signing key"
fi
end

group "1. SDK: ReXGlue v0.10.0 + WWE 2K14 patches + patches/k14-sdk"
PATCH_ID=$(cat patches/k14-sdk/*.patch | sha1sum | cut -c1-12)
SDK_ID="rex $REX_COMMIT k14 $K14_COMMIT ours $PATCH_ID"
if [ -f "$SDK/.mp3-sdk-id" ] && [ "$(cat "$SDK/.mp3-sdk-id")" = "$SDK_ID" ]; then
  echo "SDK source restored from cache: $SDK_ID"
else
  rm -rf "$SDK" "$K14"
  git init -q "$SDK" && git -C "$SDK" remote add origin https://github.com/rexglue/rexglue-sdk.git
  git -C "$SDK" fetch -q --depth 1 origin $REX_COMMIT && git -C "$SDK" checkout -q FETCH_HEAD
  git -C "$SDK" submodule update --init --recursive --depth 1 --jobs 4 -q
  git init -q "$K14" && git -C "$K14" remote add origin https://github.com/Jarrodfeng/wwe2k14-recomp.git
  git -C "$K14" fetch -q --depth 1 origin $K14_COMMIT && git -C "$K14" checkout -q FETCH_HEAD
  n=0
  for p in "$K14"/patches/rexglue-sdk/full/*.diff; do git -C "$SDK" apply --whitespace=nowarn "$p"; n=$((n + 1)); done
  echo "applied $n WWE 2K14 SDK patches"
  for p in "$ROOT"/patches/k14-sdk/*.patch; do git -C "$SDK" apply --whitespace=nowarn "$p"; echo "applied $(basename "$p")"; done
  echo "$SDK_ID" > "$SDK/.mp3-sdk-id"
  rm -rf "$HOST_BUILD" "$SDK_BUILD" "$SDK_INSTALL"   # a new SDK source: rebuild everything from it
fi
end

group "2. Host code generator (0.10)"
REXGLUE=$SDK/out/linux-amd64/rexglue
if [ -x "$REXGLUE" ]; then
  echo "host rexglue restored from cache"
else
  cat > /mnt/mp3/k14-concepts.cmake <<'EOF'
set(_cxx20 "$<AND:$<COMPILE_LANGUAGE:CXX>,$<VERSION_GREATER_EQUAL:$<TARGET_PROPERTY:CXX_STANDARD>,20>>")
add_compile_options("$<${_cxx20}:-D__cpp_concepts=202002L>" "$<${_cxx20}:-Wno-builtin-macro-redefined>")
EOF
  cmake -S "$SDK" -B "$HOST_BUILD" -G Ninja -DCMAKE_C_COMPILER=clang-18 -DCMAKE_CXX_COMPILER=clang++-18 \
    -DCMAKE_BUILD_TYPE=Release -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_ENABLE_PERF_COUNTERS=OFF -DCMAKE_CXX_FLAGS=-mssse3 \
    -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
    -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=/mnt/mp3/k14-concepts.cmake > logs/k14_host_configure.log 2>&1 \
    || { tail -40 logs/k14_host_configure.log; exit 1; }
  cmake --build "$HOST_BUILD" --target rexglue --parallel "$(nproc)" > logs/k14_host_build.log 2>&1 \
    || { grep -m30 -E "error|FAILED" logs/k14_host_build.log; exit 1; }
  rm -rf "$HOST_BUILD"
fi
"$REXGLUE" --version 2>&1 | head -1
end

group "3. Max Payne 3 recompiled with 0.10 -> generated_k14/"
CODEGEN_ID="$(sha1sum game/default.xex | cut -c1-12) $(cat mp3_k14_manifest.toml config/k14_functions.toml | sha1sum | cut -c1-12) $SDK_ID"
if [ -f generated_k14/sources.cmake ] && [ "$(cat generated_k14/.mp3-codegen-id 2>/dev/null)" = "$CODEGEN_ID" ]; then
  echo "generated_k14 restored from cache"
else
  rm -rf generated_k14
  START=$(date +%s)
  "$REXGLUE" codegen mp3_k14_manifest.toml > logs/k14_codegen.log 2>&1 || { tail -40 logs/k14_codegen.log; exit 1; }
  echo "codegen took $(( $(date +%s) - START )) s"
  echo "$CODEGEN_ID" > generated_k14/.mp3-codegen-id
fi
tail -3 logs/k14_codegen.log 2>/dev/null || true
echo "generated_k14: $(ls generated_k14 | wc -l) files, $(du -sh generated_k14 | cut -f1)"
end

group "4. Android NDK r29 + SDK for Android arm64"
if [ ! -f "$NDK/build/cmake/android.toolchain.cmake" ]; then
  curl -sfL -o /tmp/ndk.zip https://dl.google.com/android/repository/android-ndk-r29-linux.zip
  unzip -q /tmp/ndk.zip -d "$T/" && rm /tmp/ndk.zip
fi
grep Pkg.Revision "$NDK/source.properties"
TOOLCHAIN=$NDK/build/cmake/android.toolchain.cmake
LLVM=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin
if [ -f "$SDK_INSTALL/.built-from" ] && [ "$(cat "$SDK_INSTALL/.built-from")" = "$SDK_ID" ] \
   && [ -f "$SDK_INSTALL/lib/librexruntime.so" ] && [ -f "$SDK_INSTALL/lib/librexgpu-xenos.so" ]; then
  echo "Android SDK install restored from cache"
else
  rm -rf "$SDK_INSTALL"
  cmake -S "$SDK" -B "$SDK_BUILD" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-$API \
    -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$SDK_INSTALL" \
    -DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS" \
    -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
    -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_ENABLE_FIDELITYFX=OFF -DREXGLUE_BUILD_TESTS=OFF \
    -DCMAKE_EXPORT_NO_PACKAGE_REGISTRY=ON -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF > logs/k14_android_sdk_configure.log 2>&1 \
    || { tail -40 logs/k14_android_sdk_configure.log; exit 1; }
  cmake --build "$SDK_BUILD" --target install --parallel "$(nproc)" > logs/k14_android_sdk_build.log 2>&1 \
    || { grep -m40 -E " error|FAILED" logs/k14_android_sdk_build.log; exit 1; }
  echo "$SDK_ID" > "$SDK_INSTALL/.built-from"
  rm -rf "$SDK_BUILD"
fi
ls -la "$SDK_INSTALL/lib/"*.so | awk '{print $5, $9}'
end

group "5. The game -> libmain.so"
cmake -S native -B "$GAME_BUILD" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-$API \
  -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS -Xclang -fno-pch-timestamp" \
  -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DMP3_GENERATED="$ROOT/generated_k14" \
  -DCMAKE_PREFIX_PATH="$SDK_INSTALL" -DCMAKE_FIND_ROOT_PATH="$SDK_INSTALL" -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF \
  > logs/k14_game_configure.log 2>&1 || { tail -40 logs/k14_game_configure.log; exit 1; }
ccache -z >/dev/null
START=$(date +%s)
cmake --build "$GAME_BUILD" --target mp3 --parallel "$(nproc)" -- -k 0 > logs/k14_game_build.log 2>&1 || {
  echo "game build failed:"; grep -E " error:|^FAILED" logs/k14_game_build.log | sed "s#$ROOT/##" | sort -u | head -60; exit 1; }
echo "game build: $(( ($(date +%s) - START) / 60 )) min"; ccache -s | grep -iE "hits|misses" | head -4
MAIN=$(find "$GAME_BUILD" -name libmain.so -type f | head -1)
[ -n "$MAIN" ] || { echo "::error::libmain.so not built"; exit 1; }
echo "libmain.so: $(du -h "$MAIN" | cut -f1)"
end

group "6. APK"
# Native libraries: libmain.so + every non-system dependency (SDK runtime, GPU plugin, c++_shared) + adrenotools hooks.
LIBS_DIR=android/app/libs/arm64-v8a
rm -rf android/app/libs && mkdir -p "$LIBS_DIR"
SYSTEM_LIBS=" libc.so libm.so libdl.so liblog.so libandroid.so libvulkan.so libEGL.so libGLESv1_CM.so libGLESv2.so libGLESv3.so libOpenSLES.so libaaudio.so libmediandk.so libjnigraphics.so libz.so libnativewindow.so libsync.so "
LIST=("$MAIN" "$SDK_INSTALL/lib/librexgpu-xenos.so"); QUEUE=("${LIST[@]}"); SEEN=" libmain.so librexgpu-xenos.so "
while [ ${#QUEUE[@]} -gt 0 ]; do
  lib="${QUEUE[0]}"; QUEUE=("${QUEUE[@]:1}")
  for dep in $("$LLVM/llvm-readelf" -d "$lib" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
    case "$SYSTEM_LIBS" in *" $dep "*) continue;; esac
    case "$SEEN" in *" $dep "*) continue;; esac
    SEEN+="$dep "
    found=$(find "$SDK_INSTALL/lib" "$GAME_BUILD" -name "$dep" \( -type f -o -type l \) 2>/dev/null | head -1 || true)
    [ -z "$found" ] && [ "$dep" = libc++_shared.so ] && found="$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so"
    [ -n "$found" ] || { echo "::error::$(basename "$lib") needs $dep (not built, not a system library)"; exit 1; }
    found=$(readlink -f "$found"); LIST+=("$found"); QUEUE+=("$found")
  done
done
for hook in libhook_impl.so libmain_hook.so; do
  h=$(find "$GAME_BUILD" -name "$hook" -type f | head -1 || true)
  if [ -n "$h" ]; then LIST+=("$h"); else echo "WARNING: $hook not built - custom GPU drivers fall back to the phone's"; fi
done
for l in "${LIST[@]}"; do
  name=$(basename "$l"); [ "$l" = "$MAIN" ] && name=libmain.so
  soname=$("$LLVM/llvm-readelf" -d "$l" | sed -n 's/.*(SONAME).*\[\(.*\)\]/\1/p'); [ -n "$soname" ] && name=$soname
  "$LLVM/llvm-strip" --strip-unneeded -o "$LIBS_DIR/$name" "$l"
  echo "  $name ($(du -h "$LIBS_DIR/$name" | cut -f1))  needs: $("$LLVM/llvm-readelf" -d "$l" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | tr '\n' ' ')"
done
# (here-strings, not pipes into grep -q: with pipefail an early grep exit fails the pipeline and hides the line)
RT_SYMS=$("$LLVM/llvm-nm" -D --defined-only "$SDK_INSTALL/lib/librexruntime.so" | awk '{print $NF}')
MAIN_SYMS=$("$LLVM/llvm-nm" -D --defined-only "$MAIN" | awk '{print $NF}')
grep -qx JNI_OnLoad <<<"$RT_SYMS" && echo "librexruntime.so exports JNI_OnLoad (SDL)" || echo "WARNING: librexruntime.so does not export JNI_OnLoad"
grep -qx SDL_main <<<"$MAIN_SYMS" && echo "libmain.so exports SDL_main" || echo "WARNING: libmain.so does not export SDL_main"
# SDL's Java must match the SDL inside librexruntime.so: from the 0.10 SDK.
APP=android/app
rm -rf $APP/sdljava && mkdir -p $APP/sdljava/org/libsdl/app
cp "$SDK"/thirdparty/sdl3/android-project/app/src/main/java/org/libsdl/app/*.java $APP/sdljava/org/libsdl/app/
# Marks the native renderer build (the launcher reads it) + licences.
mkdir -p $APP/src/main/assets
echo "k14" > $APP/src/main/assets/sdk.txt
cp "$K14/LICENSE" $APP/src/main/assets/LICENSE-wwe2k14-recomp.txt
cp "$SDK/LICENSE" $APP/src/main/assets/LICENSE-rexglue.txt
cp mp3rex/thirdparty/libadrenotools/LICENSE $APP/src/main/assets/LICENSE-libadrenotools.txt
export MP3_ROOT=$ROOT MP3_GRADLE_ARGS="-Pmp3VersionName=0.6.1-native"
bash ci/package_apk.sh
cp out/MaxPayne3Mobile-debug.apk out/MaxPayne3Mobile-native.apk
unzip -l out/MaxPayne3Mobile-native.apk | grep -E "lib/arm64|assets/sdk.txt" | awk '{print "  " $4 " (" $1 ")"}'
end
echo "DONE: out/MaxPayne3Mobile-native.apk"
