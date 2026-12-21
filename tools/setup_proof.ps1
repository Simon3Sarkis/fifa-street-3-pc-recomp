# The installer proof (NOTES 34): install from the ISO into work\<Name>, check the result and the
# shortcuts, start the installed copy as a player would (no window first, title, fullscreen), then fake a
# driver change (gpu.txt) and play a scripted match: the update window first, then 0 pipeline builds.
# Shortcuts go to work\<Name>_shortcuts (setup_shortcut_folder), never the real desktop or Start menu.
# Usage: & .\tools\setup_proof.ps1 -Source work\bin\setup_src -Iso <disc image> [-Name inst1]
param([Parameter(Mandatory = $true)][string]$Source, [Parameter(Mandatory = $true)][string]$Iso,
      [string]$Name = 'inst1')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$src = (Resolve-Path $Source).Path
$inst = Join-Path $root "work\$Name"
$lnks = Join-Path $root "work\${Name}_shortcuts"
$snaps = Join-Path $root "work\snaps\$Name"
if (Test-Path $inst) { throw "$inst exists; pick another -Name" }
New-Item -ItemType Directory -Force $lnks, $snaps | Out-Null

Add-Type @'
using System; using System.Runtime.InteropServices;
public static class W {
  [StructLayout(LayoutKind.Sequential)] public struct R { public int L, T, Rt, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr h, int i);
  [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
}
'@

# 1. Install (the window fills itself in, presses Install and closes at the end).
$t0 = Get-Date
$p = Start-Process (Join-Path $src 'fifastreet3.exe') -WorkingDirectory $src -PassThru -ArgumentList @(
  "`"--setup_test_choices=$Iso|$inst`"", "`"--setup_test_snap_dir=$snaps\setup`"",
  "`"--setup_shortcut_folder=$lnks`"")
if (-not $p.WaitForExit(900000)) { Stop-Process -Id $p.Id -Force; throw 'install timed out' }
"1. install: exit $($p.ExitCode) in $([int]((Get-Date) - $t0).TotalSeconds) s"
foreach ($f in 'fifastreet3.exe', 'portable.txt', 'setup.txt', 'gpu.txt', 'fifastreet3.ico', 'game\default.xex',
               'VERSION', 'fonts\Anton-Regular.ttf') {
  $path = Join-Path $inst $f
  "   {0,-45} {1}" -f $f, $(if (Test-Path $path) { (Get-Item $path).Length } else { 'MISSING' })
}
"   gpu.txt: $(Get-Content (Join-Path $inst 'gpu.txt'))"
"   game files: $((Get-ChildItem (Join-Path $inst 'game') -Recurse -File).Count), " +
  "$([math]::Round(((Get-ChildItem (Join-Path $inst 'game') -Recurse -File | Measure-Object Length -Sum).Sum) / 1GB, 2)) GB"
$shell = New-Object -ComObject WScript.Shell
Get-ChildItem $lnks -Recurse -Filter *.lnk | ForEach-Object {
  $l = $shell.CreateShortcut($_.FullName)
  "   shortcut $($_.Directory.Name)\$($_.Name): target $($l.TargetPath), icon $($l.IconLocation), folder $($l.WorkingDirectory)"
}

# 2. A later start, as from the shortcut: no window first, straight into the game.
$exe = Join-Path $inst 'fifastreet3.exe'
$p = Start-Process $exe -WorkingDirectory $inst -PassThru
Start-Sleep -Seconds 25
$p.Refresh()
$r = New-Object W+R; [void][W]::GetWindowRect($p.MainWindowHandle, [ref]$r)
$style = [W]::GetWindowLong($p.MainWindowHandle, -16)
"2. later start (pid $($p.Id)): title '$($p.MainWindowTitle)', window $($r.L),$($r.T) $($r.Rt - $r.L)x$($r.B - $r.T), " +
  "screen $([W]::GetSystemMetrics(0))x$([W]::GetSystemMetrics(1)), caption $(if ($style -band 0x00C00000) { 'yes' } else { 'no' })"
Stop-Process -Id $p.Id -Force
Start-Sleep -Seconds 3

# 3. A faked driver change: the update window, then a scripted match with every first-use build logged.
$gpu = Join-Path $inst 'gpu.txt'
$real = Get-Content $gpu
($real -replace 'driver [0-9A-Fa-fx.]+', 'driver 00000001') | Set-Content $gpu -Encoding ascii
"3. gpu.txt faked: $(Get-Content $gpu)"
$script = Join-Path $root 'tests\input\play_now.txt'
$t0 = Get-Date
$p = Start-Process $exe -WorkingDirectory $inst -PassThru -ArgumentList @(
  "`"--input_script=$script`"", "`"--input_script_snap_dir=$snaps\play`"", "`"--setup_test_snap_dir=$snaps\update`"",
  '--log_first_use_pipelines=true', '--log_hitch_ms=34')
if (-not $p.WaitForExit(400000)) { Stop-Process -Id $p.Id -Force; '   timed out' }
"   exit $($p.ExitCode) in $([int]((Get-Date) - $t0).TotalSeconds) s; gpu.txt now: $(Get-Content $gpu)"
"   gpu.txt back to the real line: $(if ((Get-Content $gpu) -eq $real) { 'yes' } else { 'no' })"
$log = Get-ChildItem (Join-Path $inst 'logs') -Filter *.log | Sort-Object LastWriteTime | Select-Object -Last 1
Copy-Item $log.FullName (Join-Path $root "work\runs\$Name.play.log") -Force
"   log work\runs\$Name.play.log: first-use builds $((Select-String -Path $log.FullName -Pattern '\[first use\]').Count), " +
  "hitch lines $((Select-String -Path $log.FullName -Pattern 'hitch').Count)"
Select-String -Path $log.FullName -Pattern 'Setup:|build_shaders|\[first use\]|input_script: t=.*quit' |
  ForEach-Object { '   ' + $_.Line.Substring([Math]::Min(26, $_.Line.Length)) }
Get-ChildItem $snaps -Recurse -Filter *.bmp | ForEach-Object {
  python -c "import sys;from PIL import Image;Image.open(sys.argv[1]).save(sys.argv[1][:-4]+'.png')" $_.FullName
  Remove-Item $_.FullName
}
Get-ChildItem $snaps -Recurse -File | ForEach-Object { "   snap $($_.FullName.Substring($snaps.Length + 1))" }
