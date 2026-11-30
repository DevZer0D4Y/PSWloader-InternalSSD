# PSWPowerApply.ps1 v1.3.1 (PSWloader v1.3; v1.3.1: the live GPU clock of Performance is 2350 MHz on a PS5 Pro (was 2230); v1.3: ledColor mix + ledMix [blue, white, amber] 0..100 -> Led\Mix (ps5pwr 1.24); v1.2: console LED colour + brightness (ledColor blue|white|amber, ledBrightness 0..100 -> ps5pwr Parameters\Led Color/Brightness - the fallback; the Dashboard writes that user-writable key itself); a request with ledOnly changes nothing else; v1.1: the ThermalManager restart waits until the task has stopped; v1.0 PSWloader v1.2.1): SYSTEM helper invoked by the Dashboard's "Power & Fan" tab.
# Reads a strictly whitelisted request JSON (powerPreset, fanPreset, customCurve) and applies it live:
#   - powerPreset (efficiency|standard|oc): persists via ps5-thermal-manager.ps1 -SetPreset and updates GPU clock immediately
#   - fanPreset (0=Silent, 1=Balanced, 2=Performance, 3=Custom): writes ps5pwr\Parameters\FanPreset (picked up within 1 s)
#   - customCurve (16 ints: 8 temps C + 8 duties %): writes ps5pwr\Parameters\FanCustomCurve (REG_BINARY, safety-clamped)
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
param([string]$RequestFile = 'C:\ProgramData\PSWloader\power-req\request.json')
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath $RequestFile)) { exit 0 }
$req = Get-Content -LiteralPath $RequestFile -Raw -Encoding UTF8 | ConvertFrom-Json
$pwrKey = 'HKLM:\SYSTEM\CurrentControlSet\Services\ps5pwr\Parameters'
$stateOut = 'C:\ProgramData\PSWloader\dashboard\power-state.json'

# 0. Console LED (v1.2): colour + brightness for ps5pwr 1.23+ (it re-reads them within 1 s and keeps the LED that way)
$ledColors = @{ blue = 0; white = 1; amber = 2; ice = 3; mix = 4 }
if ($null -ne $req.ledColor -and $ledColors.ContainsKey([string]$req.ledColor) -and $null -ne $req.ledBrightness -and (Test-Path $pwrKey)) {
  $ledKey = "$pwrKey\Led"; if (-not (Test-Path $ledKey)) { New-Item -Path $ledKey | Out-Null }   # ps5pwr 1.23 makes it user-writable at its next start
  $lm = @($req.ledMix)
  if ($lm.Count -eq 3) { $lm = @($lm | ForEach-Object { [Math]::Max(0, [Math]::Min(100, [int]$_)) }); New-ItemProperty -Path $ledKey -Name 'Mix' -PropertyType DWord -Value ($lm[0] -bor ($lm[1] -shl 8) -bor ($lm[2] -shl 16)) -Force | Out-Null }
  New-ItemProperty -Path $ledKey -Name 'Color' -PropertyType DWord -Value $ledColors[[string]$req.ledColor] -Force | Out-Null
  New-ItemProperty -Path $ledKey -Name 'Brightness' -PropertyType DWord -Value ([Math]::Max(0, [Math]::Min(100, [int]$req.ledBrightness))) -Force | Out-Null
  if ($req.ledOnly) {   # only the LED - profile, fan and the ThermalManager stay as they are
    try { $st = Get-Content -LiteralPath $stateOut -Raw -ErrorAction Stop | ConvertFrom-Json } catch { $st = [pscustomobject]@{} }
    $st | Add-Member -NotePropertyName ledColor -NotePropertyValue ([string]$req.ledColor) -Force
    $st | Add-Member -NotePropertyName ledBrightness -NotePropertyValue ([Math]::Max(0, [Math]::Min(100, [int]$req.ledBrightness))) -Force
    try { Set-Content -LiteralPath $stateOut -Value ($st | ConvertTo-Json -Compress) -Encoding UTF8 } catch { }
    exit 0 }
}

# 1. Custom fan curve (16 bytes: 8x temp_C [40..89], 8x duty_pct [10..100], last point always 100%)
if ($null -ne $req.customCurve -and @($req.customCurve).Count -eq 16) {
  $bytes = New-Object byte[] 16
  $prevT = 40; $prevD = 10
  for ($i = 0; $i -lt 8; $i++) {
    $tc = [Math]::Max($prevT, [Math]::Min(89, [int]$req.customCurve[$i])); $prevT = $tc
    $dc = [Math]::Max($prevD, [Math]::Min(100, [int]$req.customCurve[$i + 8])); $prevD = $dc
    $bytes[$i] = [byte]$tc; $bytes[$i + 8] = [byte]$dc
  }
  $bytes[15] = 100
  if (Test-Path $pwrKey) { New-ItemProperty -Path $pwrKey -Name 'FanCustomCurve' -PropertyType Binary -Value $bytes -Force | Out-Null }
}

