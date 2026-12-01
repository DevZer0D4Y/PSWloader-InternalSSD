# PSWDashboard.ps1 v1.7 (PSWloader v1.3; v1.7: Troubleshoot finds the cause, repairs, verifies and shows a report (no longer experimental); "Support project" in the sidebar opens the Support page (Buy Me a Coffee button, QR code); the status square and the heart pulse gently; profile texts name the real CPU/GPU limits; loading screen with real progress; v1.8.7: Health shows the PS5 Pro GPU check; v1.8.6: the GPU driver switches to a display connected after the start by itself, the restart offer only when that has not happened after 60 s; v1.8.5: a display connected after the start (resolution set at boot) - the Dashboard offers a restart for its native resolution; v1.8.4: Mix is the sphere as an icon, apart from the presets; v1.8.3: preset Purple (a fixed mix), tidier two-row console light tile; v1.8.2: the sphere is a colour wheel and shows what the LED really mixes (blue + orange = purple/pink); v1.8.1: the sphere really mixes (shares were cut to 0 or 100 %); v1.8: console light "Mix" - a colour sphere mixes blue, white and amber freely (kept like the other colours, also by the firmware), default ice blue 50 %; v1.7.3: console light colour + brightness on Power & Fan; v1.7.2: Power & Fan crash fixed (dash pattern of the live crosshair: [DoubleCollection]@(...) is an invalid cast in PowerShell), errors in handlers are logged instead of ending the Dashboard, no redraw while it is dragged; data is read at once (the window hidden at sign-in stayed black and at "Reading ..."); Overview "Graphics card" with the clock and the video memory in use incl. shared; v1.6: runs on in the notification area when closed (one instance, Exit in the tray menu), live health checks every 30 s merged with the periodic check, Windows notifications for new problems/notes, tidier Health page, English number formats; v1.5: Network shows Wi-Fi/Ethernet by medium (not the localized adapter name), Storage shows the read/write speed of the last drive check; v1.4: dynamic live refresh for Display/Monitor/Resolution, Network Wi-Fi/Ethernet, Memory, Storage/USB drives and Health via DisplaySettingsChanged + NetworkChange events + 5 s background poll; v1.3: starts at every sign-in (-Autostart from PSWSetup's Run entry; switch "Start with Windows" under Tools, per user); software rendering (psw-ui v1.1); v1.2: the window appears first, the data is read in the background) - PSWloader Dashboard: one window for everything PSWloader puts on a PC.
#   Overview  console, PSWloader/firmware/Windows, live graphs (processor, graphics, memory, temperature + fan), hardware,
#             storage - everything read on the PC (performance counters, CIM, PS5 thermal log, the last check)
#   Health    the PSWloader check (PSWSelfCheck -ChecksOnly): problems and notes; checked at every start and every 6 hours,
#             "Check now" on demand; Troubleshoot (PSWFix.ps1): finds the cause of each finding, repairs what fits it, verifies, and shows a report
#   Tools     UEFI Boot Manager (restart straight into it), support zip (progress, folder, GitHub issue), What's new,
#             report a problem, support the project (display and Bluetooth: Windows Settings)
#   Updates   installed version, look for a new release, install it (the updater asks for administrator rights)
# Runs without administrator rights: the steps that need SYSTEM run as scheduled tasks that every user may start
# ("PSWloader Check", "PSWloader Support Zip", "PSWloader Boot Manager", "PSWloader Fix", set up by PSWSetup component Dashboard).
# Open source, part of PSWloader (https://github.com/mr-Native/PSWloader). -Preview <png> [-Page ...] renders a page with sample
# graphs; -SelfTest <png> opens the real window, lets it read live values for 8 s, saves a picture of it and closes (test).
param([string]$Preview = '', [ValidateSet('Overview', 'Power', 'Health', 'Tools', 'Updates', 'Support')][string]$Page = 'Overview', [string]$SelfTest = '', [switch]$Autostart, [string]$ReportJson = '')   # -Preview <png> -ReportJson <fix-result.json>: the troubleshooting report
$ErrorActionPreference = 'SilentlyContinue'
[Threading.Thread]::CurrentThread.CurrentCulture = [Globalization.CultureInfo]::GetCultureInfo('en-GB')   # v1.6: 1.2 Gbps and 56.9 degrees - not a localized decimal comma
if ($Autostart) {   # v1.3: at sign-in, unless it is turned off under Tools for this account; never on top of the welcome window
  if ((Get-ItemProperty -Path 'HKCU:\Software\PSWloader' -Name DashboardAutostart -ErrorAction SilentlyContinue).DashboardAutostart -eq 0) { exit 0 }
  Start-Sleep -Seconds 20
  $until = (Get-Date).AddMinutes(15)
  while ((Get-Date) -lt $until -and @(Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" -ErrorAction SilentlyContinue | Where-Object { $_.CommandLine -match 'psw-welcome\.ps1' }).Count) { Start-Sleep -Seconds 5 }
}
$Data = "$env:ProgramData\PSWloader"
$DashData = Join-Path $Data 'dashboard'
$ChecksFile = Join-Path $DashData 'checks.json'
$SupportProgress = Join-Path $DashData 'support-progress.txt'
$FixProgress = Join-Path $DashData 'fix-progress.txt'
$CheckProgress = Join-Path $DashData 'check-progress.txt'   # v1.6.2: one CHECK line per finished check (PSWSelfCheck v1.12)
$FixResult = Join-Path $DashData 'fix-result.json'
$Repo = 'mr-Native/PSWloader'
$Blue = '#3A86E0'
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase

# >>> psw-ui v1.1 (PSWloader v1.2) - the look of the PSWloader windows (WPF, 800 wide, title, text, grey footer, buttons on
# the left, first button blue (PSWloader banner colours)). Source: installer/engine/psw-ui.ps1, copied between these markers into the scripts that show
# windows (tools/psw-display.ps1, tools/psw-uefi-bootmanager.ps1, installer/updater/PSWUpdateCheck.ps1) by tools/sync-psw-ui.py.
#   Show-PswDialog -Bar -Head -Text -One [-Two] [-Three] [-Stay @{ 1 = { ... } }]  -> 1, 2 or 3 (closing the window = the last button);
#     a button listed in -Stay only runs its script block (open a folder, a web page) and the window stays (a window
#     must not disappear because something was opened from it - only its closing button ends it)
#   Show-PswChoice -Bar -Head -Text -Items -Selected -One -Two -> index of the chosen item, -1 = second button / closed
#   -Preview <png> on both: render instead of showing
# v1.3 (after a cold start a WPF window could stay a transparent frame - WPF's hardware rendering goes through D3D9 of
# the PS5 GPU driver, which presented nothing; software rendering draws it at once):
# every PSWloader window renders in software - independent of the GPU driver (broken driver, PS5 Pro without driver)
try { Add-Type -AssemblyName PresentationCore; [System.Windows.Media.RenderOptions]::ProcessRenderMode = [System.Windows.Interop.RenderMode]::SoftwareOnly } catch { }
function Set-PswDarkTitle($Window) {   # v1.2: PSWloader windows have no Windows title bar (PowerShell icon,
  # title text) - a frameless window with its own minimize/close buttons at the top right, moved by dragging any free area;
  # the PSWloader logo with an own identity in the taskbar; in front when it appears (Windows' foreground lock kept windows
  # of background tasks behind others - a short Alt key press lets SetForegroundWindow through)
  try { $pre = "$env:ProgramFiles\PSWloader\PswDwm.dll"   # compiled once by PSWSetup (component Dashboard) - saves about half a second of compiling at every start
        if (-not ('PswDwm.Native' -as [type]) -and (Test-Path -LiteralPath $pre)) { try { Add-Type -Path $pre } catch { } }
        if (-not ('PswDwm.Native' -as [type])) { Add-Type -Namespace PswDwm -Name Native -MemberDefinition @'
[DllImport("dwmapi.dll")] public static extern int DwmSetWindowAttribute(System.IntPtr h, int a, ref int v, int s);
[DllImport("user32.dll")] public static extern bool SetForegroundWindow(System.IntPtr h);
[DllImport("user32.dll")] public static extern bool BringWindowToTop(System.IntPtr h);
[DllImport("user32.dll")] public static extern bool ShowWindow(System.IntPtr h, int c);
[DllImport("user32.dll")] public static extern void keybd_event(byte k, byte s, uint f, System.UIntPtr e);
[DllImport("shell32.dll", CharSet = CharSet.Unicode)] public static extern int SetCurrentProcessExplicitAppUserModelID(string id);
'@ } } catch { }
  try { [void][PswDwm.Native]::SetCurrentProcessExplicitAppUserModelID('PSWloader.Windows')   # own taskbar entry, not PowerShell's
        if ($null -eq $Window.Icon) {
          $png = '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'
          $Window.Icon = [System.Windows.Media.Imaging.BitmapFrame]::Create((New-Object IO.MemoryStream(, [Convert]::FromBase64String($png))), [System.Windows.Media.Imaging.BitmapCreateOptions]::None, [System.Windows.Media.Imaging.BitmapCacheOption]::OnLoad) } } catch { }
  try {
    $min = ($Window.ResizeMode -ne 'NoResize')
    $Window.WindowStyle = 'None'; $Window.ResizeMode = $(if ($min) { 'CanMinimize' } else { 'NoResize' })
    $inner = $Window.Content; $Window.Content = $null
    $g = New-Object System.Windows.Controls.Grid; [void]$g.Children.Add($inner)
    $bar = New-Object System.Windows.Controls.StackPanel; $bar.Orientation = 'Horizontal'; $bar.HorizontalAlignment = 'Right'; $bar.VerticalAlignment = 'Top'
    foreach ($d in @(@('min', 0xE921), @('close', 0xE8BB))) {
      if ($d[0] -eq 'min' -and -not $min) { continue }
      $b = New-Object System.Windows.Controls.Border; $b.Width = 46; $b.Height = 32; $b.Background = [System.Windows.Media.Brushes]::Transparent; $b.Tag = $d[0]
      $t = New-Object System.Windows.Controls.TextBlock; $t.Text = [string][char]$d[1]; $t.FontFamily = 'Segoe MDL2 Assets'; $t.FontSize = 10
      $t.Foreground = [System.Windows.Media.Brushes]::Gainsboro; $t.HorizontalAlignment = 'Center'; $t.VerticalAlignment = 'Center'; $b.Child = $t
      $b.Add_MouseEnter({ $this.Background = (New-Object System.Windows.Media.BrushConverter).ConvertFromString($(if ($this.Tag -eq 'close') { '#C42B1C' } else { '#353535' })) })
      $b.Add_MouseLeave({ $this.Background = [System.Windows.Media.Brushes]::Transparent })
      $b.Add_MouseLeftButtonDown({ $_.Handled = $true })
      $b.Add_MouseLeftButtonUp({ $pw = [System.Windows.Window]::GetWindow($this); if ($this.Tag -eq 'min') { $pw.WindowState = 'Minimized' } else { $pw.Close() } })
      [void]$bar.Children.Add($b) }
    [void]$g.Children.Add($bar); $Window.Content = $g
    $Window.Add_MouseLeftButtonDown({ try { $script:PswMoving = $true; $this.DragMove() } catch { } finally { $script:PswMoving = $false } })   # v1.7.2: timers skip their drawing while the window is dragged
    $h = (New-Object System.Windows.Interop.WindowInteropHelper $Window).EnsureHandle()
    $v = 1; [void][PswDwm.Native]::DwmSetWindowAttribute($h, 20, [ref]$v, 4)            # dark frame
    $v = 2; [void][PswDwm.Native]::DwmSetWindowAttribute($h, 33, [ref]$v, 4)            # Windows 11: rounded corners (with its shadow)
    $v = 0x00383838; [void][PswDwm.Native]::DwmSetWindowAttribute($h, 34, [ref]$v, 4)   # Windows 11: thin grey edge
  } catch { }
  $Window.Add_ContentRendered({
    try { $h = (New-Object System.Windows.Interop.WindowInteropHelper $this).Handle
          [PswDwm.Native]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero); [PswDwm.Native]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)
          [void][PswDwm.Native]::ShowWindow($h, 9); [void][PswDwm.Native]::SetForegroundWindow($h); [void][PswDwm.Native]::BringWindowToTop($h) } catch { }
    $this.Activate() | Out-Null })
}
function New-PswUiRoot([string]$Head, [string]$Text, [string[]]$Buttons, [string]$Middle = '') {
  Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase
  $e = { param($t) [Security.SecurityElement]::Escape($t) -replace "`n", '&#x0a;' }
  $b = ''; for ($i = 0; $i -lt $Buttons.Count; $i++) {
    $style = if ($i -eq 0) { 'Background="#3A86E0" Foreground="#FFFFFF" BorderBrush="#3A86E0" IsDefault="True"' } else { 'Background="#262626" Foreground="#F2F2F0" BorderBrush="#454545" Margin="12,0,0,0" MinWidth="110"' }
    if ($i -eq $Buttons.Count - 1 -and $Buttons.Count -gt 1) { $style += ' IsCancel="True"' }
    $b += "<Button x:Name=""B$($i + 1)"" Style=""{StaticResource Btn}"" Content=""$(& $e $Buttons[$i])"" BorderThickness=""1"" $style/>"
  }
  [Windows.Markup.XamlReader]::Parse(@"
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml" Background="#1B1B1B" Width="800" TextOptions.TextFormattingMode="Display" UseLayoutRounding="True" SnapsToDevicePixels="True">
  <Grid.Resources>
    <Style x:Key="Btn" TargetType="Button">
      <Setter Property="FontFamily" Value="Segoe UI Semibold"/><Setter Property="FontSize" Value="14"/>
      <Setter Property="Height" Value="40"/><Setter Property="Cursor" Value="Hand"/><Setter Property="Padding" Value="22,0"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="Button">
            <Border x:Name="B" CornerRadius="8" Background="{TemplateBinding Background}" BorderBrush="{TemplateBinding BorderBrush}"
                    BorderThickness="{TemplateBinding BorderThickness}" Padding="{TemplateBinding Padding}">
              <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="B" Property="Opacity" Value="0.88"/></Trigger>
              <Trigger Property="IsPressed" Value="True"><Setter TargetName="B" Property="Opacity" Value="0.75"/></Trigger>
              <Trigger Property="IsKeyboardFocused" Value="True"><Setter TargetName="B" Property="BorderBrush" Value="#F2F2F0"/></Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>
    <Style TargetType="RadioButton">
      <Setter Property="FontFamily" Value="Segoe UI"/><Setter Property="FontSize" Value="14"/><Setter Property="Margin" Value="0,5,0,5"/>
      <Setter Property="Foreground" Value="#F2F2F0"/><Setter Property="Cursor" Value="Hand"/><Setter Property="VerticalContentAlignment" Value="Center"/><Setter Property="Padding" Value="10,0,0,0"/>
    </Style>
  </Grid.Resources>
  <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
  <StackPanel Grid.Row="0" Margin="36,30,36,28">
    <StackPanel Orientation="Horizontal" Margin="0,0,0,18"><Grid Width="30" Height="30"><Ellipse Fill="#3A86E0"/><Path Data="M10,9 L15.5,15 L10,21 M16,9 L21.5,15 L16,21" Stroke="#1B1B1B" StrokeThickness="3.2" StrokeStartLineCap="Round" StrokeEndLineCap="Round" StrokeLineJoin="Round"/></Grid><TextBlock Margin="10,0,0,0" VerticalAlignment="Center" FontFamily="Segoe UI" FontWeight="Bold" FontSize="20"><Run Text="PSW" Foreground="#F2F2F0"/><Run Text="loader" Foreground="#3A86E0"/></TextBlock></StackPanel>
    <TextBlock Text="$(& $e $Head)" FontFamily="Segoe UI Semibold" FontSize="24" Foreground="#F2F2F0" Margin="0,0,0,16" TextWrapping="Wrap"/>
    <TextBlock Text="$(& $e $Text)" FontFamily="Segoe UI" FontSize="14" LineHeight="21" Foreground="#DADAD5" TextWrapping="Wrap"/>
    $Middle
  </StackPanel>
  <Border Grid.Row="1" Background="#151515" BorderBrush="#2C2C2C" BorderThickness="0,1,0,0" Padding="36,18,36,20">
    <StackPanel Orientation="Horizontal">$b</StackPanel>
  </Border>
</Grid>
"@)
}
function Show-PswUiRoot($Root, [string]$Bar, [string]$Preview) {
  if ($Preview) {
    $Root.Measure([System.Windows.Size]::new([double]::PositiveInfinity, [double]::PositiveInfinity)); $Root.Arrange([System.Windows.Rect]::new($Root.DesiredSize)); $Root.UpdateLayout()
    $bmp = [System.Windows.Media.Imaging.RenderTargetBitmap]::new([int]($Root.ActualWidth * 2), [int]($Root.ActualHeight * 2), 192, 192, [System.Windows.Media.PixelFormats]::Pbgra32)
    $bmp.Render($Root); $enc = New-Object System.Windows.Media.Imaging.PngBitmapEncoder; $enc.Frames.Add([System.Windows.Media.Imaging.BitmapFrame]::Create($bmp))
    $fs = [IO.File]::Create($Preview); $enc.Save($fs); $fs.Close(); return
  }
  $w = New-Object System.Windows.Window
  $w.Title = $Bar; $w.Content = $Root; $w.SizeToContent = 'WidthAndHeight'; $w.ResizeMode = 'NoResize'
  $w.WindowStartupLocation = 'CenterScreen'; $w.Topmost = $true; $w.ShowInTaskbar = $true
  for ($i = 1; $i -le 3; $i++) { $btn = $Root.FindName("B$i"); if ($btn) { $btn.Tag = $i; $btn.Add_Click({
    $n = [int]$this.Tag
    if ($script:PswUiStay -and $script:PswUiStay.ContainsKey($n)) { try { & $script:PswUiStay[$n] } catch { } }   # opens something, the window stays
    else { $script:PswUiResult = $n; [System.Windows.Window]::GetWindow($this).Close() } }) } }
  Set-PswDarkTitle $w; [void]$w.ShowDialog()
}
function Show-PswDialog([string]$Bar, [string]$Head, [string]$Text, [string]$One, [string]$Two = '', [string]$Three = '', [string]$Preview = '', [hashtable]$Stay = @{}) {
  $btns = @($One) + @(@($Two, $Three) | Where-Object { $_ })
  $script:PswUiResult = $btns.Count; $script:PswUiStay = $Stay
  $r = New-PswUiRoot $Head $Text $btns
  Show-PswUiRoot $r $Bar $Preview
  $script:PswUiStay = @{}
  $script:PswUiResult
}
function Show-PswChoice([string]$Bar, [string]$Head, [string]$Text, [string[]]$Items, [int]$Selected, [string]$One, [string]$Two, [string]$Preview = '') {
  $e = { param($t) [Security.SecurityElement]::Escape($t) }
  $rows = ''; for ($i = 0; $i -lt $Items.Count; $i++) { $rows += "<RadioButton x:Name=""R$i"" GroupName=""C"" Content=""$(& $e $Items[$i])""$(if ($i -eq $Selected) { ' IsChecked="True"' })/>" }
  $mid = "<Border Background=""#242424"" BorderBrush=""#333333"" BorderThickness=""1"" CornerRadius=""10"" Padding=""18,10"" Margin=""0,18,0,0""><StackPanel>$rows</StackPanel></Border>"
  $script:PswUiResult = 2; $script:PswUiStay = @{}
  $r = New-PswUiRoot $Head $Text @($One, $Two) $mid
  Show-PswUiRoot $r $Bar $Preview
  if ($script:PswUiResult -ne 1) { return -1 }
  for ($i = 0; $i -lt $Items.Count; $i++) { if ($r.FindName("R$i").IsChecked) { return $i } }
  -1
}
# <<< psw-ui

# ---------------------------------------------------------------- window
$xaml = @"
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
      Width="1100" Height="720" Background="#1B1B1B" TextOptions.TextFormattingMode="Display" UseLayoutRounding="True" SnapsToDevicePixels="True">
  <Grid.Resources>
    <Style x:Key="Btn" TargetType="Button">
      <Setter Property="FontFamily" Value="Segoe UI Semibold"/><Setter Property="FontSize" Value="13"/><Setter Property="Height" Value="34"/>
      <Setter Property="Cursor" Value="Hand"/><Setter Property="Padding" Value="16,0"/><Setter Property="Foreground" Value="#F2F2F0"/>
      <Setter Property="Background" Value="#2A2A2A"/><Setter Property="BorderBrush" Value="#3E3E3E"/><Setter Property="BorderThickness" Value="1"/>
      <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="Button">
        <Border x:Name="B" CornerRadius="5" Background="{TemplateBinding Background}" BorderBrush="{TemplateBinding BorderBrush}" BorderThickness="{TemplateBinding BorderThickness}" Padding="{TemplateBinding Padding}">
          <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/></Border>
        <ControlTemplate.Triggers>
          <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="B" Property="Opacity" Value="0.88"/></Trigger>
          <Trigger Property="IsPressed" Value="True"><Setter TargetName="B" Property="Opacity" Value="0.75"/></Trigger>
          <Trigger Property="IsEnabled" Value="False"><Setter TargetName="B" Property="Opacity" Value="0.38"/></Trigger>
        </ControlTemplate.Triggers></ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style x:Key="Primary" TargetType="Button" BasedOn="{StaticResource Btn}"><Setter Property="Background" Value="$Blue"/><Setter Property="BorderBrush" Value="$Blue"/><Setter Property="Foreground" Value="#FFFFFF"/></Style>
    <Style x:Key="Nav" TargetType="RadioButton">
      <Setter Property="Foreground" Value="#A9A9A4"/><Setter Property="FontFamily" Value="Segoe UI"/><Setter Property="FontSize" Value="14"/><Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="RadioButton">
        <Border x:Name="B" Background="Transparent" Padding="0,9" Margin="0,1">
          <Grid><Grid.ColumnDefinitions><ColumnDefinition Width="3"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
            <Border x:Name="Bar" Background="$Blue" Visibility="Hidden"/>
            <ContentPresenter Grid.Column="1" Margin="15,0,0,0"/></Grid></Border>
        <ControlTemplate.Triggers>
          <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="B" Property="Background" Value="#1C1C1C"/></Trigger>
          <Trigger Property="IsChecked" Value="True"><Setter TargetName="B" Property="Background" Value="#202020"/><Setter TargetName="Bar" Property="Visibility" Value="Visible"/><Setter Property="Foreground" Value="#FFFFFF"/><Setter Property="FontFamily" Value="Segoe UI Semibold"/></Trigger>
        </ControlTemplate.Triggers></ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style x:Key="Switch" TargetType="CheckBox">
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="CheckBox">
        <Grid Background="Transparent" Width="44" Height="22">
          <Border x:Name="Track" CornerRadius="11" Background="#2A2A2A" BorderBrush="#5A5A5A" BorderThickness="1"/>
          <Ellipse x:Name="Knob" Width="12" Height="12" Fill="#C9C9C4" HorizontalAlignment="Left" Margin="5,0,0,0"/>
        </Grid>
        <ControlTemplate.Triggers>
          <Trigger Property="IsChecked" Value="True"><Setter TargetName="Track" Property="Background" Value="$Blue"/><Setter TargetName="Track" Property="BorderBrush" Value="$Blue"/>
            <Setter TargetName="Knob" Property="HorizontalAlignment" Value="Right"/><Setter TargetName="Knob" Property="Margin" Value="0,0,5,0"/><Setter TargetName="Knob" Property="Fill" Value="#FFFFFF"/></Trigger>
        </ControlTemplate.Triggers></ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style x:Key="Card" TargetType="Border"><Setter Property="Background" Value="#1F1F1F"/><Setter Property="BorderBrush" Value="#303030"/><Setter Property="BorderThickness" Value="1"/><Setter Property="CornerRadius" Value="4"/></Style>
    <Style x:Key="PswSliderFill" TargetType="RepeatButton"><Setter Property="Focusable" Value="False"/><Setter Property="Template"><Setter.Value><ControlTemplate TargetType="RepeatButton"><Border Height="4" CornerRadius="2" Background="$Blue"/></ControlTemplate></Setter.Value></Setter></Style>
    <Style x:Key="PswSliderRest" TargetType="RepeatButton"><Setter Property="Focusable" Value="False"/><Setter Property="Template"><Setter.Value><ControlTemplate TargetType="RepeatButton"><Border Background="Transparent"/></ControlTemplate></Setter.Value></Setter></Style>
    <Style x:Key="PswSlider" TargetType="Slider"><Setter Property="Cursor" Value="Hand"/><Setter Property="IsMoveToPointEnabled" Value="True"/><Setter Property="Template"><Setter.Value><ControlTemplate TargetType="Slider">
      <Grid Height="24" Background="Transparent"><Border Height="4" CornerRadius="2" Background="#3A3A3A" VerticalAlignment="Center"/>
        <Track x:Name="PART_Track"><Track.DecreaseRepeatButton><RepeatButton Command="Slider.DecreaseLarge" Style="{StaticResource PswSliderFill}"/></Track.DecreaseRepeatButton>
          <Track.IncreaseRepeatButton><RepeatButton Command="Slider.IncreaseLarge" Style="{StaticResource PswSliderRest}"/></Track.IncreaseRepeatButton>
          <Track.Thumb><Thumb Width="16" Height="16"><Thumb.Template><ControlTemplate TargetType="Thumb"><Ellipse Fill="#F2F2F0" Stroke="$Blue" StrokeThickness="2"/></ControlTemplate></Thumb.Template></Thumb></Track.Thumb></Track></Grid>
    </ControlTemplate></Setter.Value></Setter></Style>
    <Style x:Key="Cap" TargetType="TextBlock"><Setter Property="FontFamily" Value="Segoe UI Semibold"/><Setter Property="FontSize" Value="11.5"/><Setter Property="Foreground" Value="#8A8A85"/></Style>
    <Style x:Key="Head" TargetType="TextBlock"><Setter Property="FontFamily" Value="Segoe UI Semibold"/><Setter Property="FontSize" Value="24"/><Setter Property="Foreground" Value="#F2F2F0"/></Style>
  </Grid.Resources>
  <Grid.ColumnDefinitions><ColumnDefinition Width="210"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
  <!-- sidebar -->
  <Border Background="#151515" BorderBrush="#2A2A2A" BorderThickness="0,0,1,0">
    <DockPanel Margin="0,22,0,18">
      <StackPanel DockPanel.Dock="Top" Orientation="Horizontal" Margin="18,0,0,26">
        <Grid Width="30" Height="30"><Ellipse Fill="$Blue"/><Path Data="M10,9 L15.5,15 L10,21 M16,9 L21.5,15 L16,21" Stroke="#151515" StrokeThickness="3.2" StrokeStartLineCap="Round" StrokeEndLineCap="Round" StrokeLineJoin="Round"/></Grid>
        <TextBlock Margin="10,0,0,0" VerticalAlignment="Center" FontFamily="Segoe UI" FontWeight="Bold" FontSize="20"><Run Text="PSW" Foreground="#F2F2F0"/><Run Text="loader" Foreground="$Blue"/></TextBlock>
      </StackPanel>
      <StackPanel DockPanel.Dock="Bottom" Margin="18,0,12,0">
        <Button x:Name="SideSupport" Style="{StaticResource Btn}" Height="32" Padding="12,0" Margin="0,0,6,16" HorizontalAlignment="Stretch" ToolTip="Opens the PSWloader page on Buy Me a Coffee">
          <StackPanel Orientation="Horizontal"><TextBlock Text="&#x2665;" Foreground="#E5534B" FontSize="14" VerticalAlignment="Center" Margin="0,0,8,0" RenderTransformOrigin="0.5,0.55"><TextBlock.RenderTransform><ScaleTransform/></TextBlock.RenderTransform><TextBlock.Effect><DropShadowEffect Color="#E5534B" BlurRadius="10" ShadowDepth="0" Opacity="0"/></TextBlock.Effect><TextBlock.Triggers><EventTrigger RoutedEvent="FrameworkElement.Loaded"><BeginStoryboard><Storyboard Timeline.DesiredFrameRate="40" RepeatBehavior="Forever">
            <!-- heartbeat: two beats, then a pause -->
            <DoubleAnimationUsingKeyFrames Storyboard.TargetProperty="RenderTransform.ScaleX"><EasingDoubleKeyFrame KeyTime="0:0:0" Value="1"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame><EasingDoubleKeyFrame KeyTime="0:0:0.14" Value="1.24"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame><EasingDoubleKeyFrame KeyTime="0:0:0.28" Value="1"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame><EasingDoubleKeyFrame KeyTime="0:0:0.42" Value="1.14"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame><EasingDoubleKeyFrame KeyTime="0:0:0.64" Value="1"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame><EasingDoubleKeyFrame KeyTime="0:0:1.6" Value="1"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame></DoubleAnimationUsingKeyFrames>
            <DoubleAnimationUsingKeyFrames Storyboard.TargetProperty="RenderTransform.ScaleY"><EasingDoubleKeyFrame KeyTime="0:0:0" Value="1"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame><EasingDoubleKeyFrame KeyTime="0:0:0.14" Value="1.24"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame><EasingDoubleKeyFrame KeyTime="0:0:0.28" Value="1"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame><EasingDoubleKeyFrame KeyTime="0:0:0.42" Value="1.14"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame><EasingDoubleKeyFrame KeyTime="0:0:0.64" Value="1"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame><EasingDoubleKeyFrame KeyTime="0:0:1.6" Value="1"><EasingDoubleKeyFrame.EasingFunction><SineEase EasingMode="EaseInOut"/></EasingDoubleKeyFrame.EasingFunction></EasingDoubleKeyFrame></DoubleAnimationUsingKeyFrames>
            <DoubleAnimationUsingKeyFrames Storyboard.TargetProperty="Effect.Opacity"><EasingDoubleKeyFrame KeyTime="0:0:0" Value="0"/><EasingDoubleKeyFrame KeyTime="0:0:0.14" Value="0.9"/><EasingDoubleKeyFrame KeyTime="0:0:0.64" Value="0.5"/><EasingDoubleKeyFrame KeyTime="0:0:1.3" Value="0"/><EasingDoubleKeyFrame KeyTime="0:0:1.6" Value="0"/></DoubleAnimationUsingKeyFrames>
          </Storyboard></BeginStoryboard></EventTrigger></TextBlock.Triggers></TextBlock><TextBlock Text="Support project" VerticalAlignment="Center"/></StackPanel></Button>
        <StackPanel Orientation="Horizontal"><Rectangle x:Name="SideDot" Width="8" Height="8" Fill="#7A7A75" VerticalAlignment="Center" Margin="0,2,0,0"><Rectangle.Triggers><EventTrigger RoutedEvent="FrameworkElement.Loaded"><BeginStoryboard><Storyboard Timeline.DesiredFrameRate="20"><DoubleAnimation Storyboard.TargetProperty="Opacity" From="1" To="0.35" Duration="0:0:1.2" AutoReverse="True" RepeatBehavior="Forever"><DoubleAnimation.EasingFunction><SineEase EasingMode="EaseInOut"/></DoubleAnimation.EasingFunction></DoubleAnimation></Storyboard></BeginStoryboard></EventTrigger></Rectangle.Triggers></Rectangle>
          <TextBlock x:Name="SideState" Margin="8,0,0,0" FontSize="12.5" Foreground="#C9C9C4"/></StackPanel>
        <TextBlock x:Name="SideVersion" FontSize="11.5" Foreground="#7A7A75" Margin="0,6,0,0" TextWrapping="Wrap"/>
      </StackPanel>
      <StackPanel>
        <RadioButton x:Name="NavOverview" Style="{StaticResource Nav}" GroupName="N" Content="Overview" IsChecked="True"/>
        <RadioButton x:Name="NavPower" Style="{StaticResource Nav}" GroupName="N" Content="Power &amp; Fan"/>
        <RadioButton x:Name="NavHealth" Style="{StaticResource Nav}" GroupName="N" Content="Health"/>
        <RadioButton x:Name="NavTools" Style="{StaticResource Nav}" GroupName="N" Content="Tools"/>
        <RadioButton x:Name="NavUpdates" Style="{StaticResource Nav}" GroupName="N" Content="Updates"/>
      </StackPanel>
    </DockPanel>
  </Border>
  <!-- pages -->
  <Grid Grid.Column="1" Margin="28,36,28,20">
    <!-- overview -->
    <Grid x:Name="PageOverview">
      <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="*"/></Grid.RowDefinitions>
      <DockPanel>
        <StackPanel x:Name="StatusBanner" DockPanel.Dock="Right" Orientation="Horizontal" VerticalAlignment="Center" Cursor="Hand" Background="Transparent">
          <Rectangle x:Name="StatusDot" Width="9" Height="9" Fill="#7A7A75" VerticalAlignment="Center" Margin="0,2,0,0"><Rectangle.Triggers><EventTrigger RoutedEvent="FrameworkElement.Loaded"><BeginStoryboard><Storyboard Timeline.DesiredFrameRate="20"><DoubleAnimation Storyboard.TargetProperty="Opacity" From="1" To="0.35" Duration="0:0:1.2" AutoReverse="True" RepeatBehavior="Forever"><DoubleAnimation.EasingFunction><SineEase EasingMode="EaseInOut"/></DoubleAnimation.EasingFunction></DoubleAnimation></Storyboard></BeginStoryboard></EventTrigger></Rectangle.Triggers></Rectangle>
          <TextBlock x:Name="StatusHead" Margin="8,0,0,0" FontSize="13.5" Foreground="#F2F2F0" VerticalAlignment="Center"/>
          <TextBlock x:Name="StatusText" Margin="8,0,0,0" FontSize="13.5" Foreground="#9A9A95" VerticalAlignment="Center"/>
          <TextBlock Margin="12,0,0,0" FontSize="13.5" Foreground="$Blue" VerticalAlignment="Center" Text="Health"/>
        </StackPanel>
        <TextBlock Text="Overview" Style="{StaticResource Head}"/></DockPanel>
      <Border Grid.Row="1" Style="{StaticResource Card}" Margin="0,14,0,12"><UniformGrid x:Name="Facts" Rows="1"/></Border>
      <UniformGrid x:Name="Tiles" Grid.Row="2" Columns="2" Margin="0,0,-12,0"/>
      <Grid Grid.Row="3"><Grid.ColumnDefinitions><ColumnDefinition Width="1.25*"/><ColumnDefinition Width="12"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
        <Border Style="{StaticResource Card}" Padding="16,10,16,6"><DockPanel><TextBlock DockPanel.Dock="Top" Style="{StaticResource Cap}" Text="HARDWARE" Margin="0,0,0,4"/><StackPanel x:Name="Specs"/></DockPanel></Border>
        <Border Grid.Column="2" Style="{StaticResource Card}" Padding="16,10,16,6"><DockPanel>
          <DockPanel DockPanel.Dock="Top" Margin="0,0,0,4"><TextBlock x:Name="DiskLive" DockPanel.Dock="Right" FontSize="11.5" Foreground="#8A8A85"/><TextBlock Style="{StaticResource Cap}" Text="STORAGE"/></DockPanel>
          <ScrollViewer x:Name="DiskScroll" VerticalScrollBarVisibility="Auto" VerticalAlignment="Top">
            <ScrollViewer.Resources><Style TargetType="ScrollBar"><Setter Property="Width" Value="6"/><Setter Property="MinWidth" Value="6"/><Setter Property="Template"><Setter.Value>
              <ControlTemplate TargetType="ScrollBar"><Track x:Name="PART_Track" IsDirectionReversed="True"><Track.Thumb><Thumb><Thumb.Template>
                <ControlTemplate TargetType="Thumb"><Border Background="#3C3C3C" CornerRadius="3" Margin="0,4"/></ControlTemplate></Thumb.Template></Thumb></Track.Thumb></Track></ControlTemplate>
            </Setter.Value></Setter></Style></ScrollViewer.Resources>
            <StackPanel x:Name="Disks"/></ScrollViewer></DockPanel></Border>
      </Grid>
    </Grid>
    <!-- power & fan -->
    <Grid x:Name="PagePower" Visibility="Collapsed">
      <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="*"/></Grid.RowDefinitions>
      <DockPanel Margin="0,0,0,14">
        <Border DockPanel.Dock="Right" Background="#1F1F1F" BorderBrush="#303030" BorderThickness="1" CornerRadius="14" Padding="12,5" VerticalAlignment="Center">
          <StackPanel Orientation="Horizontal">
            <Ellipse Width="7" Height="7" Fill="#4EC97A" VerticalAlignment="Center" Margin="0,0,7,0"/>
            <TextBlock x:Name="FanLiveReadout" FontFamily="Segoe UI Semibold" FontSize="12.5" Foreground="#E6E6E2" VerticalAlignment="Center" Text="SoC -  &#x00B7;  Fan -"/>
          </StackPanel>
        </Border>
        <TextBlock Text="Power &amp; Fan" Style="{StaticResource Head}"/>
      </DockPanel>
      <Border Grid.Row="1" Style="{StaticResource Card}" Padding="16,12" Margin="0,0,0,12">
        <StackPanel>
          <TextBlock Style="{StaticResource Cap}" Text="POWER PRESET" Margin="0,0,0,10"/>
          <UniformGrid Rows="1" Margin="0,0,-10,0">
            <Border x:Name="PwrEff" Background="#242424" BorderBrush="#343434" BorderThickness="1" CornerRadius="6" Padding="14,10" Margin="0,0,10,0" Cursor="Hand">
              <StackPanel>
                <TextBlock Text="Efficiency" FontFamily="Segoe UI Semibold" FontSize="14" Foreground="#F2F2F0"/>
                <TextBlock Text="CPU up to 2.4 GHz, GPU up to 1.6 GHz, clocks down when idle &#x00B7; Quietest, saves power" FontSize="11.5" Foreground="#9A9A95" Margin="0,3,0,0" TextWrapping="Wrap"/>
              </StackPanel>
            </Border>
            <Border x:Name="PwrOc" Background="#1D2B3D" BorderBrush="#3A86E0" BorderThickness="1.5" CornerRadius="6" Padding="14,10" Margin="0,0,10,0" Cursor="Hand">
              <StackPanel>
                <TextBlock Text="Performance" FontFamily="Segoe UI Semibold" FontSize="14" Foreground="#FFFFFF"/>
                <TextBlock Text="Maximum CPU and GPU clocks under load, clocks down when idle, quiet fan &#x00B7; Default" FontSize="11.5" Foreground="#C8DCF5" Margin="0,3,0,0" TextWrapping="Wrap"/>
              </StackPanel>
            </Border>
          </UniformGrid>
        </StackPanel>
      </Border>
      <!-- console light (v1.7.3): colour + brightness of the front LED, kept by ps5pwr until changed.
           v1.8.3: two rows - caption, colour name and brightness on top, the six colours below (no preview dot) -->
      <Border Grid.Row="2" Style="{StaticResource Card}" Padding="16,12" Margin="0,0,0,12">
        <StackPanel>
          <DockPanel>
            <TextBlock x:Name="LedPct" DockPanel.Dock="Right" Width="42" TextAlignment="Right" VerticalAlignment="Center" FontFamily="Segoe UI Semibold" FontSize="13" Foreground="#F2F2F0" Text="50 %"/>
            <Slider x:Name="LedSlider" DockPanel.Dock="Right" Style="{StaticResource PswSlider}" Width="200" Minimum="0" Maximum="100" Value="50" SmallChange="1" LargeChange="10" VerticalAlignment="Center" Margin="12,0,10,0"/>
            <TextBlock DockPanel.Dock="Right" Text="Brightness" FontSize="12.5" Foreground="#9A9A95" VerticalAlignment="Center"/>
            <StackPanel Orientation="Horizontal" VerticalAlignment="Center">
              <TextBlock Style="{StaticResource Cap}" Text="CONSOLE LIGHT" VerticalAlignment="Center" Margin="0,0,14,0"/>
              <TextBlock x:Name="LedName" Text="Ice blue" FontFamily="Segoe UI Semibold" FontSize="12.5" Foreground="#F2F2F0" VerticalAlignment="Center"/>
            </StackPanel>
          </DockPanel>
          <!-- v1.8.4: Mix is a preview sphere icon, separate from the presets: presets left, divider, the sphere icon -->
          <DockPanel Margin="0,10,0,0">
            <Button x:Name="LedMix" DockPanel.Dock="Right" Width="34" Height="34" Cursor="Hand" ToolTip="Mix your own colour" Focusable="False">
              <Button.Template><ControlTemplate TargetType="Button"><Grid Background="Transparent"><Ellipse x:Name="H" Stroke="#8A8A85" StrokeThickness="1.5" Opacity="0"/><ContentPresenter/></Grid>
                <ControlTemplate.Triggers><Trigger Property="IsMouseOver" Value="True"><Setter TargetName="H" Property="Opacity" Value="1"/></Trigger></ControlTemplate.Triggers></ControlTemplate></Button.Template>
              <Grid Width="34" Height="34">
                <Ellipse x:Name="LedMixIcon" Width="26" Height="26"/>
                <Ellipse x:Name="LedMixRing" Width="34" Height="34" Stroke="$Blue" StrokeThickness="2" Visibility="Collapsed"/>
              </Grid>
            </Button>
            <Border DockPanel.Dock="Right" Width="1" Background="#3A3A3A" Margin="12,4,12,4"/>
            <UniformGrid Columns="5">
            <Button x:Name="LedBlue" Style="{StaticResource Btn}" Height="30" Padding="6,0" FontSize="12" Margin="0,0,6,0"><StackPanel Orientation="Horizontal"><Ellipse Width="8" Height="8" Fill="#3A86E0" VerticalAlignment="Center" Margin="0,0,7,0"/><TextBlock Text="Blue" VerticalAlignment="Center"/></StackPanel></Button>
            <Button x:Name="LedWhite" Style="{StaticResource Btn}" Height="30" Padding="6,0" FontSize="12" Margin="0,0,6,0"><StackPanel Orientation="Horizontal"><Ellipse Width="8" Height="8" Fill="#F2F2F0" VerticalAlignment="Center" Margin="0,0,7,0"/><TextBlock Text="White" VerticalAlignment="Center"/></StackPanel></Button>
            <Button x:Name="LedAmber" Style="{StaticResource Btn}" Height="30" Padding="6,0" FontSize="12" Margin="0,0,6,0"><StackPanel Orientation="Horizontal"><Ellipse Width="8" Height="8" Fill="#E8A33D" VerticalAlignment="Center" Margin="0,0,7,0"/><TextBlock Text="Amber" VerticalAlignment="Center"/></StackPanel></Button>
            <Button x:Name="LedIce" Style="{StaticResource Btn}" Height="30" Padding="6,0" FontSize="12" Margin="0,0,6,0"><StackPanel Orientation="Horizontal"><Ellipse Width="8" Height="8" Fill="#9ED8FF" VerticalAlignment="Center" Margin="0,0,7,0"/><TextBlock Text="Ice blue" VerticalAlignment="Center"/></StackPanel></Button>
            <Button x:Name="LedPurple" Style="{StaticResource Btn}" Height="30" Padding="6,0" FontSize="12"><StackPanel Orientation="Horizontal"><Ellipse Width="8" Height="8" Fill="#A970FF" VerticalAlignment="Center" Margin="0,0,7,0"/><TextBlock Text="Purple" VerticalAlignment="Center"/></StackPanel></Button>
            </UniformGrid>
          </DockPanel>
          <Popup x:Name="LedMixPop" PlacementTarget="{Binding ElementName=LedMix}" Placement="Bottom" VerticalOffset="8" StaysOpen="False" AllowsTransparency="True" PopupAnimation="Fade">
            <Border Background="#242424" BorderBrush="#3A3A3A" BorderThickness="1" CornerRadius="8" Padding="18,14,18,16" Margin="0,0,6,6">
              <Border.Effect><DropShadowEffect BlurRadius="14" ShadowDepth="3" Opacity="0.45"/></Border.Effect>
              <StackPanel Width="200">
                <TextBlock Text="Mix your own colour" FontFamily="Segoe UI Semibold" FontSize="13.5" Foreground="#F2F2F0" Margin="0,0,0,12"/>
                <Grid Width="180" Height="180" HorizontalAlignment="Center">
                  <Ellipse x:Name="LedSphere" Width="180" Height="180" Cursor="Hand"/>
                  <Canvas x:Name="LedSphereCanvas" Width="180" Height="180" IsHitTestVisible="False">
                    <Ellipse x:Name="LedKnob" Width="16" Height="16" Stroke="#FFFFFF" StrokeThickness="2.5"><Ellipse.Effect><DropShadowEffect BlurRadius="4" ShadowDepth="0" Opacity="0.8"/></Ellipse.Effect></Ellipse>
                  </Canvas>
                </Grid>
                <UniformGrid Columns="3" Margin="0,12,0,0">
                  <StackPanel HorizontalAlignment="Center"><TextBlock Text="Blue" FontSize="11" Foreground="#3A86E0" HorizontalAlignment="Center"/><TextBlock x:Name="LedMixB" FontFamily="Segoe UI Semibold" FontSize="12.5" Foreground="#F2F2F0" HorizontalAlignment="Center"/></StackPanel>
                  <StackPanel HorizontalAlignment="Center"><TextBlock Text="White" FontSize="11" Foreground="#D8D8D4" HorizontalAlignment="Center"/><TextBlock x:Name="LedMixW" FontFamily="Segoe UI Semibold" FontSize="12.5" Foreground="#F2F2F0" HorizontalAlignment="Center"/></StackPanel>
                  <StackPanel HorizontalAlignment="Center"><TextBlock Text="Amber" FontSize="11" Foreground="#E8A33D" HorizontalAlignment="Center"/><TextBlock x:Name="LedMixA" FontFamily="Segoe UI Semibold" FontSize="12.5" Foreground="#F2F2F0" HorizontalAlignment="Center"/></StackPanel>
                </UniformGrid>
              </StackPanel>
            </Border>
          </Popup>
        </StackPanel>
      </Border>
      <Border Grid.Row="3" Style="{StaticResource Card}" Padding="16,12">
        <Grid>
          <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="*"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
          <DockPanel Margin="0,0,0,10">
            <StackPanel DockPanel.Dock="Right" Orientation="Horizontal">
              <Button x:Name="FanSilent" Style="{StaticResource Btn}" Content="Silent" Height="28" Padding="12,0" FontSize="12" Margin="0,0,6,0"/>
              <Button x:Name="FanBalanced" Style="{StaticResource Primary}" Content="Balanced" Height="28" Padding="12,0" FontSize="12" Margin="0,0,6,0"/>
              <Button x:Name="FanPerf" Style="{StaticResource Btn}" Content="Performance" Height="28" Padding="12,0" FontSize="12" Margin="0,0,6,0"/>
              <Button x:Name="FanCustom" Style="{StaticResource Btn}" Content="Custom" Height="28" Padding="12,0" FontSize="12"/>
            </StackPanel>
            <StackPanel VerticalAlignment="Center">
              <TextBlock Style="{StaticResource Cap}" Text="FAN CURVE"/>
              <TextBlock x:Name="FanHint" FontSize="11.5" Foreground="#8A8A85" Margin="0,2,0,0" Text="Drag points to adjust &#x00B7; Click graph to add (max 8) &#x00B7; Right-click point to remove"/>
            </StackPanel>
          </DockPanel>
          <Border Grid.Row="1" Background="#161616" BorderBrush="#2C2C2C" BorderThickness="1" CornerRadius="6" Padding="4" Margin="0,0,0,12">
            <Canvas x:Name="FanCanvas" Background="Transparent" ClipToBounds="True" Cursor="Cross"/>
          </Border>
          <DockPanel Grid.Row="2">
            <StackPanel DockPanel.Dock="Right" Orientation="Horizontal">
              <Button x:Name="FanReset" Style="{StaticResource Btn}" Content="Reset" Margin="0,0,8,0"/>
              <Button x:Name="FanApply" Style="{StaticResource Primary}" Content="Apply" MinWidth="92"/>
            </StackPanel>
            <TextBlock x:Name="PwrStatus" FontSize="12.5" Foreground="#9A9A95" VerticalAlignment="Center" Text="Changes apply live within 1 second &#x00B7; Emergency 100 % at 90 &#x00B0;C."/>
          </DockPanel>
        </Grid>
      </Border>
    </Grid>
    <!-- health -->
    <Grid x:Name="PageHealth" Visibility="Collapsed">
      <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="*"/></Grid.RowDefinitions>
      <DockPanel>
        <StackPanel DockPanel.Dock="Right" Orientation="Horizontal" VerticalAlignment="Center">
          <Button x:Name="FixNow" Style="{StaticResource Btn}" IsEnabled="False" Margin="0,0,10,0" Content="Troubleshoot"/>
          <Button x:Name="CheckNow" Style="{StaticResource Primary}" Content="Check now"/>
        </StackPanel>
        <TextBlock Text="Health" Style="{StaticResource Head}"/></DockPanel>
      <TextBlock x:Name="HealthSub" Grid.Row="1" FontSize="13" Foreground="#9A9A95" Margin="0,6,0,14" TextWrapping="Wrap"/>
      <Border Grid.Row="2" Style="{StaticResource Card}" Padding="16,4">
        <ScrollViewer VerticalScrollBarVisibility="Auto">
          <ScrollViewer.Resources><Style TargetType="ScrollBar"><Setter Property="Width" Value="8"/><Setter Property="MinWidth" Value="8"/><Setter Property="Template"><Setter.Value>
            <ControlTemplate TargetType="ScrollBar"><Track x:Name="PART_Track" IsDirectionReversed="True"><Track.Thumb><Thumb><Thumb.Template>
              <ControlTemplate TargetType="Thumb"><Border Background="#3C3C3C" CornerRadius="4" Margin="0,4"/></ControlTemplate></Thumb.Template></Thumb></Track.Thumb></Track></ControlTemplate>
          </Setter.Value></Setter></Style></ScrollViewer.Resources>
          <StackPanel x:Name="HealthList" Margin="0,0,12,0"/></ScrollViewer></Border>
    </Grid>
    <!-- tools -->
    <StackPanel x:Name="PageTools" Visibility="Collapsed">
      <TextBlock Text="Tools" Style="{StaticResource Head}" Margin="0,0,0,14"/>
      <Border Style="{StaticResource Card}"><StackPanel x:Name="ToolsHelp"/></Border>
      <Border Style="{StaticResource Card}" Padding="22,14" Margin="0,12,0,0">
        <DockPanel>
          <CheckBox x:Name="ToolAutostart" DockPanel.Dock="Right" Style="{StaticResource Switch}" VerticalAlignment="Center" Margin="16,0,0,0"/>
          <StackPanel><TextBlock Text="Start with Windows" FontFamily="Segoe UI Semibold" FontSize="14" Foreground="#F2F2F0"/>
            <TextBlock FontSize="12.5" Foreground="#9A9A95" TextWrapping="Wrap" Text="Open the PSWloader Dashboard in front when you sign in. Closing it keeps it running in the notification area, where it keeps checking PSWloader and notifies you of problems."/></StackPanel>
        </DockPanel>
      </Border>
    </StackPanel>
    <!-- updates -->
    <StackPanel x:Name="PageUpdates" Visibility="Collapsed">
      <TextBlock Text="Updates" Style="{StaticResource Head}" Margin="0,0,0,14"/>
      <Border Style="{StaticResource Card}" Padding="22,18">
        <StackPanel>
          <Grid><Grid.ColumnDefinitions><ColumnDefinition Width="*"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
            <StackPanel><TextBlock Style="{StaticResource Cap}" Text="INSTALLED"/><TextBlock x:Name="UpdInstalled" FontFamily="Segoe UI Semibold" FontSize="20" Foreground="#F2F2F0" Margin="0,4,0,0"/><TextBlock x:Name="UpdFirmware" FontSize="12.5" Foreground="#9A9A95" Margin="0,2,0,0"/></StackPanel>
            <StackPanel Grid.Column="1"><TextBlock x:Name="UpdLatestCap" Style="{StaticResource Cap}" Text="LATEST RELEASE"/><TextBlock x:Name="UpdLatest" FontFamily="Segoe UI Semibold" FontSize="20" Foreground="#F2F2F0" Margin="0,4,0,0" Text="-"/><TextBlock x:Name="UpdLatestDate" FontSize="12.5" Foreground="#9A9A95" Margin="0,2,0,0"/></StackPanel>
          </Grid>
          <TextBlock x:Name="UpdState" FontSize="13.5" Foreground="#DADAD5" Margin="0,18,0,16" TextWrapping="Wrap" Text="Look for a new PSWloader release on GitHub."/>
          <StackPanel Orientation="Horizontal">
            <Button x:Name="UpdCheck" Style="{StaticResource Primary}" Content="Check for updates"/>
            <Button x:Name="UpdInstall" Style="{StaticResource Btn}" Content="Download and install" Margin="10,0,0,0" IsEnabled="False"/>
            <Button x:Name="UpdNotes" Style="{StaticResource Btn}" Content="Release notes" Margin="10,0,0,0"/>
          </StackPanel>
          <TextBlock FontSize="12" Foreground="#7A7A75" Margin="0,14,0,0" TextWrapping="Wrap" Text="Installing an update needs administrator rights (drivers are installed)."/>
        </StackPanel>
      </Border>
      <Border Style="{StaticResource Card}" Padding="22,14" Margin="0,12,0,0">
        <DockPanel>
          <CheckBox x:Name="UpdAuto" DockPanel.Dock="Right" Style="{StaticResource Switch}" VerticalAlignment="Center" Margin="16,0,0,0"/>
          <StackPanel><TextBlock Text="Automatic update check" FontFamily="Segoe UI Semibold" FontSize="14" Foreground="#F2F2F0"/>
            <TextBlock FontSize="12.5" Foreground="#9A9A95" TextWrapping="Wrap" Text="Look for a new PSWloader release at every sign-in and offer it. When this is off, look for updates here."/></StackPanel>
        </DockPanel>
      </Border>
      <Border Style="{StaticResource Card}" Padding="22,14" Margin="0,12,0,0">
        <DockPanel>
          <CheckBox x:Name="UpdBeta" DockPanel.Dock="Right" Style="{StaticResource Switch}" VerticalAlignment="Center" Margin="16,0,0,0"/>
          <StackPanel><TextBlock Text="Beta versions" FontFamily="Segoe UI Semibold" FontSize="14" Foreground="#F2F2F0"/>
            <TextBlock FontSize="12.5" Foreground="#9A9A95" TextWrapping="Wrap" Text="Also offer beta releases. Beta versions are experimental: drivers can stop working or your installation can be damaged. Use them at your own risk. An update is only offered when it is newer than the installed version."/></StackPanel>
        </DockPanel>
      </Border>
    </StackPanel>
    <!-- support (v1.7): a page of the Dashboard, opened by "Support project" in the sidebar -->
    <StackPanel x:Name="PageSupport" Visibility="Collapsed">
      <TextBlock Text="Support PSWloader" Style="{StaticResource Head}" Margin="0,0,0,14"/>
      <Border Style="{StaticResource Card}" Padding="26,24">
        <Grid>
          <Grid.ColumnDefinitions><ColumnDefinition Width="*"/><ColumnDefinition Width="Auto"/></Grid.ColumnDefinitions>
          <StackPanel Margin="0,0,32,0">
            <TextBlock FontFamily="Segoe UI Semibold" FontSize="18" Foreground="#F2F2F0" TextWrapping="Wrap" Text="Thank you for wanting to support PSWloader!"/>
            <TextBlock FontSize="13.5" LineHeight="21" Foreground="#DADAD5" TextWrapping="Wrap" Margin="0,10,0,0"
                       Text="PSWloader is a personal project without commercial purpose, built in my free time. If you enjoy using it, a contribution on Buy Me a Coffee is a great way to say thanks and helps the project keep going."/>
            <Border Background="#1B2636" BorderBrush="#2A4466" BorderThickness="1" CornerRadius="10" Padding="16,12" Margin="0,18,0,0">
              <Grid><Grid.ColumnDefinitions><ColumnDefinition Width="Auto"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
                <TextBlock Text="&#x2665;" Foreground="#E5534B" FontSize="16" Margin="0,0,12,0" VerticalAlignment="Top"/>
                <TextBlock Grid.Column="1" FontSize="13.5" LineHeight="21" Foreground="#DADAD5" TextWrapping="Wrap"
                           Text="Every supporter will be listed in the Dashboard and in the update notes of future releases - with the name you use on Buy Me a Coffee."/></Grid>
            </Border>
            <TextBlock FontSize="13.5" Foreground="#9A9A95" TextWrapping="Wrap" Margin="0,18,0,14" Text="Open the page with the button, or scan the code with your phone."/>
            <Button x:Name="SupportOpen" Style="{StaticResource Btn}" HorizontalAlignment="Left" Background="#FFDD00" BorderBrush="#FFDD00" Foreground="#1B1B1B" Content="Open Buy Me a Coffee"/>
          </StackPanel>
          <Border Grid.Column="1" VerticalAlignment="Top" Background="#242424" BorderBrush="#333333" BorderThickness="1" CornerRadius="12" Padding="14,14,14,8">
            <StackPanel>
              <Border Background="White" CornerRadius="6" Padding="12"><Image x:Name="SupportQr" Width="150" Height="150" RenderOptions.BitmapScalingMode="NearestNeighbor"/></Border>
              <TextBlock Text="Scan with Phone" FontFamily="Segoe UI Semibold" FontSize="13" Foreground="#B4B4AE" HorizontalAlignment="Center" Margin="0,8,0,0"/>
            </StackPanel>
          </Border>
        </Grid>
      </Border>
    </StackPanel>
  </Grid>
  <!-- loading screen (v1.7): over the whole window until the data is there; the bar follows the real steps -->
  <Grid x:Name="LoadOverlay" Grid.ColumnSpan="2" Background="#1B1B1B">
    <StackPanel VerticalAlignment="Center" HorizontalAlignment="Center" Width="420">
      <StackPanel Orientation="Horizontal" HorizontalAlignment="Center" Margin="0,0,0,28">
        <Grid Width="40" Height="40"><Ellipse Fill="$Blue"/><Path Data="M13.3,12 L20.7,20 L13.3,28 M21.3,12 L28.7,20 L21.3,28" Stroke="#1B1B1B" StrokeThickness="4.2" StrokeStartLineCap="Round" StrokeEndLineCap="Round" StrokeLineJoin="Round"/></Grid>
        <TextBlock Margin="13,0,0,0" VerticalAlignment="Center" FontFamily="Segoe UI" FontWeight="Bold" FontSize="27"><Run Text="PSW" Foreground="#F2F2F0"/><Run Text="loader" Foreground="$Blue"/></TextBlock>
      </StackPanel>
      <TextBlock Text="Loading PSWloader Dashboard..." FontFamily="Segoe UI Semibold" FontSize="17" Foreground="#F2F2F0" HorizontalAlignment="Center"/>
      <Border Background="#2A2A2A" CornerRadius="3" Height="6" Margin="0,20,0,0" ClipToBounds="True">
        <Border x:Name="LoadBar" Background="$Blue" CornerRadius="3" HorizontalAlignment="Left" Width="0"/>
      </Border>
      <DockPanel Margin="0,10,0,0">
        <TextBlock x:Name="LoadPct" DockPanel.Dock="Right" FontSize="12" Foreground="#8A8A85" Text="0 %"/>
        <TextBlock x:Name="LoadStep" FontSize="12" Foreground="#8A8A85" Text="Starting"/>
      </DockPanel>
    </StackPanel>
  </Grid>
</Grid>
"@
$root = [Windows.Markup.XamlReader]::Parse($xaml)
$u = @{}; foreach ($n in 'LedMixIcon','LedMixRing','LedPurple','LedName','LedMix','LedMixPop','LedSphere','LedKnob','LedMixB','LedMixW','LedMixA','LedIce','LedPct','LedSlider','LedBlue','LedWhite','LedAmber','LoadOverlay','LoadBar','LoadPct','LoadStep','SideSupport','PageSupport','SupportQr','SupportOpen','SideDot','SideState','SideVersion','NavOverview','NavPower','NavHealth','NavTools','NavUpdates','PageOverview','PagePower','PageHealth','PageTools','PageUpdates',
                      'Facts','StatusBanner','StatusDot','StatusHead','StatusText','Tiles','Specs','Disks','DiskScroll','DiskLive',
                      'FanLiveReadout','FanHint','PwrEff','PwrOc','FanSilent','FanBalanced','FanPerf','FanCustom','FanCanvas','FanReset','FanApply','PwrStatus',
                      'FixNow','CheckNow','HealthSub','HealthList','ToolsHelp',
                      'UpdInstalled','UpdFirmware','UpdLatest','UpdLatestDate','UpdLatestCap','UpdState','UpdCheck','UpdInstall','UpdNotes','UpdBeta','UpdAuto','ToolAutostart') { $u[$n] = $root.FindName($n) }
$bc = New-Object System.Windows.Media.BrushConverter
function Br([string]$c) { $bc.ConvertFromString($c) }
function T([string]$Text, [double]$Size = 13, [string]$Color = '#B4B4AE', [string]$Font = 'Segoe UI') {
  $t = New-Object System.Windows.Controls.TextBlock; $t.Text = $Text; $t.FontSize = $Size; $t.Foreground = (Br $Color); $t.FontFamily = $Font; $t.TextWrapping = 'Wrap'; $t }
function Size([double]$Bytes) { if ($Bytes -ge 1TB) { '{0:0.0} TB' -f ($Bytes / 1TB) } elseif ($Bytes -ge 1GB) { '{0:0} GB' -f ($Bytes / 1GB) } else { '{0:0} MB' -f ($Bytes / 1MB) } }
function Rate([double]$B) { if ($B -ge 1MB) { '{0:0.0} MB/s' -f ($B / 1MB) } elseif ($B -ge 1KB) { '{0:0} KB/s' -f ($B / 1KB) } else { '{0:0} B/s' -f $B } }

# ---------------------------------------------------------------- data (everything read on this PC - nothing fixed in the script)
# v1.2 (the window took 5-10 s to appear): the data is read by script text that runs in a background
# runspace after the window is shown, and with direct CIM classes instead of the Storage and NetAdapter modules
# (measured on the console: Get-PhysicalDisk 2.1 s, Win32_Processor 1.0 s, Get-NetAdapter 0.8 s, Get-Partition/Volume
# 0.45 s -> MSFT_* classes 0.2 s). The number of cores comes from Win32_Processor in a second runspace.
$InfoScript = @'
param($Data, $ChecksFile, $Prog)
function Step([int]$n, [string]$t) { if ($Prog) { $Prog.Info = $n; $Prog.Text = $t } }   # v1.7: real progress for the loading screen (8 steps)
Step 1 'Reading the PSWloader version'
[Threading.Thread]::CurrentThread.CurrentCulture = [Globalization.CultureInfo]::GetCultureInfo('en-GB')
$i = @{}
$vj = $null; try { $vj = Get-Content "$Data\version.json" -Raw | ConvertFrom-Json } catch { }
$i.Version = if ($vj -and $vj.version) { $vj.version } else { 'unknown' }
$i.Firmware = [string](Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS' -ErrorAction SilentlyContinue).BIOSVersion
if ($i.Firmware -notmatch 'r\d+\.\d+') { $i.Firmware = [string](Get-CimInstance Win32_BIOS -ErrorAction SilentlyContinue).SMBIOSBIOSVersion }   # v1.3: the registry value can be empty
$ch = $null; try { $ch = Get-Content $ChecksFile -Raw | ConvertFrom-Json } catch { }
$i.Checks = $ch; $i.Console = if ($ch -and $ch.console) { $ch.console } else { $null }
Step 2 'Reading Windows'
$cv = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
$os = Get-CimInstance Win32_OperatingSystem
$i.Windows = ($os.Caption -replace 'Microsoft ', ''); $i.WinVer = "$($cv.DisplayVersion)"; $i.WinBuild = "$($cv.CurrentBuild).$($cv.UBR)"
$i.Boot = $os.LastBootUpTime
Step 3 'Reading the processor'
$i.Cpu = ([string](Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\0' -ErrorAction SilentlyContinue).ProcessorNameString).Trim()
$i.Threads = [Environment]::ProcessorCount; $i.Cores = 0
Step 4 'Reading the graphics card'
$vc = Get-CimInstance Win32_VideoController | Where-Object { $_.PNPDeviceID -match 'VEN_1002' } | Select-Object -First 1
if (-not $vc) { $vc = Get-CimInstance Win32_VideoController | Select-Object -First 1 }
$i.Gpu = $vc.Name; $i.GpuDriver = $vc.DriverVersion; $i.Vram = $null
foreach ($k in Get-ChildItem 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}' -ErrorAction SilentlyContinue) {
  $q = (Get-ItemProperty $k.PSPath -Name 'HardwareInformation.qwMemorySize' -ErrorAction SilentlyContinue).'HardwareInformation.qwMemorySize'; if ($q) { $i.Vram = [uint64]$q; break } }
Step 5 'Reading the display'
$i.Display = if ($vc.CurrentHorizontalResolution) { "$($vc.CurrentHorizontalResolution) x $($vc.CurrentVerticalResolution), $($vc.CurrentRefreshRate) Hz" } else { 'no display' }
$mon = Get-CimInstance -Namespace root\wmi WmiMonitorID -ErrorAction SilentlyContinue | Select-Object -First 1
$i.Monitor = if ($mon -and $mon.UserFriendlyName) { -join ($mon.UserFriendlyName | Where-Object { $_ } | ForEach-Object { [char]$_ }) } else { '' }
$i.RamTotal = [double](Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory
Step 6 'Reading the drives'
# storage: only drives with a medium (empty card-reader slots report no size)
$ns = 'root/Microsoft/Windows/Storage'
$parts = @(Get-CimInstance -Namespace $ns -ClassName MSFT_Partition -ErrorAction SilentlyContinue | Where-Object { $_.DriveLetter -and [int]$_.DriveLetter -ne 0 })
$vols = @(Get-CimInstance -Namespace $ns -ClassName MSFT_Volume -ErrorAction SilentlyContinue | Where-Object { $_.DriveLetter -and [int]$_.DriveLetter -ne 0 })
$i.Disks = @(Get-CimInstance -Namespace $ns -ClassName MSFT_PhysicalDisk -ErrorAction SilentlyContinue | Where-Object { $_.Size -gt 0 } | Sort-Object { [int]$_.DeviceId } | ForEach-Object {
  $dn = [int]$_.DeviceId; $letters = @($parts | Where-Object { [int]$_.DiskNumber -eq $dn } | ForEach-Object { $_.DriveLetter })
  [pscustomobject]@{ Name = $_.FriendlyName; Size = [double]$_.Size; Bus = $(switch ([int]$_.BusType) { 17 { 'NVMe' } 7 { 'USB' } 11 { 'SATA' } default { '' } })
                     Vols = @($vols | Where-Object { $letters -contains $_.DriveLetter } | ForEach-Object { [pscustomobject]@{ DriveLetter = [string]$_.DriveLetter; Size = [double]$_.Size; SizeRemaining = [double]$_.SizeRemaining } }) } })
Step 7 'Reading the network'
$na = @(Get-CimInstance -Namespace root/StandardCimv2 -ClassName MSFT_NetAdapter -ErrorAction SilentlyContinue | Where-Object { $_.MediaConnectState -eq 1 -and -not $_.Virtual })
$i.Net = if ($na.Count) { ($na | ForEach-Object { $sp = [double]$_.Speed; "$(switch ([int]$_.NdisPhysicalMedium) { 9 { 'Wi-Fi' } 14 { 'Ethernet' } 10 { 'Bluetooth' } default { $_.Name } }) $(if ($sp -ge 1e9) { '{0:0.#} Gbps' -f ($sp / 1e9) } else { '{0:0} Mbps' -f ($sp / 1e6) })" }) -join ', ' } else { 'not connected' }
Step 8 'Done'
$i
'@
function Get-Info { & ([scriptblock]::Create($InfoScript)) $Data $ChecksFile }

# v1.4: lightweight background refresh for dynamic hardware state (monitor/resolution, network adapters/speed,
# storage/USB drives & free space, GPU driver/VRAM, and external checks.json updates) - never blocks the UI thread.
$DynScript = @'
param($ChecksFile, $LastChecksTicks, $DoLive)
[Threading.Thread]::CurrentThread.CurrentCulture = [Globalization.CultureInfo]::GetCultureInfo('en-GB')
$d = @{}
$vc = Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Where-Object { $_.PNPDeviceID -match 'VEN_1002' } | Select-Object -First 1
if (-not $vc) { $vc = Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Select-Object -First 1 }
if ($vc) {
  $d.Gpu = $vc.Name; $d.GpuDriver = $vc.DriverVersion
  $d.Display = if ($vc.CurrentHorizontalResolution) { "$($vc.CurrentHorizontalResolution) x $($vc.CurrentVerticalResolution), $($vc.CurrentRefreshRate) Hz" } else { 'no display' }
}
$mon = Get-CimInstance -Namespace root\wmi WmiMonitorID -ErrorAction SilentlyContinue | Select-Object -First 1
$d.Monitor = if ($mon -and $mon.UserFriendlyName) { -join ($mon.UserFriendlyName | Where-Object { $_ } | ForEach-Object { [char]$_ }) } else { '' }
$na = @(Get-CimInstance -Namespace root/StandardCimv2 -ClassName MSFT_NetAdapter -ErrorAction SilentlyContinue | Where-Object { $_.MediaConnectState -eq 1 -and -not $_.Virtual })
$d.Net = if ($na.Count) { ($na | ForEach-Object { $sp = [double]$_.Speed; "$(switch ([int]$_.NdisPhysicalMedium) { 9 { 'Wi-Fi' } 14 { 'Ethernet' } 10 { 'Bluetooth' } default { $_.Name } }) $(if ($sp -ge 1e9) { '{0:0.#} Gbps' -f ($sp / 1e9) } else { '{0:0} Mbps' -f ($sp / 1e6) })" }) -join ', ' } else { 'not connected' }
$ns = 'root/Microsoft/Windows/Storage'
$parts = @(Get-CimInstance -Namespace $ns -ClassName MSFT_Partition -ErrorAction SilentlyContinue | Where-Object { $_.DriveLetter -and [int]$_.DriveLetter -ne 0 })
$vols = @(Get-CimInstance -Namespace $ns -ClassName MSFT_Volume -ErrorAction SilentlyContinue | Where-Object { $_.DriveLetter -and [int]$_.DriveLetter -ne 0 })
$d.Disks = @(Get-CimInstance -Namespace $ns -ClassName MSFT_PhysicalDisk -ErrorAction SilentlyContinue | Where-Object { $_.Size -gt 0 } | Sort-Object { [int]$_.DeviceId } | ForEach-Object {
  $dn = [int]$_.DeviceId; $letters = @($parts | Where-Object { [int]$_.DiskNumber -eq $dn } | ForEach-Object { $_.DriveLetter })
  [pscustomobject]@{ Name = $_.FriendlyName; Size = [double]$_.Size; Bus = $(switch ([int]$_.BusType) { 17 { 'NVMe' } 7 { 'USB' } 11 { 'SATA' } default { '' } })
                     Vols = @($vols | Where-Object { $letters -contains $_.DriveLetter } | ForEach-Object { [pscustomobject]@{ DriveLetter = [string]$_.DriveLetter; Size = [double]$_.Size; SizeRemaining = [double]$_.SizeRemaining } }) } })
if ($DoLive) {   # v1.6: live checks (cheap, every 30 s) - the drive test and the driver/firmware checks stay in the periodic check
  $lc = New-Object System.Collections.Generic.List[object]
  $c = Get-CimInstance Win32_LogicalDisk -Filter "DeviceID='$($env:SystemDrive)'" -ErrorAction SilentlyContinue
  if ($c -and $c.Size) { $gb = [math]::Round($c.FreeSpace / 1e9, 1)
    $lc.Add([pscustomobject]@{ state = $(if ($gb -lt 3) { 2 } elseif ($gb -lt 10) { 1 } else { 0 }); name = 'Free space'; detail = $(if ($gb -lt 3) { "Only $gb GB free on $($env:SystemDrive). Windows needs more room to run and update." } elseif ($gb -lt 10) { "$gb GB free on $($env:SystemDrive) - getting low." } else { "$gb GB free on $($env:SystemDrive)." }) }) }
  # same rule as the periodic check: code 28 = no driver - about 20 Sony PCI functions of the console have none (expected)
  $bad = @(Get-CimInstance Win32_PnPEntity -Filter 'ConfigManagerErrorCode <> 0' -ErrorAction SilentlyContinue | Where-Object { $_.ConfigManagerErrorCode -notin 0, 28 })
  $lc.Add([pscustomobject]@{ state = $(if ($bad.Count) { 1 } else { 0 }); name = 'Other devices'; detail = $(if ($bad.Count) { "$($bad.Count) device(s) with a problem: $((@($bad | Select-Object -First 3 | ForEach-Object { "$($_.Name) (code $($_.ConfigManagerErrorCode))" })) -join ', ')." } else { 'No device reports a problem.' }) })
  $wp = Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\ps5wifi\Parameters' -ErrorAction SilentlyContinue
  if ($wp -and $null -ne $wp.Stage -and @(Get-CimInstance Win32_PnPEntity -Filter "Service='ps5wifi'" -ErrorAction SilentlyContinue).Count) {
    $hung = ([int]$wp.FwHung -eq 1) -or ([int]$wp.Stage -lt 10)
    $lc.Add([pscustomobject]@{ state = $(if ($hung) { 2 } else { 0 }); name = 'Wi-Fi'; detail = $(if ($hung) { 'The Wi-Fi chip stopped responding. Shut the console down completely (a restart is not enough) to bring Wi-Fi back.' } else { 'The Wi-Fi chip is answering.' }) }) }
  $up = @(Get-CimInstance -Namespace root/StandardCimv2 -ClassName MSFT_NetAdapter -ErrorAction SilentlyContinue | Where-Object { $_.MediaConnectState -eq 1 -and -not $_.Virtual })
  $lc.Add([pscustomobject]@{ state = $(if ($up.Count) { 0 } else { 1 }); name = 'Network'; detail = $(if ($up.Count) { "Connected ($((@($up | ForEach-Object { switch ([int]$_.NdisPhysicalMedium) { 9 { 'Wi-Fi' } 14 { 'Ethernet' } 10 { 'Bluetooth' } default { $_.Name } } })) -join ', '))." } else { 'Not connected to any network.' }) })
  $cf1 = Get-Item -LiteralPath $ChecksFile -ErrorAction SilentlyContinue
  $since = if ($cf1) { $cf1.LastWriteTime } else { (Get-Date).AddDays(-7) }
  $dumps = @(Get-ChildItem "$env:SystemRoot\Minidump" -Filter *.dmp -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $since })
  if ($dumps.Count) { $lc.Add([pscustomobject]@{ state = 1; name = 'Crashes'; detail = "Windows stopped with an error since the last full check ($(@($dumps | Sort-Object LastWriteTime)[-1].LastWriteTime.ToString('dd.MM. HH:mm'))). If it happens again, create a support zip under Tools." }) }
  $d.Live = @($lc.ToArray())
}
$cf = Get-Item -LiteralPath $ChecksFile -ErrorAction SilentlyContinue
if ($cf -and $cf.LastWriteTimeUtc.Ticks -gt [int64]$LastChecksTicks) {
  try { $d.Checks = Get-Content $ChecksFile -Raw | ConvertFrom-Json; $d.ChecksTicks = $cf.LastWriteTimeUtc.Ticks } catch { }
}
$d
'@

# live values: Windows performance counters + the PS5 thermal log (C:\ps5-work\thermal-manager.jsonl, written by the
# ThermalManager every few seconds: SoC temperature, fan duty, GPU clock and load). History: 60 samples, one per second.
$script:Hist = @{ cpu = New-Object System.Collections.Generic.List[double]; gpu = New-Object System.Collections.Generic.List[double]
                  ram = New-Object System.Collections.Generic.List[double]; temp = New-Object System.Collections.Generic.List[double] }
$script:Pc = $null
$CounterScript = @'
  $c = @{}
  try { $c.cpu = New-Object Diagnostics.PerformanceCounter('Processor Information', '% Processor Utility', '_Total'); [void]$c.cpu.NextValue() }
  catch { try { $c.cpu = New-Object Diagnostics.PerformanceCounter('Processor', '% Processor Time', '_Total'); [void]$c.cpu.NextValue() } catch { $c.cpu = $null } }
  try { $c.mem = New-Object Diagnostics.PerformanceCounter('Memory', 'Available Bytes'); [void]$c.mem.NextValue() } catch { $c.mem = $null }
  try { $c.disk = New-Object Diagnostics.PerformanceCounter('PhysicalDisk', '% Idle Time', '_Total'); [void]$c.disk.NextValue() } catch { $c.disk = $null }
  $c.rx = @(); $c.tx = @()
  try { foreach ($n in (New-Object Diagnostics.PerformanceCounterCategory('Network Interface')).GetInstanceNames()) {
          $c.rx += New-Object Diagnostics.PerformanceCounter('Network Interface', 'Bytes Received/sec', $n); $c.tx += New-Object Diagnostics.PerformanceCounter('Network Interface', 'Bytes Sent/sec', $n) } } catch { }
  # v1.6.3: video memory in use - dedicated and shared (system RAM the GPU uses), per adapter
  $c.vd = @(); $c.vs = @()
  try { foreach ($n in (New-Object Diagnostics.PerformanceCounterCategory('GPU Adapter Memory')).GetInstanceNames()) {
          $c.vd += New-Object Diagnostics.PerformanceCounter('GPU Adapter Memory', 'Dedicated Usage', $n); $c.vs += New-Object Diagnostics.PerformanceCounter('GPU Adapter Memory', 'Shared Usage', $n) } } catch { }
  $c
'@
function New-Counters { & ([scriptblock]::Create($CounterScript)) }
function Read-Thermal {
  $f = 'C:\ps5-work\thermal-manager.jsonl'; $r = @{}
  try {
    $fs = [IO.File]::Open($f, 'Open', 'Read', 'ReadWrite'); [void]$fs.Seek([Math]::Max(0, $fs.Length - 16384), 'Begin')
    $sr = New-Object IO.StreamReader($fs); $lines = $sr.ReadToEnd() -split "`n"; $sr.Close()
    for ($k = $lines.Count - 1; $k -ge 0 -and ($r.Count -lt 2); $k--) {
      $l = $lines[$k]
      if (-not $r.fan -and $l -match '"event":"fan_status"') { try { $r.fan = $l | ConvertFrom-Json } catch { } }
      elseif (-not $r.gfx -and $l -match '"event":"gfx_measured"') { try { $r.gfx = $l | ConvertFrom-Json } catch { } }
    }
  } catch { }
  foreach ($k in @($r.Keys)) { try { if (((Get-Date) - [datetime]$r[$k].at).TotalSeconds -gt 90) { $r.Remove($k) } } catch { } }   # stale = not live
  $r
}
function Push($List, [double]$V) { $List.Add($V); while ($List.Count -gt 60) { $List.RemoveAt(0) } }

# ---------------------------------------------------------------- overview widgets
# graph panel as in the Windows Task Manager: name and current value, plot with a grid over the last 60 seconds, one colour
function New-Tile([string]$Key, [string]$Caption) {
  $b = New-Object System.Windows.Controls.Border; $b.Style = $root.Resources['Card']; $b.Padding = '14,10,14,8'; $b.Margin = '0,0,12,12'
  $sp = New-Object System.Windows.Controls.StackPanel
  $h = New-Object System.Windows.Controls.DockPanel
  $val = T '-' 17 '#F2F2F0' 'Segoe UI Semibold'; [System.Windows.Controls.DockPanel]::SetDock($val, 'Right'); [void]$h.Children.Add($val)
  $cap = T $Caption 13.5 '#DADAD5' 'Segoe UI Semibold'; $cap.VerticalAlignment = 'Bottom'; [void]$h.Children.Add($cap); [void]$sp.Children.Add($h)
  $pb = New-Object System.Windows.Controls.Border; $pb.BorderBrush = (Br '#3A3A3A'); $pb.BorderThickness = 1; $pb.Background = (Br '#181818'); $pb.Margin = '0,6,0,4'
  $cv = New-Object System.Windows.Controls.Canvas; $cv.Height = 62; $cv.ClipToBounds = $true; $pb.Child = $cv; [void]$sp.Children.Add($pb)
  $f = New-Object System.Windows.Controls.DockPanel
  $rng = T '' 11 '#7A7A75'; [System.Windows.Controls.DockPanel]::SetDock($rng, 'Right'); [void]$f.Children.Add($rng)
  $sub = T '' 11.5 '#9A9A95'; $sub.TextWrapping = 'NoWrap'; $sub.TextTrimming = 'CharacterEllipsis'; [void]$f.Children.Add($sub); [void]$sp.Children.Add($f)
  $b.Child = $sp; $b.Tag = @{ Key = $Key; Value = $val; Sub = $sub; Range = $rng; Canvas = $cv }; $b
}
function Draw-Spark($Tile, $Values, [double]$Min, [double]$Max, [string]$Unit = '%') {
  $t = $Tile.Tag; $cv = $t.Canvas; $cv.Children.Clear()
  $w = $cv.ActualWidth; if ($w -le 0) { $w = 380 }; $h = $cv.Height
  $t.Range.Text = "60 s  |  $([int]$Min) - $([int]$Max) $Unit"
  foreach ($k in 1..3) { $ln = New-Object System.Windows.Shapes.Line; $ln.X1 = 0; $ln.X2 = $w; $ln.Y1 = [Math]::Round($h * $k / 4); $ln.Y2 = $ln.Y1; $ln.Stroke = (Br '#262626'); $ln.StrokeThickness = 1; [void]$cv.Children.Add($ln) }
  foreach ($k in 1..5) { $ln = New-Object System.Windows.Shapes.Line; $ln.Y1 = 0; $ln.Y2 = $h; $ln.X1 = [Math]::Round($w * $k / 6); $ln.X2 = $ln.X1; $ln.Stroke = (Br '#262626'); $ln.StrokeThickness = 1; [void]$cv.Children.Add($ln) }
  $n = $Values.Count; if ($n -lt 2) { return }
  $pts = New-Object System.Windows.Media.PointCollection; $area = New-Object System.Windows.Media.PointCollection
  $step = $w / 59; $x0 = $w - ($n - 1) * $step
  [void]$area.Add([System.Windows.Point]::new($x0, $h))
  for ($k = 0; $k -lt $n; $k++) {
    $v = [Math]::Max($Min, [Math]::Min($Max, $Values[$k])); $y = $h - 1 - ($h - 2) * ($v - $Min) / [Math]::Max(0.001, $Max - $Min)
    $p = [System.Windows.Point]::new($x0 + $k * $step, $y); [void]$pts.Add($p); [void]$area.Add($p) }
  [void]$area.Add([System.Windows.Point]::new($w, $h))
  $pg = New-Object System.Windows.Shapes.Polygon; $pg.Points = $area; $pg.Fill = (Br '#263A86E0'); [void]$cv.Children.Add($pg)
  $pl = New-Object System.Windows.Shapes.Polyline; $pl.Points = $pts; $pl.Stroke = (Br $Blue); $pl.StrokeThickness = 1.5; $pl.StrokeLineJoin = 'Round'; [void]$cv.Children.Add($pl)
}
function Fact([string]$Label, [string]$Value, [string]$Sub, [bool]$First = $false) {
  $b = New-Object System.Windows.Controls.Border; $b.Padding = '16,10'; if (-not $First) { $b.BorderBrush = (Br '#303030'); $b.BorderThickness = '1,0,0,0' }
  $sp = New-Object System.Windows.Controls.StackPanel
  [void]$sp.Children.Add((T $Label.ToUpper() 11 '#8A8A85' 'Segoe UI Semibold'))
  $v = T $Value 15 '#F2F2F0' 'Segoe UI Semibold'; $v.Margin = '0,3,0,0'; $v.TextWrapping = 'NoWrap'; $v.TextTrimming = 'CharacterEllipsis'; [void]$sp.Children.Add($v)
  $x = T $Sub 11.5 '#8A8A85'; $x.TextWrapping = 'NoWrap'; $x.TextTrimming = 'CharacterEllipsis'; if ($Sub) { $x.ToolTip = $Sub }; [void]$sp.Children.Add($x)
  $b.Child = $sp; $b.Tag = $v; $b
}
function Spec([string]$Label, [string]$Value, [bool]$Last = $false) {   # one table row: label, value
  $b = New-Object System.Windows.Controls.Border; $b.Padding = '0,6'; if (-not $Last) { $b.BorderBrush = (Br '#2A2A2A'); $b.BorderThickness = '0,0,0,1' }
  $g = New-Object System.Windows.Controls.Grid
  foreach ($wd in '92', '*') { $cd = New-Object System.Windows.Controls.ColumnDefinition; $cd.Width = $wd; $g.ColumnDefinitions.Add($cd) }
  $l = T $Label 12.5 '#8A8A85'
  $m = T $Value 12.5 '#E6E6E2'; $m.TextWrapping = 'NoWrap'; $m.TextTrimming = 'CharacterEllipsis'; if ($Value) { $m.ToolTip = $Value }; [System.Windows.Controls.Grid]::SetColumn($m, 1)
  [void]$g.Children.Add($l); [void]$g.Children.Add($m); $b.Child = $g; $b.Tag = $m; $b
}
function Bar([double]$Frac, [string]$Color) {   # used part as a star column - no size events needed
  $f = [Math]::Max(0.01, [Math]::Min(1, $Frac))
  $g = New-Object System.Windows.Controls.Grid; $g.Height = 4; $g.Margin = '0,5,0,3'
  foreach ($wd in $f, (1 - $f)) { $cd = New-Object System.Windows.Controls.ColumnDefinition; $cd.Width = [System.Windows.GridLength]::new([Math]::Max(0.0001, $wd), 'Star'); $g.ColumnDefinitions.Add($cd) }
  $bg = New-Object System.Windows.Controls.Border; $bg.Background = (Br '#303030'); [System.Windows.Controls.Grid]::SetColumnSpan($bg, 2); [void]$g.Children.Add($bg)
  $fg = New-Object System.Windows.Controls.Border; $fg.Background = (Br $Color); [void]$g.Children.Add($fg); $g
}

$script:T = @{ cpu = (New-Tile 'cpu' 'Processor'); gpu = (New-Tile 'gpu' 'Graphics card'); ram = (New-Tile 'ram' 'Memory'); temp = (New-Tile 'temp' 'Temperature') }
foreach ($k in 'cpu', 'gpu', 'ram', 'temp') { [void]$u.Tiles.Children.Add($script:T[$k]) }

function Show-Page([string]$Name) {
  foreach ($p in 'Overview', 'Power', 'Health', 'Tools', 'Updates', 'Support') { $u["Page$p"].Visibility = if ($p -eq $Name) { 'Visible' } else { 'Collapsed' } }
  if ($u["Nav$Name"]) { $u["Nav$Name"].IsChecked = $true }
  else { foreach ($p in 'Overview', 'Power', 'Health', 'Tools', 'Updates') { $u["Nav$p"].IsChecked = $false } }   # Support has no nav entry
  if ($Name -eq 'Power') { Draw-FanCurve }
}
function Get-Uptime($Boot) { $up = (Get-Date) - $Boot; if ($up.TotalDays -ge 1) { '{0} d {1} h' -f [int][Math]::Floor($up.TotalDays), $up.Hours } else { '{0} h {1} min' -f [int][Math]::Floor($up.TotalHours), $up.Minutes } }
function Fill-Disks($DiskList) {
  $u.Disks.Children.Clear(); $shown = @($DiskList); $dn = 0   # v1.6: all drives - the list scrolls, three fit without scrolling
  foreach ($d in $shown) {
    $dn++; $row = New-Object System.Windows.Controls.Border; $row.Padding = '0,4'; if ($dn -lt $shown.Count) { $row.BorderBrush = (Br '#2A2A2A'); $row.BorderThickness = '0,0,0,1' }
    $sp = New-Object System.Windows.Controls.StackPanel
    $top = New-Object System.Windows.Controls.DockPanel
    $sz = T (Size $d.Size) 12.5 '#8A8A85'; [System.Windows.Controls.DockPanel]::SetDock($sz, 'Right'); [void]$top.Children.Add($sz)
    $nm = T $d.Name 12.5 '#E6E6E2'; $nm.TextWrapping = 'NoWrap'; $nm.TextTrimming = 'CharacterEllipsis'; [void]$top.Children.Add($nm)
    [void]$sp.Children.Add($top)
    $bus = switch ($d.Bus) { 'NVMe' { 'Internal M.2' } 'USB' { 'USB' } default { $d.Bus } }
    $v = @($d.Vols | Where-Object { $_.Size -gt 0 })
    if ($v.Count) {
      $tot = ($v | Measure-Object -Property Size -Sum).Sum; $used = $tot - ($v | Measure-Object -Property SizeRemaining -Sum).Sum
      [void]$sp.Children.Add((Bar ($used / $tot) $(if ($used / $tot -gt 0.9) { '#E5534B' } else { $Blue })))
      # v1.5/v1.6: read/write speed of the last drive check (PSWSelfCheck -> checks.json 'drives') as two small tiles at the
      # right of the free-space line - read blue, write green
      $ln = New-Object System.Windows.Controls.DockPanel
      $inv = [Globalization.CultureInfo]::InvariantCulture
      function Speed([double]$Mb) { if ($Mb -ge 1000) { [string]::Format($inv, '{0:0.00} GB/s', $Mb / 1000) } else { [string]::Format($inv, '{0:0} MB/s', $Mb) } }
      function Tile([string]$Arrow, [string]$Value, [string]$Color) {
        $b = New-Object System.Windows.Controls.Border; $b.Background = (Br '#24282E'); $b.CornerRadius = 4; $b.Padding = '6,0,7,1'; $b.Margin = '6,0,0,0'
        $sp2 = New-Object System.Windows.Controls.StackPanel; $sp2.Orientation = 'Horizontal'
        $a = T $Arrow 11.5 $Color 'Segoe UI Semibold'; $a.Margin = '0,0,5,0'
        $v2 = T $Value 11.5 '#E6E6E2' 'Segoe UI Semibold'; $v2.TextWrapping = 'NoWrap'
        [void]$sp2.Children.Add($a); [void]$sp2.Children.Add($v2); $b.Child = $sp2; $b }
      $tiles = New-Object System.Windows.Controls.StackPanel; $tiles.Orientation = 'Horizontal'; $tiles.VerticalAlignment = 'Center'; $tiles.Margin = '12,0,0,0'
      foreach ($x in $v) {
        $dc = @($script:Info.Checks.drives | Where-Object { $_.drive -eq "$($x.DriveLetter):" }) | Select-Object -First 1
        if (-not $dc) { continue }
        if ($v.Count -gt 1) { $lt = T "$($x.DriveLetter):" 11.5 '#8A8A85'; $lt.Margin = '8,0,0,0'; $lt.VerticalAlignment = 'Center'; [void]$tiles.Children.Add($lt) }
        if ($dc.verified) {
          [void]$tiles.Children.Add((Tile ([string][char]0x2193) (Speed $dc.readMBs) '#3A86E0'))
          [void]$tiles.Children.Add((Tile ([string][char]0x2191) (Speed $dc.writeMBs) '#7BC67E'))
          $tiles.ToolTip = [string]::Format($inv, 'Drive test: read {0:N0} MB/s, write {1:N0} MB/s - written and read back without errors.', $dc.readMBs, $dc.writeMBs)
        } elseif ($dc.result -match 'mismatch|failed') { [void]$tiles.Children.Add((Tile '!' 'test failed' '#E5534B')); $tiles.ToolTip = "Drive test: $($dc.result)" }
      }
      if ($tiles.Children.Count) { [System.Windows.Controls.DockPanel]::SetDock($tiles, 'Right'); [void]$ln.Children.Add($tiles) }
      $fr = T ((@($bus) + @($v | ForEach-Object { "$($_.DriveLetter): $(Size $_.SizeRemaining) free" }) | Where-Object { $_ }) -join ', ') 11.5 '#8A8A85'; $fr.TextWrapping = 'NoWrap'; $fr.TextTrimming = 'CharacterEllipsis'; $fr.VerticalAlignment = 'Center'
      [void]$ln.Children.Add($fr); [void]$sp.Children.Add($ln)
    } else { [void]$sp.Children.Add((T ((@($bus, 'no drive letter') | Where-Object { $_ }) -join ', ') 11.5 '#8A8A85')) }
    $row.Child = $sp; [void]$u.Disks.Children.Add($row)
  }
  # the visible height is that of the first three drives; more drives scroll (a little room on the right for the scrollbar)
  $hgt = 0.0; foreach ($r in @($u.Disks.Children | Select-Object -First 3)) { $r.Measure([System.Windows.Size]::new([double]::PositiveInfinity, [double]::PositiveInfinity)); $hgt += $r.DesiredSize.Height }
  if ($hgt -gt 0) { $u.DiskScroll.MaxHeight = [Math]::Ceiling($hgt) + 1 }
  $u.Disks.Margin = $(if ($shown.Count -gt 3) { '0,0,10,0' } else { '0' })
}
function Fill-Overview($i) {
  $con = $i.Console
  $model = if ($con -and $con.model) { $con.model } else { 'PlayStation 5' }
  $board = if ($con -and $con.board -and $con.board -notmatch 'unknown') { "board $($con.board)" } elseif ($con -and $con.boardId -and -not $con.chassis) { "board id $($con.boardId)" } else { '' }   # v1.6: the long board id only when nothing else names the console
  $board = ((@($(if ($con -and $con.systemSoftware) { "System software $($con.systemSoftware)" }), $(if ($con -and $con.chassis) { "Chassis $($con.chassis)" }), $board) | Where-Object { $_ }) -join ', ')
  if ($board) { $board = $board.Substring(0, 1).ToUpper() + $board.Substring(1) }
  $fwRel = if ($i.Firmware -match '(r\d+(\.\d+)+)') { $Matches[1] } else { $i.Firmware }
  $u.Facts.Children.Clear()
  [void]$u.Facts.Children.Add((Fact 'Console' $model $board $true))
  [void]$u.Facts.Children.Add((Fact 'PSWloader' $i.Version "Firmware $fwRel"))
  [void]$u.Facts.Children.Add((Fact 'Windows' "$($i.Windows -replace '^Windows ', '') $($i.WinVer)" "Build $($i.WinBuild)"))
  $script:UpFact = Fact 'Running for' (Get-Uptime $i.Boot) ("since " + $i.Boot.ToString('dd.MM. HH:mm')); [void]$u.Facts.Children.Add($script:UpFact)
  $u.Specs.Children.Clear()
  $script:CpuSpec = Spec 'Processor' "$($i.Cpu), $(if ($i.Cores) { "$($i.Cores) cores, " })$($i.Threads) threads"; [void]$u.Specs.Children.Add($script:CpuSpec)
  $script:GpuSpec = Spec 'Graphics card' $i.Gpu; [void]$u.Specs.Children.Add($script:GpuSpec)
  $script:GpuDrvSpec = Spec 'GPU driver' ((@("$($i.GpuDriver)", $(if ($i.Vram) { "$(Size $i.Vram) video memory" })) | Where-Object { $_ }) -join ', '); [void]$u.Specs.Children.Add($script:GpuDrvSpec)
  $script:MemSpec = Spec 'Memory' "$(Size $i.RamTotal) usable by Windows"; [void]$u.Specs.Children.Add($script:MemSpec)
  $script:DispSpec = Spec 'Display' ((@($i.Display, $i.Monitor) | Where-Object { $_ }) -join ', '); [void]$u.Specs.Children.Add($script:DispSpec)
  $script:NetSpec = Spec 'Network' $i.Net $true; [void]$u.Specs.Children.Add($script:NetSpec)
  Fill-Disks $i.Disks
  $u.SideVersion.Text = "PSWloader $($i.Version)`nFirmware $fwRel"
}
function Update-Live([switch]$Sample) {
  $th = Read-Thermal
  if (-not $Sample) { if (-not $script:Pc) { $script:Pc = New-Counters }
    $p = $script:Pc
    $cpu = if ($p.cpu) { [Math]::Min(100, $p.cpu.NextValue()) } else { 0 }
    $avail = if ($p.mem) { $p.mem.NextValue() } else { 0 }
    $ram = if ($script:Info.RamTotal -gt 0 -and $avail -gt 0) { 100 * (1 - $avail / $script:Info.RamTotal) } else { 0 }
    $dsk = if ($p.disk) { 100 - [Math]::Min(100, $p.disk.NextValue()) } else { $null }
    $rx = 0; foreach ($c in $p.rx) { try { $rx += $c.NextValue() } catch { } }; $tx = 0; foreach ($c in $p.tx) { try { $tx += $c.NextValue() } catch { } }
    $vd = $null; $vs = 0   # the adapter with the most dedicated memory in use (the Basic Render Driver has none)
    for ($k = 0; $k -lt $p.vd.Count; $k++) { try { $d = [double]$p.vd[$k].NextValue(); if ($null -eq $vd -or $d -gt $vd) { $vd = $d; $vs = [double]$p.vs[$k].NextValue() } } catch { } }
    Push $script:Hist.cpu $cpu; Push $script:Hist.ram $ram
    if ($th.gfx) { Push $script:Hist.gpu ([double]$th.gfx.gfx_busy_permille / 10) }
    $temp = if ($th.fan) { $(if ($th.fan.zone0_mainsoc) { [double]$th.fan.zone0_mainsoc } else { [double]$th.fan.tctl_c }) } else { $null }
    if ($null -ne $temp) { Push $script:Hist.temp $temp }
  } else { $avail = $script:Info.RamTotal * (1 - $script:Hist.ram[$script:Hist.ram.Count - 1] / 100); $dsk = 2; $rx = 14336; $tx = 3072; $vd = 791MB; $vs = 272MB }
  # one number like the other tiles: dedicated + shared in use; the split is in the tooltip
  $vram = if ($null -ne $vd) { '{0:0.0} GB VRAM in use' -f (($vd + $vs) / 1GB) } else { '' }
  $vtip = if ($null -ne $vd) { "Video memory in use: {0:0.0} GB dedicated$(if ($script:Info.Vram) { ' of {1:0.0} GB' }) + {2:0.0} GB shared (system memory)" -f ($vd / 1GB), ([double]$script:Info.Vram / 1GB), ($vs / 1GB) } else { $null }
  if ($null -ne $dsk) { $u.DiskLive.Text = "activity $([int]$dsk) %" }
  if ($script:MemSpec -and $script:Info.RamTotal -gt 0 -and $avail -gt 0) {
    $script:MemSpec.Tag.Text = "$(Size ($script:Info.RamTotal - $avail)) / $(Size $script:Info.RamTotal) used ($(Size $avail) free)"
  }
  if ($script:NetSpec) { $script:NetSpec.Tag.Text = "$($script:Info.Net)  $([char]0x2193) $(Rate $rx)  $([char]0x2191) $(Rate $tx)"; $script:NetSpec.Tag.ToolTip = $script:NetSpec.Tag.Text }
  if ($script:UpFact) { $script:UpFact.Tag.Text = Get-Uptime $script:Info.Boot }
  $t = $script:T
  $t.cpu.Tag.Value.Text = '{0:0} %' -f $script:Hist.cpu[$script:Hist.cpu.Count - 1]; $t.cpu.Tag.Sub.Text = "$(if ($script:Info.Cores) { "$($script:Info.Cores) cores, " })$($script:Info.Threads) threads"
  Draw-Spark $t.cpu $script:Hist.cpu 0 100
  $t.ram.Tag.Value.Text = '{0:0} %' -f $script:Hist.ram[$script:Hist.ram.Count - 1]; $t.ram.Tag.Sub.Text = "$(Size ($script:Info.RamTotal - $avail)) of $(Size $script:Info.RamTotal) in use"
  Draw-Spark $t.ram $script:Hist.ram 0 100
  if ($th.gfx -or $Sample) {
    $mhz = if ($th.gfx) { $th.gfx.gfx_measured_mhz } else { 2219 }   # always the measured clock (real values only)
    $t.gpu.Tag.Value.Text = '{0:0} %' -f $script:Hist.gpu[$script:Hist.gpu.Count - 1]; $t.gpu.Tag.Sub.Text = (@("$mhz MHz", $vram) | Where-Object { $_ }) -join " $([char]0xB7) "; $t.gpu.Tag.Sub.ToolTip = $vtip; Draw-Spark $t.gpu $script:Hist.gpu 0 100
  } else { $t.gpu.Tag.Value.Text = '-'; $t.gpu.Tag.Sub.Text = $(if ($vram) { $vram } else { 'no values from the console yet' }); $t.gpu.Tag.Canvas.Children.Clear() }
  if ($th.fan -or $Sample) {
    $duty = if ($th.fan) { [int]$th.fan.duty_percent } else { 32 }
    $soc = $script:Hist.temp[$script:Hist.temp.Count - 1]
    $t.temp.Tag.Value.Text = "{0:0} $([char]0xB0)C" -f $soc; $t.temp.Tag.Sub.Text = "SoC, fan at $duty %"
    Draw-Spark $t.temp $script:Hist.temp 30 100 "$([char]0xB0)C"
    $script:LiveSoC = $soc; $script:LiveFan = $duty
    $u.FanLiveReadout.Text = "SoC {0:0.0} $([char]0xB0)C  $([char]0xB7)  Fan {1} %" -f $soc, $duty
    if ($u.PagePower.Visibility -eq 'Visible') { Draw-FanCurve }
  } else { $t.temp.Tag.Value.Text = '-'; $t.temp.Tag.Sub.Text = 'no values from the console yet'; $t.temp.Tag.Canvas.Children.Clear() }
}

# ---------------------------------------------------------------- health
# v1.2: callers wrap it in @() - Windows PowerShell 5.1 unrolls a one-item result to a PSCustomObject without .Count (otherwise
# Troubleshoot stayed grey with exactly one fixable problem)
# v1.6: display layer - the check names in checks.json stay as they are
# (Troubleshooting and the v1.3 build refer to them). Category order, title, short text for a passed check.
$script:HealthCats = @('PSWloader', 'Security', 'Drivers', 'Cooling & power', 'Storage', 'Network & system', 'Other')
$script:HealthList = @(   # check name, category, title, text when it passed - in display order (consistent names)
  @('PSWloader',            'PSWloader',        'Installed version',   'PSWloader is installed and up to date.'),
  @('Firmware',             'PSWloader',        'Boot firmware',       'Windows was started by the PSWloader firmware.'),
  @('PSWloader Watch',      'PSWloader',        'Background check',    'PSWloader keeps checking the system in the background.'),
  @('Console',              'PSWloader',        'Console',             'The console model was recognised.'),
  @('Hardware',             'PSWloader',        'Same hardware',       'Same console and SSD as at the installation.'),
  @('Restart',              'PSWloader',        'Pending restart',     'Nothing waits for a restart.'),
  @('Secure Boot & CKS',    'Security',         'Secure Boot',         'Secure Boot is on and test signing is off.'),
  @('Test signing',         'Security',         'Test signing',        'Test signing is set up as PSWloader needs it.'),
  @('TPM 2.0',              'Security',         'TPM 2.0',             'The TPM 2.0 device is running.'),
  @('CKS 2026 policy',      'Security',         'Signing policy',      'The PSWloader driver signing policy is active.'),
  @('Signed drivers',       'Security',         'Driver signatures',   'All PSWloader drivers carry a valid signature.'),
  @('Graphics driver',      'Drivers',          'Graphics driver',     'The PS5 graphics driver is running.'),
  @('Graphics',             'Drivers',          'Graphics driver',     'The PS5 graphics driver is running.'),
  @('Graphics settings',    'Drivers',          'Graphics settings',   'The graphics driver settings are in place.'),
  @('Wi-Fi driver',         'Drivers',          'Wi-Fi driver',        'The Wi-Fi driver is running.'),
  @('Ethernet driver',      'Drivers',          'Ethernet driver',     'The Ethernet driver is running.'),
  @('Bluetooth driver',     'Drivers',          'Bluetooth driver',    'The Bluetooth driver is running.'),
  @('Power and fan driver', 'Drivers',          'Power & fan driver',  'The power and fan driver is running.'),
  @('HDMI audio',           'Drivers',          'HDMI sound',          'HDMI sound works.'),
  @('PS5 Pro GPU',          'Drivers',          'PS5 Pro GPU',         'All 60 compute units are active.'),
  @('Other devices',        'Drivers',          'Other devices',       'No other device reports a problem.'),
  @('Temperature',          'Cooling & power',  'Temperature',         'The console runs at a normal temperature.'),
  @('Thermal control',      'Cooling & power',  'Fan control',         'The fan follows the temperature.'),
  @('Thermal guard',        'Cooling & power',  'Overheat protection', 'The console is protected against overheating.'),
  @('Power button',         'Cooling & power',  'Power button',        'The power button shuts Windows down cleanly.'),
  @('Internal M.2 SSD',     'Storage',          'Internal SSD',        'The internal SSD reports no problem.'),
  @('Free space',           'Storage',          'Free space',          'There is enough free space on the system drive.'),
  @('USB disk mode',        'Storage',          'USB disk mode',       'USB drives use the stable mode.'),
  @('Drive check',          'Storage',          'Drive test',          'The drive test ran.'),
  @('Network',              'Network & system', 'Network',             'Connected to a network.'),
  @('Wi-Fi',                'Network & system', 'Wi-Fi chip',          'The Wi-Fi chip is answering.'),
  @('Services',             'Network & system', 'Windows services',    'No service stopped unexpectedly in the last 24 hours.'),
  @('Crashes',              'Network & system', 'Crashes',             'No crash in the last 7 days.'),
  @('Start history',        'Network & system', 'Recent starts',       'The recent starts went normally.'))
$script:HealthMap = @{}; $script:HealthOrder = @{}; $k0 = 0
foreach ($e in $script:HealthList) { $script:HealthMap[$e[0]] = @($e[1], $e[2], $e[3]); $script:HealthOrder[$e[0]] = $k0++ }
function Get-HealthOrder($c) { $n = [string]$c.name; if ($n -match '^Drive [A-Z]:$') { $script:HealthOrder['Internal M.2 SSD'] + 0.01 * ([int][char]$n[6] - 64) } elseif ($script:HealthOrder.ContainsKey($n)) { $script:HealthOrder[$n] } else { 999 } }
function Get-HealthView($c) {   # -> category, title, text shown for this check
  $n = [string]$c.name
  if ($n -match '^Drive ([A-Z]:)$') { return @('Storage', "Drive $($Matches[1])", $(if ([int]$c.state -eq 0) { 'Read and write test passed.' } else { [string]$c.detail })) }
  $m = $script:HealthMap[$n]
  if ($m) { @($m[0], $m[1], $(if ([int]$c.state -eq 0) { $m[2] } else { [string]$c.detail })) } else { @('Other', $n, [string]$c.detail) }
}
function Fill-Health($i) {
  # v1.6: the periodic check (SYSTEM task, every start + every 6 hours) and the
  # live checks of this window (every 30 s) are merged - a live result replaces the periodic one with the same name.
  $ch = $i.Checks; $u.HealthList.Children.Clear()
  $list = New-Object System.Collections.Generic.List[object]
  $pend = [bool]$script:HealthPending; $periodic = @{}
  $live = @($script:LiveChecks); $liveNames = @($live | ForEach-Object { $_.name })
  if ($ch) { foreach ($c in @($ch.checks)) { $periodic[[string]$c.name] = $true; if ($liveNames -notcontains $c.name) { $list.Add($c) } } }
  foreach ($c in $live) { $list.Add($c) }
  if (-not $list.Count) {
    $u.StatusDot.Fill = (Br '#7A7A75'); $u.StatusHead.Text = 'Not checked yet'; $u.StatusText.Text = ''
    $u.SideDot.Fill = (Br '#7A7A75'); $u.SideState.Text = 'Not checked yet'
    $u.HealthSub.Text = 'Last check: -'; $u.FixNow.IsEnabled = $false; return }
  $np = @($list | Where-Object { $_.state -eq 2 }).Count; $nn = @($list | Where-Object { $_.state -eq 1 }).Count
  $when = if ($ch) { try { ([datetime]$ch.time).ToString('dd.MM.yyyy HH:mm') } catch { $ch.time } } else { 'not yet' }
  if ($np) { $col = '#E5534B'; $u.StatusHead.Text = "$np problem$(if ($np -gt 1) { 's' })" }
  elseif ($nn) { $col = '#E8A33D'; $u.StatusHead.Text = "$nn note$(if ($nn -gt 1) { 's' })" }
  else { $col = '#7BC67E'; $u.StatusHead.Text = 'No problems' }
  $u.StatusDot.Fill = (Br $col); $u.SideDot.Fill = (Br $col); $u.SideState.Text = $u.StatusHead.Text
  $u.StatusText.Text = "checked $when"
  $lt = if ($script:LiveTime) { $script:LiveTime.ToString('HH:mm:ss') } else { '-' }
  $u.HealthSub.Text = "Last check: $(if ($script:LiveTime) { $script:LiveTime.ToString('dd.MM.yyyy HH:mm:ss') } else { $when })"   # only this line
  # v1.6.2: during "Check now" every dot of the full check turns grey and gets its colour back as soon as that
  # check is done (check-progress.txt); live checks keep theirs
  $dotState = { param($c) if ($pend -and $periodic.ContainsKey([string]$c.name)) { if ($script:ProgressDone.ContainsKey([string]$c.name)) { [int]$script:ProgressDone[[string]$c.name] } else { -1 } } else { [int]$c.state } }
  if ($pend) { $u.HealthSub.Text = "Checking ... $($script:ProgressDone.Count) of $(@($periodic.Keys).Count) done" }
  $fx = @(Get-Troubleshootable $ch); $u.FixNow.IsEnabled = ($fx.Count -gt 0)
  $bad = @($list | Where-Object { $_.state -ge 1 } | Sort-Object { - $_.state }, { $script:HealthCats.IndexOf((Get-HealthView $_)[0]) }); 
  if ($pend) { $bad = @() }   # the attention list comes back with the new results
  if ($bad.Count) {
    $cap = T 'NEEDS ATTENTION' 11 '#8A8A85' 'Segoe UI Semibold'; $cap.Margin = '0,10,0,4'; [void]$u.HealthList.Children.Add($cap)
    foreach ($c in $bad) {
      $row = New-Object System.Windows.Controls.Border; $row.Padding = '0,8'; $row.BorderBrush = (Br '#2A2A2A'); $row.BorderThickness = '0,0,0,1'
      $g = New-Object System.Windows.Controls.Grid
      foreach ($wd in '26', '176', '*') { $cd = New-Object System.Windows.Controls.ColumnDefinition; $cd.Width = $wd; $g.ColumnDefinitions.Add($cd) }
      $ic = New-Object System.Windows.Shapes.Ellipse; $ic.Width = 10; $ic.Height = 10; $ic.Margin = '0,5,0,0'; $ic.VerticalAlignment = 'Top'; $ic.HorizontalAlignment = 'Left'
      $ic.Fill = (Br @('#7BC67E', '#E8A33D', '#E5534B')[[int]$c.state])
      $hv = Get-HealthView $c
      $nm = T $hv[1] 13 '#F2F2F0' 'Segoe UI Semibold'; [System.Windows.Controls.Grid]::SetColumn($nm, 1)
      $dt = T $hv[2] 13 '#DADAD5'; [System.Windows.Controls.Grid]::SetColumn($dt, 2)
      [void]$g.Children.Add($ic); [void]$g.Children.Add($nm); [void]$g.Children.Add($dt); $row.Child = $g; [void]$u.HealthList.Children.Add($row)
    }
  }
  # all checks as dots (green / orange / red) with their name; the detail is in the tooltip - only orange and red get a
  # line with the detail above
  # one card per category (title, "n/n OK", rows of dot + name) in a grid of three - no free-floating dots
  $cards = New-Object System.Windows.Controls.Primitives.UniformGrid; $cards.Columns = 3; $cards.Margin = $(if ($bad.Count) { '0,14,0,0' } else { '0,8,0,0' })
  foreach ($cat in $script:HealthCats) {
    $items = @($list | Where-Object { (Get-HealthView $_)[0] -eq $cat } | Sort-Object { Get-HealthOrder $_ })
    if (-not $items.Count) { continue }
    $st = @($items | ForEach-Object { & $dotState $_ }); $nOk = @($st | Where-Object { $_ -eq 0 }).Count; $worst = ($st | Measure-Object -Maximum).Maximum
    $card = New-Object System.Windows.Controls.Border; $card.Background = (Br '#232323'); $card.BorderBrush = (Br '#2E2E2E'); $card.BorderThickness = 1
    $card.CornerRadius = 6; $card.Padding = '14,10,14,10'; $card.Margin = '0,0,10,10'
    $sp3 = New-Object System.Windows.Controls.StackPanel
    $hd = New-Object System.Windows.Controls.DockPanel; $hd.Margin = '0,0,0,6'
    $waiting = @($st | Where-Object { $_ -lt 0 }).Count
    $cnt = T $(if ($waiting) { "$($items.Count - $waiting)/$($items.Count)" } else { "$nOk/$($items.Count) OK" }) 11 $(if ($waiting) { '#7A7A75' } else { @('#7BC67E', '#E8A33D', '#E5534B')[[int]$worst] }) 'Segoe UI Semibold'
    $cnt.VerticalAlignment = 'Center'; [System.Windows.Controls.DockPanel]::SetDock($cnt, 'Right'); [void]$hd.Children.Add($cnt)
    $ht = T $cat.ToUpper() 11 '#9A9A95' 'Segoe UI Semibold'; [void]$hd.Children.Add($ht)
    [void]$sp3.Children.Add($hd)
    foreach ($c in $items) {
      $hv = Get-HealthView $c
      $row = New-Object System.Windows.Controls.StackPanel; $row.Orientation = 'Horizontal'; $row.Margin = '0,3,0,3'; $row.Background = [System.Windows.Media.Brushes]::Transparent
      $row.ToolTip = "$($hv[1]): $($hv[2])"
      $dot = New-Object System.Windows.Shapes.Ellipse; $dot.Width = 8; $dot.Height = 8; $dot.Margin = '1,1,10,0'; $dot.VerticalAlignment = 'Center'
      $ds = & $dotState $c
      $dot.Fill = (Br $(if ($ds -lt 0) { '#4A4A47' } else { @('#7BC67E', '#E8A33D', '#E5534B')[$ds] }))
      $nm = T $hv[1] 12.5 $(if ($ds -lt 0) { '#7A7A75' } elseif ($ds) { '#F2F2F0' } else { '#C8C8C3' }); $nm.TextWrapping = 'NoWrap'; $nm.TextTrimming = 'CharacterEllipsis'; $nm.VerticalAlignment = 'Center'
      [void]$row.Children.Add($dot); [void]$row.Children.Add($nm); [void]$sp3.Children.Add($row)
    }
    $card.Child = $sp3; [void]$cards.Children.Add($card)
  }
  [void]$u.HealthList.Children.Add($cards)
  if (-not $pend) { Send-HealthNotes $list }
}

# v1.6: live checks of this window - temperature comes from the PS5 thermal log already read for the graph
function Get-LiveTempCheck {
  $soc = if ($script:Hist -and $script:Hist.temp.Count) { [double]$script:Hist.temp[$script:Hist.temp.Count - 1] } else { 0 }
  if ($soc -le 0) { return $null }
  if ($soc -ge 88) { [pscustomobject]@{ state = 2; name = 'Temperature'; detail = (('SoC at {0:0} ' + [char]0xB0 + 'C - the console is close to its limit. Check that the vents are free.') -f $soc) } }
  elseif ($soc -ge 82) { [pscustomobject]@{ state = 1; name = 'Temperature'; detail = (('SoC at {0:0} ' + [char]0xB0 + 'C - running hot.') -f $soc) } }
  else { [pscustomobject]@{ state = 0; name = 'Temperature'; detail = (('SoC at {0:0} ' + [char]0xB0 + 'C.') -f $soc) } }
}

# v1.6: a Windows notification for every new problem or note - once per problem; it comes again when the
# problem went away and returns. Remembered per user so a standing note does not pop up at every sign-in.
function Send-HealthNotes($List) {
  if ($Preview -or $SelfTest -or -not $script:Tray) { return }
  $key = 'HKCU:\Software\PSWloader'
  $seen = @(); try { $seen = @(((Get-ItemProperty -Path $key -Name DashboardNotified -ErrorAction Stop).DashboardNotified -split "`n") | Where-Object { $_ }) } catch { }
  $now = @($List | Where-Object { $_.state -ge 1 } | ForEach-Object { "$($_.state)|$($_.name)" })
  $new = @($List | Where-Object { $_.state -ge 1 -and $seen -notcontains "$($_.state)|$($_.name)" } | Sort-Object { - $_.state })
  if ($new.Count) {
    $c = $new[0]; $more = if ($new.Count -gt 1) { " (+$($new.Count - 1) more)" } else { '' }
    $hv = Get-HealthView $c; $txt = "$($hv[1]): $($c.detail)"; if ($txt.Length -gt 220) { $txt = $txt.Substring(0, 217) + '...' }
    $script:Tray.ShowBalloonTip(10000, $(if ($c.state -ge 2) { "PSWloader: problem$more" } else { "PSWloader: note$more" }), $txt, $(if ($c.state -ge 2) { 'Error' } else { 'Warning' }))
  }
  if (($now -join "`n") -ne ($seen -join "`n")) { try { if (-not (Test-Path $key)) { New-Item -Path $key -Force | Out-Null }; Set-ItemProperty -Path $key -Name DashboardNotified -Value ($now -join "`n") -Type String } catch { } }
}

# ---------------------------------------------------------------- tools (grouped rows)
function Ask([string]$Head, [string]$Text, [string]$Yes) { (Show-PswDialog -Bar 'PSWloader Dashboard' -Head $Head -Text $Text -One $Yes -Two 'Cancel') -eq 1 }
function Say([string]$Head, [string]$Text) { [void](Show-PswDialog -Bar 'PSWloader Dashboard' -Head $Head -Text $Text -One 'Close') }
function Start-UserTask([string]$Name) { try { Start-ScheduledTask -TaskName $Name -ErrorAction Stop; $true } catch { $false } }
function Row([string]$Title, [string]$Text, [string]$Button, [scriptblock]$Do, [bool]$Last = $false, [bool]$Primary = $false) {
  $b = New-Object System.Windows.Controls.Border; $b.Padding = '18,12'; if (-not $Last) { $b.BorderBrush = (Br '#2A2A2A'); $b.BorderThickness = '0,0,0,1' }
  $g = New-Object System.Windows.Controls.Grid
  foreach ($wd in '*', 'Auto') { $cd = New-Object System.Windows.Controls.ColumnDefinition; $cd.Width = $wd; $g.ColumnDefinitions.Add($cd) }
  $sp = New-Object System.Windows.Controls.StackPanel; $sp.VerticalAlignment = 'Center'
  [void]$sp.Children.Add((T $Title 14 '#F2F2F0' 'Segoe UI Semibold')); [void]$sp.Children.Add((T $Text 12.5 '#9A9A95'))
  $st = T '' 12 '#8FB8EC'; $st.Margin = '0,4,0,0'; $st.Visibility = 'Collapsed'; [void]$sp.Children.Add($st)
  $btn = New-Object System.Windows.Controls.Button; $btn.Content = $Button; $btn.Style = $root.Resources[$(if ($Primary) { 'Primary' } else { 'Btn' })]; $btn.MinWidth = 150
  $btn.VerticalAlignment = 'Center'; $btn.Margin = '16,0,0,0'; $btn.Add_Click($Do); [System.Windows.Controls.Grid]::SetColumn($btn, 1)
  [void]$g.Children.Add($sp); [void]$g.Children.Add($btn); $b.Child = $g
  $b.Tag = @{ Button = $btn; Status = $st }; $b
}
$script:zip = ''
function Fill-Tools {
  $u.ToolsHelp.Children.Clear()
  [void]$u.ToolsHelp.Children.Add((Row 'UEFI Boot Manager' 'Restart straight into it: start another disk, boot order, PSWloader settings.' 'Restart' {
    if (Ask 'UEFI Boot Manager' "Windows restarts now and opens the PSWloader UEFI Boot Manager.`n`nOpen programs are closed - save your work first." 'Restart') {
      $t0 = Get-Date
      if (-not (Start-UserTask 'PSWloader Boot Manager')) { Say 'Restart not available' 'The restart task is missing - run the PSWloader updater once.'; return }
      # v1.3 (a click must never fail silently): the task's result decides - Windows restarts within
      # seconds after a good one; a failed one is reported with its code
      for ($i = 0; $i -lt 24; $i++) {
        Start-Sleep -Milliseconds 500
        $ti = Get-ScheduledTaskInfo -TaskName 'PSWloader Boot Manager' -ErrorAction SilentlyContinue
        if ($ti -and $ti.LastRunTime -ge $t0.AddSeconds(-2) -and (Get-ScheduledTask -TaskName 'PSWloader Boot Manager').State -ne 'Running') {
          if ([int64]$ti.LastTaskResult -ne 0) { Say 'Restart failed' ("Windows refused the restart into the UEFI Boot Manager (code 0x{0:X}). Restart Windows normally and press DEL on the PSWloader screen, or create a support zip." -f [int64]$ti.LastTaskResult) }
          break } } } }))
  $script:SupportRow = Row 'Support zip' 'Check PSWloader and collect the logs into one zip for a GitHub issue. Personal details are removed.' 'Create zip' {
    $t = $script:SupportRow.Tag
    $script:SupportStart = Get-Date
    if (-not (Start-UserTask 'PSWloader Support Zip')) { $t.Status.Text = 'The support task is missing - run the PSWloader updater once.'; $t.Status.Visibility = 'Visible'; return }
    $t.Button.IsEnabled = $false; $t.Status.Text = 'Starting ...'; $t.Status.Visibility = 'Visible'; $script:zip = ''; $script:SupportTimer.Start() } $false $true
  [void]$u.ToolsHelp.Children.Add($script:SupportRow)
  [void]$u.ToolsHelp.Children.Add((Row "What's new" 'The new features of this PSWloader release.' "Show" {
    $s = @("$PSScriptRoot\psw-welcome.ps1", "$Data\psw-welcome.ps1") | Where-Object { Test-Path $_ } | Select-Object -First 1
    if ($s) { Start-Process powershell.exe -WindowStyle Hidden -ArgumentList "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$s`" -Page WhatsNew -Show" }
    else { Start-Process "https://github.com/$Repo/releases" } }))
  [void]$u.ToolsHelp.Children.Add((Row 'Report a problem' 'Open an issue on GitHub - attach the support zip.' 'Open GitHub' { Start-Process "https://github.com/$Repo/issues/new" }))
  [void]$u.ToolsHelp.Children.Add((Row 'Support the project' 'PSWloader is a personal project without commercial purpose. A coffee keeps it going.' 'Buy me a coffee' { Start-Process 'https://buymeacoffee.com/mrnative' } $true))
}

# progress files are written by the SYSTEM tasks (users only read them): lines of an older run do not count
function Read-Progress([string]$File, [datetime]$Since) {
  try { if ((Get-Item -LiteralPath $File -ErrorAction Stop).LastWriteTime -lt $Since.AddSeconds(-2)) { return @() }
        $fs = [IO.File]::Open($File, 'Open', 'Read', 'ReadWrite'); $sr = New-Object IO.StreamReader($fs); $l = @(($sr.ReadToEnd() -split "`r?`n") | Where-Object { $_ }); $sr.Close(); return $l } catch { return @() }
}
# support zip progress (written by the SYSTEM task): "<pct>`t<text>", "ZIP`t<path>" at the end
$script:SupportTimer = New-Object System.Windows.Threading.DispatcherTimer; $script:SupportTimer.Interval = [TimeSpan]::FromMilliseconds(500)
$script:SupportTimer.Add_Tick({
  $t = $script:SupportRow.Tag
  $lines = Read-Progress $SupportProgress $script:SupportStart
  $last = @($lines | Where-Object { $_ -match '^\d+\t' } | Select-Object -Last 1); $z = @($lines | Where-Object { $_ -match '^ZIP\t' } | Select-Object -Last 1)
  if ($last.Count) { $p = $last[0] -split "`t", 2; $t.Status.Text = "$($p[0]) %  $($p[1])" }
  if ($z.Count) {
    $script:SupportTimer.Stop(); $script:zip = ($z[0] -split "`t", 2)[1]
    $t.Status.Text = "Done: $($script:zip)"; $t.Button.IsEnabled = $true
    # "Open folder" and "Open an issue" only open something - the window stays until Close
    [void](Show-PswDialog -Bar 'PSWloader Dashboard' -Head 'Support zip ready' -One 'Open folder' -Two 'Open an issue on GitHub' -Three 'Close' `
           -Text "Attach this file to an issue on GitHub:`n$($script:zip)`n`nPersonal details (user and computer names, Wi-Fi names, MAC addresses, serial numbers) were removed from the files." `
           -Stay @{ 1 = { Start-Process explorer.exe "/select,`"$($script:zip)`"" }; 2 = { Start-Process "https://github.com/$Repo/issues/new" } })
    $script:Info = Get-Info; $script:Info.Cores = $script:Cores; Fill-Health $script:Info
  }
})

# check: starts the SYSTEM task "PSWloader Check" and waits for a newer checks.json; $script:AfterCheck runs once it is there
$script:AfterCheck = $null
$script:HealthPending = $false; $script:ProgressDone = @{}
$script:CheckTimer = New-Object System.Windows.Threading.DispatcherTimer; $script:CheckTimer.Interval = [TimeSpan]::FromMilliseconds(300)
$script:CheckTimer.Add_Tick({
  $f = Get-Item -LiteralPath $ChecksFile -ErrorAction SilentlyContinue
  $fresh = $f -and $f.LastWriteTime -gt $script:CheckStart; $secs = [int]((Get-Date) - $script:CheckStart).TotalSeconds
  $n0 = $script:ProgressDone.Count
  foreach ($l in @(Read-Progress $CheckProgress $script:CheckStart)) { if ($l -like "CHECK`t*") { $p = $l -split "`t", 4; if ($p.Count -ge 3) { $script:ProgressDone[$p[2]] = [int]$p[1] } } }
  if ($script:ProgressDone.Count -ne $n0 -and -not $fresh -and $script:Info) { Fill-Health $script:Info }
  if ($fresh -or $secs -gt 90) {
    $script:HealthPending = $false
    $script:CheckTimer.Stop(); $u.CheckNow.IsEnabled = $true; $u.CheckNow.Content = 'Check now'
    $script:Info = Get-Info; $script:Info.Cores = $script:Cores; Fill-Health $script:Info; Fill-Overview $script:Info
    if (-not $fresh) { $u.HealthSub.Text = 'The check did not finish within 90 seconds - the results shown are from the last finished check. Create a support zip if this repeats.' }
    if ($script:AfterCheck) { $a = $script:AfterCheck; $script:AfterCheck = $null; & $a } }
  else { $u.CheckNow.Content = "Checking ... $secs s" }
})
# v1.3 (after "Check now" the old results must not look current): while a check runs, every result of the last check is
# marked pending and greyed out, and the status says the check is running; the new results replace them when it is done
function Set-HealthPending {
  $u.StatusDot.Fill = (Br '#7A7A75'); $u.StatusHead.Text = 'Checking ...'; $u.StatusText.Text = 'started ' + (Get-Date).ToString('HH:mm:ss')
  $u.SideDot.Fill = (Br '#7A7A75'); $u.SideState.Text = 'Checking ...'
  $script:HealthPending = $true; $script:ProgressDone = @{}
  if ($script:Info) { Fill-Health $script:Info }
}
function Start-Check {
  $script:CheckStart = Get-Date
  if (-not (Start-UserTask 'PSWloader Check')) { $u.HealthSub.Text = 'The check task is missing - run the PSWloader updater once.'; $script:AfterCheck = $null; return }
  $u.CheckNow.IsEnabled = $false; $u.FixNow.IsEnabled = $false; $u.CheckNow.Content = 'Checking ...'; Set-HealthPending; $script:CheckTimer.Start()
}
$u.CheckNow.Add_Click({ Start-Check })

# troubleshooting: fresh check -> the findings it can work on -> confirm -> SYSTEM task "PSWloader Fix" (PSWFix.ps1: cause, repair,
# verify) -> report window. v1.6.3: real repairs and a report; no longer experimental
$FixReport = Join-Path $Data 'logs\fix-report.txt'
function Show-FixReport($res) {
  $e = { param($s) $s = [string]$s; if ($s) { $s = $s.Substring(0, 1).ToUpper() + $s.Substring(1) }; [Security.SecurityElement]::Escape($s) }   # sentences start with a capital
  $items = @(); if ($res) { if ($res.items) { $items = @($res.items) } else { $items = @(@($res.actions) | ForEach-Object { [pscustomobject]@{ check = $_.name; result = $(if ($_.ok) { 'fixed' } else { 'failed' }); cause = ''; action = $_.detail; next = '' } }) } }
  $look = @{ fixed = @('#7BC67E', 'Repaired'); restart = @('#3A86E0', 'Restart needed'); failed = @('#E5534B', 'Not repaired'); manual = @('#E8A33D', 'Needs you') }
  $cards = ''
  foreach ($it in $items) {
    $lk = $look[[string]$it.result]; if (-not $lk) { $lk = @('#7A7A75', [string]$it.result) }
    $title = (Get-HealthView ([pscustomobject]@{ name = $it.check; state = 1; detail = '' }))[1]
    $rows = ''; $r = 0
    foreach ($f in @(@('Cause', $it.cause), @('Done', $it.action), @('Next', $it.next))) {
      if (-not $f[1]) { continue }
      $rows += "<TextBlock Grid.Row=""$r"" Text=""$($f[0])"" FontSize=""12.5"" Foreground=""#8A8A85"" Margin=""0,3,0,0""/><TextBlock Grid.Row=""$r"" Grid.Column=""1"" Text=""$(& $e $f[1])"" FontSize=""12.5"" Foreground=""#DADAD5"" TextWrapping=""Wrap"" Margin=""0,3,0,0""/>"; $r++ }
    $rd = '<RowDefinition Height="Auto"/>' * [Math]::Max(1, $r)
    $cards += @"
<Border Background="#242424" BorderBrush="#333333" BorderThickness="1" CornerRadius="8" Padding="14,10,14,11" Margin="0,0,0,8"><StackPanel>
  <DockPanel><Border DockPanel.Dock="Right" Background="#1B1B1B" CornerRadius="4" Padding="7,2" VerticalAlignment="Center"><TextBlock Text="$($lk[1])" FontSize="11" FontFamily="Segoe UI Semibold" Foreground="$($lk[0])"/></Border>
    <Ellipse Width="9" Height="9" Fill="$($lk[0])" VerticalAlignment="Center" Margin="0,0,9,0"/><TextBlock Text="$(& $e $title)" FontFamily="Segoe UI Semibold" FontSize="14" Foreground="#F2F2F0" VerticalAlignment="Center"/></DockPanel>
  <Grid Margin="18,4,0,0"><Grid.ColumnDefinitions><ColumnDefinition Width="52"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions><Grid.RowDefinitions>$rd</Grid.RowDefinitions>$rows</Grid>
</StackPanel></Border>
"@ }
  $bar = '<ScrollViewer.Resources><Style TargetType="ScrollBar"><Setter Property="Width" Value="8"/><Setter Property="MinWidth" Value="8"/><Setter Property="Template"><Setter.Value><ControlTemplate TargetType="ScrollBar"><Track x:Name="PART_Track" IsDirectionReversed="True"><Track.Thumb><Thumb><Thumb.Template><ControlTemplate TargetType="Thumb"><Border Background="#3C3C3C" CornerRadius="4" Margin="0,4"/></ControlTemplate></Thumb.Template></Thumb></Track.Thumb></Track></ControlTemplate></Setter.Value></Setter></Style></ScrollViewer.Resources>'
  $mid = if ($cards) { "<ScrollViewer MaxHeight=""390"" VerticalScrollBarVisibility=""Auto"" Margin=""0,18,0,0"">$bar<StackPanel Margin=""0,0,12,0"">$cards</StackPanel></ScrollViewer>" } else { '' }
  $cnt = @{}; foreach ($it in $items) { $cnt[[string]$it.result] = 1 + [int]$cnt[[string]$it.result] }
  $sum = @(foreach ($k in 'fixed', 'restart', 'manual', 'failed') { if ($cnt[$k]) { "$($cnt[$k]) $(@{ fixed = 'repaired'; restart = 'need a restart'; manual = 'need you'; failed = 'not repaired' }[$k])" } }) -join "  $([char]0xB7)  "
  $head = if (-not $items.Count) { 'No problem found' } elseif ($cnt['failed'] -or $cnt['manual']) { 'Troubleshooting finished - some findings need you' } elseif ($res.restart) { 'Troubleshooting finished - restart to complete' } else { 'Troubleshooting finished - all repaired' }
  $text = if (-not $res) { 'No result - see C:\ProgramData\PSWloader\logs\fix.log.' } elseif (-not $items.Count) { 'The check found nothing that troubleshooting has to work on.' } else { "$sum.  The report is also in the support zip." }
  $btn = if ($res -and $res.restart) { @('Restart now', 'Open report', 'Later') } else { @('Close', 'Open report') }
  $script:PswUiResult = $btn.Count; $script:PswUiStay = @{ 2 = { if (Test-Path -LiteralPath $FixReport) { Start-Process notepad.exe -ArgumentList "`"$FixReport`"" } } }
  $root2 = New-PswUiRoot $head $text $btn $mid
  Show-PswUiRoot $root2 'PSWloader Dashboard' $script:FixPreview
  $script:PswUiStay = @{}
  if ($res -and $res.restart -and $script:PswUiResult -eq 1) { & shutdown.exe /r /t 5 /c 'PSWloader troubleshooting' }
}
function Get-Troubleshootable($ch) { @(@($ch.checks) | Where-Object { [int]$_.state -ge 2 -or ($_.fix -and $_.fix -ne 'restart' -and [int]$_.state -ge 1) -or ([string]$_.name -eq 'Crashes' -and [int]$_.state -ge 1) }) }
$script:FixTimer = New-Object System.Windows.Threading.DispatcherTimer; $script:FixTimer.Interval = [TimeSpan]::FromMilliseconds(600)
$script:FixTimer.Add_Tick({
  $lines = Read-Progress $FixProgress $script:FixStart
  $last = @($lines | Where-Object { $_ -match '^\d+\t' } | Select-Object -Last 1)
  if ($last.Count) { $p = $last[0] -split "`t", 2; $u.HealthSub.Text = "Troubleshooting: $($p[0]) %  $($p[1])" }
  if ($lines -contains 'DONE' -or ((Get-Date) - $script:FixStart).TotalMinutes -gt 12) {
    $script:FixTimer.Stop(); $u.CheckNow.IsEnabled = $true
    $res = $null; try { $f = Get-Item -LiteralPath $FixResult -ErrorAction Stop; if ($f.LastWriteTime -ge $script:FixStart.AddSeconds(-2)) { $res = Get-Content $FixResult -Raw | ConvertFrom-Json } } catch { }
    $script:Info = Get-Info; $script:Info.Cores = $script:Cores; Fill-Health $script:Info; Fill-Overview $script:Info
    Show-FixReport $res
  }
})
# v1.7: "Support project" opens the Support page (thank you, Buy Me a Coffee button, QR code)
$SupportUrl = 'https://buymeacoffee.com/mrnative'
# QR code of $SupportUrl (qrencode -s 10 -m 0 -l M, 29 modules, 290 x 290 px) - the same as in the welcome window
$qrPng = 'iVBORw0KGgoAAAANSUhEUgAAASIAAAEiAQMAAABncE31AAAABlBMVEUAAAD///+l2Z/dAAAAAnRSTlP//8i138cAAAAJcEhZcwAACxIAAAsSAdLdfvwAAAGVSURBVGiB7ZnLDYQwDEQtbQEpidYpiQKQvGT8C3uO9zQ+RAE/TiN/EXH7qJ7jFjmueXteqF7hO4RUC3XoNPiGmgE13h5JNVFTCNPlUQi6xO1Bp3Sk/kAhFAYUElJ/pVSnLtPOmahI9VORmZzX+/2lkmqj3D5LLYgjfKR6KP0xtETmq5ekWiiEA1IRXBUnXpZJdVKovrgOHLeLc4p3p1E7SG2nALzMxMk4MR1JNVBWh6cQ0KU60ajNpJooe4AhRynqMOKkthGkWqgApuUYhnZUYhGR0UNqL2W7HqsAdViIeJWeOpJqoNysDschi0y3VNUgtZWqGKmk5MXYOlFSfdQp1YlCHJ9+zeGdKKkOKtY8tWnOPVstgUi1ULHWV13FyTFMSfVRPgBAlxGjQGYr+0hJtVCatvBemzVChFQLFeZNqPlkrHz1TKT2UgfkedWCRTB8TqqLqj9ZGRi+eZAIEVLNlN18CshKIetejlQTZX2RqoYvouNXR1LbqMhM3n9e4pZTwCt/kdpIuXlV8H+MORS8d0OkdlJfix6mko20RWEAAAAASUVORK5CYII='
$qr = New-Object System.Windows.Media.Imaging.BitmapImage
$qr.BeginInit(); $qr.StreamSource = New-Object IO.MemoryStream (, [Convert]::FromBase64String($qrPng)); $qr.CacheOption = 'OnLoad'; $qr.EndInit(); $qr.Freeze()
$u.SupportQr.Source = $qr
$u.SupportOpen.Add_Click({ Start-Process $SupportUrl })
$u.SideSupport.Add_Click({ Show-Page 'Support' })
$u.FixNow.Add_Click({
  $script:AfterCheck = {
    $fx = @(Get-Troubleshootable $script:Info.Checks)
    if (-not $fx.Count) { Say 'Nothing to troubleshoot' 'The fresh check found no problem.'; return }
    $plan = ($fx | Select-Object -First 6 | ForEach-Object { "-  $((Get-HealthView $_)[1]): $($_.detail)" }) -join "`n"
    if ($fx.Count -gt 6) { $plan += "`n-  and $($fx.Count - 6) more" }
    if (-not (Ask 'Troubleshoot' "PSWloader looks for the cause of each finding, repairs what it can, checks again and shows a report:`n`n$plan`n`nDrivers may be installed again, and some repairs need a restart." 'Start')) { return }
    $script:FixStart = Get-Date
    if (-not (Start-UserTask 'PSWloader Fix')) { Say 'Troubleshooting not available' 'The task is missing - run the PSWloader updater once.'; return }
    $u.CheckNow.IsEnabled = $false; $u.FixNow.IsEnabled = $false; $u.HealthSub.Text = 'Troubleshooting: starting ...'; $script:FixTimer.Start()
  }
  Start-Check
})

# updates: newest GitHub release vs version.json; with the beta switch on, pre-releases count too. The switch is kept per user
# (HKCU\Software\PSWloader BetaUpdates) and PSWUpdateCheck.ps1 - the sign-in check and "Download and install" - reads the same value.
function Compare-PswVersion([string]$A, [string]$B) {   # -1 / 0 / 1, $null when one of them is not a version; a release ranks above its own betas (as in PSWUpdate.ps1)
    $re = '^\s*[vV]?(\d+(?:\.\d+)*)(?:-(\S+))?\s*$'
    if ($A -notmatch $re -or $B -notmatch $re) { return $null }
    $p = foreach ($v in $A, $B) {
        [void]($v -match $re)
        $n = @($Matches[1].Split('.') | ForEach-Object { [int]$_ }); while ($n.Count -lt 3) { $n += 0 }
        , @($n, $Matches[2]) }
    for ($i = 0; $i -lt [Math]::Max($p[0][0].Count, $p[1][0].Count); $i++) {
        $x = if ($i -lt $p[0][0].Count) { $p[0][0][$i] } else { 0 }; $y = if ($i -lt $p[1][0].Count) { $p[1][0][$i] } else { 0 }
        if ($x -ne $y) { return [Math]::Sign($x - $y) } }
    if ($p[0][1] -eq $p[1][1]) { return 0 }
    if (-not $p[0][1]) { return 1 }; if (-not $p[1][1]) { return -1 }
    return [Math]::Sign([string]::CompareOrdinal($p[0][1], $p[1][1]))
}
$BetaKey = 'HKCU:\Software\PSWloader'
$u.UpdBeta.IsChecked = ((Get-ItemProperty -Path $BetaKey -Name BetaUpdates -ErrorAction SilentlyContinue).BetaUpdates -eq 1)
function Find-Update {
  $beta = [bool]$u.UpdBeta.IsChecked
  $u.UpdState.Text = 'Looking for updates ...'; $u.UpdInstall.IsEnabled = $false; $u.UpdInstall.Style = $root.Resources['Btn']
  $u.UpdLatestCap.Text = if ($beta) { 'NEWEST VERSION (BETA CHANNEL)' } else { 'LATEST RELEASE' }
  try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $hdr = @{ 'User-Agent' = 'PSWloader-Dashboard' }
    if ($beta) {
      # v1.3.1: Windows PowerShell 5.1 puts the JSON array of Invoke-RestMethod into the pipeline as ONE object - filtered
      # directly, $_ was the whole list and nothing passed ("No release found."). Through a variable the array is enumerated.
      $resp = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases?per_page=30" -Headers $hdr -TimeoutSec 15
      $all = @($resp | Where-Object { $_.tag_name -and -not $_.draft })
      $rel = $null; foreach ($r in $all) { if (-not $rel -or (Compare-PswVersion ([string]$r.tag_name) ([string]$rel.tag_name)) -gt 0) { $rel = $r } }
    } else { $rel = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases/latest" -Headers $hdr -TimeoutSec 15 }
    if (-not $rel) { $u.UpdLatest.Text = '-'; $u.UpdLatestDate.Text = ''; $u.UpdState.Text = 'No release found.'; return }
    $u.UpdLatest.Text = "$($rel.tag_name)$(if ($rel.prerelease) { '  (beta)' })"; $u.UpdLatestDate.Text = try { 'published ' + ([datetime]$rel.published_at).ToString('dd.MM.yyyy') } catch { '' }
    $cmp = Compare-PswVersion ([string]$rel.tag_name) ([string]$script:Info.Version)
    if ($null -ne $cmp -and $cmp -gt 0) {   # only a newer version can be installed
      $u.UpdState.Text = "PSWloader $($rel.tag_name) is available$(if ($rel.prerelease) { ' - a beta version, experimental, at your own risk' })."; $u.UpdInstall.IsEnabled = $true; $u.UpdInstall.Style = $root.Resources['Primary'] }
    elseif ($null -eq $cmp) { $u.UpdState.Text = "The installed version ($($script:Info.Version)) could not be compared with $($rel.tag_name)." }
    else { $u.UpdState.Text = if ($beta) { 'Nothing newer than the installed version, also not in the beta channel.' } else { 'PSWloader is up to date.' } }
  } catch { $u.UpdState.Text = 'GitHub could not be reached - check the network connection.' }
}
$u.UpdCheck.Add_Click({ Find-Update })
# automatic update check at sign-in: per user (HKCU AutoUpdateCheck); without it the machine-wide updater.json counts
$autoVal = (Get-ItemProperty -Path $BetaKey -Name AutoUpdateCheck -ErrorAction SilentlyContinue).AutoUpdateCheck
if ($null -eq $autoVal) { $autoVal = 1; try { $j = Get-Content "$Data\updater.json" -Raw | ConvertFrom-Json; if ($null -ne $j.autoCheck -and -not [bool]$j.autoCheck) { $autoVal = 0 } } catch { } }
$u.UpdAuto.IsChecked = ([int]$autoVal -ne 0)
$u.UpdAuto.Add_Click({
  try { if (-not (Test-Path $BetaKey)) { New-Item -Path $BetaKey -Force | Out-Null }
        Set-ItemProperty -Path $BetaKey -Name AutoUpdateCheck -Value ([int][bool]$this.IsChecked) -Type DWord } catch { } })
# start with Windows: per user (HKCU DashboardAutostart, 0 = off); the Run entry itself belongs to PSWSetup (all users)
$u.ToolAutostart.IsChecked = ((Get-ItemProperty -Path $BetaKey -Name DashboardAutostart -ErrorAction SilentlyContinue).DashboardAutostart -ne 0)
$u.ToolAutostart.Add_Click({
  try { if (-not (Test-Path $BetaKey)) { New-Item -Path $BetaKey -Force | Out-Null }
        Set-ItemProperty -Path $BetaKey -Name DashboardAutostart -Value ([int][bool]$this.IsChecked) -Type DWord } catch { } })
$u.UpdBeta.Add_Click({
  try { if (-not (Test-Path $BetaKey)) { New-Item -Path $BetaKey -Force | Out-Null }
        Set-ItemProperty -Path $BetaKey -Name BetaUpdates -Value ([int][bool]$this.IsChecked) -Type DWord } catch { }
  Find-Update })
$u.UpdInstall.Add_Click({
  $chk = "$Data\updater\PSWUpdateCheck.ps1"
  if (Test-Path $chk) { Start-Process powershell.exe -WindowStyle Hidden -ArgumentList "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$chk`" -Force" }
  else { Start-Process "https://github.com/$Repo/releases/latest" } })
$u.UpdNotes.Add_Click({ Start-Process "https://github.com/$Repo/releases" })

# ---------------------------------------------------------------- power & fan (v1.6: interactive gaming curve editor + live apply)
$script:PwrPreset = 'oc'   # v1.3: Performance is the default, Balanced/Standard removed
$script:FanPreset = 0
$script:LiveSoC = $null; $script:LiveFan = $null
$script:FanCurvePresets = @{
  0 = @{ t = @(55,68,72,76,80,84,87,89); d = @(10,10,10,15,24,42,68,100) }   # Silent (Efficiency)
  1 = @{ t = @(55,68,72,76,80,84,87,89); d = @(10,10,14,22,34,46,68,100) }   # Balanced (Standard)
  2 = @{ t = @(55,68,72,76,80,84,87,89); d = @(10,10,16,26,38,50,72,100) }   # Performance (OC)
}
$script:FanTemps  = [System.Collections.Generic.List[int]]::new([int[]]@(55,68,72,76,80,84,87,89))
$script:FanDuties = [System.Collections.Generic.List[int]]::new([int[]]@(10,10,14,22,34,46,68,100))
$script:FanDragIdx = -1
$script:FanHoverIdx = -1
$script:FanDirty = $false

function Set-FanPoints([int[]]$Temps, [int[]]$Duties) {
  $script:FanTemps.Clear(); $script:FanDuties.Clear()
  $n = [Math]::Min($Temps.Count, $Duties.Count)
  for ($i = 0; $i -lt $n; $i++) { [void]$script:FanTemps.Add([int]$Temps[$i]); [void]$script:FanDuties.Add([int]$Duties[$i]) }
}
function Set-PowerCardStyle($Card, [bool]$Active) {
  $Card.Background = (Br $(if ($Active) { '#1D2B3D' } else { '#242424' }))
  $Card.BorderBrush = (Br $(if ($Active) { $Blue } else { '#343434' }))
  $Card.BorderThickness = if ($Active) { '1.5' } else { '1' }
  $sp = $Card.Child
  if ($sp -and $sp.Children.Count -ge 2) {
    $sp.Children[0].Foreground = (Br $(if ($Active) { '#FFFFFF' } else { '#E6E6E2' }))
    $sp.Children[1].Foreground = (Br $(if ($Active) { '#BBD6F7' } else { '#8E8E88' }))
  }
}
function Update-PowerFanButtons {
  Set-PowerCardStyle $u.PwrEff ($script:PwrPreset -eq 'efficiency')
  Set-PowerCardStyle $u.PwrOc  ($script:PwrPreset -ne 'efficiency')   # a stored 'standard' counts as Performance
  $u.FanSilent.Style   = $root.Resources[$(if ($script:FanPreset -eq 0) { 'Primary' } else { 'Btn' })]
  $u.FanBalanced.Style = $root.Resources[$(if ($script:FanPreset -eq 1) { 'Primary' } else { 'Btn' })]
  $u.FanPerf.Style     = $root.Resources[$(if ($script:FanPreset -eq 2) { 'Primary' } else { 'Btn' })]
  $u.FanCustom.Style   = $root.Resources[$(if ($script:FanPreset -eq 3) { 'Primary' } else { 'Btn' })]
}
function Get-FanPlotMetrics {
  $w = $u.FanCanvas.ActualWidth; $h = $u.FanCanvas.ActualHeight
  if ($w -lt 80) { $w = 780 }; if ($h -lt 80) { $h = 300 }
  $ml = 42.0; $mr = 18.0; $mt = 16.0; $mb = 28.0
  @{ w = $w; h = $h; ml = $ml; mr = $mr; mt = $mt; mb = $mb; pw = ($w - $ml - $mr); ph = ($h - $mt - $mb); tMin = 35.0; tMax = 95.0 }
}
function Draw-FanCurve {
  $c = $u.FanCanvas; $c.Children.Clear()
  $m = Get-FanPlotMetrics
  $ml = $m.ml; $mt = $m.mt; $pw = $m.pw; $ph = $m.ph; $tMin = $m.tMin; $tMax = $m.tMax
  $xOf = { param($tc) $ml + (([Math]::Max($tMin, [Math]::Min($tMax, [double]$tc)) - $tMin) / ($tMax - $tMin)) * $pw }
  $yOf = { param($dp) $mt + (1.0 - ([Math]::Max(0.0, [Math]::Min(100.0, [double]$dp)) / 100.0)) * $ph }
  $cnt = $script:FanTemps.Count; if ($cnt -lt 2) { return }

  # Thermal safety zone (>= 90 C)
  $x90 = & $xOf 90
  $safe = New-Object System.Windows.Shapes.Rectangle
  $safe.Width = [Math]::Max(0, ($ml + $pw) - $x90); $safe.Height = $ph; $safe.Fill = (Br '#1AE5534B')
  [System.Windows.Controls.Canvas]::SetLeft($safe, $x90); [System.Windows.Controls.Canvas]::SetTop($safe, $mt)
  [void]$c.Children.Add($safe)

  # Horizontal grid (0..100%)
  foreach ($dp in 0, 20, 40, 60, 80, 100) {
    $y = & $yOf $dp
    $ln = New-Object System.Windows.Shapes.Line; $ln.X1 = $ml; $ln.X2 = $ml + $pw; $ln.Y1 = $y; $ln.Y2 = $y
    $ln.Stroke = (Br $(if ($dp -eq 0) { '#383838' } else { '#242424' })); $ln.StrokeThickness = 1; [void]$c.Children.Add($ln)
    $lb = T "$dp%" 10.5 '#7E7E78'; $lb.Width = 34; $lb.TextAlignment = 'Right'
    [System.Windows.Controls.Canvas]::SetLeft($lb, 2); [System.Windows.Controls.Canvas]::SetTop($lb, $y - 7); [void]$c.Children.Add($lb)
  }
  # Vertical grid (40..90 C)
  foreach ($tc in 40, 50, 60, 70, 80, 90) {
    $x = & $xOf $tc
    $ln = New-Object System.Windows.Shapes.Line; $ln.X1 = $x; $ln.X2 = $x; $ln.Y1 = $mt; $ln.Y2 = $mt + $ph
    $ln.Stroke = (Br $(if ($tc -eq 90) { '#663432' } else { '#242424' })); $ln.StrokeThickness = 1; [void]$c.Children.Add($ln)
    $lb = T "$tc$([char]0xB0)C" 10.5 $(if ($tc -eq 90) { '#E06C65' } else { '#7E7E78' })
    [System.Windows.Controls.Canvas]::SetLeft($lb, $x - 14); [System.Windows.Controls.Canvas]::SetTop($lb, $mt + $ph + 6); [void]$c.Children.Add($lb)
  }
  # Curve fill + line
  $pts = New-Object System.Windows.Media.PointCollection
  $fill = New-Object System.Windows.Media.PointCollection
  $x0 = & $xOf $tMin; $y0 = & $yOf $script:FanDuties[0]
  [void]$pts.Add((New-Object System.Windows.Point($x0, $y0)))
  [void]$fill.Add((New-Object System.Windows.Point($x0, ($mt + $ph))))
  [void]$fill.Add((New-Object System.Windows.Point($x0, $y0)))
  for ($i = 0; $i -lt $cnt; $i++) {
    $pt = New-Object System.Windows.Point((& $xOf $script:FanTemps[$i]), (& $yOf $script:FanDuties[$i]))
    [void]$pts.Add($pt); [void]$fill.Add($pt)
  }
  $xe = & $xOf $tMax; $ye = & $yOf 100
  [void]$pts.Add((New-Object System.Windows.Point($xe, $ye)))
  [void]$fill.Add((New-Object System.Windows.Point($xe, $ye)))
  [void]$fill.Add((New-Object System.Windows.Point($xe, ($mt + $ph))))
  $pg = New-Object System.Windows.Shapes.Polygon; $pg.Points = $fill; $pg.Fill = (Br '#283A86E0'); [void]$c.Children.Add($pg)
  $pl = New-Object System.Windows.Shapes.Polyline; $pl.Points = $pts; $pl.Stroke = (Br $Blue); $pl.StrokeThickness = 2.5; $pl.StrokeLineJoin = 'Round'; [void]$c.Children.Add($pl)

  # Live SoC / Fan crosshair + dot
  if ($null -ne $script:LiveSoC -and $null -ne $script:LiveFan) {
    $lx = & $xOf $script:LiveSoC; $ly = & $yOf $script:LiveFan
    $vl = New-Object System.Windows.Shapes.Line; $vl.X1 = $lx; $vl.X2 = $lx; $vl.Y1 = $mt; $vl.Y2 = $mt + $ph
    $vl.Stroke = (Br '#444EC97A'); $vl.StrokeThickness = 1; $vl.StrokeDashArray = [System.Windows.Media.DoubleCollection]::Parse('3 3'); [void]$c.Children.Add($vl)
    $hl = New-Object System.Windows.Shapes.Line; $hl.X1 = $ml; $hl.X2 = $ml + $pw; $hl.Y1 = $ly; $hl.Y2 = $ly
    $hl.Stroke = (Br '#444EC97A'); $hl.StrokeThickness = 1; $hl.StrokeDashArray = [System.Windows.Media.DoubleCollection]::Parse('3 3'); [void]$c.Children.Add($hl)
    $dot = New-Object System.Windows.Shapes.Ellipse; $dot.Width = 10; $dot.Height = 10
    $dot.Fill = (Br '#4EC97A'); $dot.Stroke = (Br '#121212'); $dot.StrokeThickness = 2
    [System.Windows.Controls.Canvas]::SetLeft($dot, $lx - 5); [System.Windows.Controls.Canvas]::SetTop($dot, $ly - 5); [void]$c.Children.Add($dot)
  }

  # Draggable control points (last point locked at 100% duty for thermal safety)
  $last = $cnt - 1
  for ($i = 0; $i -lt $cnt; $i++) {
    $px = & $xOf $script:FanTemps[$i]; $py = & $yOf $script:FanDuties[$i]
    $active = ($i -eq $script:FanDragIdx -or $i -eq $script:FanHoverIdx)
    if ($active) {
      $halo = New-Object System.Windows.Shapes.Ellipse; $halo.Width = 22; $halo.Height = 22
      $halo.Fill = (Br $(if ($i -eq $last) { '#33E5534B' } else { '#383A86E0' }))
      [System.Windows.Controls.Canvas]::SetLeft($halo, $px - 11); [System.Windows.Controls.Canvas]::SetTop($halo, $py - 11); [void]$c.Children.Add($halo)
    }
    $sz = if ($active) { 13.0 } else { 11.0 }
    $el = New-Object System.Windows.Shapes.Ellipse; $el.Width = $sz; $el.Height = $sz
    $el.Fill = (Br $(if ($i -eq $last) { '#E5534B' } elseif ($active) { '#FFFFFF' } else { '#EAEAE5' }))
    $el.Stroke = (Br $(if ($i -eq $last) { '#FF8A84' } else { $Blue })); $el.StrokeThickness = 2.2
    [System.Windows.Controls.Canvas]::SetLeft($el, $px - $sz / 2); [System.Windows.Controls.Canvas]::SetTop($el, $py - $sz / 2)
    [void]$c.Children.Add($el)
  }

  # Floating callout badge for active/hovered point
  $ti = if ($script:FanDragIdx -ge 0) { $script:FanDragIdx } else { $script:FanHoverIdx }
  if ($ti -ge 0 -and $ti -lt $cnt) {
    $px = & $xOf $script:FanTemps[$ti]; $py = & $yOf $script:FanDuties[$ti]
    $tipTxt = "P$($ti + 1)/$cnt : $($script:FanTemps[$ti]) $([char]0xB0)C  $([char]0xB7)  $($script:FanDuties[$ti]) %$(if ($ti -eq $last) { ' (max)' })"
    $tip = New-Object System.Windows.Controls.Border; $tip.Background = (Br '#E6222222'); $tip.BorderBrush = (Br $Blue)
    $tip.BorderThickness = 1; $tip.CornerRadius = '4'; $tip.Padding = '8,3'
    $tip.Child = (T $tipTxt 11.5 '#FFFFFF' 'Segoe UI Semibold')
    $tx = [Math]::Max($ml + 4, [Math]::Min($ml + $pw - 165, $px - 70))
    $ty = if ($py -lt ($mt + 38)) { $py + 14 } else { $py - 32 }
    [System.Windows.Controls.Canvas]::SetLeft($tip, $tx); [System.Windows.Controls.Canvas]::SetTop($tip, $ty)
    [void]$c.Children.Add($tip)
  }
}
function Find-NearestFanPoint([double]$X, [double]$Y) {
  $m = Get-FanPlotMetrics; $best = -1; $bestD = 22.0; $cnt = $script:FanTemps.Count
  for ($i = 0; $i -lt $cnt; $i++) {
    $px = $m.ml + (([double]$script:FanTemps[$i] - $m.tMin) / ($m.tMax - $m.tMin)) * $m.pw
    $py = $m.mt + (1.0 - ([double]$script:FanDuties[$i] / 100.0)) * $m.ph
    $dist = [Math]::Sqrt(($X - $px) * ($X - $px) + ($Y - $py) * ($Y - $py))
    if ($dist -lt $bestD) { $bestD = $dist; $best = $i }
  }
  $best
}
function Move-FanPoint([int]$Idx, [double]$X, [double]$Y) {
  $cnt = $script:FanTemps.Count; $last = $cnt - 1
  if ($Idx -lt 0 -or $Idx -gt $last) { return }
  if ([double]::IsNaN($X) -or [double]::IsNaN($Y) -or [double]::IsInfinity($X) -or [double]::IsInfinity($Y)) { return }   # v1.7.2: no [int] cast of NaN
  $m = Get-FanPlotMetrics
  $tc = [int][Math]::Round($m.tMin + (($X - $m.ml) / $m.pw) * ($m.tMax - $m.tMin))
  $dp = [int][Math]::Round((1.0 - (($Y - $m.mt) / $m.ph)) * 100.0)
  $tLo = if ($Idx -eq 0) { 35 } else { $script:FanTemps[$Idx - 1] + 1 }
  $tHi = if ($Idx -eq $last) { 89 } else { $script:FanTemps[$Idx + 1] - 1 }
  $script:FanTemps[$Idx] = [Math]::Max($tLo, [Math]::Min($tHi, $tc))
  if ($Idx -eq $last) { $script:FanDuties[$last] = 100 }
  else {
    $dp = [Math]::Max(10, [Math]::Min(100, $dp))
    $script:FanDuties[$Idx] = $dp
    for ($k = $Idx + 1; $k -lt $cnt; $k++) { if ($script:FanDuties[$k] -lt $dp) { $script:FanDuties[$k] = $dp } }
    for ($k = $Idx - 1; $k -ge 0; $k--) { if ($script:FanDuties[$k] -gt $dp) { $script:FanDuties[$k] = $dp } }
    $script:FanDuties[$last] = 100
  }
  $script:FanPreset = 3; $script:FanDirty = $true
  Update-PowerFanButtons; Draw-FanCurve
  $u.PwrStatus.Text = "Custom ($cnt pts) - P$($Idx + 1): $($script:FanTemps[$Idx]) $([char]0xB0)C -> $($script:FanDuties[$Idx]) % - click Apply to save."
}
function Add-FanPointAt([double]$X, [double]$Y) {
  if ([double]::IsNaN($X) -or [double]::IsNaN($Y) -or [double]::IsInfinity($X) -or [double]::IsInfinity($Y)) { return -1 }   # v1.7.2
  $cnt = $script:FanTemps.Count
  if ($cnt -ge 8) { $u.PwrStatus.Text = 'Maximum 8 points reached - right-click any point to remove one first.'; return -1 }
  $m = Get-FanPlotMetrics
  if ($X -lt $m.ml -or $X -gt ($m.ml + $m.pw) -or $Y -lt $m.mt -or $Y -gt ($m.mt + $m.ph)) { return -1 }
  $tc = [int][Math]::Max(35, [Math]::Min(88, [Math]::Round($m.tMin + (($X - $m.ml) / $m.pw) * ($m.tMax - $m.tMin))))
  $dp = [int][Math]::Max(10, [Math]::Min(100, [Math]::Round((1.0 - (($Y - $m.mt) / $m.ph)) * 100.0)))
  # Avoid exact duplicate temperature
  if ($script:FanTemps.Contains($tc)) {
    if (-not $script:FanTemps.Contains($tc + 1) -and ($tc + 1) -lt $script:FanTemps[$cnt - 1]) { $tc++ }
    elseif (-not $script:FanTemps.Contains($tc - 1) -and ($tc - 1) -ge 35) { $tc-- }
    else { return -1 }
  }
  $ins = 0; while ($ins -lt ($cnt - 1) -and $script:FanTemps[$ins] -lt $tc) { $ins++ }
  $script:FanTemps.Insert($ins, $tc); $script:FanDuties.Insert($ins, $dp)
  $cnt = $script:FanTemps.Count
  for ($k = $ins + 1; $k -lt $cnt; $k++) { if ($script:FanDuties[$k] -lt $dp) { $script:FanDuties[$k] = $dp } }
  for ($k = $ins - 1; $k -ge 0; $k--) { if ($script:FanDuties[$k] -gt $dp) { $script:FanDuties[$k] = $dp } }
  $script:FanDuties[$cnt - 1] = 100
  $script:FanPreset = 3; $script:FanDirty = $true
  Update-PowerFanButtons; Draw-FanCurve
  $u.PwrStatus.Text = "Added point P$($ins + 1) ($tc $([char]0xB0)C -> $dp %) - click Apply to save."
  $ins
}
function Remove-FanPointAt([int]$Idx) {
  $cnt = $script:FanTemps.Count
  if ($cnt -le 2) { $u.PwrStatus.Text = 'At least 2 points are required.'; return }
  if ($Idx -lt 0 -or $Idx -ge ($cnt - 1)) { $u.PwrStatus.Text = 'The 100 % thermal safety point cannot be removed.'; return }
  $script:FanTemps.RemoveAt($Idx); $script:FanDuties.RemoveAt($Idx)
  $script:FanHoverIdx = -1; $script:FanPreset = 3; $script:FanDirty = $true
  Update-PowerFanButtons; Draw-FanCurve
  $u.PwrStatus.Text = "Removed point ($($script:FanTemps.Count) pts left) - click Apply to save."
}
function Export-FanCurve8 {
  # Resample 2..8 user points cleanly to the 8 monotonic points ps5pwr.sys expects (40..89 C, 10..100%)
  $cnt = $script:FanTemps.Count
  $tOut = New-Object int[] 8; $dOut = New-Object int[] 8
  if ($cnt -eq 8) {
    for ($i = 0; $i -lt 8; $i++) { $tOut[$i] = [Math]::Max(40, [Math]::Min(89, $script:FanTemps[$i])); $dOut[$i] = $script:FanDuties[$i] }
  } else {
    $t0 = [double]$script:FanTemps[0]; $tN = [double]$script:FanTemps[$cnt - 1]
    for ($i = 0; $i -lt 8; $i++) {
      $tc = if ($i -eq 0) { $t0 } elseif ($i -eq 7) { $tN } else { $t0 + ($tN - $t0) * ($i / 7.0) }
      $j = 0; while ($j -lt ($cnt - 2) -and $script:FanTemps[$j + 1] -lt $tc) { $j++ }
      $xa = [double]$script:FanTemps[$j]; $xb = [double]$script:FanTemps[$j + 1]
      $ya = [double]$script:FanDuties[$j]; $yb = [double]$script:FanDuties[$j + 1]
      $f = if ($xb -gt $xa) { [Math]::Max(0.0, [Math]::Min(1.0, ($tc - $xa) / ($xb - $xa))) } else { 0.0 }
      $tOut[$i] = [int][Math]::Max(40, [Math]::Min(89, [Math]::Round($tc)))
      $dOut[$i] = [int][Math]::Max(10, [Math]::Min(100, [Math]::Round($ya + $f * ($yb - $ya))))
    }
  }
  $dOut[7] = 100
  @($tOut + $dOut)
}
function Load-PowerFanState {
  $pwrKey = 'HKLM:\SYSTEM\CurrentControlSet\Services\ps5pwr\Parameters'
  try {
    $fp = (Get-ItemProperty -Path $pwrKey -Name 'FanPreset' -EA SilentlyContinue).FanPreset
    if ($null -ne $fp -and [int]$fp -ge 0 -and [int]$fp -le 3) { $script:FanPreset = [int]$fp }
    $bin = (Get-ItemProperty -Path $pwrKey -Name 'FanCustomCurve' -EA SilentlyContinue).FanCustomCurve
    if ($script:FanPreset -eq 3 -and $bin -and $bin.Length -eq 16) {
      Set-FanPoints @(0..7 | ForEach-Object { [int]$bin[$_] }) @(8..15 | ForEach-Object { [int]$bin[$_] })
    } elseif ($script:FanCurvePresets.ContainsKey($script:FanPreset)) {
      Set-FanPoints $script:FanCurvePresets[$script:FanPreset].t $script:FanCurvePresets[$script:FanPreset].d
    }
  } catch { }
  try {
    $stFile = "$DashData\power-state.json"
    if (Test-Path -LiteralPath $stFile) {
      $st = Get-Content -LiteralPath $stFile -Raw | ConvertFrom-Json
      if ($st.powerPreset -in 'efficiency','standard','oc') { $script:PwrPreset = $(if ([string]$st.powerPreset -eq 'efficiency') { 'efficiency' } else { 'oc' }) }
      if ($script:FanPreset -eq 3 -and $st.customTemps -and $st.customDuties -and @($st.customTemps).Count -ge 2) {
        Set-FanPoints @($st.customTemps | ForEach-Object { [int]$_ }) @($st.customDuties | ForEach-Object { [int]$_ })
      }
    } else {
      $tmLog = 'C:\ps5-work\thermal-manager.jsonl'
      if (Test-Path -LiteralPath $tmLog) {
        $pl = Select-String -Path $tmLog -Pattern '"event":"preset"' | Select-Object -Last 1
        if ($pl -and $pl.Line -match '"preset":"(efficiency|standard|oc)"') { $script:PwrPreset = $(if ($Matches[1] -eq 'efficiency') { 'efficiency' } else { 'oc' }) }
      }
    }
  } catch { }
  try {   # v1.7.3: console light as the driver keeps it (Led\Color / Brightness, v1.8: Mix), else the default ice blue 50 %
    $lc = (Get-ItemProperty -Path "$pwrKey\Led" -Name 'Color' -EA SilentlyContinue).Color; $lb = (Get-ItemProperty -Path "$pwrKey\Led" -Name 'Brightness' -EA SilentlyContinue).Brightness
    $lm = (Get-ItemProperty -Path "$pwrKey\Led" -Name 'Mix' -EA SilentlyContinue).Mix
    if ($null -ne $lc -and [int]$lc -ge 0 -and [int]$lc -le 4) { $script:LedColor = @('blue', 'white', 'amber', 'ice', 'mix')[[int]$lc] }
    if ($null -ne $lb) { $script:LedLevel = [Math]::Max(0, [Math]::Min(100, [int]$lb)) }
    if ($null -ne $lm) { $m = @(([int]$lm -band 0xff), (([int]$lm -shr 8) -band 0xff), (([int]$lm -shr 16) -band 0xff)); if (($m | Measure-Object -Maximum).Maximum -le 100) { $script:LedMix = $m } }
    # v1.8.3: Purple is a fixed mix (colour 4 for driver and firmware); the own mix is kept in MixCustom (only the Dashboard reads it)
    if ($script:LedColor -eq 'mix' -and $null -ne $lm -and [int]$lm -eq $LedPurpleVal) { $script:LedColor = 'purple' }
    $lcm = (Get-ItemProperty -Path "$pwrKey\Led" -Name 'MixCustom' -EA SilentlyContinue).MixCustom
    if ($null -ne $lcm) { $m = @(([int]$lcm -band 0xff), (([int]$lcm -shr 8) -band 0xff), (([int]$lcm -shr 16) -band 0xff)); if (($m | Measure-Object -Maximum).Maximum -le 100) { $script:LedMix = $m } }
    elseif ($script:LedColor -eq 'purple') { $script:LedMix = @(100, 100, 0) }
  } catch { }
  $script:LedLoading = $true; $u.LedSlider.Value = $script:LedLevel; $script:LedLoading = $false; Update-LedKnob; Update-LedUi
  Update-PowerFanButtons; Draw-FanCurve
}
# v1.7.3 (live, without Apply, saved permanently): the console light is written straight to
# ps5pwr Parameters\Led (ps5pwr 1.23 creates it writable for users and applies a change at once); a running slider writes
# at most every 40 ms and its last value always. Without that key (older driver) the SYSTEM task "PSWloader Power" sets it.
$script:LedColor = 'ice'; $script:LedLevel = 50; $script:LedLoading = $false; $script:LedLastWrite = [datetime]::MinValue   # v1.8: default ice blue 50 %, as ps5pwr/firmware
$script:LedMix = @(100, 100, 0)   # v1.8: own mix blue/white/amber in % (Led\Mix = blue | white << 8 | amber << 16)
$LedPurpleMix = @(26, 15, 100); $LedPurpleVal = 26 -bor (15 -shl 8) -bor (100 -shl 16)   # v1.8.3: preset Purple = a fixed mix
$LedKey = 'HKLM:\SYSTEM\CurrentControlSet\Services\ps5pwr\Parameters\Led'
# v1.8.2: the colour sphere is a colour wheel (make-led-sphere.py v1.1 draws it with the same formula): the angle is the hue -
# blue at the top, orange bottom right, white bottom left, half way between two poles both at 100 % (e.g. ice blue); towards the
# centre the third channel comes in, (1 - r)^2 (centre = all three). Colour shown = what the LEDs look like together: blue +
# orange is purple/pink (PS5 Linux presets "purple", "pink_violet", "salmon_pink"), perceived strength = share^0.6 * gain.
$LedSphereR = 90.0
$LedOrder = @(0, 2, 1)   # channel at -90, 30, 150 degrees: blue, orange, white
function Get-LedMixAt([double]$x, [double]$y) {
  $r = [Math]::Min(1.0, [Math]::Sqrt($x * $x + $y * $y) / $LedSphereR)
  $a = ([Math]::Atan2($y, $x) * 180.0 / [Math]::PI + 90.0 + 360.0) % 360.0
  $seg = [int][Math]::Floor($a / 120.0) % 3; $tt = ($a - 120.0 * $seg) / 120.0
  $rim = @(0.0, 0.0, 0.0)
  $rim[$LedOrder[$seg]] = [Math]::Min(1.0, 2.0 * (1.0 - $tt)); $rim[$LedOrder[($seg + 1) % 3]] = [Math]::Min(1.0, 2.0 * $tt)
  $c = (1.0 - $r) * (1.0 - $r)
  @($rim | ForEach-Object { [int][Math]::Round(100.0 * ($_ + (1.0 - $_) * $c)) }) }
function Get-LedMixPoint($m) {   # inverse: the point of a mix
  $mx = [double][Math]::Max($m[0], [Math]::Max($m[1], $m[2])); if ($mx -le 0) { return @(0.0, 0.0) }
  $f = @($m | ForEach-Object { [double]$_ / $mx }); $c = [Math]::Min($f[0], [Math]::Min($f[1], $f[2]))
  if ($c -ge 0.999) { return @(0.0, 0.0) }
  $r = 1.0 - [Math]::Sqrt($c); $rim = @($f | ForEach-Object { ($_ - $c) / (1.0 - $c) })
  $z = 0; for ($i = 1; $i -lt 3; $i++) { if ($rim[$i] -lt $rim[$z]) { $z = $i } }
  $k = ([array]::IndexOf($LedOrder, $z) + 1) % 3; $mA = $rim[$LedOrder[$k]]; $mB = $rim[$LedOrder[($k + 1) % 3]]
  $tt = if ($mA -ge $mB) { $mB / 2.0 } else { 1.0 - $mA / 2.0 }
  $th = (120.0 * $k + 120.0 * $tt - 90.0) * [Math]::PI / 180.0
  @(($r * $LedSphereR * [Math]::Cos($th)), ($r * $LedSphereR * [Math]::Sin($th))) }
function Get-LedMixHex($m) {     # what the three LEDs look like together, brightest channel = 255 (as the sphere)
  $c = @(0.0, 0.0, 0.0); $led = @(@(40, 90, 255), @(255, 248, 240), @(255, 80, 0)); $gain = @(1.0, 0.7, 0.6)
  for ($i = 0; $i -lt 3; $i++) { $s = [Math]::Pow([Math]::Max(0.0, [double]$m[$i] / 100.0), 0.6) * $gain[$i]; for ($k = 0; $k -lt 3; $k++) { $c[$k] += $s * $led[$i][$k] } }
  $mx = [Math]::Max($c[0], [Math]::Max($c[1], $c[2])); if ($mx -le 0) { return '#2A2A2A' }
  '#{0:X2}{1:X2}{2:X2}' -f [int](255 * $c[0] / $mx), [int](255 * $c[1] / $mx), [int](255 * $c[2] / $mx) }
function Update-LedKnob {
  $pt = Get-LedMixPoint $script:LedMix
  [System.Windows.Controls.Canvas]::SetLeft($u.LedKnob, $LedSphereR + $pt[0] - 8); [System.Windows.Controls.Canvas]::SetTop($u.LedKnob, $LedSphereR + $pt[1] - 8)
  $u.LedKnob.Fill = (Br (Get-LedMixHex $script:LedMix))
  $u.LedMixB.Text = '{0} %' -f $script:LedMix[0]; $u.LedMixW.Text = '{0} %' -f $script:LedMix[1]; $u.LedMixA.Text = '{0} %' -f $script:LedMix[2] }
function Update-LedUi {
  $u.LedMixRing.Visibility = $(if ($script:LedColor -eq 'mix') { 'Visible' } else { 'Collapsed' })   # v1.8.4: the sphere icon is not a preset button
  $u.LedName.Text = @{ blue = 'Blue'; white = 'White'; amber = 'Amber'; ice = 'Ice blue'; purple = 'Purple'; mix = 'Own mix' }[$script:LedColor]
  $u.LedPct.Text = $(if ($script:LedLevel -le 0) { 'Off' } else { '{0} %' -f [int]$script:LedLevel })
  foreach ($k in @(@('blue', $u.LedBlue), @('white', $u.LedWhite), @('amber', $u.LedAmber), @('ice', $u.LedIce), @('purple', $u.LedPurple))) { $k[1].Style = $root.Resources[$(if ($script:LedColor -eq $k[0]) { 'Primary' } else { 'Btn' })] }
}
function Write-Led {
  $ci = @{ blue = 0; white = 1; amber = 2; ice = 3; mix = 4; purple = 4 }[$script:LedColor]
  try {   # .NET with exactly "set value" (users have only that on the key; Set-ItemProperty asks for more and was refused)
    if (-not $script:LedRk) { $script:LedRk = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey('SYSTEM\CurrentControlSet\Services\ps5pwr\Parameters\Led', [Microsoft.Win32.RegistryKeyPermissionCheck]::ReadWriteSubTree, [System.Security.AccessControl.RegistryRights]'SetValue, QueryValues') }
    if (-not $script:LedRk) { return $false }
    $own = [int]($script:LedMix[0] -bor ($script:LedMix[1] -shl 8) -bor ($script:LedMix[2] -shl 16))
    if ($script:LedColor -eq 'purple') { $script:LedRk.SetValue('Mix', [int]$LedPurpleVal, [Microsoft.Win32.RegistryValueKind]::DWord) }   # v1.8.3: preset
    elseif ($ci -eq 4) { $script:LedRk.SetValue('Mix', $own, [Microsoft.Win32.RegistryValueKind]::DWord); $script:LedRk.SetValue('MixCustom', $own, [Microsoft.Win32.RegistryValueKind]::DWord) }   # v1.8: before Color - the driver reads both on the change
    $script:LedRk.SetValue('Color', [int]$ci, [Microsoft.Win32.RegistryValueKind]::DWord)
    $script:LedRk.SetValue('Brightness', [int]$script:LedLevel, [Microsoft.Win32.RegistryValueKind]::DWord)
    $script:LedLastWrite = Get-Date
    $u.PwrStatus.Text = "Console light: $(if ($script:LedColor -eq 'purple') { 'Purple' } elseif ($ci -eq 4) { 'Mix (blue {0} %, white {1} %, amber {2} %)' -f $script:LedMix[0], $script:LedMix[1], $script:LedMix[2] } else { @{ blue = 'Blue'; white = 'White'; amber = 'Amber'; ice = 'Ice blue' }[$script:LedColor] }), $(if ($script:LedLevel -le 0) { 'off' } else { "$([int]$script:LedLevel) %" }) - saved."
    return $true
  } catch { try { $script:LedRk.Close() } catch { }; $script:LedRk = $null; return $false }
}
$script:LedTimer = New-Object System.Windows.Threading.DispatcherTimer([System.Windows.Threading.DispatcherPriority]::Normal); $script:LedTimer.Interval = [TimeSpan]::FromMilliseconds(45)
$script:LedTimer.Add_Tick({ $script:LedTimer.Stop(); if (-not (Write-Led)) { Apply-Led } })   # the last value of a fast slider move
function Apply-Led {   # fallback: older ps5pwr without the user-writable key - one SYSTEM task run
  if ((Get-ScheduledTask -TaskName 'PSWloader Power' -ErrorAction SilentlyContinue).State -eq 'Running') { $script:LedTimer.Interval = [TimeSpan]::FromMilliseconds(600); $script:LedTimer.Start(); return }
  $reqDir = "$Data\power-req"; $reqFile = "$reqDir\request.json"
  try { if (-not (Test-Path -LiteralPath $reqDir)) { New-Item -ItemType Directory -Force $reqDir | Out-Null }
        $lcN = if ($script:LedColor -eq 'purple') { 'mix' } else { $script:LedColor }; $lmN = if ($script:LedColor -eq 'purple') { $LedPurpleMix } else { $script:LedMix }   # v1.8.3
        Set-Content -LiteralPath $reqFile -Value (([ordered]@{ ledColor = $lcN; ledBrightness = [int]$script:LedLevel; ledMix = @($lmN); ledOnly = $true }) | ConvertTo-Json -Compress) -Encoding UTF8 } catch { return }
  if (Start-UserTask 'PSWloader Power') { $u.PwrStatus.Text = "Console light: $((Get-Culture).TextInfo.ToTitleCase($script:LedColor)), $([int]$script:LedLevel) % - saved." }
}
function Request-Led {   # real time: write now unless the last write was under 40 ms ago - then the timer writes the last value
  if (((Get-Date) - $script:LedLastWrite).TotalMilliseconds -ge 40 -and (Write-Led)) { return }
  $script:LedTimer.Interval = [TimeSpan]::FromMilliseconds(45); $script:LedTimer.Stop(); $script:LedTimer.Start()
}
# the slider follows the mouse while the left button is held - anywhere on the screen, back and forth as often as needed.
# A 16 ms timer reads the real cursor position and button state, so it depends on no WPF mouse capture
# (the capture version stopped after the first change on the console).
function Set-LedFromScreen {
  try {
    $cp = [System.Windows.Forms.Cursor]::Position
    $pt = $u.LedSlider.PointFromScreen([System.Windows.Point]::new($cp.X, $cp.Y))
    $w = [Math]::Max(1, $u.LedSlider.ActualWidth - 16)
    $v = [Math]::Round([Math]::Max(0, [Math]::Min(100, 100 * ($pt.X - 8) / $w)))
    if ($v -ne $u.LedSlider.Value) { $u.LedSlider.Value = $v }
  } catch { }
}
$script:LedDrag = New-Object System.Windows.Threading.DispatcherTimer([System.Windows.Threading.DispatcherPriority]::Input); $script:LedDrag.Interval = [TimeSpan]::FromMilliseconds(16)
$script:LedDrag.Add_Tick({
  if ([System.Windows.Forms.Control]::MouseButtons -band [System.Windows.Forms.MouseButtons]::Left) { Set-LedFromScreen }
  else { $script:LedDrag.Stop(); $script:LedTimer.Stop(); [void](Write-Led) } })   # released: the final value is written at once
# v1.8: the point on the sphere follows the mouse the same way (held button, polled cursor; outside the circle = its edge)
function Set-LedMixFromScreen {
  try {
    $cp = [System.Windows.Forms.Cursor]::Position
    $pt = $u.LedSphere.PointFromScreen([System.Windows.Point]::new($cp.X, $cp.Y))
    $x = $pt.X - $LedSphereR; $y = $pt.Y - $LedSphereR; $r = [Math]::Sqrt($x * $x + $y * $y); $max = $LedSphereR - 6
    if ($r -gt $max) { $x = $x * $max / $r; $y = $y * $max / $r }
    $m = Get-LedMixAt $x $y
    $pt2 = Get-LedMixPoint $m
    $changed = ($m[0] -ne $script:LedMix[0] -or $m[1] -ne $script:LedMix[1] -or $m[2] -ne $script:LedMix[2] -or $script:LedColor -ne 'mix')
    $script:LedMix = $m; $script:LedColor = 'mix'
    Update-LedKnob; [System.Windows.Controls.Canvas]::SetLeft($u.LedKnob, $LedSphereR + $x - 8); [System.Windows.Controls.Canvas]::SetTop($u.LedKnob, $LedSphereR + $y - 8)   # the knob stays under the mouse
    if ($changed) { Update-LedUi; Request-Led }
  } catch { }
}
$script:LedMixDrag = New-Object System.Windows.Threading.DispatcherTimer([System.Windows.Threading.DispatcherPriority]::Input); $script:LedMixDrag.Interval = [TimeSpan]::FromMilliseconds(16)
$script:LedMixDrag.Add_Tick({
  if ([System.Windows.Forms.Control]::MouseButtons -band [System.Windows.Forms.MouseButtons]::Left) { Set-LedMixFromScreen }
  else { $script:LedMixDrag.Stop(); $script:LedTimer.Stop(); [void](Write-Led) } })
$LedSpherePng = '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'   # make-led-sphere.py
$ledSphereImg = New-Object System.Windows.Media.Imaging.BitmapImage
$ledSphereImg.BeginInit(); $ledSphereImg.StreamSource = New-Object IO.MemoryStream (, [Convert]::FromBase64String($LedSpherePng)); $ledSphereImg.CacheOption = 'OnLoad'; $ledSphereImg.EndInit(); $ledSphereImg.Freeze()
$u.LedSphere.Fill = New-Object System.Windows.Media.ImageBrush $ledSphereImg
$u.LedMixIcon.Fill = New-Object System.Windows.Media.ImageBrush $ledSphereImg   # v1.8.4: the Mix button is the sphere itself
function Apply-PowerFan {
  $u.PwrStatus.Text = 'Applying ...'
  $reqDir = "$Data\power-req"; $reqFile = "$reqDir\request.json"
  try { if (-not (Test-Path -LiteralPath $reqDir)) { New-Item -ItemType Directory -Force $reqDir | Out-Null } } catch { }
  $payload = [ordered]@{
    powerPreset  = $script:PwrPreset
    fanPreset    = $script:FanPreset
    customCurve  = @(Export-FanCurve8)
    customTemps  = @($script:FanTemps.ToArray())
    customDuties = @($script:FanDuties.ToArray())
  }
  try { Set-Content -LiteralPath $reqFile -Value ($payload | ConvertTo-Json -Compress) -Encoding UTF8 }
  catch { $u.PwrStatus.Text = "Could not write request: $($_.Exception.Message)"; return }
  $pLabel = if ($script:PwrPreset -eq 'efficiency') { 'Efficiency' } else { 'Performance' }
  $fLabel = @('Silent','Balanced','Performance','Custom')[$script:FanPreset]
  if (Start-UserTask 'PSWloader Power') {
    $script:FanDirty = $false
    $u.PwrStatus.Text = "Active: $pLabel  $([char]0xB7)  Fan: $fLabel (applied live)."
  } else {
    $helper = @("$PSScriptRoot\PSWPowerApply.ps1", "$env:ProgramFiles\PSWloader\PSWPowerApply.ps1") | Where-Object { Test-Path $_ } | Select-Object -First 1
    if ($helper) {
      try {
        Start-Process powershell.exe -Verb RunAs -WindowStyle Hidden -Wait -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$helper`" -RequestFile `"$reqFile`""
        $script:FanDirty = $false
        $u.PwrStatus.Text = "Active: $pLabel  $([char]0xB7)  Fan: $fLabel (applied live)."
      } catch { $u.PwrStatus.Text = 'Cancelled or administrator rights required.' }
    } else { $u.PwrStatus.Text = 'PSWloader Power task missing - run the PSWloader updater once.' }
  }
}
$u.FanCanvas.Add_SizeChanged({ if ($u.PagePower.Visibility -eq 'Visible') { Draw-FanCurve } })
$u.FanCanvas.Add_MouseLeftButtonDown({
  $_.Handled = $true
  $pos = $_.GetPosition($u.FanCanvas)
  $idx = Find-NearestFanPoint $pos.X $pos.Y
  if ($idx -lt 0) { $idx = Add-FanPointAt $pos.X $pos.Y }
  if ($idx -ge 0) {
    $script:FanDragIdx = $idx
    [void]$u.FanCanvas.CaptureMouse()
    Draw-FanCurve
  }
})
$u.FanCanvas.Add_MouseRightButtonDown({
  $_.Handled = $true
  $pos = $_.GetPosition($u.FanCanvas)
  $idx = Find-NearestFanPoint $pos.X $pos.Y
  if ($idx -ge 0) { Remove-FanPointAt $idx }
})
$u.FanCanvas.Add_MouseMove({
  $pos = $_.GetPosition($u.FanCanvas)
  if ($script:FanDragIdx -ge 0) {
    $_.Handled = $true
    Move-FanPoint $script:FanDragIdx $pos.X $pos.Y
  } else {
    $h = Find-NearestFanPoint $pos.X $pos.Y
    if ($h -ne $script:FanHoverIdx) {
      $script:FanHoverIdx = $h
      $u.FanCanvas.Cursor = if ($h -ge 0) { [System.Windows.Input.Cursors]::Hand } else { [System.Windows.Input.Cursors]::Cross }
      Draw-FanCurve
    }
  }
})
$u.FanCanvas.Add_MouseLeftButtonUp({
  if ($script:FanDragIdx -ge 0) {
    $_.Handled = $true
    $script:FanDragIdx = -1
    $u.FanCanvas.ReleaseMouseCapture()
    Draw-FanCurve
  }
})
$u.FanCanvas.Add_MouseLeave({
  if ($script:FanDragIdx -lt 0 -and $script:FanHoverIdx -ge 0) {
    $script:FanHoverIdx = -1; Draw-FanCurve
  }
})
$u.PwrEff.Add_MouseLeftButtonDown({ $_.Handled = $true; $script:PwrPreset = 'efficiency'; if ($script:FanPreset -ne 3) { $script:FanPreset = 0; Set-FanPoints $script:FanCurvePresets[0].t $script:FanCurvePresets[0].d }; Update-PowerFanButtons; Draw-FanCurve; Apply-PowerFan })
$u.PwrOc.Add_MouseLeftButtonDown({ $_.Handled = $true; $script:PwrPreset = 'oc'; if ($script:FanPreset -ne 3) { $script:FanPreset = 0; Set-FanPoints $script:FanCurvePresets[0].t $script:FanCurvePresets[0].d }; Update-PowerFanButtons; Draw-FanCurve; Apply-PowerFan })
$u.FanSilent.Add_Click({ $script:FanPreset = 0; Set-FanPoints $script:FanCurvePresets[0].t $script:FanCurvePresets[0].d; Update-PowerFanButtons; Draw-FanCurve; Apply-PowerFan })
$u.FanBalanced.Add_Click({ $script:FanPreset = 1; Set-FanPoints $script:FanCurvePresets[1].t $script:FanCurvePresets[1].d; Update-PowerFanButtons; Draw-FanCurve; Apply-PowerFan })
$u.FanPerf.Add_Click({ $script:FanPreset = 2; Set-FanPoints $script:FanCurvePresets[2].t $script:FanCurvePresets[2].d; Update-PowerFanButtons; Draw-FanCurve; Apply-PowerFan })
$u.FanCustom.Add_Click({ $script:FanPreset = 3; Update-PowerFanButtons; Draw-FanCurve; $u.PwrStatus.Text = 'Drag points, click to add (max 8), right-click to remove, then Apply.' })
$u.FanReset.Add_Click({ $p = 0;   # v1.3: both profiles default to the silent curve
  $script:FanPreset = $p; Set-FanPoints $script:FanCurvePresets[$p].t $script:FanCurvePresets[$p].d; Update-PowerFanButtons; Draw-FanCurve; Apply-PowerFan })
$u.FanApply.Add_Click({ Apply-PowerFan })
$u.LedBlue.Add_Click({ $script:LedColor = 'blue'; Update-LedUi; Request-Led })
$u.LedWhite.Add_Click({ $script:LedColor = 'white'; Update-LedUi; Request-Led })
$u.LedAmber.Add_Click({ $script:LedColor = 'amber'; Update-LedUi; Request-Led })
$u.LedIce.Add_Click({ $script:LedColor = 'ice'; Update-LedUi; Request-Led })
$u.LedPurple.Add_Click({ $script:LedColor = 'purple'; Update-LedUi; Request-Led })   # v1.8.3
$u.LedMix.Add_Click({ $script:LedColor = 'mix'; Update-LedKnob; Update-LedUi; Request-Led; $u.LedMixPop.IsOpen = $true })   # v1.8: the own mix at once, the sphere to change it
$u.LedSphere.Add_PreviewMouseLeftButtonDown({ $_.Handled = $true; Set-LedMixFromScreen; $script:LedMixDrag.Start() })
$u.LedSlider.Add_ValueChanged({ $script:LedLevel = [int][Math]::Round($u.LedSlider.Value); Update-LedUi; if (-not $script:LedLoading) { Request-Led } })
$u.LedSlider.Add_PreviewMouseLeftButtonDown({ $_.Handled = $true; Set-LedFromScreen; $script:LedDrag.Start() })   # no window drag, no thumb drag - the timer follows the mouse
Load-PowerFanState

$u.NavOverview.Add_Checked({ Show-Page 'Overview' }); $u.NavPower.Add_Checked({ Show-Page 'Power' }); $u.NavHealth.Add_Checked({ Show-Page 'Health' })
$u.NavTools.Add_Checked({ Show-Page 'Tools' }); $u.NavUpdates.Add_Checked({ Show-Page 'Updates' })
$u.StatusBanner.Add_MouseLeftButtonUp({ Show-Page 'Health' })

function Show-Info {   # everything that depends on the data read from the PC
  if (-not $script:TData) { $script:TData = [int]((Get-Date) - $script:T0).TotalMilliseconds }
  Fill-Overview $script:Info; Fill-Health $script:Info
  $u.UpdInstalled.Text = $script:Info.Version; $u.UpdFirmware.Text = $script:Info.Firmware
}
$script:T0 = [Diagnostics.Process]::GetCurrentProcess().StartTime   # start times for -SelfTest
Fill-Tools; Show-Page $Page
if ($Preview) { $u.LoadOverlay.Visibility = 'Collapsed'; $script:Info = Get-Info; $script:Info.Cores = [int]((Get-CimInstance Win32_Processor | Measure-Object NumberOfCores -Sum).Sum); Show-Info }

if ($Preview) {
  if ($ReportJson) { $script:FixPreview = $Preview; Show-FixReport (Get-Content -LiteralPath $ReportJson -Raw | ConvertFrom-Json); exit 0 }
  # preview picture only: a sample history so the graphs are visible (the real window reads live values)
  $rnd = New-Object Random 7
  for ($k = 0; $k -lt 60; $k++) { Push $script:Hist.cpu (12 + 10 * [Math]::Sin($k / 6) + $rnd.Next(0, 9)); Push $script:Hist.gpu ([Math]::Max(0, 30 * [Math]::Sin($k / 9) + $rnd.Next(0, 12)))
                                  Push $script:Hist.ram (41 + $rnd.Next(0, 3)); Push $script:Hist.temp (60 + 4 * [Math]::Sin($k / 12) + $rnd.NextDouble()) }
  $root.Measure([System.Windows.Size]::new([double]::PositiveInfinity, [double]::PositiveInfinity)); $root.Arrange([System.Windows.Rect]::new($root.DesiredSize)); $root.UpdateLayout()
  Update-Live -Sample; $root.UpdateLayout()
  $bmp = [System.Windows.Media.Imaging.RenderTargetBitmap]::new([int]($root.ActualWidth * 2), [int]($root.ActualHeight * 2), 192, 192, [System.Windows.Media.PixelFormats]::Pbgra32)
  $bmp.Render($root); $enc = New-Object System.Windows.Media.Imaging.PngBitmapEncoder; $enc.Frames.Add([System.Windows.Media.Imaging.BitmapFrame]::Create($bmp))
  $fs = [IO.File]::Create($Preview); $enc.Save($fs); $fs.Close(); exit 0
}
# v1.6: one Dashboard per session - a second start brings the running window to the front and ends
$script:Mutex = New-Object Threading.Mutex($false, 'Local\PSWloaderDashboard')
$script:ShowEvt = New-Object Threading.EventWaitHandle($false, 'AutoReset', 'Local\PSWloaderDashboardShow')
$first = $false; try { $first = $script:Mutex.WaitOne(0) } catch [Threading.AbandonedMutexException] { $first = $true }
if (-not $first -and -not $SelfTest) { if (-not $Autostart) { [void]$script:ShowEvt.Set() }; exit 0 }
$w = New-Object System.Windows.Window
# v1.7.2 (crash in Power & Fan - WER: PSInvalidCast on the UI thread): an error in an
# event handler or timer no longer ends the Dashboard; it is written with the script stack to %LOCALAPPDATA%\PSWloader\dashboard-errors.log
$script:ErrLog = Join-Path $env:LOCALAPPDATA 'PSWloader\dashboard-errors.log'
$w.Dispatcher.add_UnhandledException({ param($s, $e)
  try {
    $ex = $e.Exception; $er = $null; $x = $ex
    while ($x -and -not $er) { if ($x.PSObject.Properties['ErrorRecord'] -and $x.ErrorRecord) { $er = $x.ErrorRecord }; $x = $x.InnerException }
    $txt = '{0:yyyy-MM-dd HH:mm:ss} page={1} {2}' -f (Get-Date), $(foreach ($pn in 'Overview', 'Power', 'Health', 'Tools', 'Updates', 'Support') { if ($u["Page$pn"].Visibility -eq 'Visible') { $pn } }), $ex.ToString()
    if ($er) { $txt += "`r`n  at: " + $er.ScriptStackTrace + "`r`n  " + ($er.InvocationInfo.PositionMessage -replace "`n", "`n  ") }
    New-Item -ItemType Directory -Force (Split-Path $script:ErrLog) | Out-Null
    if ((Test-Path $script:ErrLog) -and (Get-Item $script:ErrLog).Length -gt 1MB) { Remove-Item $script:ErrLog -Force }
    Add-Content -LiteralPath $script:ErrLog -Value $txt -Encoding UTF8
  } catch { }
  $e.Handled = $true })
$w.Title = 'PSWloader Dashboard'; $w.Content = $root; $w.SizeToContent = 'WidthAndHeight'; $w.ResizeMode = 'CanMinimize'; $w.WindowStartupLocation = 'CenterScreen'
# on a small desktop (a TV at 720p, or 4K at 300 % scaling = 1280 x 720) the whole window is scaled down to fit above the taskbar
function Update-WindowScale {
  $wa = [System.Windows.SystemParameters]::WorkArea; $fit = [Math]::Min(1.0, [Math]::Min(($wa.Width - 16) / 1100, ($wa.Height - 16) / 720))
  $root.LayoutTransform = if ($fit -lt 1 -and $fit -gt 0.3) { New-Object System.Windows.Media.ScaleTransform($fit, $fit) } else { $null }
}
Update-WindowScale
$ico = "$Data\icons\psw-dashboard.ico"; if (Test-Path $ico) { try { $w.Icon = [System.Windows.Media.Imaging.BitmapFrame]::Create([Uri]$ico) } catch { } }
# v1.8.5 (a monitor that was off at the restart gets Full HD instead of its native resolution):
# the resolution is set when the console starts. ps5pwr 1.26 marks a display that was not there at the start
# (Parameters\HotplugLastEdidSame = 0, its EDID in HotplugLastEdid); when its native mode differs from the current one,
# the Dashboard offers a restart - once per display.
$script:DispAsked = ''; $script:DispSeen = ''; $script:DispSince = [datetime]::MinValue
function Get-DisplayHint {
  try {
    $p = Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\ps5pwr\Parameters' -ErrorAction Stop
    if ($null -eq $p.HotplugLastEdidSame -or [int]$p.HotplugLastEdidSame -ne 0) { return $null }
    $e = [byte[]]$p.HotplugLastEdid; if (-not $e -or $e.Length -lt 128 -or ($e[54] -bor $e[55]) -eq 0) { return $null }
    $wN = [int]$e[56] -bor (([int]$e[58] -band 0xF0) -shl 4); $hN = [int]$e[59] -bor (([int]$e[61] -band 0xF0) -shl 4)
    $name = ''; foreach ($o in 72, 90, 108) { if ($e[$o] -eq 0 -and $e[$o + 1] -eq 0 -and $e[$o + 3] -eq 0xFC) { $name = (-join ($e[($o + 5)..($o + 17)] | ForEach-Object { [char]$_ })).Trim() } }
    $vc = Get-CimInstance Win32_VideoController -ErrorAction Stop | Where-Object { $_.CurrentHorizontalResolution } | Select-Object -First 1
    if (-not $vc -or ([int]$vc.CurrentHorizontalResolution -eq $wN -and [int]$vc.CurrentVerticalResolution -eq $hN)) { return $null }
    [pscustomobject]@{ Id = (($e[8..17] | ForEach-Object { $_.ToString('x2') }) -join ''); W = $wN; H = $hN; Name = $name
                       CurW = [int]$vc.CurrentHorizontalResolution; CurH = [int]$vc.CurrentVerticalResolution }
  } catch { $null } }
$script:DispTimer = New-Object System.Windows.Threading.DispatcherTimer; $script:DispTimer.Interval = [TimeSpan]::FromSeconds(10)
$script:DispTimer.Add_Tick({
  if ($script:PswMoving) { return }
  $h = Get-DisplayHint
  if (-not $h) { $script:DispSeen = ''; return }
  # v1.8.6: GPU driver 0.7.216.1232 switches to the new display's mode by itself (no restart) - ask only when the
  # difference is still there after 60 s (the automatic switch failed or the mode is not supported)
  if ($script:DispSeen -ne $h.Id) { $script:DispSeen = $h.Id; $script:DispSince = Get-Date; return }
  if (((Get-Date) - $script:DispSince).TotalSeconds -lt 60 -or $script:DispAsked -eq $h.Id) { return }
  $script:DispAsked = $h.Id
  $mon = if ($h.Name) { $h.Name } else { 'A display' }
  $text = "$mon was connected after the console started, so Windows is running at $($h.CurW) x $($h.CurH). PSWloader sets the resolution when the console starts - restart now to use $($h.W) x $($h.H)?"
  if (-not $w.IsVisible -or $w.WindowState -eq 'Minimized') { Show-Dash 'Overview' }
  if (Ask 'New display detected' $text 'Restart now') { Start-Process shutdown.exe -ArgumentList '/r /t 0' -WindowStyle Hidden } })
$script:DispTimer.Start()
$script:LiveTimer = New-Object System.Windows.Threading.DispatcherTimer; $script:LiveTimer.Interval = [TimeSpan]::FromSeconds(1)
$script:LiveTimer.Add_Tick({ if ($script:PswMoving) { return }; if ($u.PageOverview.Visibility -eq 'Visible' -and $w.WindowState -ne 'Minimized') { Update-Live } else { $null = Update-Live } })   # v1.7.2: no redraw while dragging (it stuttered)
# the window comes first; three background runspaces read the data (info, performance counters, number of cores) and a
# timer puts each result on the pages when it is there
$u.HealthSub.Text = 'Reading ...'; $u.StatusHead.Text = 'Reading ...'; $u.SideState.Text = 'Reading ...'
$script:Bg = @{}; $script:LastChecksTicks = [int64]0; $script:DynPending = $false
function Start-Bg([string]$Name, [string]$Script, [object[]]$BgArgs = @()) {
  if ($script:Bg.ContainsKey($Name)) { return }
  $ps = [powershell]::Create(); [void]$ps.AddScript($Script); foreach ($a in $BgArgs) { [void]$ps.AddArgument($a) }
  $script:Bg[$Name] = @{ Ps = $ps; Handle = $ps.BeginInvoke() }
  if (-not $script:BgTimer.IsEnabled) { $script:BgTimer.Start() } }
function Start-DynRefresh {
  if (-not $script:Info -or $script:Bg.ContainsKey('dyn')) { return }
  $script:DynCount++; $live = (($script:DynCount % 6) -eq 1)   # v1.6: live checks every 6th refresh (30 s), the first one at once
  Start-Bg 'dyn' $DynScript @($ChecksFile, $script:LastChecksTicks, $live) }
$script:DynCount = 0; $script:LiveChecks = @(); $script:LiveTime = $null
$script:DynTimer = New-Object System.Windows.Threading.DispatcherTimer; $script:DynTimer.Interval = [TimeSpan]::FromSeconds(5)
$script:DynTimer.Add_Tick({
  if ($script:Info) { Start-DynRefresh } })   # v1.6: also hidden/minimized - the live checks run in the background
$script:BgTimer = New-Object System.Windows.Threading.DispatcherTimer; $script:BgTimer.Interval = [TimeSpan]::FromMilliseconds(120)
$script:BgTimer.Add_Tick({
  if ($script:PswMoving) { return }   # v1.7.2: results are put on the pages after the drag
  foreach ($n in @($script:Bg.Keys)) {
    $b = $script:Bg[$n]; if (-not $b.Handle.IsCompleted) { continue }
    $res = $null; try { $res = @($b.Ps.EndInvoke($b.Handle))[0] } catch { }; $b.Ps.Dispose(); $script:Bg.Remove($n)
    if ($n -eq 'info') {
      $script:Info = if ($res) { $res } else { Get-Info }
      if ($script:Cores) { $script:Info.Cores = $script:Cores }
      $cf0 = Get-Item -LiteralPath $ChecksFile -ErrorAction SilentlyContinue
      if ($cf0) { $script:LastChecksTicks = $cf0.LastWriteTimeUtc.Ticks }
      Show-Info
      # a fresh check in the background when the last one is older than an hour
      if (-not $cf0 -or $cf0.LastWriteTime -lt (Get-Date).AddHours(-1)) { Start-Check }
    } elseif ($n -eq 'counters') { $script:Pc = if ($res) { $res } else { New-Counters } }
    elseif ($n -eq 'cores') { $script:Cores = [int]$res; if ($script:Info -and $script:Cores) { $script:Info.Cores = $script:Cores; if ($script:CpuSpec) { $script:CpuSpec.Tag.Text = "$($script:Info.Cpu), $($script:Cores) cores, $($script:Info.Threads) threads" } } }
    elseif ($n -eq 'dyn' -and $res -and $script:Info) {
      # v1.4: apply live hardware updates (Display/Monitor, Network, GPU, Storage, Health) without rebuilding the whole page
      if ($res.Display) {
        $script:Info.Display = $res.Display; $script:Info.Monitor = $res.Monitor
        if ($script:DispSpec) { $script:DispSpec.Tag.Text = ((@($res.Display, $res.Monitor) | Where-Object { $_ }) -join ', ') }
      }
      if ($res.Gpu) { $script:Info.Gpu = $res.Gpu; if ($script:GpuSpec) { $script:GpuSpec.Tag.Text = $res.Gpu } }
      if ($res.GpuDriver) {
        $script:Info.GpuDriver = $res.GpuDriver
        if ($script:GpuDrvSpec) { $script:GpuDrvSpec.Tag.Text = ((@("$($res.GpuDriver)", $(if ($script:Info.Vram) { "$(Size $script:Info.Vram) video memory" })) | Where-Object { $_ }) -join ', ') }
      }
      if ($res.Net) {
        $netChanged = ($res.Net -ne $script:Info.Net)
        $script:Info.Net = $res.Net
        if ($netChanged) { Start-Bg 'counters' $CounterScript }
      }
      if ($res.Disks) { $script:Info.Disks = $res.Disks; Fill-Disks $res.Disks }
      if ($res.Checks) { $script:Info.Checks = $res.Checks; $script:LastChecksTicks = [int64]$res.ChecksTicks; Fill-Disks $script:Info.Disks }
      if ($res.Live) { $tc = Get-LiveTempCheck; $script:LiveChecks = @(@($res.Live) + @($tc | Where-Object { $_ })); $script:LiveTime = Get-Date }
      if ($res.Checks -or $res.Live) { Fill-Health $script:Info }
    }
  }
  if ($script:Info -and $script:Pc -and -not $script:LiveTimer.IsEnabled) { Update-Live; $script:LiveTimer.Start(); $script:DynTimer.Start() }
  if (-not $script:Bg.Count) { $script:BgTimer.Stop() }
})
# Instant OS notifications for display/resolution changes and network connect/disconnect/IP changes
$script:OnDispChange = [EventHandler]{
  try { $w.Dispatcher.BeginInvoke([Action]{ Update-WindowScale; Start-DynRefresh }) | Out-Null } catch { } }
$script:OnNetAddr = [System.Net.NetworkInformation.NetworkAddressChangedEventHandler]{
  try { $w.Dispatcher.BeginInvoke([Action]{ Start-DynRefresh }) | Out-Null } catch { } }
$script:OnNetAvail = [System.Net.NetworkInformation.NetworkAvailabilityChangedEventHandler]{
  try { $w.Dispatcher.BeginInvoke([Action]{ Start-DynRefresh }) | Out-Null } catch { } }
try { [Microsoft.Win32.SystemEvents]::add_DisplaySettingsChanged($script:OnDispChange) } catch { }
try { [System.Net.NetworkInformation.NetworkChange]::add_NetworkAddressChanged($script:OnNetAddr) } catch { }
try { [System.Net.NetworkInformation.NetworkChange]::add_NetworkAvailabilityChanged($script:OnNetAvail) } catch { }
$w.Add_ContentRendered({ $script:TWin = [int]((Get-Date) - $script:T0).TotalMilliseconds })
# v1.7 (black window, "Reading ..." for ever): the data is read at once - before, it started on ContentRendered,
# which never comes for the window hidden at sign-in (minimised, shown, hidden), so a later open showed an unpainted window.
# Weights of the real steps: cores 10, counters 15, the 8 info steps 60, pages filled + first live values 15.
$script:LoadProg = [hashtable]::Synchronized(@{ Info = 0; Text = 'Starting' }); $script:LoadShown = 0.0; $script:LoadDone = $false
function Get-LoadTarget {
  $p = 0.0; if ($script:Cores) { $p += 10 }; if ($script:Pc) { $p += 15 }
  $p += 60 * [Math]::Min(8, [int]$script:LoadProg.Info) / 8
  if ($script:Info -and $script:LiveTimer.IsEnabled) { $p += 15 }
  [Math]::Min(100, $p) }
# Normal priority: at Background the timer starved behind the pulse animations (software rendering) and stopped at 98 %
$script:LoadTimer = New-Object System.Windows.Threading.DispatcherTimer([System.Windows.Threading.DispatcherPriority]::Normal); $script:LoadTimer.Interval = [TimeSpan]::FromMilliseconds(30)
$script:LoadLast = Get-Date
$script:LoadTimer.Add_Tick({
  $target = Get-LoadTarget; $now = Get-Date; $dt = [Math]::Min(0.5, ($now - $script:LoadLast).TotalSeconds); $script:LoadLast = $now
  if ($target -gt $script:LoadShown) {   # eases towards the real value by elapsed time (about 0.25 s), never ahead of it
    $script:LoadShown = [Math]::Min($target, $script:LoadShown + [Math]::Max(12 * $dt, ($target - $script:LoadShown) * [Math]::Min(1, $dt / 0.25))) }
  $u.LoadBar.Width = 420 * $script:LoadShown / 100; $u.LoadPct.Text = '{0:0} %' -f $script:LoadShown
  $u.LoadStep.Text = if ($target -ge 100) { 'Ready' } elseif ([int]$script:LoadProg.Info -ge 8) { 'Reading live values' } else { [string]$script:LoadProg.Text }
  if ($script:LoadShown -ge 99.5 -and -not $script:LoadDone) {
    $script:LoadDone = $true; $script:LoadTimer.Stop()
    $fade = New-Object System.Windows.Media.Animation.DoubleAnimation(1, 0, [TimeSpan]::FromMilliseconds(280))
    $fade.Add_Completed({ $u.LoadOverlay.Visibility = 'Collapsed' })
    $u.LoadOverlay.BeginAnimation([System.Windows.UIElement]::OpacityProperty, $fade) } })
Start-Bg 'info' $InfoScript @($Data, $ChecksFile, $script:LoadProg); Start-Bg 'counters' $CounterScript
Start-Bg 'cores' '(Get-CimInstance Win32_Processor | Measure-Object NumberOfCores -Sum).Sum'
$script:BgTimer.Start(); $script:LoadTimer.Start()
# v1.6: closing the window keeps the Dashboard running in the notification area (live checks and
# notifications go on); Exit in the tray menu ends it
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$script:ReallyExit = $false
function Show-Dash([string]$PageName = '') {
  $w.Show(); if ($w.WindowState -eq 'Minimized') { $w.WindowState = 'Normal' }; [void]$w.Activate(); $w.Topmost = $true; $w.Topmost = $false
  if ($PageName) { Show-Page $PageName } }
function Exit-Dash { $script:ReallyExit = $true; $w.Close() }
if (-not $SelfTest) {
  # Windows only shows notifications of a registered app id: the Dashboard runs as 'PSWloader.Windows' (own taskbar entry),
  # so that id gets a name and an icon here (per user, no admin rights) - without it the notifications were dropped silently
  try { $ak = 'HKCU:\Software\Classes\AppUserModelId\PSWloader.Windows'; if (-not (Test-Path $ak)) { New-Item -Path $ak -Force | Out-Null }
        Set-ItemProperty -Path $ak -Name DisplayName -Value 'PSWloader' -Type String
        if (Test-Path "$Data\icons\psw-dashboard.ico") { Set-ItemProperty -Path $ak -Name IconUri -Value "$Data\icons\psw-dashboard.ico" -Type String } } catch { }
  $script:Tray = New-Object System.Windows.Forms.NotifyIcon
  $ti = "$Data\icons\psw-dashboard.ico"; $script:Tray.Icon = if (Test-Path $ti) { New-Object System.Drawing.Icon($ti) } else { [System.Drawing.SystemIcons]::Information }
  $script:Tray.Text = 'PSWloader Dashboard'
  $cm = New-Object System.Windows.Forms.ContextMenuStrip
  [void]$cm.Items.Add('Open Dashboard', $null, [EventHandler]{ Show-Dash })
  [void]$cm.Items.Add('Health', $null, [EventHandler]{ Show-Dash 'Health' })
  [void]$cm.Items.Add('-')
  [void]$cm.Items.Add('Exit', $null, [EventHandler]{ Exit-Dash })
  $script:Tray.ContextMenuStrip = $cm
  $script:Tray.Add_MouseClick([System.Windows.Forms.MouseEventHandler]{ param($s, $e) if ($e.Button -eq 'Left') { Show-Dash } })
  $script:Tray.Add_BalloonTipClicked([EventHandler]{ Show-Dash 'Health' })
  $script:Tray.Visible = $true
}
$script:ShowTimer = New-Object System.Windows.Threading.DispatcherTimer; $script:ShowTimer.Interval = [TimeSpan]::FromMilliseconds(500)
$script:ShowTimer.Add_Tick({ if ($script:ShowEvt.WaitOne(0)) { Show-Dash } }); $script:ShowTimer.Start()
$w.Add_Closing({ param($s, $e)
  if (-not $script:ReallyExit -and -not $SelfTest) {
    $e.Cancel = $true; $w.Hide()
    $k = 'HKCU:\Software\PSWloader'
    if (-not (Get-ItemProperty -Path $k -Name DashboardTrayHint -ErrorAction SilentlyContinue)) {
      $script:Tray.ShowBalloonTip(6000, 'PSWloader keeps running', 'The Dashboard checks PSWloader in the background and tells you about problems. Open or exit it here.', 'Info')
      try { if (-not (Test-Path $k)) { New-Item -Path $k -Force | Out-Null }; Set-ItemProperty -Path $k -Name DashboardTrayHint -Value 1 -Type DWord } catch { } } } })
$w.Add_Closed({
  $script:LiveTimer.Stop(); $script:DynTimer.Stop(); $script:BgTimer.Stop(); $script:ShowTimer.Stop()
  if ($script:Tray) { $script:Tray.Visible = $false; $script:Tray.Dispose() }
  $w.Dispatcher.InvokeShutdown()
  try { [Microsoft.Win32.SystemEvents]::remove_DisplaySettingsChanged($script:OnDispChange) } catch { }
  try { [System.Net.NetworkInformation.NetworkChange]::remove_NetworkAddressChanged($script:OnNetAddr) } catch { }
  try { [System.Net.NetworkInformation.NetworkChange]::remove_NetworkAvailabilityChanged($script:OnNetAvail) } catch { } })
Set-PswDarkTitle $w
if ($SelfTest) {
  $script:TestTimer = New-Object System.Windows.Threading.DispatcherTimer; $script:TestTimer.Interval = [TimeSpan]::FromSeconds(8)
  $script:TestTimer.Add_Tick({ $script:TestTimer.Stop(); $c = $w.Content
    $bmp = [System.Windows.Media.Imaging.RenderTargetBitmap]::new([int]($c.ActualWidth * 2), [int]($c.ActualHeight * 2), 192, 192, [System.Windows.Media.PixelFormats]::Pbgra32)
    $bmp.Render($c); $enc = New-Object System.Windows.Media.Imaging.PngBitmapEncoder; $enc.Frames.Add([System.Windows.Media.Imaging.BitmapFrame]::Create($bmp))
    $fs = [IO.File]::Create($SelfTest); $enc.Save($fs); $fs.Close()
    "window after $($script:TWin) ms, data after $($script:TData) ms, cores $($script:Info.Cores), counters $([bool]$script:Pc), disks $(@($script:Info.Disks).Count), net $($script:Info.Net)" | Set-Content "$SelfTest.txt"
    $w.Close() })
  $script:TestTimer.Start()
}
# v1.6: own message loop instead of ShowDialog - the window can be hidden (tray) without ending the Dashboard
if ($Autostart -and -not $SelfTest) {   # at sign-in: the window opens in front (Set-PswDarkTitle brings it to the foreground)
  $w.Show()   # v1.7.3: at sign-in the Dashboard starts in front; closing keeps it in the tray
} else { $w.Show() }
[System.Windows.Threading.Dispatcher]::Run()
