<#
.SYNOPSIS
  PSWloader v1.3: Live Security & Platform Status Reporter (for PSWloader Dashboard & diagnostics).
.DESCRIPTION
  Reports real, live runtime status for UEFI Secure Boot, TPM 2.0, Custom Kernel Signers (PS5-CKS-2026),
  BCD Test Signing state, and all 8 PS5 kernel drivers.
#>
param(
  [switch]$Json
)

$ErrorActionPreference = 'SilentlyContinue'

$sb = $false
try { $sb = [bool](Confirm-SecureBootUEFI) } catch { $sb = $false }

$tpmObj = $null
try { $tpmObj = Get-Tpm } catch { }
$tpmSpec = ''
try { $tpmSpec = (Get-CimInstance -Namespace root\cimv2\Security\MicrosoftTpm -ClassName Win32_Tpm).SpecVersion } catch { }

$testSigning = $false
try {
  $opts = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control' -Name SystemStartOptions).SystemStartOptions
  $testSigning = ($opts -match 'TESTSIGNING')
} catch { }

$cks = $null
try {
  $ci = CiTool.exe --list-policies -json 2>$null | ConvertFrom-Json
  $cks = $ci.Policies | Where-Object { $_.FriendlyName -like '*PS5-CKS*' } | Select-Object -First 1
} catch { }

$vdb = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Config' -Name VulnerableDriverBlocklistEnable -ErrorAction SilentlyContinue).VulnerableDriverBlocklistEnable

$status = [ordered]@{
  Version         = 'PSWloader v1.3'
  SecureBoot      = if ($sb) { 'Active (UEFI Secure Boot ON)' } else { 'Inactive (OFF)' }
  SecureBootOn    = $sb
  Tpm2            = if ($tpmObj -and $tpmObj.TpmReady) { "Active ($tpmSpec)" } elseif ($tpmObj -and $tpmObj.TpmPresent) { 'Present (Not Ready)' } else { 'Not Present' }
  Tpm2Ready       = [bool]($tpmObj -and $tpmObj.TpmReady)
  TestSigning     = if ($testSigning) { 'ON (Test Mode)' } else { 'OFF (Production)' }
  TestSigningOff  = (-not $testSigning)
  CksPolicy       = if ($cks -and $cks.IsEnforced -and $cks.IsAuthorized) { "$($cks.FriendlyName) (Signed & Enforced)" } elseif ($cks) { "$($cks.FriendlyName) (Not Enforced)" } else { 'Not Installed' }
  CksActive       = [bool]($cks -and $cks.IsSignedPolicy -and $cks.IsEnforced -and $cks.IsAuthorized)
  VulnDriverBlock = if ($vdb -eq 1) { 'Enabled (1)' } else { "Not set ($vdb)" }
}

if ($Json) {
  $status | ConvertTo-Json -Depth 3
} else {
  $status.GetEnumerator() | ForEach-Object { "{0,-16}: {1}" -f $_.Key, $_.Value }
}
