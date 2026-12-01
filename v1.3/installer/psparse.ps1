# psparse.ps1 -Files <ps1...> - release check for PowerShell scripts: parse errors, Register-Task calls with fewer than 4 arguments
# (a comment in the middle of the line once swallowed the trailing arguments) and code-like text inside comments.
# Prints one line per finding; no output = clean.
param([string[]]$Files)
foreach ($f in $Files) {
  $t = $null; $e = $null; $ast = [System.Management.Automation.Language.Parser]::ParseFile($f, [ref]$t, [ref]$e)
  foreach ($x in $e) { "PARSE $f :$($x.Extent.StartLineNumber) $($x.Message)" }
  $ast.FindAll({ param($n) $n -is [System.Management.Automation.Language.CommandAst] -and $n.GetCommandName() -eq 'Register-Task' }, $true) | ForEach-Object {
    $c = @($_.CommandElements).Count; if ($c -lt 5) { "REGTASK $f :$($_.Extent.StartLineNumber) args=$($c - 1)" } }
  foreach ($k in $t) {
    if ($k.Kind -ne 'Comment' -or $k.Text -match '^<#') { continue }
    $c = $k.Text
    if ($c -match ';\s*\$[A-Za-z_]\w*\s*=\s*[\[\(\$@''"]' -or $c -match '\)\s+\$[a-z]\w*\s+\$[a-z]\w*\s*$') {
      "COMMENT $f :$($k.Extent.StartLineNumber): $($c.Substring(0, [Math]::Min(170, $c.Length)))" } }
}
