# PSWFix.ps1 v2.1 (PSWloader v1.3; v2.1: HDMI sound repair (hdmiaudio: cause, kill switch, audio services, codec restart); v2.0: rebuilt - every finding is diagnosed first (why it happened), the repair follows the cause,
# every repair is verified, and a report says per finding: problem, cause, what was done, result, next step; ps5pwr is never
# restarted while Windows runs, external tools have time limits, one run at a time; v1.1: driver reinstall forces the PSWloader
# package onto the devices) - Dashboard troubleshooting. Runs as SYSTEM from the task "PSWloader Fix", which every account may
# start (Dashboard: Health > Troubleshoot; the welcome window at the first sign-in runs it silently).
#   1. the findings of the last check (a fresh one when it is older than 3 minutes)
#   2. per finding: diagnose -> repair that fits the cause -> verify. Fix keys from PSWSelfCheck:
#        testsigning      bcdedit testsigning on (restart)
#        driver:<svc>     driver missing / Windows uses another driver: package from the driver store forced onto the device;
#                         a driver from Windows Update in its place -> Windows Update stops replacing device drivers
#        device:<svc>     the device code tells the repair: turned off -> on; service off -> on; signature -> test signing or the
#                         package again; file missing/damaged -> package again; start failed -> GPU state / device restart /
#                         package again; Wi-Fi chip not started -> adapter restart, else a cold start is needed
#        m2filter/usbbot  PSWloader Watch sets it (active after a restart), verified in the registry
#        watchtask        PSWloader Watch on again
#        task:<name>      why it stopped (last result, missing script) -> on and started, verified
#        service:<name>   why it stopped (start type, exit code, missing file) -> started, verified
#        network          adapter turned off -> on; Wi-Fi not connected -> saved networks tried; cable -> says so
#        freespace        temporary files, Windows Update download cache, old crash dumps, hibernation file
#        hdmiaudio        HDMI sound: graphics driver audio start (kill switch / old driver), audio services, codec restart
#        hardware         other console or SSD: the console's VBIOS from the boot ESP, PSWloader Watch, new reference (restart)
#      Findings without a repair (crashes, firmware, restart, ...) get their cause and the next step.
#   3. a second check; a repair counts as done only when that check agrees
# Progress: ProgramData\PSWloader\dashboard\fix-progress.txt ("<pct><TAB><text>", "DONE" at the end); result fix-result.json
# (items: check, problem, cause, action, result fixed|restart|failed|manual, next; actions: the v1.x list for older readers);
# report ProgramData\PSWloader\logs\fix-report.txt (in the support zip), log logs\fix.log.
$ErrorActionPreference = 'Continue'
$Data = "$env:ProgramData\PSWloader"; $Dash = Join-Path $Data 'dashboard'
$Prog = Join-Path $Dash 'fix-progress.txt'; $ResFile = Join-Path $Dash 'fix-result.json'
$Log = Join-Path $Data 'logs\fix.log'; $RepFile = Join-Path $Data 'logs\fix-report.txt'
New-Item -ItemType Directory -Force $Dash, (Split-Path $Log) | Out-Null
function L([string]$m) { try { Add-Content -LiteralPath $Log -Value ('{0:yyyy-MM-dd HH:mm:ss} {1}' -f (Get-Date), $m) -Encoding UTF8 } catch { } }
function P([int]$Pct, [string]$Text) { try { Add-Content -LiteralPath $Prog -Value "$Pct`t$Text" -Encoding UTF8 } catch { }; L "$Pct% $Text" }

# one run at a time (the Dashboard and the welcome window both start the task)
$Mutex = New-Object System.Threading.Mutex($false, 'Global\PSWloaderFix')
try { $own = $Mutex.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $own = $true }
if (-not $own) { L 'already running - this start ends'; exit 0 }
Set-Content -LiteralPath $Prog -Value '' -Encoding UTF8

$SelfCheck = @("$PSScriptRoot\PSWSelfCheck.ps1") | Where-Object { Test-Path $_ } | Select-Object -First 1   # only next to this script (C:\Program Files\PSWloader, administrators write)
$ChecksFile = Join-Path $Dash 'checks.json'
function Invoke-Check {
  if ($SelfCheck) { $r = Invoke-Tool 'powershell.exe' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $SelfCheck, '-ChecksOnly') 300; if ($r.TimedOut) { L 'check: time limit reached' } }
  try { Get-Content $ChecksFile -Raw | ConvertFrom-Json } catch { $null } }
$Inf = @{ bc250kmd = 'ps5gpu.inf'; ps5pwr = 'ps5pwr.inf'; ps5gbe = 'ps5gbe.inf'; ps5wifi = 'ps5wifi.inf'; mtkwlex = 'mtkwl6ex.inf'; mtkwecx = 'mtkwecx.inf'; ps5btx = 'ps5btx.inf' }
$DevName = @{ bc250kmd = 'graphics'; ps5pwr = 'power and fan'; ps5gbe = 'Ethernet'; ps5wifi = 'Wi-Fi'; mtkwlex = 'Wi-Fi'; mtkwecx = 'Wi-Fi'; ps5btx = 'Bluetooth' }
$NextZip = 'Create a support zip (Tools) and open an issue on GitHub.'
$NextUpdater = 'Run the PSWloader updater (Updates page), then troubleshoot again.'
$NextRestart = 'Restart Windows.'
$NextCold = 'Shut the console down completely (Start > Power > Shut down), switch it on, and start PSWloader again from GameOS.'
$Items = New-Object System.Collections.Generic.List[object]; $restart = $false
try { Add-Type -Namespace PswFixNative -Name PswNewDev -MemberDefinition '[DllImport("newdev.dll", SetLastError = true, CharSet = CharSet.Unicode)] public static extern bool UpdateDriverForPlugAndPlayDevicesW(System.IntPtr hwnd, string hardwareId, string infPath, uint flags, out bool reboot);' -ErrorAction Stop } catch { }

# ---------------------------------------------------------------- helpers
function New-FixResult([string]$Cause, [string]$Action, [string]$Result, [string]$Next = '') { @{ cause = $Cause; action = $Action; result = $Result; next = $Next } }
function Invoke-Tool([string]$Exe, [string[]]$ArgList, [int]$Sec = 120) {   # external tool with a time limit; output and exit code
  $o = [IO.Path]::GetTempFileName(); $e = [IO.Path]::GetTempFileName()
  try {
    $q = @($ArgList | ForEach-Object { if ($_ -match '[\s"]') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ } }) -join ' '
    $p = Start-Process -FilePath $Exe -ArgumentList $q -NoNewWindow -PassThru -RedirectStandardOutput $o -RedirectStandardError $e
    $done = $p.WaitForExit($Sec * 1000)
    if (-not $done) { try { $p.Kill() } catch { }; L "$Exe $q -> time limit ($Sec s)" }
    $out = ((Get-Content -LiteralPath $o -ErrorAction SilentlyContinue) + (Get-Content -LiteralPath $e -ErrorAction SilentlyContinue)) -join ' '
    $code = if ($done) { $p.ExitCode } else { -1 }
    L "$Exe $q -> exit $code $(if ($out.Length -gt 300) { $out.Substring(0, 300) } else { $out })"
    @{ Code = $code; Out = $out; TimedOut = -not $done }
  } finally { Remove-Item -LiteralPath $o, $e -Force -ErrorAction SilentlyContinue } }
function Hex([object]$v) { if ($null -eq $v) { return '' }; '0x{0:X}' -f ([BitConverter]::ToUInt32([BitConverter]::GetBytes([int64]$v), 0)) }
function Get-SvcDevices([string]$Svc) { @(Get-CimInstance Win32_PnPEntity -Filter "Service='$Svc'" -ErrorAction SilentlyContinue) }
function Get-DevProp([string]$Id, [string]$Key) { try { (Get-PnpDeviceProperty -InstanceId $Id -KeyName $Key -ErrorAction Stop).Data } catch { $null } }
function Wait-Devices([string]$Svc, [int]$Sec) {   # until every device of the service works, at most $Sec seconds; -> the devices with a problem
  $t0 = Get-Date
  do { Start-Sleep -Seconds 2; $bad = @(Get-SvcDevices $Svc | Where-Object { $_.ConfigManagerErrorCode -ne 0 }); $any = (Get-SvcDevices $Svc).Count
  } while (($bad.Count -or -not $any) -and ((Get-Date) - $t0).TotalSeconds -lt $Sec)
  , $bad }
