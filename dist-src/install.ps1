# Install or remove dhnet in a Darkest Hour folder (Windows). Usually run through install.bat.
#   install.bat                                   asks for the game folder
#   install.bat "C:\GOG Games\Darkest Hour"       multiplayer fix
#   install.bat "C:\GOG Games\Darkest Hour" -Display 1366x768   also scale the picture
#   install.bat "C:\GOG Games\Darkest Hour" -Display off        remove the scaling
#   install.bat "C:\GOG Games\Darkest Hour" -Uninstall          remove everything
param([string]$Game, [string]$Display = "", [switch]$Uninstall)
$ErrorActionPreference = "Stop"
$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
$Supported = "7A1AE8BB802377B6C9EC808F420ACE58475D1816464390422CF97AD450A51EB4"
$Interactive = -not $Game
if (-not $Game) {
  foreach ($c in "C:\GOG Games\Darkest Hour", "C:\Program Files (x86)\GOG Galaxy\Games\Darkest Hour") { if (Test-Path "$c\Darkest Hour.exe") { $Game = $c; break } }
  $in = Read-Host "Darkest Hour folder [$Game]"; if ($in) { $Game = $in.Trim('"') }
}
$Exe = Join-Path $Game "Darkest Hour.exe"; $Cfg = Join-Path $Game "settings.cfg"; $Bak = "$Cfg.dhnet-bak"
if (-not (Test-Path $Exe)) { Write-Host "No 'Darkest Hour.exe' in $Game"; exit 1 }

function Set-Cfg($vals) {   # lines 4-7: resolution choice, width, height, display mode
  $lines = [IO.File]::ReadAllText($Cfg) -split "`r`n"
  for ($i = 0; $i -lt 4; $i++) { $lines[3 + $i] = $lines[3 + $i] -replace '^[^ #]*', $vals[$i] }
  [IO.File]::WriteAllText($Cfg, ($lines -join "`r`n"))
}
function Display-Off {
  Remove-Item -ErrorAction SilentlyContinue (Join-Path $Game "ddraw.dll"), (Join-Path $Game "ddraw.ini")
  if (Test-Path $Bak) {
    $old = ([IO.File]::ReadAllText($Bak) -split "`r`n")[3..6] | ForEach-Object { ($_ -split '[ #]')[0] }
    Set-Cfg $old; Remove-Item $Bak
  }
}

if ($Uninstall) {
  Remove-Item -ErrorAction SilentlyContinue (Join-Path $Game "dhnet.dll"), (Join-Path $Game "Darkest Hour.exe.manifest")
  Display-Off; Write-Host "Removed dhnet. dhnet.ini and dhnet.log were kept."; exit 0
}
if ($Interactive -and -not $Display) {
  Write-Host ""
  Write-Host "Bigger menus and text? The game renders smaller and the picture is scaled to your screen."
  Write-Host "  1 = 1366x768  (everything 1.4x larger, recommended for 1920x1080 screens)"
  Write-Host "  2 = 1600x900  (1.2x larger, more map visible)"
  Write-Host "  3 = keep the current display settings"
  Write-Host "  4 = remove the scaling, restore the old resolution"
  $Display = @{ "1" = "1366x768"; "2" = "1600x900"; "3" = ""; "4" = "off" }[(Read-Host "Choice [1]").Trim() -replace '^$', '1']
  if ($Display -eq $null) { Write-Host "Unknown choice."; exit 2 }
}
$hash = (Get-FileHash $Exe -Algorithm SHA256).Hash
if ($hash -ne $Supported) { Write-Host "This Darkest Hour.exe is not the tested GOG 1.05.2 build ($hash). Not installing."; exit 1 }
Copy-Item (Join-Path $Here "dhnet.dll"), (Join-Path $Here "Darkest Hour.exe.manifest") $Game -Force
if (-not (Test-Path (Join-Path $Game "dhnet.ini"))) { Copy-Item (Join-Path $Here "dhnet.ini") $Game }
# Windows caches the activation context per exe timestamp: touch the exe so the new manifest is read.
(Get-Item $Exe).LastWriteTime = Get-Date
Write-Host "Installed the multiplayer fix."

if ($Display -eq "off") { Display-Off; Write-Host "Display scaling removed, previous resolution restored." }
elseif ($Display -match '^(\d+)x(\d+)$') {
  if (-not (Test-Path $Bak)) { Copy-Item $Cfg $Bak }
  Copy-Item (Join-Path $Here "ddraw.dll") $Game -Force
  if (-not (Test-Path (Join-Path $Game "ddraw.ini"))) { Copy-Item (Join-Path $Here "ddraw.ini") $Game }
  Set-Cfg @("6", $Matches[1], $Matches[2], "0")
  Write-Host "Display: game renders at $Display, scaled to your screen (settings in ddraw.ini)."
}
elseif ($Display) { Write-Host "-Display needs WxH (e.g. 1366x768) or off"; exit 2 }
Write-Host "Start the game as usual."
