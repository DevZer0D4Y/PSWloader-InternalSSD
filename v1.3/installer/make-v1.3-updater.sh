#!/bin/bash
# make-v1.3-updater.sh - build the PSWloader updater package (pswloader-<version>-Updater.zip) for v1.3.x from a finished
# v1.3.x install stick (make-v1.3-release-stick.sh output) and the repository - never from an older updater stage.
# The package updates v1.3 installations only (payload version.json minInstalled = v1.3): v1.3 needed a new installation.
#
# Usage: ./make-v1.3-updater.sh <stick_out_dir> <version, e.g. v1.3.1> <out_dir>
#   payload/   drivers (CKS-signed, as on the stick), tools, firmware (stick PSW/pswloader-upl.bin + pswloader-kernel.bin),
#              certs, cks, vcruntime, updater, version.json (+ minInstalled)
#   setup/     PSWSetup engine + the stick payload without the large driver packages (the components the updater runs:
#              Boot, SelfCheck, PowerButton, Cmos, Tpm, NetMsi, Names, System, PowerPlan, Thermal, Tasks, Watermark,
#              BootMenu, Dashboard, Signing), manifest filtered to the files present
#   engine/    PSWUpdate.ps1, PSWUpdateCheck.ps1, PSWDialog.ps1, PSWProgress.ps1, PSWRebootScreen.ps1 from the repository
#   PSWUpdater-<version>.exe built from installer/updater/PSWUpdater.c
set -euo pipefail
STICK="${1:?Usage: $0 <stick_out_dir> <version> <out_dir>}"
VER="${2:?missing version}"
OUT="${3:?missing out_dir}"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SP="$STICK/sources/\$OEM\$/\$1/PSWSetup"
[ -f "$SP/engine/PSWSetup.ps1" ] && [ -f "$SP/payload/manifest.json" ] || { echo "not a v1.3 stick: $STICK" >&2; exit 1; }
[ -f "$STICK/PSW/pswloader-upl.bin" ] && [ -f "$STICK/PSW/pswloader-kernel.bin" ] || { echo "stick has no PSW firmware files" >&2; exit 1; }
grep -q "\"version\": \"$VER\"" "$SP/payload/version.json" || { echo "stick payload is not $VER" >&2; exit 1; }

rm -rf "$OUT"; mkdir -p "$OUT/payload/tools/thermal" "$OUT/payload/tools/icons" "$OUT/payload/firmware" "$OUT/engine" "$OUT/setup"
P="$OUT/payload"

# payload: drivers, certs, cks, vcruntime, updater exactly as on the stick
cp -a "$SP/payload/drivers" "$SP/payload/certs" "$SP/payload/cks" "$SP/payload/vcruntime" "$SP/payload/updater" "$P/"
# tools: the layout PSWUpdate.ps1 reads (tools\dashboard, selfcheck, ps5pwr, thermal, icons, psw-*.ps1, PSWEdition.exe)
cp -a "$SP/payload/tools/dashboard" "$SP/payload/tools/selfcheck" "$SP/payload/tools/ps5pwr" "$P/tools/"
cp "$SP/payload/scripts/ps5-thermal-manager.ps1" "$P/tools/thermal/"
cp "$SP/payload/scripts/icons/"* "$P/tools/icons/"
for f in psw-uefi-bootmanager.ps1 psw-hide-testmode.ps1 psw-startpins.ps1 psw-welcome.ps1 psw-display.ps1 PSWEdition.exe; do
  [ -f "$SP/payload/scripts/$f" ] && cp "$SP/payload/scripts/$f" "$P/tools/"
done
cp "$STICK/PSW/pswloader-upl.bin" "$STICK/PSW/pswloader-kernel.bin" "$P/firmware/"
python3 - "$SP/payload/version.json" "$P/version.json" <<'PYEOF'
import json, sys
v = json.load(open(sys.argv[1]))
v["minInstalled"] = "v1.3"
json.dump(v, open(sys.argv[2], "w"), indent=2)
PYEOF

# setup: engine + payload without the large driver packages; manifest filtered to what is present
mkdir -p "$OUT/setup/engine" "$OUT/setup/payload"
cp "$SP/engine/"*.ps1 "$OUT/setup/engine/"
( cd "$SP/payload" && tar cf - --exclude='./drivers' --exclude='./vcredist' --exclude='./licenses' . ) | ( cd "$OUT/setup/payload" && tar xf - )
mkdir -p "$OUT/setup/payload/drivers"
for d in ps5cmos ps5tpm ps5nvmsi; do [ -d "$SP/payload/drivers/$d" ] && cp -a "$SP/payload/drivers/$d" "$OUT/setup/payload/drivers/"; done
cp "$P/version.json" "$OUT/setup/payload/version.json"
python3 - "$OUT/setup/payload/manifest.json" <<'PYEOF'
import json, sys
from pathlib import Path
m = Path(sys.argv[1]); d = json.loads(m.read_text())
before = len(d["files"])
d["files"] = [f for f in d["files"] if (m.parent / f["path"]).is_file()]
m.write_text(json.dumps(d, indent=2) + "\n")
print(f"setup manifest: {len(d['files'])} of {before} entries present")
PYEOF

# engine + launcher
for f in PSWUpdate.ps1 PSWUpdateCheck.ps1 PSWDialog.ps1 PSWProgress.ps1 PSWRebootScreen.ps1; do cp "$REPO/installer/updater/$f" "$OUT/engine/"; done
( cd "$REPO/installer/updater" && sh build.sh "$VER" >/dev/null && mv "PSWUpdater-$VER.exe" "$OUT/" )

# checks: every PSWSetup component the updater runs must find its payload files; the components named in PSWUpdate exist
for rel in drivers/ps5tpm/ps5tpm.sys drivers/ps5tpm/ps5tpmd.exe drivers/ps5nvmsi/ps5nvmsi.sys drivers/ps5cmos/ps5cmos.sys; do
  [ -f "$OUT/setup/payload/$rel" ] || { echo "MISSING setup/payload/$rel" >&2; exit 1; }
done
comps=$(grep -o "\$comps = '[^']*'" "$OUT/engine/PSWUpdate.ps1" | sed "s/.*'\(.*\)'/\1/")
for c in ${comps//,/ }; do grep -q "^\$Comp\.$c = " "$OUT/setup/engine/PSWSetup.ps1" || { echo "PSWSetup has no component $c" >&2; exit 1; }; done
echo "updater $VER staged in $OUT (components: $comps)"