function Get-SecureBoot { try { [bool](Confirm-SecureBootUEFI -ErrorAction Stop) } catch { $false } }
function Get-TestSigning { ((& bcdedit.exe /enum '{current}' 2>$null | Select-String -Pattern 'testsigning') -join ' ') -match 'Yes' }
function Enable-TestSigning {
  $out = (& bcdedit.exe /set '{current}' testsigning on 2>&1) -join ' '
  L "bcdedit: $out"
  Get-TestSigning }

# Windows device codes (Device Manager) and the NTSTATUS a failed start leaves - in words for the report
$CodeText = @{ 1 = 'the device is not set up'; 3 = 'the driver is damaged or Windows ran out of memory'; 10 = 'the device could not start'
  12 = 'the device found no free resources'; 14 = 'the device waits for a restart'; 18 = 'the driver has to be installed again'
  19 = 'its registry settings are damaged'; 21 = 'Windows is removing the device'; 22 = 'the device is turned off in Device Manager'
  24 = 'the device is not present'; 28 = 'no driver is installed'; 31 = 'the driver could not be loaded'; 32 = 'the driver service is turned off'
  37 = 'the driver failed while it started'; 39 = 'the driver file is missing or damaged'; 40 = 'the driver service entry is missing'
  43 = 'the driver stopped the device after an error'; 45 = 'the device is not connected'; 47 = 'the device was prepared for removal'
  48 = 'Windows blocks this driver'; 52 = 'Windows does not accept the driver signature' }
$StatusText = @{ '0xC0000182' = 'configuration error'; '0xC0000428' = 'invalid signature'; '0xC0000603' = 'signature not allowed by the policy'
  '0xC000009A' = 'out of resources'; '0xC0000017' = 'out of memory'; '0xC0000034' = 'file not found'; '0xC00000BB' = 'not supported'
  '0xC000000E' = 'no such device'; '0xC00002B6' = 'device removed'; '0xC0000001' = 'general failure'; '0xC00000E5' = 'internal driver error' }
function Get-CodeCause($Dev) {
  $code = [int]$Dev.ConfigManagerErrorCode
  $st = Hex (Get-DevProp $Dev.PNPDeviceID 'DEVPKEY_Device_ProblemStatus')
  $t = if ($CodeText.ContainsKey($code)) { $CodeText[$code] } else { "Windows reports code $code" }
  $s = if ($st -and $st -ne '0x0') { " (status $st$(if ($StatusText.ContainsKey($st)) { ', ' + $StatusText[$st] }))" } else { '' }
  @{ Code = $code; Status = $st; Text = "$t$s" } }

# driver package in the Windows driver store (only administrators write there) and the hardware it is made for
function Get-StorePackage([string]$Svc) {
  $name = $Inf[$Svc]; if (-not $name) { return $null }
  # several versions can sit in the store (updates, test builds): the highest DriverVer, then the newest
  $ver = { param($f) $m = Select-String -LiteralPath $f.FullName -Pattern '^\s*DriverVer\s*=\s*[^,]+,\s*([0-9.]+)' -ErrorAction SilentlyContinue | Select-Object -First 1
           try { [version]$m.Matches[0].Groups[1].Value } catch { [version]'0.0' } }
  $store = @(Get-ChildItem "$env:SystemRoot\System32\DriverStore\FileRepository\$($name -replace '\.inf$', '').inf_*\$name" -ErrorAction SilentlyContinue | Sort-Object @{ e = { & $ver $_ }; Descending = $true }, @{ e = { $_.Directory.LastWriteTime }; Descending = $true })
  if ($store.Count) { $store[0].FullName } else { $null } }
function Get-PackageIds([string]$InfPath) {
  @([regex]::Matches((Get-Content -LiteralPath $InfPath -Raw), '(?i)(PCI\\VEN_[0-9A-F]{4}&DEV_[0-9A-F]{4}(&SUBSYS_[0-9A-F]{8})?(&REV_[0-9A-F]{2})?|USB\\VID_[0-9A-F]{4}&PID_[0-9A-F]{4}(&MI_[0-9A-F]{2})?)') | ForEach-Object { $_.Value.ToUpper() } | Sort-Object -Unique) }
function Get-ForeignDevices([string]$Svc, [string]$InfPath) {   # the hardware of this package with another driver, no driver, or a problem
  if (-not $InfPath) { return @() }
  $ids = Get-PackageIds $InfPath
  @(foreach ($dev in @(Get-CimInstance Win32_PnPEntity -ErrorAction SilentlyContinue | Where-Object { $_.PNPDeviceID -match '^(PCI|USB)\\' })) {
    $hit = @(@($dev.HardwareID | ForEach-Object { "$_".ToUpper() }) | Where-Object { $ids -contains $_ }) | Select-Object -First 1
    if ($hit -and $dev.Service -ne $Svc) { [pscustomobject]@{ Dev = $dev; Id = $hit } } }) }
# the package again: pnputil from the store, then forced onto every device of it that has another driver or a problem
# (UpdateDriverForPlugAndPlayDevices, INSTALLFLAG_FORCE - a driver from Windows Update ranks higher and pnputil keeps it)
function Install-Package([string]$Svc) {
  $src = Get-StorePackage $Svc
  if (-not $src) { return @{ Ok = $false; Restart = $false; Text = 'the driver package is not in the Windows driver store' } }
  # v1.2: ps5pwr is never reinstalled or restarted while Windows runs - a stop of 104D:9107 reset the USB boot
  # disk and ended in BUGCODE_USB3_DRIVER. Its service is pointed at the newest package; it loads at the next start.
  if ($Svc -eq 'ps5pwr' -and (Get-SvcDevices 'ps5pwr').Count) {
    $img = '\SystemRoot\System32\DriverStore\FileRepository\' + (Split-Path -Leaf (Split-Path -Parent $src)) + '\ps5pwr.sys'
    Set-ItemProperty -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Services\ps5pwr' -Name ImagePath -Value $img -Type ExpandString
    return @{ Ok = $true; Restart = $true; Text = 'the power driver loads its installed package at the next start (it is never reinstalled while Windows runs)' } }
  $r = Invoke-Tool 'pnputil.exe' @('/add-driver', $src, '/install') 180
  $ok = (-not $r.TimedOut) -and ($r.Code -eq 0 -or $r.Code -eq 3010 -or $r.Out -match '(?i)up to date|already')
  $rb = ($r.Code -eq 3010); $txt = @("driver package installed again$(if (-not $ok) { " - pnputil failed (exit $($r.Code))" })")
  foreach ($f in Get-ForeignDevices $Svc $src) {
    $was = if ($f.Dev.Service) { "driver $($f.Dev.Service)" } else { 'no driver' }
    $b = $false; $ret = [PswFixNative.PswNewDev]::UpdateDriverForPlugAndPlayDevicesW([IntPtr]::Zero, $f.Id, $src, 1, [ref]$b)
    if ($ret) { $rb = $true; $txt += "PSWloader driver put on the device (it had $was)" }
    else { $ok = $false; $txt += "the PSWloader driver could not be put on the device (it has $was, error $([Runtime.InteropServices.Marshal]::GetLastWin32Error()))" } }
  @{ Ok = $ok; Restart = $rb; Text = ($txt -join '; ') } }
function Set-NoWindowsUpdateDrivers {   # Windows Update stops replacing device drivers (both switches: policy + "device installation settings")
  $pk = 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\WindowsUpdate'; $dk = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\DriverSearching'
  foreach ($k in $pk, $dk) { if (-not (Test-Path $k)) { New-Item -Path $k | Out-Null } }   # never New-Item -Force on an existing key: it empties it
  Set-ItemProperty -LiteralPath $pk -Name ExcludeWUDriversInQualityUpdate -Value 1 -Type DWord
  Set-ItemProperty -LiteralPath $dk -Name SearchOrderConfig -Value 0 -Type DWord }
