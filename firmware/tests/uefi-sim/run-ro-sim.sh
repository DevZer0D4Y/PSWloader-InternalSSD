#!/usr/bin/env bash
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# run-ro-sim.sh - SIMULATED test of the Stage 1 read-only build under OVMF in QEMU (not a PS5).
#
# Two apps, built from PS5SimPkg with EDK2:
#   RoTest     probes the glue (firmware/ps5-readonly-diag.h): the variable guard, the write-deny hooks, the NVMe filter
#              and the log on the marked USB stick (check-ro-sim.py --mode glue).
#   RoRunTest  runs the whole diagnostic, Ps5RoRun (firmware/ps5-readonly-run.h): inventory, log, power off
#              (check-ro-sim.py --mode run), plus a variant whose stick has no marker: no log, nothing written.
# The machine: OVMF, an ESP on virtio-blk, the internal disk on QEMU NVMe, the marked stick and a second USB disk without
# the marker on xHCI. Every run boots on fresh copies of the images; the checker compares them with the originals, and only
# the marked stick may change.
#
#   EDK2=/path/to/edk2 firmware/tests/uefi-sim/run-ro-sim.sh [OUTDIR]
#
# EDK2 defaults to $PSW_WORK/edk2 (PSW_WORK defaults to /opt/pswloader-work). Results are for the EDK2 release given; they
# say nothing about the pinned build of firmware/build-vN.sh or about a PS5.
# Exit status: 1 when a check fails, 2 for a missing tool or input.
set -e

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
EDK2="${EDK2:-${PSW_WORK:-/opt/pswloader-work}/edk2}"
OUT="${1:-$REPO/build/uefi-sim-ro}"
OVMF_CODE="${OVMF_CODE:-/usr/share/OVMF/OVMF_CODE_4M.fd}"
OVMF_VARS="${OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}"
VARIANTS="${VARIANTS:-good corrupt junk0 blank mbr}"
BT="$EDK2/BaseTools"

need() { command -v "$1" >/dev/null 2>&1 || { echo "missing tool: $1" >&2; exit 2; }; }
for t in qemu-system-x86_64 mkfs.fat mmd mcopy mtype python3 make timeout; do need "$t"; done
[ -f "$OVMF_CODE" ] && [ -f "$OVMF_VARS" ] || { echo "OVMF not found: $OVMF_CODE / $OVMF_VARS" >&2; exit 2; }
[ -d "$EDK2/MdePkg" ] || { echo "EDK2 tree not found at $EDK2 (set EDK2=...)" >&2; exit 2; }

mkdir -p "$OUT"

# BaseTools C tools (see run-m2-sim.sh for why the failure of BrotliCompress is ignored)
if [ ! -x "$BT/Bin/Linux-x86_64/GenFw" ]; then
  make -C "$BT/Source/C" -k -j"$(nproc)" > "$OUT/basetools.log" 2>&1 || true
  mkdir -p "$BT/Bin/Linux-x86_64"
  cp -f "$BT/Source/C/bin/"* "$BT/Bin/Linux-x86_64/"
fi
for t in GenFw GenFv GenSec GenFfs VfrCompile EfiRom GenCrc32; do
  [ -x "$BT/Bin/Linux-x86_64/$t" ] || { echo "BaseTools $t missing (see $OUT/basetools.log)" >&2; exit 2; }
done

# Start from scratch: EDK2 would otherwise reuse objects of an earlier build
rm -rf "$EDK2/Build/PS5SimPkg"
export WORKSPACE="$EDK2" PACKAGES_PATH="$HERE:$EDK2" EDK_TOOLS_PATH="$BT" PYTHON_COMMAND=python3
cd "$EDK2"
set +e
source ./edksetup.sh BaseTools > "$OUT/edksetup.log" 2>&1
set -e
for M in RoTest RoRunTest; do
  build -a X64 -t GCC5 -b DEBUG -p PS5SimPkg/PS5SimPkg.dsc -m "PS5SimPkg/$M/$M.inf" \
    -n "$(nproc)" > "$OUT/build-$M.log" 2>&1 || { echo "EDK2 build failed: $OUT/build-$M.log" >&2; exit 2; }
  [ -f "$EDK2/Build/PS5SimPkg/DEBUG_GCC5/X64/$M.efi" ] || { echo "no $M.efi after the build" >&2; exit 2; }
done
EFI_DIR="$EDK2/Build/PS5SimPkg/DEBUG_GCC5/X64"
cd "$HERE"

# One boot: fresh copies of the images (run-*.img), QEMU's exit status in qemu-exit-<variant>.txt
run_one() {
  local d="$1" v="$2" f src
  local usb2=()
  for f in esp internal usb usb2; do
    src="$d/$f-$v.img"
    if [ "$f" = esp ]; then src="$d/esp.img"; fi
    if [ -f "$src" ]; then cp -f "$src" "$d/run-$f-$v.img"; else rm -f "$d/run-$f-$v.img"; fi
  done
  if [ -f "$d/run-usb2-$v.img" ]; then
    usb2=(-drive "if=none,id=usb1,format=raw,file=$d/run-usb2-$v.img" -device usb-storage,bus=xhci.0,drive=usb1)
  fi
  cp -f "$OVMF_VARS" "$d/vars-$v.fd"
  rm -f "$d/serial-$v.log"
  set +e
  # The apps end with a power-off. -no-reboot makes QEMU exit then (status 0); the timeout (status 124) is only a backstop.
  timeout 240 qemu-system-x86_64 -machine q35 -m 256 -no-reboot -nic none -display none \
    -serial "file:$d/serial-$v.log" \
    -drive "if=pflash,format=raw,unit=0,readonly=on,file=$OVMF_CODE" \
    -drive "if=pflash,format=raw,unit=1,file=$d/vars-$v.fd" \
    -drive "if=none,id=esp,format=raw,file=$d/run-esp-$v.img" -device virtio-blk-pci,drive=esp \
    -drive "if=none,id=nvme0,format=raw,file=$d/run-internal-$v.img" -device nvme,serial=PS5SIM0001,drive=nvme0 \
    -device qemu-xhci,id=xhci \
    -drive "if=none,id=usb0,format=raw,file=$d/run-usb-$v.img" -device usb-storage,bus=xhci.0,drive=usb0 \
    "${usb2[@]}"
  echo $? > "$d/qemu-exit-$v.txt"
  set -e
}

python3 "$HERE/make_images.py" "$OUT/glue" --efi "$EFI_DIR/RoTest.efi" \
  --variants "$(echo $VARIANTS | tr ' ' ',')" --marker --usb2 || exit 2
python3 "$HERE/make_images.py" "$OUT/run" --efi "$EFI_DIR/RoRunTest.efi" \
  --variants "$(echo $VARIANTS nomarker | tr ' ' ',')" --marker --usb2 || exit 2
for v in $VARIANTS; do run_one "$OUT/glue" "$v"; done
for v in $VARIANTS nomarker; do run_one "$OUT/run" "$v"; done

rc=0
python3 "$HERE/check-ro-sim.py" "$OUT/glue" --mode glue --variants "$(echo $VARIANTS | tr ' ' ',')" || rc=1
python3 "$HERE/check-ro-sim.py" "$OUT/run" --mode run --variants "$(echo $VARIANTS nomarker | tr ' ' ',')" || rc=1
exit $rc
