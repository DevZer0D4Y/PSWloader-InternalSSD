#!/usr/bin/env bash
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# run-m2-sim.sh - SIMULATED test of firmware/ps5-m2-overlay.h under OVMF in QEMU (not a PS5).
#
# Builds PS5SimPkg/M2OverlayTest with EDK2, makes synthetic disks (make_images.py), boots every variant under OVMF,
# and checks the USB report and the disk images (check-m2-sim.py). See README.md next to this script.
#
#   EDK2=/path/to/edk2 firmware/tests/uefi-sim/run-m2-sim.sh [OUTDIR]
#
# EDK2 defaults to $PSW_WORK/edk2 (PSW_WORK defaults to /opt/pswloader-work). It must be an EDK2 tree with BaseTools.
# The result of this script is for the EDK2 release it is given (the tests in this repo used 2024.02); it is not the
# pinned build of firmware/build-vN.sh.
# Exit status: the checker's (1 when any variant fails), 2 for a missing tool or input.
set -e

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
EDK2="${EDK2:-${PSW_WORK:-/opt/pswloader-work}/edk2}"
OUT="${1:-$REPO/build/uefi-sim}"
OVMF_CODE="${OVMF_CODE:-/usr/share/OVMF/OVMF_CODE_4M.fd}"
OVMF_VARS="${OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}"
VARIANTS="${VARIANTS:-good corrupt junk0 blank mbr}"
BT="$EDK2/BaseTools"

need() { command -v "$1" >/dev/null 2>&1 || { echo "missing tool: $1" >&2; exit 2; }; }
for t in qemu-system-x86_64 mkfs.fat mmd mcopy mtype python3 make; do need "$t"; done
[ -f "$OVMF_CODE" ] && [ -f "$OVMF_VARS" ] || { echo "OVMF not found: $OVMF_CODE / $OVMF_VARS" >&2; exit 2; }
[ -d "$EDK2/MdePkg" ] || { echo "EDK2 tree not found at $EDK2 (set EDK2=...)" >&2; exit 2; }

mkdir -p "$OUT"

# BaseTools C tools. The 2024.02 tarball cannot build BrotliCompress (its submodule is not in the tarball); the tools
# this test needs build without it, so the failure is ignored and only the required binaries are checked.
if [ ! -x "$BT/Bin/Linux-x86_64/GenFw" ]; then
  make -C "$BT/Source/C" -k -j"$(nproc)" > "$OUT/basetools.log" 2>&1 || true
  mkdir -p "$BT/Bin/Linux-x86_64"
  cp -f "$BT/Source/C/bin/"* "$BT/Bin/Linux-x86_64/"
fi
for t in GenFw GenFv GenSec GenFfs VfrCompile EfiRom GenCrc32; do
  [ -x "$BT/Bin/Linux-x86_64/$t" ] || { echo "BaseTools $t missing (see $OUT/basetools.log)" >&2; exit 2; }
done

# EDK2 environment and the test app. edksetup.sh changes PATH, so it has to run in this shell.
# Start from scratch: EDK2 would otherwise reuse objects of an earlier build (possibly from another source tree).
rm -rf "$EDK2/Build/PS5SimPkg"
export WORKSPACE="$EDK2" PACKAGES_PATH="$HERE:$EDK2" EDK_TOOLS_PATH="$BT" PYTHON_COMMAND=python3
cd "$EDK2"
set +e
source ./edksetup.sh BaseTools > "$OUT/edksetup.log" 2>&1
set -e
build -a X64 -t GCC5 -b DEBUG -p PS5SimPkg/PS5SimPkg.dsc -m PS5SimPkg/M2OverlayTest/M2OverlayTest.inf \
  -n "$(nproc)" > "$OUT/build.log" 2>&1 || { echo "EDK2 build failed: $OUT/build.log" >&2; exit 2; }
EFI="$EDK2/Build/PS5SimPkg/DEBUG_GCC5/X64/M2OverlayTest.efi"
[ -f "$EFI" ] || { echo "no M2OverlayTest.efi after the build" >&2; exit 2; }
cd "$HERE"

python3 "$HERE/make_images.py" "$OUT" --efi "$EFI" --variants "$(echo $VARIANTS | tr ' ' ',')" || exit 2

for v in $VARIANTS; do
  cp -f "$OVMF_VARS" "$OUT/vars-$v.fd"
  rm -f "$OUT/serial-$v.log"
  # The app ends with a power-off. -no-reboot makes QEMU exit then; the timeout is only a backstop.
  timeout 240 qemu-system-x86_64 -machine q35 -m 256 -no-reboot -nic none -display none \
    -serial "file:$OUT/serial-$v.log" \
    -drive "if=pflash,format=raw,unit=0,readonly=on,file=$OVMF_CODE" \
    -drive "if=pflash,format=raw,unit=1,file=$OUT/vars-$v.fd" \
    -drive "if=none,id=esp,format=raw,file=$OUT/esp.img" -device virtio-blk-pci,drive=esp \
    -drive "if=none,id=nvme0,format=raw,file=$OUT/internal-$v.img" -device nvme,serial=PS5SIM0001,drive=nvme0 \
    -device qemu-xhci,id=xhci \
    -drive "if=none,id=usb0,format=raw,file=$OUT/usb-$v.img" -device usb-storage,bus=xhci.0,drive=usb0 \
    || echo "qemu exited with $? for $v (the checker decides from the report)" >&2
done

python3 "$HERE/check-m2-sim.py" "$OUT" --variants "$(echo $VARIANTS | tr ' ' ',')"