function Restart-Devices([string]$Svc) {
  if ($Svc -eq 'ps5pwr') { return $false }   # never while Windows runs (see Install-Package)
  foreach ($dev in Get-SvcDevices $Svc) { [void](Invoke-Tool 'pnputil.exe' @('/restart-device', $dev.PNPDeviceID) 90) }
  $true }
function Invoke-Watch {   # PSWloader Watch once, until it ended (at most 90 s) -> $null or why it could not run
  $t = Get-ScheduledTask -TaskName 'PSWloader Watch' -ErrorAction SilentlyContinue
  if (-not $t) { return 'the task PSWloader Watch is missing' }
  if ($t.State -eq 'Disabled') { Enable-ScheduledTask -TaskName 'PSWloader Watch' -ErrorAction SilentlyContinue | Out-Null }
  try { Start-ScheduledTask -TaskName 'PSWloader Watch' -ErrorAction Stop } catch { return "PSWloader Watch did not start ($($_.Exception.Message))" }
  $t0 = Get-Date; Start-Sleep -Seconds 3
  while ((Get-ScheduledTask -TaskName 'PSWloader Watch').State -eq 'Running' -and ((Get-Date) - $t0).TotalSeconds -lt 90) { Start-Sleep -Seconds 2 }
  $res = [int64](Get-ScheduledTask -TaskName 'PSWloader Watch' | Get-ScheduledTaskInfo).LastTaskResult
  if ($res -ne 0 -and $res -ne 0x41301) { return "PSWloader Watch ended with error $(Hex $res)" }
  $null }
$TaskResText = @{ '0x1' = 'its script stopped with an error'; '0x2' = 'a file it needs is missing'; '0x41303' = 'it has not run since it was set up'
  '0x41306' = 'it was ended (Task Manager, a cleanup tool or a crash of PowerShell)'; '0x800710E0' = 'Windows refused to start it'
  '0x80070002' = 'its program file is missing'; '0x80070005' = 'access was denied'; '0xC000013A' = 'it was ended when Windows shut down'
  '0x40010004' = 'it was ended from outside'; '0xFFFD0000' = 'PowerShell could not find its script'; '0x8004131F' = 'it was already running' }

# ---------------------------------------------------------------- repairs (one per fix key; each returns R cause action result next)
function Fix-Device([string]$Svc, $c, [bool]$Missing) {
  $what = if ($DevName.ContainsKey($Svc)) { $DevName[$Svc] } else { $Svc }
  $pkg = Get-StorePackage $Svc
  $foreign = @(Get-ForeignDevices $Svc $pkg)
  $devs = Get-SvcDevices $Svc
  # 1. the hardware runs with another driver or none
  if ($foreign.Count -and -not $devs.Count) {
    $f = $foreign[0].Dev
    $drv = if ($f.Service) { $f.Service } else { '' }
    $inf = [string](Get-DevProp $f.PNPDeviceID 'DEVPKEY_Device_DriverInfPath'); $prov = [string](Get-DevProp $f.PNPDeviceID 'DEVPKEY_Device_DriverProvider')
    $fromWu = $drv -and $inf -match '^oem\d+\.inf$'
    $cause = if (-not $drv) { "the $what hardware has no driver ($($f.Name))" }
             elseif ($drv -eq 'BasicDisplay') { 'Windows uses its basic display driver instead of the PS5 graphics driver - the PS5 driver was not bound to the GPU at the last start' }
             elseif ($fromWu) { "Windows Update put another driver on the $what hardware ($drv from $prov), it ranks higher than the PSWloader driver" }
             else { "the $what hardware uses the Windows driver $drv instead of the PSWloader driver" }
    if (-not $pkg) { return New-FixResult "$cause, and the PSWloader driver package is not on this Windows" 'nothing changed' 'manual' $NextUpdater }
    $r = Install-Package $Svc; $act = $r.Text
    if ($fromWu) { Set-NoWindowsUpdateDrivers; $act += '; Windows Update no longer replaces device drivers' }
    if (-not $r.Ok) { return New-FixResult $cause $act 'failed' $NextZip }
    $now = Get-SvcDevices $Svc
    if ($now.Count -and -not @($now | Where-Object { $_.ConfigManagerErrorCode -ne 0 }).Count -and -not $r.Restart) { return New-FixResult $cause $act 'fixed' }
    return New-FixResult $cause $act 'restart' $NextRestart }
  # 2. not visible at all
  if (-not $devs.Count) {
    if (-not $pkg) { return New-FixResult "the PSWloader $what driver is not installed and its package is not on this Windows" 'nothing changed' 'manual' $NextUpdater }
    return New-FixResult "Windows does not see the $what hardware - the console did not report it at this start (Windows not started through PSWloader, or the hardware is switched off in the firmware)" 'nothing changed' 'manual' 'Start Windows through PSWloader from GameOS; if it stays missing, create a support zip (Tools).' }
  $bad = @($devs | Where-Object { $_.ConfigManagerErrorCode -ne 0 })
  # 3. the Wi-Fi chip: the device looks fine, but the chip did not start or finds no networks
  if (-not $bad.Count -and $Svc -eq 'ps5wifi') { return Fix-WifiChip }
  if (-not $bad.Count) { return New-FixResult 'the problem is gone - it was temporary' 'nothing needed' 'fixed' }
  $cc = Get-CodeCause $bad[0]; $cause = "the $what device: $($cc.Text)"
  if ($Svc -eq 'ps5pwr') {   # never restarted or reinstalled while Windows runs
    $r = Install-Package $Svc; return New-FixResult $cause $r.Text $(if ($r.Ok) { 'restart' } else { 'failed' }) $(if ($r.Ok) { $NextRestart } else { $NextUpdater }) }
  switch ($cc.Code) {
    22 { [void](Invoke-Tool 'pnputil.exe' @('/enable-device', $bad[0].PNPDeviceID) 60); $left = Wait-Devices $Svc 20
         return New-FixResult $cause 'device turned on again' $(if ($left.Count) { 'failed' } else { 'fixed' }) $(if ($left.Count) { $NextRestart }) }
    32 { $k = "HKLM:\SYSTEM\CurrentControlSet\Services\$Svc"; $was = (Get-ItemProperty $k -Name Start -ErrorAction SilentlyContinue).Start
         Set-ItemProperty $k -Name Start -Value 3 -Type DWord; [void](Restart-Devices $Svc); $left = Wait-Devices $Svc 20
         return New-FixResult "$cause (start type was $was)" 'driver service set back to start with its device, device restarted' $(if ($left.Count) { 'restart' } else { 'fixed' }) $(if ($left.Count) { $NextRestart }) }
    { $_ -in 14, 21, 47 } { return New-FixResult $cause 'nothing to do while Windows runs' 'restart' $NextRestart }
  }
  # signature refused: test signing (v1.2) or the signed package again (v1.3, Secure Boot + CKS)
  if ($cc.Code -eq 52 -or $cc.Status -in '0xC0000428', '0xC0000603') {
    $sb = Get-SecureBoot
    if (-not $sb -and -not (Get-TestSigning)) {
      $on = Enable-TestSigning
      return New-FixResult "$cause - test signing is off, so Windows refuses the PS5 drivers" $(if ($on) { 'test signing turned on' } else { 'test signing could not be turned on' }) $(if ($on) { 'restart' } else { 'failed' }) $(if ($on) { $NextRestart } else { $NextZip }) }
    $r = Install-Package $Svc
    return New-FixResult "$cause - the driver file does not match its signed catalog$(if ($sb) { ' (Secure Boot is on, only drivers signed for PSWloader v1.3 load)' })" $r.Text $(if ($r.Ok) { 'restart' } else { 'failed' }) $(if ($r.Ok) { $NextRestart } else { $NextUpdater }) }
  # file missing or damaged, registry entries damaged
  if ($cc.Code -in 3, 18, 19, 31, 39, 40 -or $cc.Status -eq '0xC0000034') {
    $ip = [string](Get-ItemProperty "HKLM:\SYSTEM\CurrentControlSet\Services\$Svc" -Name ImagePath -ErrorAction SilentlyContinue).ImagePath
    $file = $ip -replace '^\\SystemRoot', $env:SystemRoot -replace '^System32', "$env:SystemRoot\System32" -replace '^\\\?\?\\', ''
    if ($ip -and -not (Test-Path -LiteralPath $file)) { $cause += " - the driver file $(Split-Path -Leaf $file) is missing" }
    $r = Install-Package $Svc
    if (-not $r.Ok) { return New-FixResult $cause $r.Text 'failed' $NextUpdater }
    [void](Restart-Devices $Svc); $left = Wait-Devices $Svc 20
    return New-FixResult $cause "$($r.Text); device restarted" $(if ($left.Count -or $r.Restart) { 'restart' } else { 'fixed' }) $(if ($left.Count -or $r.Restart) { $NextRestart }) }
  # start failed: the GPU state first (v1.1), then a device restart, then the package again
  if ($Svc -eq 'bc250kmd') { $g = Repair-GpuState; if ($g) { return $g } }
  [void](Restart-Devices $Svc); $left = Wait-Devices $Svc 25
  if (-not $left.Count) { return New-FixResult $cause 'device restarted - it works again' 'fixed' }
  $c2 = Get-CodeCause $left[0]
  $r = Install-Package $Svc
  if (-not $r.Ok) { return New-FixResult $cause "device restarted (still: $($c2.Text)); $($r.Text)" 'failed' $NextZip }
  [void](Restart-Devices $Svc); $left = Wait-Devices $Svc 25
  if (-not $left.Count -and -not $r.Restart) { return New-FixResult $cause "device restarted, $($r.Text) - it works again" 'fixed' }
  New-FixResult $cause "device restarted (still: $($c2.Text)); $($r.Text)" 'restart' "$NextRestart If it stays, $($NextZip.Substring(0,1).ToLower())$($NextZip.Substring(1))" }

