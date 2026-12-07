#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE RECOMP - Stage 9: ReXGlue toolchain + recompile game code with ReXGlue codegen
ROOT=/workspaces/MAXPAYNE3_MOBILE_RECOMP
cd "$ROOT"; mkdir -p logs diag tools
: > logs/stage9.log
exec > >(tee -a logs/stage9.log) 2>&1
push_log() { cd "$ROOT"; cp logs/stage9.log diag/stage9_log.txt; git add diag; git commit -qm "Stage 9 log" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"; git push -q; }
trap 'push_log' EXIT
echo "===== MP3 STAGE 9 (run 2): ReXGlue codegen ====="
df -h /workspaces | tail -1

echo "--- 1. Clang 20 + build deps ---"
if ! command -v clang-20 >/dev/null; then
  wget -qO /tmp/llvm.sh https://apt.llvm.org/llvm.sh && sudo bash /tmp/llvm.sh 20 >/dev/null || { echo "✗ clang-20 install failed"; exit 1; }
fi
sudo apt-get install -y lld-20 g++-13 libstdc++-13-dev cmake ninja-build libgtk-3-dev libx11-xcb-dev libxss-dev \
  libwayland-dev libwayland-bin wayland-protocols libxkbcommon-dev libdecor-0-dev \
  libasound2-dev libpulse-dev libpipewire-0.3-dev >/dev/null
clang-20 --version | head -1

echo "--- 2. ReXGlue SDK source ---"
SDK=tools/rexglue-sdk
if [ ! -d $SDK/.git ]; then
  git clone --recursive --depth 1 --shallow-submodules https://github.com/rexglue/rexglue-sdk.git $SDK || { echo "✗ clone failed"; exit 1; }
fi
git -C $SDK log -1 --format='SDK commit %h (%cd)'

echo "--- 3. building the rexglue tool (codegen only) ---"
cmake -S $SDK --preset linux-amd64 -DCMAKE_C_COMPILER=clang-20 -DCMAKE_CXX_COMPILER=clang++-20 > logs/rex_configure.log 2>&1 \
  || { echo "✗ configure failed"; tail -30 logs/rex_configure.log; cp logs/rex_configure.log diag/; git add diag; git commit -qm "Stage 9: configure log"; git push -q; exit 1; }
cmake --build $SDK/out/build/linux-amd64 --config Release --target rexglue -j"$(nproc)" > logs/rex_build.log 2>&1 \
  || { echo "✗ build failed"; grep -m20 "error" logs/rex_build.log; tail -40 logs/rex_build.log > diag/rex_build_tail.txt; git add diag; git commit -qm "Stage 9: build log"; git push -q; exit 1; }
echo "candidates:"; find $SDK/out -name 'rexglue*' -type f | head
REX=""
for c in $(find $SDK/out -type f -name rexglue); do
  if file "$c" | grep -q ELF; then REX=$(realpath "$c"); break; fi
done
[ -n "$REX" ] || { echo "✗ rexglue binary not found"; exit 1; }
chmod +x "$REX"; file "$REX"
echo "rexglue: $REX"; "$REX" --version; echo "version exit: $?"
ldd "$REX" | grep "not found"

echo "--- 4. creating ReXGlue project ---"
mkdir -p mp3rex/assets
cp -u game/default.xex mp3rex/assets/default.xex
printf 'assets/\ngenerated/\nout/\n' > mp3rex/.gitignore
cd mp3rex
[ -f mp3_manifest.toml ] || "$REX" init --project-name mp3 --xex-path ./assets/default.xex --project-root .
ls -la

echo "--- 5. ReXGlue codegen (recompiling the game code) ---"
START=$(date +%s)
"$REX" codegen mp3_manifest.toml --log-file "$ROOT/logs/rex_codegen.log"
RC=$?
END=$(date +%s)
cd "$ROOT"
echo "codegen exit: $RC  time: $((END-START))s"
GEN=mp3rex/generated
[ -d $GEN ] && echo "generated files: $(find $GEN -type f | wc -l)  size: $(du -sh $GEN | cut -f1)"

{
  echo "codegen exit: $RC  time: $((END-START))s"
  git -C $SDK log -1 --format='SDK commit %h (%cd)'
  [ -d $GEN ] && echo "generated files: $(find $GEN -type f | wc -l)  size: $(du -sh $GEN | cut -f1)" || echo "generated: none"
  echo "---- warnings/errors by type ----"
  grep -iE "warn|error|fail|unresolved|millicode" logs/rex_codegen.log | sed -E 's/0x[0-9A-Fa-f]+/ADDR/g; s/^\[[^]]*\]//; s/[0-9]+/N/g' | sort | uniq -c | sort -rn | head -40
  echo "---- jump table / function stats ----"
  grep -iE "jump|switch|functions|vtable|rtti" logs/rex_codegen.log | head -30
  echo "---- last 60 log lines ----"
  tail -60 logs/rex_codegen.log
} > diag/stage9_summary.txt

echo "--- 6. pushing ---"
cp logs/stage9.log diag/stage9_log.txt 2>/dev/null
tail -80 logs/rex_build.log > diag/rex_build_tail.txt 2>/dev/null
git add diag stage9.sh mp3rex
git commit -q -m "Stage 9: ReXGlue project + codegen" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"; echo "✓ results committed (pushed on exit)"
echo "===== STAGE 9 DONE ====="
