#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE - full CI build (GitHub Actions): host codegen tool -> libmain.so -> APK
set -o pipefail
export MP3_ROOT=${MP3_ROOT:-$GITHUB_WORKSPACE}
export CCACHE_DIR=${CCACHE_DIR:-/mnt/mp3/ccache}
export CCACHE_MAXSIZE=6G
ROOT=$MP3_ROOT
cd "$ROOT"; mkdir -p logs diag out game
REX_COMMIT=0834472ee354e10b90555019c89a921dc14369f0
SDK=$ROOT/tools/rexglue-sdk

echo "::group::Build deps"
sudo apt-get install -y ccache >/dev/null
if [ ! -x $SDK/out/linux-amd64/Release/rexglue ]; then   # clang 20 is only needed to build the host tool
wget -qO /tmp/llvm.sh https://apt.llvm.org/llvm.sh && sudo bash /tmp/llvm.sh 20 >/dev/null
sudo apt-get install -y lld-20 g++-13 libstdc++-13-dev ninja-build libgtk-3-dev libx11-xcb-dev libxss-dev \
  libwayland-dev libwayland-bin wayland-protocols libxkbcommon-dev libdecor-0-dev \
  libasound2-dev libpulse-dev libpipewire-0.3-dev >/dev/null
clang-20 --version | head -1
fi
cmake --version | head -1
echo "::endgroup::"
if [ -n "$MP3_KEYSTORE_B64" ]; then
  echo "$MP3_KEYSTORE_B64" | base64 -d > /mnt/mp3/mp3.keystore && export MP3_KEYSTORE=/mnt/mp3/mp3.keystore && echo "✓ CATONIX signing key"
else
  echo "! no MP3_KEYSTORE_B64 secret: debug key (each build needs a reinstall)"
fi

echo "::group::ReXGlue SDK $REX_COMMIT"
if [ ! -d $SDK/.git ]; then
  git init -q $SDK && git -C $SDK remote add origin https://github.com/rexglue/rexglue-sdk.git
  git -C $SDK fetch -q --depth 1 origin $REX_COMMIT && git -C $SDK checkout -q FETCH_HEAD
  git -C $SDK submodule update --init --recursive --depth 1 -q
fi
git -C $SDK log -1 --format='SDK %h %cd'
echo "::endgroup::"

echo "::group::Host rexglue tool (codegen)"
if [ -x $SDK/out/linux-amd64/Release/rexglue ]; then
  echo "host rexglue restored from cache"
else
cmake -S $SDK --preset linux-amd64 -DCMAKE_C_COMPILER=clang-20 -DCMAKE_CXX_COMPILER=clang++-20 > logs/rex_configure.log 2>&1 || { tail -40 logs/rex_configure.log; exit 1; }
cmake --build $SDK/out/build/linux-amd64 --config Release --target rexglue -j"$(nproc)" > logs/rex_build.log 2>&1 || { grep -m20 error logs/rex_build.log; exit 1; }
fi
echo "::endgroup::"

echo "::group::Android NDK r29"
NDK=$ROOT/tools/android-ndk-r29
if [ ! -f $NDK/build/cmake/android.toolchain.cmake ]; then
  curl -sfL -o /tmp/ndk.zip https://dl.google.com/android/repository/android-ndk-r29-linux.zip && unzip -q /tmp/ndk.zip -d tools/ && rm /tmp/ndk.zip
fi
ls $NDK/source.properties
echo "::endgroup::"

[ -f mp3rex/assets/default.xex ] || cp game/default.xex mp3rex/assets/default.xex

echo "::group::Game -> libmain.so"
bash game_android_build.sh ci_game || true
cat diag/game_android_summary.txt
echo "::endgroup::"
[ -n "$(find mp3rex/out/android -name libmain.so)" ] || { echo "::error::libmain.so not built"; exit 1; }

echo "::group::APK"
bash apk_build.sh ci_apk || true
cat diag/apk_summary.txt
echo "::endgroup::"
[ -f out/MaxPayne3Mobile-debug.apk ] || { echo "::error::APK not built"; exit 1; }