# v1.1: the GPU driver creates its state at its first start only while Parameters holds no values besides
# DefaultsV2 - with the 1230 INF's hotplug values it failed on every fresh install (code 37, 0xC0000182). Values out,
# device restarted, state created, values back (they are read at the next driver start).
function Repair-GpuState {
  $p = 'HKLM:\SYSTEM\CurrentControlSet\Services\bc250kmd\Parameters'; $st = 'HKLM:\SYSTEM\CurrentControlSet\Services\bc250kmd\SharedState\StateV2'
  if ((Test-Path $st) -or -not (Test-Path $p)) { return $null }
  $vals = @((Get-Item $p).Property); if (-not $vals.Count) { return $null }
  $cause = 'the graphics driver could not create its state at its first start - its settings were already filled in by the installation'
  $keep = @{}; foreach ($v in $vals) { $keep[$v] = (Get-ItemProperty $p -Name $v).$v }
  try {
    foreach ($v in $vals) { Remove-ItemProperty $p -Name $v }
    [void](Restart-Devices 'bc250kmd'); $left = Wait-Devices 'bc250kmd' 20
  } finally { foreach ($k in $keep.Keys) { New-ItemProperty $p -Name $k -Value $keep[$k] -PropertyType DWord -Force | Out-Null } }
  if ((Test-Path $st) -and -not $left.Count) { return New-FixResult $cause 'settings moved aside, device restarted, state created, settings put back' 'restart' 'Restart Windows so the graphics driver reads its settings again.' }
  New-FixResult $cause "settings moved aside and the device restarted, but the state is $(if (Test-Path $st) { 'there and the device still reports a problem' } else { 'still missing' }); settings put back" 'failed' $NextZip }

function Fix-WifiChip {   # ps5wifi records how far the chip start got (Stage 10 = ready), firmware hangs and scans
  $k = 'HKLM:\SYSTEM\CurrentControlSet\Services\ps5wifi\Parameters'; $w = Get-ItemProperty $k -ErrorAction SilentlyContinue
  if (-not $w) { return New-FixResult 'the Wi-Fi driver has not written its state yet' 'nothing changed' 'manual' $NextRestart }
  $stage = if ($null -ne $w.Stage) { [int]$w.Stage } else { 10 }
  if ($stage -ne 10) {
    $warm = ($stage -eq 5 -and [int]$w.LastErr -eq 0x2003)
    $cause = "the Wi-Fi chip did not start (step $stage of 10, code $(Hex $w.LastErr))" + $(if ($warm) { ' - its firmware was still running from before the last restart; only a full power-off resets it' } else { '' })
    [void](Restart-Devices 'ps5wifi'); Start-Sleep -Seconds 15
    $now = [int](Get-ItemProperty $k -ErrorAction SilentlyContinue).Stage
    if ($now -eq 10) { return New-FixResult $cause 'Wi-Fi adapter restarted - the chip started' 'fixed' }
    return New-FixResult $cause "Wi-Fi adapter restarted - the chip still stops at step $now" 'manual' $NextCold }
  if ([int]$w.FwHung -gt 0) {
    $cause = "the Wi-Fi firmware stopped answering ($([int]$w.FwHung) time$(if ([int]$w.FwHung -gt 1) { 's' }) since the start)"
    [void](Restart-Devices 'ps5wifi'); Start-Sleep -Seconds 15
    $w2 = Get-ItemProperty $k -ErrorAction SilentlyContinue
    if ([int]$w2.Stage -eq 10 -and [int]$w2.FwHung -eq 0) { return New-FixResult $cause 'Wi-Fi adapter restarted - the firmware answers again' 'fixed' }
    return New-FixResult $cause 'Wi-Fi adapter restarted - the firmware still does not answer' 'manual' $NextCold }
  if ([int]$w.ScanCount -ge 10 -and [int]$w.BssCount -eq 0) {
    $ad = Get-NetAdapter -ErrorAction SilentlyContinue | Where-Object { [int]$_.NdisPhysicalMedium -eq 9 } | Select-Object -First 1
    $cause = "the Wi-Fi chip runs but found no network in $([int]$w.ScanCount) scans"
    if ($ad -and $ad.Status -eq 'Disabled') { Enable-NetAdapter -Name $ad.Name -Confirm:$false -ErrorAction SilentlyContinue; $cause += ' (the adapter was turned off)' }
    [void](Restart-Devices 'ps5wifi'); Start-Sleep -Seconds 20
    $w2 = Get-ItemProperty $k -ErrorAction SilentlyContinue
    if ([int]$w2.BssCount -gt 0) { return New-FixResult $cause "Wi-Fi adapter restarted - $([int]$w2.BssCount) networks found" 'fixed' }
    return New-FixResult $cause 'Wi-Fi adapter restarted - still no network found' 'manual' "Check that the router is on and near the console. If phones see it, $($NextCold.Substring(0,1).ToLower())$($NextCold.Substring(1))" }
  New-FixResult 'the Wi-Fi chip works now' 'nothing needed' 'fixed' }

function Fix-Task([string]$Name) {
  if ($Name -notmatch '^PSW[\w -]+$') { return New-FixResult "not a PSWloader task: $Name" 'nothing changed' 'manual' $NextZip }
  $tk = Get-ScheduledTask -TaskName $Name -ErrorAction SilentlyContinue
  if (-not $tk) { return New-FixResult "the task $Name is missing" 'nothing changed' 'manual' $NextUpdater }
  $ti = $tk | Get-ScheduledTaskInfo -ErrorAction SilentlyContinue; $res = Hex ([int64]$ti.LastTaskResult)
  # the program or script the task starts must exist
  $a = @($tk.Actions)[0]; $file = [string]$a.Execute
  if ([string]$a.Arguments -match '-File\s+"?([^"]+?\.ps1)') { $file = $Matches[1] }
  $file = [Environment]::ExpandEnvironmentVariables($file)
  if ($file -match '^[A-Za-z]:\\' -and -not (Test-Path -LiteralPath $file)) { return New-FixResult "the task $Name starts $file, which is missing" 'nothing changed' 'manual' $NextUpdater }
  $cause = if ($tk.State -eq 'Disabled') { "the task $Name was turned off (by a user or a cleanup tool)" }
           elseif ($TaskResText.ContainsKey($res)) { "the task $Name stopped - $($TaskResText[$res]) (result $res)" }
           else { "the task $Name stopped with error $res" }
  if ($ti.LastRunTime -and $ti.LastRunTime.Year -gt 2000) { $cause += ", last start $($ti.LastRunTime.ToString('yyyy-MM-dd HH:mm'))" }
  try { Enable-ScheduledTask -TaskName $Name -ErrorAction Stop | Out-Null; Start-ScheduledTask -TaskName $Name -ErrorAction Stop }
  catch { return New-FixResult $cause "the task could not be started ($($_.Exception.Message))" 'failed' $NextZip }
  Start-Sleep -Seconds 10
  $tk = Get-ScheduledTask -TaskName $Name; $r2 = [int64]($tk | Get-ScheduledTaskInfo).LastTaskResult
  if ($tk.State -eq 'Running' -or $r2 -eq 0) { return New-FixResult $cause "turned on and started - $(if ($tk.State -eq 'Running') { 'it runs' } else { 'it ended without an error' })" 'fixed' }
  New-FixResult $cause "turned on and started, but it stopped again ($(Hex $r2)$(if ($TaskResText.ContainsKey((Hex $r2))) { ', ' + $TaskResText[(Hex $r2)] }))" 'failed' $NextZip }

