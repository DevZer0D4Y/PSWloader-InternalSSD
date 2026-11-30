# PSWRebootScreen.ps1 v1.1 (PSWloader v1.2.1) - full-screen "processing updates / restarting" cover in the exact look of the
# Windows Setup status screen (installer/pswui/pswui.c paint_full): dark background, the PSWloader logo + wordmark, a heading,
# a dim line of text and a three-dot activity mark. Shown (1) right after "Restart now" is picked, during the shutdown
# countdown, and (2) on the following boot(s) by the per-session logon task while C:\PSWSetup\Update\reboot-pending.txt exists
# - so a branded screen always shows that the update is being applied and the console restarts, instead of a blank
# desktop between the reboots. It closes itself when the marker is gone (the update finished) or after -MaxSeconds.
# Marker reboot-pending.txt (optional, key=value per line): phase=restarting|applying ; step=<text> ; stage=<n>
# -Preview <png> renders a sample into a picture instead of showing the window.
param(
  [string]$Marker   = 'C:\PSWSetup\Update\reboot-pending.txt',
  [string]$Phase    = '',
  [int]   $MaxSeconds = 300,
  [string]$Preview  = ''
)
$ErrorActionPreference = 'Stop'
# No pending update -> exit at once (the logon task runs this at every sign-in; no window should flash when idle).
if (-not $Preview -and -not (Test-Path -LiteralPath $Marker)) { return }
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase
try { [System.Windows.Media.RenderOptions]::ProcessRenderMode = [System.Windows.Interop.RenderMode]::SoftwareOnly } catch { }  # software rendering, independent of the GPU driver

# PSWloader logo (blue circle + chevrons), same artwork as pswui/the PSWloader windows
$LOGO = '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'

$ph = if ($Phase) { $Phase } else { 'restarting' }
if (Test-Path -LiteralPath $Marker) {
  foreach ($ln in (Get-Content -LiteralPath $Marker -ErrorAction SilentlyContinue)) {
    if ($ln -match '^\s*phase\s*=\s*(.+)$' -and -not $Phase) { $ph = $Matches[1].Trim() }
  }
}
if ($ph -eq 'applying') {
  $sub = 'PSWloader is finishing driver setup and restarts once more. Please do not switch it off.'
} else {
  $sub = 'PSWloader is verifying and applying the update. Please do not switch it off.'
}

# Colours and look of pswui.c paint_full: C_BG #1B1B1B, C_TEXT #F2F2F0, C_DIM #B4B4AE, C_BLUE #3A86E0, unlit dot #3A3A3A, Tahoma.
$xaml = @"
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
      Background="#1B1B1B" TextOptions.TextFormattingMode="Display" TextOptions.TextRenderingMode="ClearType" UseLayoutRounding="True" SnapsToDevicePixels="True">
  <StackPanel HorizontalAlignment="Center" VerticalAlignment="Center" Width="640">
    <StackPanel Orientation="Horizontal" HorizontalAlignment="Left" Margin="0,0,0,26">
      <Image x:Name="Logo" Width="52" Height="52" VerticalAlignment="Center"/>
      <TextBlock VerticalAlignment="Center" Margin="16,0,0,0" FontFamily="Tahoma" FontSize="34" FontWeight="Bold">
        <Run Text="PSW" Foreground="#F2F2F0"/><Run Text="loader" Foreground="#3A86E0"/>
      </TextBlock>
    </StackPanel>
    <TextBlock Text="Processing updates ..." Foreground="#F2F2F0" FontFamily="Tahoma" FontSize="30" FontWeight="SemiBold" HorizontalAlignment="Left" Margin="0,0,0,18"/>
    <TextBlock x:Name="Sub" Text="$sub" Foreground="#B4B4AE" FontFamily="Tahoma" FontSize="17" HorizontalAlignment="Left" TextWrapping="Wrap" Margin="0,0,0,36"/>
    <StackPanel Orientation="Horizontal" HorizontalAlignment="Left">
      <Ellipse x:Name="D0" Width="10" Height="10" Margin="0,0,12,0" Fill="#3A3A3A"/>
      <Ellipse x:Name="D1" Width="10" Height="10" Margin="0,0,12,0" Fill="#3A3A3A"/>
      <Ellipse x:Name="D2" Width="10" Height="10" Fill="#3A3A3A"/>
    </StackPanel>
  </StackPanel>
