#!/usr/bin/env bash
# MAX PAYNE 3 MOBILE RECOMP - Stage 4: RAGE jump tables + helper addresses + config + first recompile
ROOT=/workspaces/MAXPAYNE3_MOBILE_RECOMP
cd "$ROOT"; mkdir -p logs out config diag
exec > >(tee -a logs/stage4.log) 2>&1
XR_DIR=tools/XenonRecomp
B=$XR_DIR/build
echo "===== MP3 STAGE 4: jump tables + config + first recompile ====="

echo "--- 1. patching XenonAnalyse for Rockstar switch layout ---"
if git -C $XR_DIR apply --check "$ROOT/patches/xenonanalyse-rage-switch.patch" 2>/dev/null; then
  git -C $XR_DIR apply "$ROOT/patches/xenonanalyse-rage-switch.patch" && echo "✓ patch applied"
elif git -C $XR_DIR apply -R --check "$ROOT/patches/xenonanalyse-rage-switch.patch" 2>/dev/null; then
  echo "✓ patch already applied"
else
  echo "✗ patch does not apply"; exit 1
fi

echo "--- 2. adding MP3Find + rebuilding tools ---"
rm -rf $XR_DIR/MP3Find && cp -r tools/MP3Find $XR_DIR/MP3Find
grep -q MP3Find $XR_DIR/CMakeLists.txt || echo 'add_subdirectory(MP3Find)' >> $XR_DIR/CMakeLists.txt
cmake -S $XR_DIR -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ >/dev/null
cmake --build $B --target XenonAnalyse XenonRecomp MP3Find -j"$(nproc)" || { echo "✗ build failed"; exit 1; }

echo "--- 3. finding jump tables ---"
$B/XenonAnalyse/XenonAnalyse game/default.xex config/mp3_switch_tables.toml
TABLES=$(grep -c '^\[\[switch\]\]' config/mp3_switch_tables.toml)
echo "jump tables found: $TABLES"

echo "--- 4. finding register save/restore helpers ---"
$B/MP3Find/MP3Find game/default.xex | tee out/helpers.txt

echo "--- 5. writing config/MP3Config.toml ---"
{
  echo "[main]"
  echo 'file_path = "../game/default.xex"'
  echo 'out_directory_path = "../out/ppc"'
  echo 'switch_table_file_path = "mp3_switch_tables.toml"'
  echo "skip_lr = false"
  echo "skip_msr = false"
  echo "ctr_as_local = false"
  echo "xer_as_local = false"
  echo "reserved_as_local = false"
  echo "cr_as_local = false"
  echo "non_argument_as_local = false"
  echo "non_volatile_as_local = false"
  cat out/helpers.txt
} > config/MP3Config.toml
cat config/MP3Config.toml

{
  echo "jump tables: $TABLES"
  cat out/helpers.txt
} > diag/stage4_summary.txt

if grep "NOT FOUND" out/helpers.txt | grep -qv "fpr_14"; then
  echo "✗ some helpers missing - skipping recompile (summary pushed for analysis)"
else
  grep -q "fpr_14.*NOT FOUND" out/helpers.txt && echo "! FPR helpers not found - game may not use them, recompiling anyway"
  echo "--- 6. FIRST RECOMPILE (this takes a while) ---"
  rm -rf out/ppc && mkdir -p out/ppc
  START=$(date +%s)
  $B/XenonRecomp/XenonRecomp config/MP3Config.toml $XR_DIR/XenonUtils/ppc_context.h > logs/recomp.log 2>&1
  RC=$?
  END=$(date +%s)
  echo "XenonRecomp exit code: $RC  time: $((END-START))s"
  echo "generated files: $(ls out/ppc | wc -l)   size: $(du -sh out/ppc | cut -f1)"
  echo "log lines: $(wc -l < logs/recomp.log)"
  tail -25 logs/recomp.log
  {
    echo "recomp exit code: $RC  time: $((END-START))s"
    echo "generated files: $(ls out/ppc | wc -l)  size: $(du -sh out/ppc | cut -f1)"
    echo "---- log message types (top 30) ----"
    sed -E 's/0x[0-9A-Fa-f]+/ADDR/g; s/[0-9]+/N/g' logs/recomp.log | sort | uniq -c | sort -rn | head -30
    echo "---- last 40 log lines ----"
    tail -40 logs/recomp.log
  } >> diag/stage4_summary.txt
fi

echo "--- 7. pushing results ---"
git add config diag stage4.sh
git commit -q -m "Stage 4: switch tables, helper addresses, recomp config" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>" && git push -q && echo "✓ pushed config + diag/stage4_summary.txt"
echo "===== STAGE 4 DONE ====="