$SvcExitText = @{ 2 = 'its file is missing'; 5 = 'access was denied'; 31 = 'its device does not work'; 577 = 'Windows does not accept its signature'
  1053 = 'it did not answer in time'; 1058 = 'it is turned off'; 1067 = 'its process ended unexpectedly'; 1068 = 'a service it needs did not start'
  1275 = 'Windows blocks this driver'; 1077 = 'it has not been started since the last start' }
function Fix-Service([string]$Name) {
  if ($Name -notmatch '^(psw|ps5|bc250)[\w-]*$') { return New-FixResult "not a PSWloader service: $Name" 'nothing changed' 'manual' $NextZip }
  $s = Get-CimInstance Win32_Service -Filter "Name='$Name'" -ErrorAction SilentlyContinue
  if (-not $s) { return New-FixResult "the service $Name is missing" 'nothing changed' 'manual' $NextUpdater }
  $ex = [int]$s.ExitCode; if ($ex -eq 1066) { $ex = [int]$s.ServiceSpecificExitCode }
  $cause = "the service $Name is $($s.State.ToLower())$(if ($ex -and $SvcExitText.ContainsKey($ex)) { ' - ' + $SvcExitText[$ex] } elseif ($ex) { " (exit code $ex)" })"
  $file = ([string]$s.PathName -replace '^"([^"]+)".*$', '$1' -replace '^(\S+\.exe)\s.*$', '$1')
  if ($file -match '^[A-Za-z]:\\' -and -not (Test-Path -LiteralPath $file)) { return New-FixResult "$cause - its file $file is missing" 'nothing changed' 'manual' $NextUpdater }
  if ($s.StartMode -eq 'Disabled') { Set-Service -Name $Name -StartupType Automatic -ErrorAction SilentlyContinue; $cause += ' (it was turned off)' }
  foreach ($dep in @(Get-Service -Name $Name -RequiredServices -ErrorAction SilentlyContinue | Where-Object { $_.Status -ne 'Running' })) {
    try { Start-Service -Name $dep.Name -ErrorAction Stop } catch { return New-FixResult "$cause - it needs $($dep.Name), which does not start" "could not start $($dep.Name): $($_.Exception.Message)" 'failed' $NextZip } }
  try { Start-Service -Name $Name -ErrorAction Stop } catch { }
  Start-Sleep -Seconds 4; $st = (Get-Service -Name $Name).Status
  if ($st -eq 'Running') { return New-FixResult $cause 'service started - it runs' 'fixed' }
  $s2 = Get-CimInstance Win32_Service -Filter "Name='$Name'"; $ex2 = [int]$s2.ExitCode
  New-FixResult $cause "service started, but it is $("$st".ToLower()) again$(if ($ex2 -and $SvcExitText.ContainsKey($ex2)) { ' - ' + $SvcExitText[$ex2] } elseif ($ex2) { " (exit code $ex2)" })" 'failed' $NextZip }

function Fix-Network {
  $ads = @(Get-NetAdapter -Physical -ErrorAction SilentlyContinue | Where-Object { [int]$_.NdisPhysicalMedium -in 9, 14 })
  if (-not $ads.Count) { return New-FixResult 'there is no Ethernet or Wi-Fi adapter - their drivers do not run' 'nothing changed (the driver findings cover it)' 'manual' $NextRestart }
  $acts = @()
  foreach ($a in @($ads | Where-Object { $_.Status -eq 'Disabled' })) { Enable-NetAdapter -Name $a.Name -Confirm:$false -ErrorAction SilentlyContinue; $acts += "$($a.Name) turned on" }
  if ($acts.Count) { Start-Sleep -Seconds 12; if (@(Get-NetAdapter -Physical -ErrorAction SilentlyContinue | Where-Object { $_.Status -eq 'Up' }).Count) { return New-FixResult 'the network adapter was turned off' ($acts -join ', ') 'fixed' } }
  $eth = $ads | Where-Object { [int]$_.NdisPhysicalMedium -eq 14 } | Select-Object -First 1
  $wifi = $ads | Where-Object { [int]$_.NdisPhysicalMedium -eq 9 -and $_.Status -ne 'Disabled' } | Select-Object -First 1
  if ($wifi) {   # saved Wi-Fi networks (profiles of all accounts), newest first
    $prof = @(Get-ChildItem "$env:ProgramData\Microsoft\Wlansvc\Profiles\Interfaces\*\*.xml" -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending |
              ForEach-Object { try { ([xml](Get-Content -LiteralPath $_.FullName -Raw)).WLANProfile.name } catch { } } | Where-Object { $_ } | Select-Object -Unique -First 3)
    if (-not $prof.Count) { return New-FixResult "not connected - Ethernet $(if ($eth) { 'has no cable' } else { 'is missing' }) and no Wi-Fi network is saved" ($(if ($acts.Count) { $acts -join ', ' } else { 'nothing changed' })) 'manual' 'Plug in a network cable, or connect to your Wi-Fi once (taskbar > network icon).' }
    foreach ($pn in $prof) {
      [void](Invoke-Tool 'netsh.exe' @('wlan', 'connect', "name=$pn", "interface=$($wifi.Name)") 30)
      for ($i = 0; $i -lt 10; $i++) { Start-Sleep -Seconds 2; if ((Get-NetAdapter -Name $wifi.Name -ErrorAction SilentlyContinue).Status -eq 'Up') { break } }
      if ((Get-NetAdapter -Name $wifi.Name -ErrorAction SilentlyContinue).Status -eq 'Up') { return New-FixResult 'the Wi-Fi was not connected to a network' (($acts + "connected to the saved network '$pn'") -join ', ') 'fixed' } }
    $wp = Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\ps5wifi\Parameters' -ErrorAction SilentlyContinue
    $seen = if ($wp -and $null -ne $wp.BssCount) { " (the Wi-Fi chip sees $([int]$wp.BssCount) networks)" } else { '' }
    return New-FixResult "not connected - the saved Wi-Fi networks ($($prof -join ', ')) did not connect$seen" (($acts + 'tried each saved network') -join ', ') 'manual' 'Check the Wi-Fi password and that the router is in range, or plug in a network cable.' }
  if ($eth -and [int]$eth.MediaConnectState -ne 1) { return New-FixResult 'not connected - no network cable is plugged into the console, or the other end is switched off' ($(if ($acts.Count) { $acts -join ', ' } else { 'nothing changed' })) 'manual' 'Plug in a network cable, or use Wi-Fi.' }
  New-FixResult 'not connected - the adapters are on but get no connection' ($(if ($acts.Count) { $acts -join ', ' } else { 'nothing changed' })) 'manual' $NextZip }

function Get-FolderBytes([string]$Path, [int]$OlderDays = 0) {
  $lim = (Get-Date).AddDays(-$OlderDays)
  [double](@(Get-ChildItem -LiteralPath $Path -Recurse -Force -File -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -lt $lim }) | Measure-Object Length -Sum).Sum }
