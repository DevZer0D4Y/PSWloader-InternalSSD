#!/bin/bash
# verify-v1.3.1.sh <stick_out> <updater_out> <elf> <upl> <stage1> - is every v1.3.1 fix in BOTH delivery paths (install stick
# and updater package) and in the ELF? Checks function (components present, files with the right hashes, parser clean),
# not only the absence of old text. Exit 1 on any missing item.
S="${1:?stick}"; U="${2:?updater}"; ELF="${3:?elf}"; UPL="${4:?upl}"; ST1="${5:?stage1}"
R="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
P="$S/sources/\$OEM\$/\$1/PSWSetup/payload"
OLDID="$(printf '\107')LXPS5"   # the former lab identity of the stage-1 ACPI tables (must be gone)
: "${KMD_SYS:?KMD_SYS = the GPU driver build to compare}" "${NVMSI_OUT:=${PSW_WORK:-/opt/pswloader-work}/nvme-msi-out}"; E="$S/sources/\$OEM\$/\$1/PSWSetup/engine"
VER="${RELEASE_VERSION:-v1.3.1}"
fail=0; ok(){ echo "OK    $1"; }; bad(){ echo "MISSING $1"; fail=1; }
chk(){ if eval "$2" >/dev/null 2>&1; then ok "$1"; else bad "$1"; fi; }
nosig(){ rm -f "$2"; osslsigncode remove-signature -in "$1" -out "$2" >/dev/null 2>&1 || cp "$1" "$2"; }
same_unsigned(){ nosig "$1" /tmp/v131-a; nosig "$2" /tmp/v131-b; cmp -s /tmp/v131-a /tmp/v131-b; }
manifest_ok(){ python3 - "$1" "$2" <<'PYEOF'
import hashlib, json, sys
from pathlib import Path
m = Path(sys.argv[1]); need = sys.argv[2].split(',') if len(sys.argv) > 2 and sys.argv[2] else []
d = json.loads(m.read_text()); have = {f["path"]: f for f in d["files"]}
for rel in need:
    if rel not in have: sys.exit(1)
for rel, f in have.items():
    p = m.parent / rel
    if not p.is_file() or hashlib.sha256(p.read_bytes()).hexdigest() != f.get("sha256", "").lower(): sys.exit(1)
PYEOF
}
TPM='drivers/ps5tpm/ps5tpm.sys,drivers/ps5tpm/ps5tpmd.exe'
echo "== firmware / ELF"
chk "stick UPL = r6.2.4 build"                       "cmp -s '$S/PSW/pswloader-upl.bin' '$UPL' && grep -aq 'r6\.2\.4' '$UPL'"
chk "stick stage 1 = PSWLDR build, no lab identity"          "cmp -s '$S/PSW/pswloader-kernel.bin' '$ST1' && ! grep -aq "$OLDID" '$ST1'"
chk "ELF embeds this UPL + stage 1"                   "python3 -c \"import sys;e=open('$ELF','rb').read();sys.exit(0 if open('$UPL','rb').read() in e and open('$ST1','rb').read() in e and '$OLDID'.encode() not in e else 1)\""
chk "updater firmware = stick firmware"              "cmp -s '$U/payload/firmware/pswloader-upl.bin' '$UPL' && cmp -s '$U/payload/firmware/pswloader-kernel.bin' '$ST1'"
echo "== stick (new installation)"
chk "version.json $VER"                            "grep -q '\"version\": \"$VER\"' '$P/version.json'"
chk "PSWSetup 0.7.1 + v1.3 CKS patch (test signing off)" "grep -q \"SetupVersion = '0.7.1'\" '$E/PSWSetup.ps1' && grep -q 'TestSigningOff' '$E/PSWSetup.ps1' && ! grep -q \"@('testsigning', 'on'\" '$E/PSWSetup.ps1'"
chk "PSWSetup components Tpm + NetMsi"              "grep -q '^\$Comp.Tpm = ' '$E/PSWSetup.ps1' && grep -q '^\$Comp.NetMsi = ' '$E/PSWSetup.ps1'"
chk "PowerPlan: no PROCTHROTTLEMAX, MIN 5"          "! grep -q \"'PROCTHROTTLEMAX', 100\" '$E/PSWSetup.ps1' && grep -q \"'PROCTHROTTLEMIN', 5\" '$E/PSWSetup.ps1'"
chk "manifest: all hashes + ps5tpm"                 "manifest_ok '$P/manifest.json' '$TPM'"
chk "ThermalManager 1.13.0 = repo"                   "cmp -s '$P/scripts/ps5-thermal-manager.ps1' '$R/thermal/ps5-thermal-manager.ps1' && grep -q 'v1.13.0' '$P/scripts/ps5-thermal-manager.ps1'"
for d in "$S/PSW/drivers/ps5nvmsi" "$S/PSW/drivers/installdrivers/ps5nvmsi" "$P/drivers/ps5nvmsi"; do
  chk "ps5nvmsi 0.9.0 in ${d#$S/}"                   "same_unsigned '$d/ps5nvmsi.sys' $NVMSI_OUT/ps5nvmsi.sys && grep -q '0.9.0.0' '$d/ps5nvmsi.inf'"
