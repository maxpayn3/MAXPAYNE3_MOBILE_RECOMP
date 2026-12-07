#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE RECOMP - Stage 6: more instructions + switch-function growth + recompile
ROOT=/workspaces/MAXPAYNE3_MOBILE_RECOMP
cd "$ROOT"; mkdir -p logs out diag
exec > >(tee -a logs/stage6.log) 2>&1
XR_DIR=tools/XenonRecomp
B=$XR_DIR/build
P="$ROOT/patches/xenonrecomp-mp3-instructions.patch"
echo "===== MP3 STAGE 6: missing instructions + recompile ====="

echo "--- 1. patching recompiler (fresh) ---"
git -C $XR_DIR checkout -- XenonRecomp/recompiler.cpp
git -C $XR_DIR apply "$P" && echo "✓ patch applied" || { echo "✗ patch does not apply"; exit 1; }

echo "--- 2. rebuilding XenonRecomp ---"
cmake --build $B --target XenonRecomp -j"$(nproc)" || { echo "✗ build failed"; exit 1; }

echo "--- 3. recompiling ---"
rm -rf out/ppc && mkdir -p out/ppc
START=$(date +%s)
$B/XenonRecomp/XenonRecomp config/MP3Config.toml $XR_DIR/XenonUtils/ppc_context.h > logs/recomp.log 2>&1
RC=$?
END=$(date +%s)
UNREC=$(grep -c "Unrecognized instruction" logs/recomp.log)
SWERR=$(grep -c "Switch case" logs/recomp.log)
echo "exit code: $RC  time: $((END-START))s  files: $(ls out/ppc | wc -l)  size: $(du -sh out/ppc | cut -f1)"
echo "unrecognized instructions: $UNREC   switch errors: $SWERR"

{
  echo "recomp exit code: $RC  time: $((END-START))s"
  echo "generated files: $(ls out/ppc | wc -l)  size: $(du -sh out/ppc | cut -f1)"
  echo "unrecognized instructions: $UNREC"
  echo "switch errors: $SWERR"
  grep "MP3: grew" logs/recomp.log
  echo "---- unrecognized by name (all) ----"
  grep "Unrecognized instruction" logs/recomp.log | awk '{print $NF}' | sort | uniq -c | sort -rn
  echo "---- unrecognized addresses by section (first 3 hex digits) ----"
  grep "Unrecognized instruction" logs/recomp.log | sed -E 's/.*at 0x(...).*/0x\1xxxxx/' | sort | uniq -c | sort -rn | head
  echo "---- first 40 switch errors ----"
  grep "Switch case" logs/recomp.log | head -40
  echo "---- other messages ----"
  grep -v "Unrecognized instruction\|Switch case\|Recompiling functions" logs/recomp.log | sort | uniq -c | sort -rn | head -30
} > diag/stage6_summary.txt

echo "--- 4. pushing summary ---"
git add diag stage6.sh
git commit -q -m "Stage 6: recompile with function growth" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>" && git push -q && echo "✓ pushed diag/stage6_summary.txt"
echo "===== STAGE 6 DONE ====="
