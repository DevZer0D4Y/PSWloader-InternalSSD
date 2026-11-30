# ps5-postboot.ps1 v1.0.3 (v1.0.3: USB hubs and input devices are never switched off to save power; v1.0.2: the hotplug settings of GPU driver 1228+ once the state exists; v1.0.1: every PS5 GPU id, not only 13FC/13FE) - installed by PS5 Windows Setup as task "PS5-BootConfirm" (SYSTEM,
# at logon +90 s and at startup +4 min). Replaces the two old tasks PS5ConfirmStart (T1) and PS5NagiStartConfirm (T2).
#  1. Boot-loop guard of bc250kmd: UnconfirmedStarts=0 in the active StateV2 generation, once the desktop runs
#     (explorer present) or the GPU reports Status OK. At >= 2 unconfirmed starts the KMD refuses to start (Code 43).
#  2. A1 once per generation (only with exactly one generation): EnableGpuPresentBlit=1, EnableCddDwmInterop=0
#     in the active generation's Data, only when exactly one generation exists. Takes effect with the next driver start.
#  3. EnableDisplayModes=0 in the active generation's Data (the release KMD runs with mode 0).
#  4. v1.0.2: Parameters\EnableHotplugModeSet=7 and Ps5EdidDescriptor=1 (monitor change, real resolutions) - only once StateV2
#     exists: the KMD creates its state only while Parameters holds nothing but DefaultsV2 (fresh installs failed with
#     0xC0000182), so the INF no longer writes them. Takes effect with the next driver start.
#  5. v1.0.3 (the USB hub dropped out completely or partly, sporadically; input devices came back, a keyboard's lighting
#     only after replugging): Windows put the front hub and the HID devices to sleep
#     (DeviceSelectiveSuspended 1 although selective suspend is off in the power plan - that setting does not cover the
#     "allow the computer to turn off this device" switch of hubs and HID devices). After waking, the keyboard lost its
#     lighting or failed enumeration (port status FailedEnumeration, a port cycle did not help, only power). Every boot:
#     Services\USB\DisableSelectiveSuspend = 1 and, for every present USB hub / composite / HID device, the power-management
#     switch off (MSPower_DeviceEnable) and EnhancedPowerManagementEnabled/AllowIdleIrpInD3 = 0. Runs before the GPU part.
# Log: C:\ps5-work\ps5-postboot.log
$ErrorActionPreference = 'Stop'
$log = 'C:\ps5-work\ps5-postboot.log'; New-Item -ItemType Directory -Force C:\ps5-work | Out-Null
function L($m) { Add-Content $log ('{0:o} {1}' -f (Get-Date), $m) }
try {   # 5. v1.0.3: USB hubs and input devices stay powered
  $uk = 'HKLM:\SYSTEM\CurrentControlSet\Services\USB'
  if (-not (Test-Path $uk)) { New-Item $uk -Force | Out-Null }
  if ((Get-ItemProperty $uk -Name DisableSelectiveSuspend -ErrorAction SilentlyContinue).DisableSelectiveSuspend -ne 1) {
    New-ItemProperty $uk -Name DisableSelectiveSuspend -PropertyType DWord -Value 1 -Force | Out-Null; L 'usb: DisableSelectiveSuspend=1' }
  $usbDev = @(Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -match '^USB\\' -and
             ($_.Service -in 'USBHUB3', 'usbhub', 'usbccgp', 'HidUsb' -or $_.Class -in 'USB', 'HIDClass') })
  $mspower = @(Get-CimInstance -Namespace root\wmi -ClassName MSPower_DeviceEnable -ErrorAction SilentlyContinue)
  $nOff = 0
  foreach ($dv in $usbDev) {
    $dp = "HKLM:\SYSTEM\CurrentControlSet\Enum\$($dv.InstanceId)\Device Parameters"
    if (Test-Path $dp) { foreach ($v in 'EnhancedPowerManagementEnabled', 'AllowIdleIrpInD3') {
      if ((Get-ItemProperty $dp -Name $v -ErrorAction SilentlyContinue).$v -ne 0) { New-ItemProperty $dp -Name $v -PropertyType DWord -Value 0 -Force | Out-Null } } }
    foreach ($x in @($mspower | Where-Object { $_.InstanceName -like "$($dv.InstanceId)*" -and $_.Enable })) {
      $x.Enable = $false; Set-CimInstance -InputObject $x -ErrorAction SilentlyContinue; $nOff++ }
  }
  if ($nOff) { L "usb: power-management switch off for $nOff device(s) of $($usbDev.Count)" }
} catch { L "usb: ERROR $($_.Exception.Message)" }
try {
  $b = 'HKLM:\SYSTEM\CurrentControlSet\Services\bc250kmd\SharedState\StateV2'
  if (-not (Test-Path $b)) { L 'no StateV2 (bc250kmd never started yet)'; exit 0 }
  $pk = 'HKLM:\SYSTEM\CurrentControlSet\Services\bc250kmd\Parameters'   # v1.0.2
  $hotplugChanged = $false
  foreach ($kv in @(@('EnableHotplugModeSet', 7), @('Ps5EdidDescriptor', 1))) {
    if ((Get-ItemProperty $pk -Name $kv[0] -ErrorAction SilentlyContinue).($kv[0]) -ne $kv[1]) { New-ItemProperty $pk -Name $kv[0] -PropertyType DWord -Value $kv[1] -Force | Out-Null; $hotplugChanged = $true; L "hotplug setting $($kv[0])=$($kv[1]) set (active from the next start)" } }
  $a = (Get-ItemProperty $b).Active; $d = "$b\Generations\$a\Data"
  $gens = @(Get-ChildItem "$b\Generations" -ErrorAction SilentlyContinue)
  $gpu = @(Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match 'VEN_1002&DEV_13[0-9A-F]{2}' })
  $desk = @(Get-Process explorer -ErrorAction SilentlyContinue).Count -gt 0
  $old = (Get-ItemProperty $d -ErrorAction SilentlyContinue).UnconfirmedStarts
  if ($desk -or ($gpu.Count -and $gpu[0].Status -eq 'OK')) { New-ItemProperty $d -Name UnconfirmedStarts -PropertyType DWord -Value 0 -Force | Out-Null }
  $changed = @()
  if ($gens.Count -eq 1 -and $gens[0].PSChildName -eq $a) {
    foreach ($kv in @(@('EnableGpuPresentBlit', 1), @('EnableCddDwmInterop', 0), @('EnableDisplayModes', 0))) {
      $cur = (Get-ItemProperty $d -Name $kv[0] -ErrorAction SilentlyContinue).($kv[0])
      if ($cur -ne $kv[1]) { New-ItemProperty $d -Name $kv[0] -PropertyType DWord -Value $kv[1] -Force | Out-Null; $changed += "$($kv[0])=$($kv[1]) (was $cur)" }
    }
  } else { $changed += "A1 skipped: generations=$($gens.Count) active=$a" }
  L ('gen={0} unconfirmed {1}->{2} desktop={3} gpu={4} {5}' -f $a, $old, (Get-ItemProperty $d).UnconfirmedStarts, $desk, ($gpu | Select-Object -First 1).Status, ($changed -join '; '))

  # v1.2.2: HDMI audio phantom-endpoint recovery. After a GPU driver swap or warm restart + FLAVA3 replay,
  # HDAUDIO\VEN_1002&DEV_AA01 can report OK while its AudioEndpoint stays CM_PROB_PHANTOM (0 sound devices).
  # If the HDMI codec is OK but no AudioEndpoint is OK, gently restart the codec once so Windows re-enumerates ELD.
  try {
    $hda = @(Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like 'HDAUDIO\FUNC_01&VEN_1002&DEV_AA01*' -and $_.Status -eq 'OK' })
    if ($hda.Count) {
      $epOk = @(Get-PnpDevice -Class AudioEndpoint -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.Status -eq 'OK' })
      if (-not $epOk.Count) {
        & pnputil.exe /restart-device "$($hda[0].InstanceId)" 2>&1 | Out-Null
        L "hdmi-audio: no active AudioEndpoint -> restarted $($hda[0].InstanceId) (exit $LASTEXITCODE)"
      }
    }
  } catch { L "hdmi-audio check: $($_.Exception.Message)" }

  # v1.2.2: post-update verification + reboot-cover lifecycle with strict loop guard (max 1 automatic restart).
  # Verifies all PS5 drivers (GPU, power/fan, Ethernet, Wi-Fi IW620/MediaTek, Bluetooth) and checks whether
  # another restart is still needed (GPU real-mode settings, CM_PROB_NEED_RESTART=14, CONFIGFLAG_REINSTALL=0x20).
  # Stage cap: stage < 2 -> at most ONE automatic restart; stage >= 2 -> ALWAYS clear cover & show desktop (never loops).
  $marker = 'C:\PSWSetup\Update\reboot-pending.txt'
  if (Test-Path $marker) {
    $mk = @{}; foreach ($ln in (Get-Content $marker -ErrorAction SilentlyContinue)) { if ($ln -match '^\s*([^=]+)=(.*)$') { $mk[$Matches[1].Trim()] = $Matches[2].Trim() } }
    $stage = 0; [void][int]::TryParse([string]$mk['stage'], [ref]$stage)
    $deskNow = @(Get-Process explorer -ErrorAction SilentlyContinue).Count -gt 0

    $reasons = New-Object System.Collections.Generic.List[string]
    if ($hotplugChanged) { $reasons.Add('gpu-realmode') }
    $drvReport = New-Object System.Collections.Generic.List[object]
    foreach ($svc in 'bc250kmd', 'ps5pwr', 'ps5gbe', 'ps5wifi', 'mtkwlex', 'mtkwecx', 'ps5btx') {
      $devs = @(Get-CimInstance Win32_PnPEntity -Filter "Service='$svc'" -ErrorAction SilentlyContinue)
      foreach ($dv in $devs) {
        $ver = (Get-PnpDeviceProperty -InstanceId $dv.PNPDeviceID -KeyName DEVPKEY_Device_DriverVersion -ErrorAction SilentlyContinue).Data
        $cf = (Get-ItemProperty "HKLM:\SYSTEM\CurrentControlSet\Enum\$($dv.PNPDeviceID)" -Name ConfigFlags -ErrorAction SilentlyContinue).ConfigFlags
        $drvReport.Add([ordered]@{ service = $svc; status = $dv.Status; code = [int]$dv.ConfigManagerErrorCode; version = [string]$ver })
        if ([int]$dv.ConfigManagerErrorCode -eq 14) { $reasons.Add("${svc}:need-restart") }
        if ($null -ne $cf -and (([int]$cf) -band 0x20) -ne 0) { $reasons.Add("${svc}:reinstall-flag") }
      }
    }
    $drvSummary = ($drvReport | ForEach-Object { "$($_.service)=$($_.status)(c$($_.code),$($_.version))" }) -join ' '
    L "post-update verify (stage=$stage desktop=$deskNow): $drvSummary | reasons=$($reasons -join ',')"

    if ($reasons.Count -gt 0 -and $stage -lt 2 -and $deskNow) {
      Set-Content $marker "phase=applying`r`nstage=2`r`nstep=Finishing driver setup and restarting once more" -Encoding UTF8
      L "reboot-cover: restart needed ($($reasons -join ', ')) -> one automatic restart (stage $stage->2), loop-guarded"
      Start-Process -FilePath "$env:SystemRoot\System32\shutdown.exe" -ArgumentList '/r', '/t', '6', '/c', 'PSWloader finishes driver updates' -WindowStyle Hidden
    } elseif ($deskNow -or $stage -ge 2) {
      try {
        [ordered]@{
          verifiedAt  = (Get-Date).ToString('o')
          stage       = $stage
          needRestart = ($reasons.Count -gt 0)
          reasons     = $reasons.ToArray()
          drivers     = $drvReport.ToArray()
          ok          = (@($drvReport | Where-Object { $_.code -ne 0 }).Count -eq 0)
        } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'C:\PSWSetup\Update\verify-result.json' -Encoding UTF8
      } catch { }
      try {
        $sc = "$env:ProgramFiles\PSWloader\PSWSelfCheck.ps1"
        if (Test-Path -LiteralPath $sc) { & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $sc -ChecksOnly 2>&1 | Out-Null }
      } catch { }
      Remove-Item $marker -Force -ErrorAction SilentlyContinue
      Unregister-ScheduledTask -TaskName 'PSWloader Reboot Cover' -Confirm:$false -ErrorAction SilentlyContinue
      L "reboot-cover: verification complete (stage=$stage) -> marker removed + cover task unregistered (desktop shown)"
    } else {
      L "reboot-cover: waiting for desktop (stage=$stage reasons=$($reasons -join ','))"
    }
  }
} catch { L "ERROR $($_.Exception.Message)"; exit 1 }