done
KV="${KMD_DRIVERVER:-0.7.216.1235}"; KS="$KMD_SYS"
chk "GPU driver $KV = build, INF stamped"            "same_unsigned '$P/drivers/bc250kmd/bc250kmd.sys' '$KS' && grep -q '^DriverVer.*,$KV' '$P/drivers/bc250kmd/ps5gpu.inf'"
chk "ps5pwr 1.28.0 = repo build"                     "same_unsigned '$P/drivers/ps5pwr/ps5pwr.sys' '$R/drivers/ps5pwr/out/ps5pwr.sys' && grep -q '1.28.0.0' '$P/drivers/ps5pwr/ps5pwr.inf'"
chk "selfcheck expects v1.3.1, r6.2.4, GPU $KV, ps5pwr 1.28" "f=\"\$(find '$P/tools/selfcheck' -name PSWSelfCheck.ps1)\"; grep -q \"relVer = '$VER'\" \"\$f\" && grep -q \"bc250kmd = '$KV'; ps5pwr = '1.28.0.0'\" \"\$f\" && grep -q 'r6.2.4' \"\$f\""
chk "status window names Tpm/NetMsi"                 "grep -q \"NetMsi = 'Wi-Fi interrupts'\" \"\$(find '$S/sources' -name psw-firstlogin-status.ps1 | head -1)\""
echo "== Updater (v1.3 -> v1.3.1)"
chk "payload version.json $VER, minInstalled v1.3" "grep -q '\"version\": \"$VER\"' '$U/payload/version.json' && grep -q '\"minInstalled\": \"v1.3\"' '$U/payload/version.json'"
chk "PSWUpdate = repo, runs Tpm + NetMsi"            "cmp -s '$U/engine/PSWUpdate.ps1' '$R/installer/updater/PSWUpdate.ps1' && grep -q 'Cmos,Tpm,NetMsi,Names' '$U/engine/PSWUpdate.ps1'"
chk "no PSWloader.elf replacement asked (payloadChanged false)" "grep -q '\"payloadChanged\": false' '$U/payload/version.json' && grep -q '\"payloadChanged\": false' '$P/version.json'"
chk "PSWUpdate checks minInstalled"                   "grep -q 'MinInstalled' '$U/engine/PSWUpdate.ps1'"
chk "PSWUpdate resets the saved display config once" "grep -q 'GraphicsDrivers.Configuration' '$U/engine/PSWUpdate.ps1'"
chk "PSWUpdater.exe checks minInstalled"              "grep -aq 'minInstalled' '$U/PSWUpdater-$VER.exe'"
chk "setup engine = stick engine"                    "cmp -s '$U/setup/engine/PSWSetup.ps1' '$E/PSWSetup.ps1'"
chk "setup manifest: hashes + ps5tpm + ps5nvmsi"     "manifest_ok '$U/setup/payload/manifest.json' '$TPM,drivers/ps5nvmsi/ps5nvmsi.sys'"
chk "drivers = stick drivers"                        "diff -rq '$U/payload/drivers' '$P/drivers'"
chk "ThermalManager in the updater = repo"               "cmp -s '$U/payload/tools/thermal/ps5-thermal-manager.ps1' '$R/thermal/ps5-thermal-manager.ps1'"
chk "Dashboard/Selfcheck = Stick"                    "diff -rq '$U/payload/tools/dashboard' '$P/tools/dashboard' && diff -rq '$U/payload/tools/selfcheck' '$P/tools/selfcheck'"
echo "== PowerShell (parser, Register-Task arguments, code in comments)"
mapfile -t PS < <(find "$S" "$U" -name '*.ps1' | sort)
out=$(pwsh -NoProfile -File "$R/v1.3-beta/installer/psparse.ps1" -Files "${PS[@]}" 2>&1)
if [ -z "$out" ]; then ok "${#PS[@]} scripts clean"; else echo "$out" | head; bad "PowerShell check"; fi
exit $fail
