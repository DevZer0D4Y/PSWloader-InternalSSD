#!/usr/bin/env bash
# run-host-tests.sh - Stage 0: run every host-side test of this repository and summarise the result.
#
#   tools/stage0/run-host-tests.sh [OUTDIR]
#
# OUTDIR defaults to build/stage0-tests (build/ is ignored by git). It gets summary.tsv (test, status, detail), one log
# per test in logs/, and pins.txt (the source revisions the build expects and whether they are present).
#
# Status of each test:
#   PASS             exit code 0
#   FAIL             the test ran and reported a failure: a regression, or a bug in the test
#   EDK2-DEP         needs the EDK2 tree at $PSW_WORK (default /opt/pswloader-work); not runnable without it
#   FIXTURE-MISSING  needs a file that is not in git (firmware/testdata/*.bin is ignored by .gitignore)
#   HDR-MISSING      a C test includes a header that is not installed here (EDK2, WDK, ...); the detail names it
#   TOOL-MISSING     a command the test needs (pwsh, mingw, ...) is not installed
#   COVERED          a C test that a run-*.sh wrapper in its folder builds and runs (the wrapper is the test entry)
#   LINK-DEP         a C test needs companion sources: add a row to tools/stage0/c-tests.tsv
#
# Nothing here touches hardware or the network, and nothing is written outside OUTDIR.
# Exit status: 1 when at least one test is FAIL, otherwise 0. The other statuses are reported, not hidden.
set -u

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${1:-$HERE/build/stage0-tests}"
CC="${CC:-clang}"
export PSW_WORK="${PSW_WORK:-/opt/pswloader-work}"

rm -rf "$OUT"
mkdir -p "$OUT/logs" "$OUT/bin"
SUMMARY="$OUT/summary.tsv"
printf 'test\tstatus\tdetail\n' > "$SUMMARY"
fails=0

record() {  # name exit-code log-file
  local name="$1" rc="$2" log="$3" status detail
  if [ "$rc" -eq 0 ]; then
    status=PASS; detail=""
  elif grep -q "FIXTURE MISSING\|^missing .*/testdata/" "$log"; then
    status=FIXTURE-MISSING
    detail=$(grep -m1 "^FileNotFoundError: FIXTURE MISSING" "$log" | sed 's/^FileNotFoundError: //' | cut -c1-160)
    [ -n "$detail" ] || detail="$(grep -c '^missing .*/testdata/' "$log") fixture file(s) missing; $(grep -c '^FAIL' "$log") FAIL line(s) in the log"
  elif grep -q "'[^'/]*\.h' file not found" "$log"; then
    status=HDR-MISSING; detail=$(grep -m1 -o "'[^'/]*\.h' file not found" "$log" | tr -d "'")
  elif grep -q "MdePkg\|$PSW_WORK" "$log"; then
    status=EDK2-DEP; detail="needs the EDK2 tree at $PSW_WORK"
  elif grep -q "command not found\|No such file or directory: '[A-Za-z0-9_.+-]*'" "$log"; then
    status=TOOL-MISSING; detail=$(grep -m1 -o "command not found.*\|No such file or directory: '[A-Za-z0-9_.+-]*'" "$log" | head -1)
  else
    status=FAIL; fails=$((fails + 1))
    detail=$(grep -m1 -E "FAIL|Error|error:|Traceback|Assert" "$log" | cut -c1-160)
    [ -n "$detail" ] || detail="exit code $rc"
  fi
  printf '%s\t%s\t%s\n' "$name" "$status" "$detail" >> "$SUMMARY"
}

logname() { echo "$1" | tr '/' '_'; }

run_py() {  # python unittest/script test, run from its own folder
  local src="$1" name log rc
  name="${src#"$HERE"/}"; log="$OUT/logs/$(logname "$name").log"
  (cd "$(dirname "$src")" && timeout 600 python3 "$(basename "$src")") > "$log" 2>&1; rc=$?
  record "$name" "$rc" "$log"
}

run_sh() {  # shell test wrapper, run from its own folder
  local src="$1" name log rc
  name="${src#"$HERE"/}"; log="$OUT/logs/$(logname "$name").log"
  (cd "$(dirname "$src")" && timeout 600 bash "$(basename "$src")") > "$log" 2>&1; rc=$?
  record "$name" "$rc" "$log"
}