function Fix-FreeSpace {
  $free0 = [double](Get-PSDrive C).Free; $acts = @()
  $clean = @(@("$env:SystemRoot\Temp", 2, 'Windows temporary files'), @("$env:SystemRoot\SoftwareDistribution\Download", 0, 'Windows Update downloads'))
  foreach ($u in @(Get-ChildItem "$env:SystemDrive\Users" -Directory -ErrorAction SilentlyContinue)) { $clean += , @("$($u.FullName)\AppData\Local\Temp", 2, 'temporary files') }
  $sum = @{}
  foreach ($e in $clean) {
    if (-not (Test-Path -LiteralPath $e[0])) { continue }
    $lim = (Get-Date).AddDays(-$e[1]); $b = 0
    foreach ($f in @(Get-ChildItem -LiteralPath $e[0] -Recurse -Force -File -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -lt $lim })) {
      try { Remove-Item -LiteralPath $f.FullName -Force -ErrorAction Stop; $b += $f.Length } catch { } }
    $sum[$e[2]] = [double]$sum[$e[2]] + $b }
  try { Delete-DeliveryOptimizationCache -Force -ErrorAction Stop; $acts += 'delivery optimisation cache emptied' } catch { }
  $dumps = @(Get-ChildItem "$env:SystemRoot\Minidump" -Filter *.dmp -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -lt (Get-Date).AddDays(-30) })
  $md = Get-Item "$env:SystemRoot\MEMORY.DMP" -ErrorAction SilentlyContinue; if ($md -and $md.LastWriteTime -lt (Get-Date).AddDays(-7)) { $dumps += $md }
  foreach ($d in $dumps) { try { Remove-Item -LiteralPath $d.FullName -Force -ErrorAction Stop; $sum['old crash dumps'] = [double]$sum['old crash dumps'] + $d.Length } catch { } }
  if (Test-Path "$env:SystemDrive\hiberfil.sys") { [void](Invoke-Tool 'powercfg.exe' @('/hibernate', 'off') 30); $acts += 'hibernation file removed (PSWloader keeps hibernation off)' }
  foreach ($k in $sum.Keys) { if ($sum[$k] -ge 1MB) { $acts += ('{0} ({1:0.0} GB)' -f $k, ($sum[$k] / 1GB)) } }
  $free1 = [double](Get-PSDrive C).Free
  $act = ('freed {0:0.0} GB: {1}' -f (($free1 - $free0) / 1GB), $(if ($acts.Count) { $acts -join ', ' } else { 'nothing could be removed' }))
  $cause = 'C: was {0:0.0} GB free' -f ($free0 / 1GB)
  $big = @(foreach ($p in @("$env:SystemDrive\Windows.old") + @(Get-ChildItem "$env:SystemDrive\Users" -Directory -ErrorAction SilentlyContinue | ForEach-Object { "$($_.FullName)\Downloads" })) {
           if (Test-Path -LiteralPath $p) { $b = Get-FolderBytes $p; if ($b -ge 1GB) { '{0} ({1:0.0} GB)' -f $p, ($b / 1GB) } } })
  if ($big.Count) { $cause += '; the largest folders are ' + ($big -join ', ') }
  if ($free1 -ge 10GB) { return New-FixResult $cause $act 'fixed' }
  New-FixResult $cause $act $(if ($free1 -ge 3GB) { 'fixed' } else { 'failed' }) ('C: has {0:0.0} GB free now. Delete files you do not need{1}.' -f ($free1 / 1GB), $(if ($big.Count) { ' - see the largest folders above' } else { '' })) }

function Fix-Hardware {
  # the VBIOS of this console: the firmware writes \PS5VBIOS.BIN to the boot ESP at every start
  $free = [char[]](70..90) | Where-Object { -not (Test-Path "$($_):\") } | Select-Object -Last 1; $vb = $null
  if ($free) { [void](Invoke-Tool 'mountvol.exe' @("$($free):", '/S') 30) }
  try { foreach ($cand in @("$($free):\PS5VBIOS.BIN") + @(Get-Volume | Where-Object { $_.DriveLetter -and $_.FileSystemType -match 'FAT' } | ForEach-Object { "$($_.DriveLetter):\PS5VBIOS.BIN" })) {
          if (Test-Path -LiteralPath $cand) { $b = [IO.File]::ReadAllBytes($cand); if ($b.Length -ge 32768 -and $b[0] -eq 0x55 -and $b[1] -eq 0xAA) { $vb = $b; break } } } }
  finally { if ($free) { [void](Invoke-Tool 'mountvol.exe' @("$($free):", '/D') 30) } }
  $dst = "$env:SystemRoot\System32\drivers\ps5-vbios.bin"; $acts = @()
  if ($vb) {
    $h = { param($x) [Convert]::ToBase64String([Security.Cryptography.SHA256]::Create().ComputeHash($x)) }
    $same = (Test-Path $dst) -and ((& $h $vb) -eq (& $h ([IO.File]::ReadAllBytes($dst))))
    if (-not $same) { if (Test-Path $dst) { Copy-Item $dst "$dst.old" -Force }; [IO.File]::WriteAllBytes($dst, $vb) }
    $acts += $(if ($same) { 'graphics BIOS is already the one of this console' } else { 'graphics BIOS of this console taken' })
  } else { $acts += 'graphics BIOS not found on the boot disk' }
  $w = Invoke-Watch; $acts += $(if ($w) { $w } else { 'PSWloader Watch set up the SSD' })
  Remove-Item -LiteralPath "$Dash\hardware.json" -Force -ErrorAction SilentlyContinue   # the next check takes this hardware as the reference
  $acts += 'this console is the reference now'
  New-FixResult 'this Windows was installed on another console or with another SSD' ($acts -join '; ') $(if ($vb) { 'restart' } else { 'failed' }) $(if ($vb) { $NextRestart } else { 'Start Windows through PSWloader once, then troubleshoot again.' }) }

function Fix-Filter([string]$Key) {   # m2filter / usbbot: PSWloader Watch sets both, active after a restart
  if ($Key -eq 'm2filter') {
    if (-not (Test-Path 'HKLM:\SYSTEM\CurrentControlSet\Services\ps5nvmsi')) { return New-FixResult 'the PS5 NVMe filter driver is not installed' 'nothing changed' 'manual' $NextUpdater }
    $cause = 'the PS5 NVMe filter is not set on the internal SSD (a new SSD, or PSWloader Watch has not run since it was put in)'
    $test = { @(Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like 'PCI\*' -and @($_.CompatibleID) -contains 'PCI\CC_010802' } |
                Where-Object { @((Get-ItemProperty "HKLM:\SYSTEM\CurrentControlSet\Enum\$($_.InstanceId)" -Name LowerFilters -ErrorAction SilentlyContinue).LowerFilters) -notcontains 'ps5nvmsi' }).Count -eq 0 }
    $what = 'filter set on the SSD'
  } else {
    if (-not (Test-Path "$env:SystemRoot\System32\drivers\pswbot.sys")) { $cause = 'USB disks use UAS, and the Bulk-Only driver pswbot.sys is missing' } else { $cause = 'USB disks use UAS (Windows may set it back after an update), which can crash the PS5 USB stack' }
    $test = { [string](Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\UASPStor' -Name ImagePath -ErrorAction SilentlyContinue).ImagePath -match '(?i)\\pswbot\.sys$' }
    $what = 'USB disks set to Bulk-Only'
  }
  $w = Invoke-Watch
  if (& $test) { return New-FixResult $cause "PSWloader Watch ran - $what" 'restart' $NextRestart }
  New-FixResult $cause "PSWloader Watch ran$(if ($w) { " ($w)" }), but it is not set" 'failed' $(if ($w -match 'missing') { $NextUpdater } else { $NextZip }) }

function Fix-HdmiAudio {   # v2.1: HDMI sound - cause first (controller, codec, graphics driver audio start, services), then the fitting step
  $ctl = @(Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like 'PCI\VEN_1002*' -and @($_.CompatibleID) -match 'CC_0403' }) | Select-Object -First 1
  $cod = @(Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like 'HDAUDIO\FUNC_01&VEN_1002&DEV_AA01*' }) | Select-Object -First 1
  $hdmiOk = { @(Get-PnpDevice -Class AudioEndpoint -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.FriendlyName -match 'HDMI' -and $_.Status -eq 'OK' }).Count -gt 0 }
  $kmd = ''
  try { $sv2 = 'HKLM:\SYSTEM\CurrentControlSet\Services\bc250kmd\SharedState\StateV2'; $ga = (Get-ItemProperty $sv2 -ErrorAction Stop).Active
        $glog = [string](Get-ItemProperty "$sv2\Generations\$ga\Data\StartRecord" -ErrorAction Stop).Log
        if ($glog -match 'dpaudio: start refused: ([^;|]+)') { $kmd = $Matches[1].Trim() } } catch { }
  if (-not $ctl) { return New-FixResult 'the GPU HDMI audio controller is not there - the graphics driver does not run' 'nothing changed (the graphics driver finding covers it)' 'manual' $NextRestart }
  if ($kmd) {
    $kill = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\bc250kmd\Parameters' -Name EnableDpAudio -ErrorAction SilentlyContinue).EnableDpAudio
    if ($null -ne $kill -and [int]$kill -eq 0) {   # the kill switch was set by hand
      Remove-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\bc250kmd\Parameters' -Name EnableDpAudio -ErrorAction SilentlyContinue
      return New-FixResult "the graphics driver did not start HDMI audio ($kmd) - EnableDpAudio was set to 0 in its Parameters" 'the setting removed, so the driver default (on) applies' 'restart' $NextRestart }
    return New-FixResult "the graphics driver did not start HDMI audio ($kmd) - this driver version has HDMI audio switched off" 'nothing changed - it needs the graphics driver of PSWloader v1.3' 'manual' $NextUpdater }
  $acts = @()
  foreach ($s in @(Get-Service AudioEndpointBuilder, Audiosrv -ErrorAction SilentlyContinue | Where-Object { $_.Status -ne 'Running' })) {
    try { Start-Service -Name $s.Name -ErrorAction Stop; $acts += "$($s.Name) started" } catch { $acts += "$($s.Name) did not start" } }
  if ($acts.Count) { Start-Sleep -Seconds 3; if (& $hdmiOk) { return New-FixResult 'the Windows audio service was stopped' ($acts -join ', ') 'fixed' } }
  if (-not $cod) { return New-FixResult 'the HDMI codec is missing on the GPU audio controller' (@($acts + 'nothing else changed') -join ', ') 'manual' $NextRestart }
  if ($cod.Status -ne 'OK' -or -not (& $hdmiOk)) {
    $cause = if ($cod.Status -ne 'OK') { "the HDMI codec reports a problem ($($cod.Status))" } else { 'the HDMI codec runs but Windows has no active HDMI output (the display audio data was not taken over at the start)' }
    [void](Invoke-Tool 'pnputil.exe' @('/restart-device', $cod.InstanceId) 60); Start-Sleep -Seconds 8
    if (& $hdmiOk) { return New-FixResult $cause (@($acts + 'HDMI codec restarted - the HDMI output is back') -join ', ') 'fixed' }
    return New-FixResult $cause (@($acts + 'HDMI codec restarted - still no HDMI output') -join ', ') 'manual' 'Check that the display (or receiver) takes audio over HDMI and is not muted; then restart Windows.' }
  New-FixResult 'HDMI sound works now' (@($acts + 'nothing else needed') -join ', ') 'fixed'
}
function Fix-WatchTask {
  $t = Get-ScheduledTask -TaskName 'PSWloader Watch' -ErrorAction SilentlyContinue
  if (-not $t) { return New-FixResult 'the task PSWloader Watch is missing' 'nothing changed' 'manual' $NextUpdater }
  $cause = if ($t.State -eq 'Disabled') { 'PSWloader Watch was turned off (by a user or a cleanup tool)' } else { 'PSWloader Watch was not active' }
  try { Enable-ScheduledTask -TaskName 'PSWloader Watch' -ErrorAction Stop | Out-Null } catch { return New-FixResult $cause "could not turn it on ($($_.Exception.Message))" 'failed' $NextZip }
  $w = Invoke-Watch
  New-FixResult $cause "turned on$(if ($w) { " - $w" } else { ' and run once' })" $(if ((Get-ScheduledTask -TaskName 'PSWloader Watch').State -ne 'Disabled') { 'fixed' } else { 'failed' }) }