# 2. Fan preset (0=Silent, 1=Balanced, 2=Performance, 3=Custom)
$fanApplied = $null
if ($null -ne $req.fanPreset) {
  $fp = [int]$req.fanPreset
  if ($fp -ge 0 -and $fp -le 3 -and (Test-Path $pwrKey)) {
    New-ItemProperty -Path $pwrKey -Name 'FanPreset' -PropertyType DWord -Value $fp -Force | Out-Null
    $fanApplied = $fp
  }
}

# 3. Power preset (efficiency | standard | oc)
$pwrApplied = $null
if ($req.powerPreset -in 'efficiency', 'standard', 'oc') {
  $p = [string]$req.powerPreset
  $tm = 'C:\ps5-work\ps5-thermal-manager.ps1'
  if (Test-Path -LiteralPath $tm) {
    # Save preset to PS5UEFI.CFG + guard file (preserve an explicitly chosen fanPreset: Custom or a different fan preset)
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $tm -SetPreset $p | Out-Null
    if ($null -ne $fanApplied -and (Test-Path $pwrKey)) {
      New-ItemProperty -Path $pwrKey -Name 'FanPreset' -PropertyType DWord -Value $fanApplied -Force | Out-Null
    }
    # Apply GPU clock ceiling immediately so the change is felt live without waiting for reboot
    $drv = 'C:\BC250\drivers\ps5pwr\v1.10\ps5pwr.ps1'
    if (Test-Path -LiteralPath $drv) {
      $pro = $false; try { $pro = @(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Where-Object { $_.PNPDeviceID -match 'DEV_13D[AC]' }).Count -gt 0 } catch { }   # same test as the ThermalManager
      $clk = if ($p -eq 'efficiency') { 1800 } elseif ($pro) { 2350 } else { 2230 }
      try { & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $drv -SetGfxClk $clk | Out-Null } catch { }
    }
    # Restart ThermalManager task so its TargetC / MaxMhz / GuardC adopt the new preset live
    # v1.1: stop the TASK first and wait until it is no longer running - after only killing the process the
    # task still showed "Running" for a moment, Start-ScheduledTask was ignored and the manager stayed off
    try {
      Stop-ScheduledTask -TaskName 'PSW-ThermalManager' -EA SilentlyContinue
      Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" -EA SilentlyContinue |
        Where-Object { $_.CommandLine -match 'ps5-thermal-manager\.ps1' -and $_.CommandLine -notmatch '-SetPreset' } |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force -EA SilentlyContinue }
      for ($i = 0; $i -lt 20 -and (Get-ScheduledTask -TaskName 'PSW-ThermalManager' -EA SilentlyContinue).State -eq 'Running'; $i++) { Start-Sleep -Milliseconds 250 }
      Start-ScheduledTask -TaskName 'PSW-ThermalManager' -EA SilentlyContinue
    } catch { }
  }
  $pwrApplied = $p
}

# Write confirmed state for Dashboard
try {
  $curFan = if (Test-Path $pwrKey) { (Get-ItemProperty $pwrKey -Name 'FanPreset' -EA SilentlyContinue).FanPreset } else { 1 }
  $curBin = if (Test-Path $pwrKey) { (Get-ItemProperty $pwrKey -Name 'FanCustomCurve' -EA SilentlyContinue).FanCustomCurve } else { $null }
  $st = [ordered]@{
    powerPreset  = $(if ($pwrApplied) { $pwrApplied } else { [string]$req.powerPreset })
    fanPreset    = $(if ($null -ne $curFan) { [int]$curFan } else { 1 })
    customCurve  = $(if ($curBin -and $curBin.Length -eq 16) { @($curBin | ForEach-Object { [int]$_ }) } else { $null })
    customTemps  = $(if ($req.customTemps -and @($req.customTemps).Count -ge 2) { @($req.customTemps | ForEach-Object { [int]$_ }) } else { $null })
    customDuties = $(if ($req.customDuties -and @($req.customDuties).Count -ge 2) { @($req.customDuties | ForEach-Object { [int]$_ }) } else { $null })
    ledColor     = $(try { @('blue', 'white', 'amber', 'ice')[[int](Get-ItemProperty "$pwrKey\Led" -Name Color -ErrorAction Stop).Color] } catch { $null })
    ledBrightness = $(try { [int](Get-ItemProperty "$pwrKey\Led" -Name Brightness -ErrorAction Stop).Brightness } catch { $null })
    appliedAt    = (Get-Date).ToString('o')
  }
  $dir = Split-Path -Parent $stateOut; if (-not (Test-Path $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
  Set-Content -LiteralPath $stateOut -Value ($st | ConvertTo-Json -Compress) -Encoding UTF8
} catch { }
