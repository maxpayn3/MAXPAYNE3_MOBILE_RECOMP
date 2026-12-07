#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE RECOMP - Stage 1: tools + XEX analysis
set -e
ROOT=/workspaces/MAXPAYNE3_MOBILE_RECOMP
cd "$ROOT"; mkdir -p logs tools out
exec > >(tee -a logs/stage1.log) 2>&1
echo "===== MP3 STAGE 1: tools + XEX analysis ====="
test -f game/default.xex || { echo "✗ game/default.xex missing"; exit 1; }
ls -la game/default.xex; sha1sum game/default.xex

echo "--- installing build tools ---"
sudo apt-get update -y >/dev/null
sudo apt-get install -y clang lld cmake ninja-build python3 >/dev/null
clang --version | head -1; cmake --version | head -1

echo "--- protecting game files from git ---"
printf 'game/\n*.iso\n*.xex\n*.rpf\nout/\ntools/\nlogs/\n' > .gitignore

echo "--- building XenonRecomp ---"
[ -d tools/XenonRecomp ] || git clone --recursive https://github.com/hedge-dev/XenonRecomp tools/XenonRecomp
cd tools/XenonRecomp
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build -j"$(nproc)"
cd "$ROOT"
XA=$(find tools/XenonRecomp/build -type f -name XenonAnalyse -perm -u+x | head -1)
XR=$(find tools/XenonRecomp/build -type f -name XenonRecomp -perm -u+x | head -1)
echo "XenonAnalyse: ${XA:-NOT FOUND}"
echo "XenonRecomp:  ${XR:-NOT FOUND}"
[ -n "$XA" ] || { echo "✗ XenonAnalyse did not build"; exit 1; }

echo "--- analysing default.xex ---"
"$XA" game/default.xex out/mp3_switch_tables.toml
ls -la out/
echo "lines in switch table file: $(wc -l < out/mp3_switch_tables.toml)"
head -20 out/mp3_switch_tables.toml

echo "--- first commit ---"
git add .gitignore stage1.sh
git commit -m "Stage 1: tools setup and gitignore" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>" || true
git push || true
echo "===== STAGE 1 DONE ====="