# ---------------------------------------------------------------- findings without a repair: cause and next step
$BugText = @{ '0x116' = 'the graphics driver stopped responding'; '0x117' = 'the graphics driver stopped responding'; '0x119' = 'the graphics driver reported an internal error'
  '0x10E' = 'the graphics memory manager failed'; '0x144' = 'the USB stack failed (USB disks with UAS)'; '0x7B' = 'the boot disk was lost'; '0x109' = 'kernel memory was changed (a driver or tool modified Windows)'
  '0x9F' = 'a driver did not finish a power change'; '0xD1' = 'a driver accessed invalid memory'; '0xA' = 'a driver accessed invalid memory'; '0x133' = 'a driver took too long (DPC watchdog)'
  '0x101' = 'a processor core stopped answering'; '0x124' = 'the hardware reported an error (heat or clocks)'; '0xEF' = 'a system process ended'; '0x7A' = 'a page could not be read from the disk'
  '0x154' = 'the disk did not answer in time'; '0x50' = 'invalid memory was read'; '0x1E' = 'a driver caused an error'; '0x3B' = 'a system service caused an error'; '0x7E' = 'a system thread caused an error' }
function Get-Manual($c) {
  switch -Regex ([string]$c.name) {
    '^Restart$' { return New-FixResult 'an update or a repair waits for the next start' 'nothing to do while Windows runs' 'manual' $NextRestart }
    '^Firmware$' { return New-FixResult ([string]$c.detail) 'nothing changed - the firmware is not part of Windows' 'manual' 'Put the PSWloader.elf of the current release into the Payload Manager and start Windows with it.' }
    '^Crashes$' {
      $ev = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; Id = 1001; StartTime = (Get-Date).AddDays(-7) } -ErrorAction SilentlyContinue | Where-Object { $_.ProviderName -match 'WER-SystemErrorReporting|BugCheck' })
      $codes = @($ev | ForEach-Object { if (($_.Properties | ForEach-Object { "$($_.Value)" }) -join ' ' -match '0x([0-9a-fA-F]{8})') { '0x{0:X}' -f [Convert]::ToUInt32($Matches[1], 16) } })
      $hard = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; ProviderName = 'Microsoft-Windows-Kernel-Power'; Id = 41; StartTime = (Get-Date).AddDays(-7) } -ErrorAction SilentlyContinue | Where-Object { [int64]$_.Properties[0].Value -eq 0 }).Count
      $parts = @($codes | Group-Object | Sort-Object Count -Descending | ForEach-Object { "$($_.Name)$(if ($BugText.ContainsKey($_.Name)) { ' = ' + $BugText[$_.Name] }) ($($_.Count)x)" })
      if ($hard) { $parts += "$hard start$(if ($hard -gt 1) { 's' }) after the console was switched off without shutting down or froze" }
      $cause = if ($parts.Count) { 'stop codes: ' + ($parts -join '; ') } else { [string]$c.detail }
      $next = if ($codes -contains '0x144') { 'USB crashes: check USB disk mode in Health; then ' + $NextZip.Substring(0,1).ToLower() + $NextZip.Substring(1) }
              elseif (@($codes | Where-Object { $_ -in '0x116', '0x117', '0x119', '0x10E' }).Count) { 'Graphics crashes: note what was running (game, video) and ' + $NextZip.Substring(0,1).ToLower() + $NextZip.Substring(1) }
              else { $NextZip }
      return New-FixResult $cause 'nothing changed - the crash reports are in the support zip' 'manual' $next }
    '^Other devices$' {
      $bad = @(Get-CimInstance Win32_PnPEntity -ErrorAction SilentlyContinue | Where-Object { $_.ConfigManagerErrorCode -notin 0, 28 } | Select-Object -First 4 | ForEach-Object { "$($_.Name): $((Get-CodeCause $_).Text)" })
      return New-FixResult $(if ($bad.Count) { $bad -join '; ' } else { 'the devices work again' }) 'nothing changed - these devices are not part of PSWloader' $(if ($bad.Count) { 'manual' } else { 'fixed' }) $(if ($bad.Count) { 'Unplug and plug in USB devices listed here; otherwise ' + $NextZip.Substring(0,1).ToLower() + $NextZip.Substring(1) }) }
    '^Drive [A-Z]:$' { return New-FixResult ([string]$c.detail) 'nothing changed' 'manual' 'Back up the data on this drive, try another cable or port, then check again.' }
    '^Internal M\.2 SSD$' { return New-FixResult ([string]$c.detail) 'nothing changed' 'manual' 'Shut down, reseat the SSD in the M.2 slot, start again; if it stays, back up your data.' }
  }
  if ([int]$c.state -ge 2) { return New-FixResult ([string]$c.detail) 'nothing changed - no automatic repair for this' 'manual' $NextZip }
  $null }