run_c() {  # C test: compile with the host compiler (plus the companions in c-tests.tsv), then run from its own folder
  local src="$1" name log bin rc dir base wrapper comps args c n sym
  local -a srcs=()
  name="${src#"$HERE"/}"; log="$OUT/logs/$(logname "$name").log"
  bin="$OUT/bin/$(logname "$name")"; dir="$(dirname "$src")"; base="$(basename "$src")"
  # /dev/null as an extra file: with nullglob and no run-*.sh, grep would otherwise read standard input and wait on it
  wrapper=$(grep -l -F "$base" "$dir"/run-*.sh /dev/null 2>/dev/null | head -1)
  if [ -n "$wrapper" ]; then
    printf '%s\tCOVERED\tbuilt and run by %s\n' "$name" "$(basename "$wrapper")" >> "$SUMMARY"
    return
  fi
  comps="${MAP_COMP[$name]:-}"; args="${MAP_ARGS[$name]:--}"
  for c in $comps; do srcs+=("$dir/$c"); done
  if ! "$CC" -std=gnu11 -Wall -Wextra -I"$dir" -I"$HERE/firmware" -o "$bin" "$src" "${srcs[@]}" > "$log" 2>&1; then
    if [ -z "$comps" ] && grep -q "undefined reference" "$log"; then
      sym=$(grep -m1 -o "undefined reference to \`[^']*'" "$log" | sed "s/.*\`//;s/'//")
      printf '%s\tLINK-DEP\tneeds companion sources: add a row to tools/stage0/c-tests.tsv (first missing symbol: %s)\n' "$name" "$sym" >> "$SUMMARY"
      return
    fi
    record "$name" 1 "$log"
    return
  fi
  if [ "$args" != "-" ]; then
    n="${args#REQUIRED:}"
    printf '%s\tFIXTURE-MISSING\tcompiles; running it needs %s file argument(s) (EDID or mode dumps, not in git)\n' "$name" "$n" >> "$SUMMARY"
    return
  fi
  (cd "$dir" && timeout 300 "$bin") > "$log" 2>&1; rc=$?
  record "$name" "$rc" "$log"
}

shopt -s nullglob

# C tests that need companion sources or arguments (see c-tests.tsv)
declare -A MAP_COMP MAP_ARGS
while IFS=$'\t' read -r mtest mcomp margs; do
  case "$mtest" in ''|'#'*) continue ;; esac
  MAP_COMP["$mtest"]="$mcomp"; MAP_ARGS["$mtest"]="$margs"
done < "$HERE/tools/stage0/c-tests.tsv"

# 1. Python tests (firmware, drivers)
for t in "$HERE"/firmware/test_*.py "$HERE"/drivers/*/test_*.py; do run_py "$t"; done

# 2. C tests (host builds of the portable firmware and driver logic)
for t in "$HERE"/firmware/test_*.c "$HERE"/drivers/*/test_*.c; do run_c "$t"; done

# 3. Shell wrappers that build and run host tests
for t in "$HERE"/drivers/*/run-*-tests.sh; do run_sh "$t"; done

# 4. Artifact check: the PS5 DSDT must compile with iasl, the same call as firmware/build-acpi-candidate.py
if command -v iasl >/dev/null 2>&1; then
  log="$OUT/logs/acpi_ps5-dsdt.asl.log"
  iasl -p "$OUT/bin/ps5-dsdt" "$HERE/firmware/acpi/ps5-dsdt.asl" > "$log" 2>&1; rc=$?
  record "firmware/acpi/ps5-dsdt.asl (iasl)" "$rc" "$log"
else
  printf '%s\t%s\t%s\n' "firmware/acpi/ps5-dsdt.asl (iasl)" "TOOL-MISSING" "iasl not installed (apt: acpica-tools)" >> "$SUMMARY"
fi

# 5. Pins: what the build expects, and whether it is present here
PINS="$OUT/pins.txt"
EDK2_PIN=$(grep -m1 -o 'PINNED_EDK2_REV="[0-9a-f]*"' "$HERE/firmware/build-vN.sh" | cut -d'"' -f2)
{
  echo "EDK2 revision expected by firmware/build-vN.sh: ${EDK2_PIN:-unknown}"
  if [ -d "$PSW_WORK/edk2/.git" ]; then
    echo "EDK2 checkout at $PSW_WORK/edk2: $(git -C "$PSW_WORK/edk2" rev-parse HEAD 2>/dev/null)"
  else
    echo "EDK2 checkout at $PSW_WORK/edk2: MISSING"
  fi
  echo "PS5 Linux loader expected by pswloader/pswloader-v1.3-from-upstream-14276a7.patch: commit 14276a7 - MISSING (not in this repository)"
  echo "Test fixtures: firmware/testdata/ (EDID dumps, gitignored): $([ -d "$HERE/firmware/testdata" ] && echo present || echo MISSING)"
} > "$PINS"

echo "Stage 0 host tests -> $SUMMARY"
echo "Pins -> $PINS"
echo
awk -F'\t' 'NR>1 {count[$2]++} END {for (s in count) printf "  %-16s %d\n", s, count[s]}' "$SUMMARY" | sort
if [ "$fails" -ne 0 ]; then
  echo
  echo "FAIL:"
  awk -F'\t' '$2=="FAIL" {printf "  %s  %s\n", $1, $3}' "$SUMMARY"
  exit 1
fi
exit 0
