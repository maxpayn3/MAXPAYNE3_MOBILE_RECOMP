#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE RECOMP - Stage 8: fix out-of-function bdzf branches + finish ARM64 library
ROOT=/workspaces/MAXPAYNE3_MOBILE_RECOMP
cd "$ROOT"; mkdir -p logs diag
exec > >(tee -a logs/stage8.log) 2>&1
XR_DIR=tools/XenonRecomp
B=$XR_DIR/build
P="$ROOT/patches/xenonrecomp-mp3-instructions.patch"
echo "===== MP3 STAGE 8: bdzf fix + ARM64 library ====="

echo "--- 1. patching + rebuilding recompiler ---"
git -C $XR_DIR checkout -- XenonRecomp/recompiler.cpp
git -C $XR_DIR apply "$P" && echo "✓ patch applied" || { echo "✗ patch does not apply"; exit 1; }
cmake --build $B --target XenonRecomp -j"$(nproc)" || { echo "✗ build failed"; exit 1; }

echo "--- 2. recompiling into a temp folder ---"
sed 's#"../out/ppc"#"../out/ppc_new"#' config/MP3Config.toml > config/MP3Config_new.toml
rm -rf out/ppc_new && mkdir -p out/ppc_new
$B/XenonRecomp/XenonRecomp config/MP3Config_new.toml $XR_DIR/XenonUtils/ppc_context.h > logs/recomp8.log 2>&1
echo "recomp exit: $?  unrecognized: $(grep -c 'Unrecognized' logs/recomp8.log)  switch errors: $(grep -c 'Switch case' logs/recomp8.log)"

echo "--- 3. copying only changed files (keeps the rest already compiled) ---"
CHANGED=0
for f in out/ppc_new/*; do
  n=$(basename "$f")
  if ! cmp -s "$f" "out/ppc/$n"; then cp "$f" "out/ppc/$n"; echo "  changed: $n"; CHANGED=$((CHANGED+1)); fi
done
rm -rf out/ppc_new config/MP3Config_new.toml
echo "changed files: $CHANGED"

echo "--- 4. finishing ARM64 build ---"
START=$(date +%s)
cmake --build build-android -j"$(nproc)" -- -k 0 > logs/arm64_build8.log 2>&1
RC=$?
END=$(date +%s)
ERRS=$(grep -c " error: " logs/arm64_build8.log)
LIB=build-android/libmp3_ppc.a
echo "build exit: $RC  time: $(( (END-START)/60 )) min  errors: $ERRS"
ls -la $LIB 2>/dev/null && echo "✓ libmp3_ppc.a BUILT"

{
  echo "changed files: $CHANGED"
  echo "arm64 build exit: $RC  time: $(( (END-START)/60 )) min  errors: $ERRS"
  ls -la $LIB 2>/dev/null || echo "library: NOT BUILT"
  [ -f $LIB ] && echo "objects in library: $($(ls tools/android-ndk-*/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-ar | head -1) t $LIB | wc -l)"
  echo "---- errors ----"
  grep -B2 " error: " logs/arm64_build8.log | head -60
} > diag/stage8_summary.txt

echo "--- 5. pushing summary ---"
git add diag stage8.sh
git commit -q -m "Stage 8: bdzf fix + ARM64 library" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>" && git push -q && echo "✓ pushed diag/stage8_summary.txt"
echo "===== STAGE 8 DONE ====="