function Invoke-Fix($c) {
  $key, $arg = ([string]$c.fix) -split ':', 2
  switch ($key) {
    'testsigning' {
      if (Get-SecureBoot) { return New-FixResult 'Secure Boot is on - then Windows ignores test signing' 'nothing changed' 'manual' 'Use PSWloader v1.3 (Secure Boot + CKS) or start Windows with Secure Boot off.' }
      $on = Enable-TestSigning
      return New-FixResult 'test signing is off, so Windows refuses the PS5 drivers (it was turned off by hand, by an update, or by a tool)' $(if ($on) { 'test signing turned on' } else { 'test signing could not be turned on' }) $(if ($on) { 'restart' } else { 'failed' }) $(if ($on) { $NextRestart } else { $NextZip }) }
    'driver' { return Fix-Device $arg $c $true }
    'device' { return Fix-Device $arg $c $false }
    { $_ -in 'm2filter', 'usbbot' } { return Fix-Filter $key }
    'watchtask' { return Fix-WatchTask }
    'task' { return Fix-Task $arg }
    'service' { return Fix-Service $arg }
    'network' { return Fix-Network }
    'hdmiaudio' { return Fix-HdmiAudio }
    'freespace' { return Fix-FreeSpace }
    'hardware' { return Fix-Hardware }
  }
  New-FixResult "no automatic repair for '$($c.fix)'" 'nothing changed' 'manual' $NextUpdater }

# ---------------------------------------------------------------- run
$Order = @{ hardware = 0; testsigning = 1; driver = 2; device = 3; m2filter = 4; usbbot = 5; watchtask = 6; task = 7; service = 8; network = 9; freespace = 10; hdmiaudio = 11 }
try {
  L '--- troubleshooting started'
  P 5 'Reading the last check'
  $before = $null; $cf = Get-Item -LiteralPath $ChecksFile -ErrorAction SilentlyContinue
  if ($cf -and ((Get-Date) - $cf.LastWriteTime).TotalMinutes -lt 3) { try { $before = Get-Content $ChecksFile -Raw | ConvertFrom-Json } catch { } }
  if (-not $before) { P 8 'Checking PSWloader'; $before = Invoke-Check }
  if (-not $before) { throw 'the check did not run (PSWSelfCheck.ps1 missing or failed)' }
  $found = @(@($before.checks) | Where-Object { [int]$_.state -ge 1 })
  $todo = @($found | Where-Object { $_.fix -and $_.fix -ne 'restart' } | Sort-Object { $k = ([string]$_.fix -split ':')[0]; if ($Order.ContainsKey($k)) { $Order[$k] } else { 99 } })
  $rest = @($found | Where-Object { -not $_.fix -or $_.fix -eq 'restart' })
  L "findings: $($found.Count) (repairable $($todo.Count))"
  $done = @{}; $n = 0
  foreach ($c in $todo) {
    $n++; P (10 + [int](70 * ($n - 1) / [Math]::Max(1, $todo.Count))) "Repairing: $($c.name)"
    $r = $null
    if ($done.ContainsKey([string]$c.fix)) { $p0 = $done[[string]$c.fix]; $r = New-FixResult $p0.cause "handled together with '$($p0.with)'" $p0.result $p0.next }
    else {
      try { $r = Invoke-Fix $c } catch { $r = New-FixResult 'unknown - the repair stopped with an error' $_.Exception.Message 'failed' $NextZip; L "repair error: $($_.ScriptStackTrace)" }
      if (-not $r -or -not $r.result) { $r = New-FixResult 'unknown' 'the repair returned no result' 'failed' $NextZip }
      $done[[string]$c.fix] = @{ cause = $r.cause; result = $r.result; next = $r.next; with = [string]$c.name } }
    $Items.Add([ordered]@{ check = [string]$c.name; state = [int]$c.state; problem = [string]$c.detail; cause = $r.cause; action = $r.action; result = $r.result; next = $r.next })
    L "[$($r.result)] $($c.name) | cause: $($r.cause) | done: $($r.action) | next: $($r.next)"
    if ($r.result -eq 'restart') { $restart = $true } }
  P 82 'Looking for causes'
  foreach ($c in $rest) {
    $r = $null; try { $r = Get-Manual $c } catch { L "diagnose error $($c.name): $($_.Exception.Message)" }
    if (-not $r) { continue }
    $Items.Add([ordered]@{ check = [string]$c.name; state = [int]$c.state; problem = [string]$c.detail; cause = $r.cause; action = $r.action; result = $r.result; next = $r.next })
    L "[$($r.result)] $($c.name) | cause: $($r.cause) | next: $($r.next)"
    if ([string]$c.name -eq 'Restart') { $restart = $true } }
  if ($todo.Count) {
    P 86 'Checking again'
    $after = Invoke-Check
    if ($after) {   # a repair counts only when the second check agrees
      $now = @{}; foreach ($c in @($after.checks)) { $now[[string]$c.name] = $c }
      foreach ($it in $Items) {
        $a = $now[$it.check]
        if ($it.result -eq 'fixed' -and $a -and [int]$a.state -ge 1) { $it.result = 'failed'; $it.next = "The check still reports: $($a.detail) $NextZip" }
        elseif ($it.result -eq 'failed' -and (-not $a -or [int]$a.state -eq 0)) { $it.result = 'fixed'; $it.next = '' } } } }
  $cnt = @{}; foreach ($it in $Items) { $cnt[$it.result] = 1 + [int]$cnt[$it.result] }
  P 100 $(if (-not $Items.Count) { 'No problem found' } elseif ($cnt['failed'] -or $cnt['manual']) { 'Done - some findings need you' } elseif ($restart) { 'Done - restart Windows to finish' } else { 'Done - everything repaired' })
} catch { L "error: $($_.Exception.Message) $($_.ScriptStackTrace)"; $Items.Add([ordered]@{ check = 'Troubleshooting'; state = 2; problem = ''; cause = 'troubleshooting stopped with an error'; action = $_.Exception.Message; result = 'failed'; next = $NextZip }); P 100 'Stopped with an error' }
finally {
  $arr = $Items.ToArray()   # .ToArray(): @() around a generic list throws "Argument types do not match" on Windows PowerShell 5.1
  $res = [ordered]@{ version = 2; time = (Get-Date).ToString('o'); restart = [bool]$restart; items = $arr
                     actions = @($arr | ForEach-Object { [ordered]@{ name = $_.check; ok = ($_.result -in 'fixed', 'restart'); detail = "$($_.action) - $($_.cause)" } }) }
  try { $tmp = "$ResFile.tmp"; $res | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $tmp -Encoding UTF8; Move-Item -LiteralPath $tmp -Destination $ResFile -Force } catch { L "result file: $($_.Exception.Message)" }
  $word = @{ fixed = 'REPAIRED'; restart = 'RESTART'; failed = 'NOT REPAIRED'; manual = 'NEEDS YOU' }
  $rep = @("PSWloader troubleshooting $((Get-Date).ToString('yyyy-MM-dd HH:mm'))", '')
  if (-not $arr.Count) { $rep += 'No problem found.' }
  foreach ($it in $arr) { $rep += "[$($word[$it.result])] $($it.check)"; if ($it.problem) { $rep += "  Problem: $($it.problem)" }
                          $rep += "  Cause:   $($it.cause)"; $rep += "  Done:    $($it.action)"; if ($it.next) { $rep += "  Next:    $($it.next)" }; $rep += '' }
  try { $rep | Set-Content -LiteralPath $RepFile -Encoding UTF8 } catch { }
  Add-Content -LiteralPath $Prog -Value 'DONE' -Encoding UTF8; L '--- troubleshooting ended'
  try { $Mutex.ReleaseMutex() } catch { }
}