</Grid>
"@

$win = New-Object System.Windows.Window
$win.WindowStyle = 'None'
$win.ResizeMode = 'NoResize'
$win.WindowState = 'Maximized'
$win.Topmost = $true
$win.ShowInTaskbar = $false
$win.Background = (New-Object System.Windows.Media.BrushConverter).ConvertFromString('#1B1B1B')
$win.Cursor = [System.Windows.Input.Cursors]::None
$win.Content = [Windows.Markup.XamlReader]::Parse($xaml)
try {
  $win.Content.FindName('Logo').Source = [System.Windows.Media.Imaging.BitmapFrame]::Create((New-Object IO.MemoryStream(, [Convert]::FromBase64String($LOGO))), [System.Windows.Media.Imaging.BitmapCreateOptions]::None, [System.Windows.Media.Imaging.BitmapCacheOption]::OnLoad)
} catch { }

$blue = (New-Object System.Windows.Media.BrushConverter).ConvertFromString('#3A86E0')
$off  = (New-Object System.Windows.Media.BrushConverter).ConvertFromString('#3A3A3A')
$dots = @($win.Content.FindName('D0'), $win.Content.FindName('D1'), $win.Content.FindName('D2'))

if ($Preview) {
  for ($i = 0; $i -lt 3; $i++) { if ($i -lt 2) { $dots[$i].Fill = $blue } }   # a lit sample
  $win.Width = 1280; $win.Height = 720; $win.WindowState = 'Normal'
  $win.Show(); $win.Dispatcher.Invoke([action] {}, 'Background'); Start-Sleep -Milliseconds 400
  $rtb = New-Object System.Windows.Media.Imaging.RenderTargetBitmap 1280, 720, 96, 96, ([System.Windows.Media.PixelFormats]::Pbgra32)
  $rtb.Render($win)
  $enc = New-Object System.Windows.Media.Imaging.PngBitmapEncoder
  $enc.Frames.Add([System.Windows.Media.Imaging.BitmapFrame]::Create($rtb))
  $fs = [IO.File]::Open($Preview, 'Create'); $enc.Save($fs); $fs.Close(); $win.Close(); return
}

$subCtrl = $win.Content.FindName('Sub')
try {
  if (-not ('PswCoverTop.Native' -as [type])) {
    Add-Type -Namespace PswCoverTop -Name Native -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool SetWindowPos(System.IntPtr hWnd, System.IntPtr hWndInsertAfter, int X, int Y, int cx, int cy, uint uFlags);
'@
  }
} catch { }
$win.Add_PreviewKeyDown({ $_.Handled = $true })
$win.Add_KeyDown({ $_.Handled = $true })
$win.Add_Deactivated({ try { $this.Topmost = $true; $this.Activate() | Out-Null } catch { } })
$script:elapsed = 0
$script:ticks = 0
$timer = New-Object System.Windows.Threading.DispatcherTimer
$timer.Interval = [TimeSpan]::FromMilliseconds(400)
$timer.Add_Tick({
  $script:elapsed += 0.4; $script:ticks++
  if ($script:elapsed -ge $MaxSeconds -or -not (Test-Path -LiteralPath $Marker)) { $timer.Stop(); $win.Close(); return }
  try {
    $h = (New-Object System.Windows.Interop.WindowInteropHelper $win).Handle
    if ($h -ne [IntPtr]::Zero) { [void][PswCoverTop.Native]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 0x0013) }
  } catch { }
  if ($script:ticks % 5 -eq 0) {
    try {
      foreach ($ln in (Get-Content -LiteralPath $Marker -ErrorAction SilentlyContinue)) {
        if ($ln -match '^\s*step\s*=\s*(.+)$') { $st = $Matches[1].Trim(); if ($st) { $subCtrl.Text = "$st. Please do not switch it off." } }
      }
    } catch { }
  }
  $lit = [int]([math]::Floor($script:elapsed / 0.4)) % 4       # same activity mark as pswui: (tick/400)%4
  for ($i = 0; $i -lt 3; $i++) { $dots[$i].Fill = $(if ($i -lt $lit) { $blue } else { $off }) }
})
$win.Add_ContentRendered({ $timer.Start(); $win.Activate() | Out-Null })
[void]$win.ShowDialog()
