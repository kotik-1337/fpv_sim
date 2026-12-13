# A3-11: запись окна ace.exe в lossless-видео (gdigrab) для анализа мерцания.
param(
    [string]$Exe = "build\ace.exe",
    [string]$Out = "agents\verification\A3-11_record.mkv",
    [int]$WarmupSec = 3,
    [int]$Seconds = 3,
    [int]$Fps = 60,
    [string]$Args = ""
)

Add-Type @"
using System;
using System.Runtime.InteropServices;
public class WinCapRec {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
}
"@

$outPath = Join-Path (Get-Location) $Out
$outDir = Split-Path -Parent $outPath
if (-not (Test-Path $outDir)) { New-Item -ItemType Directory -Force -Path $outDir | Out-Null }

$argsList = @()
if ($Args) { $argsList = $Args.Split(' ') }
if ($argsList.Count -gt 0) {
    $proc = Start-Process -FilePath (Resolve-Path $Exe) -ArgumentList $argsList -PassThru
} else {
    $proc = Start-Process -FilePath (Resolve-Path $Exe) -PassThru
}
Start-Sleep -Seconds $WarmupSec
$proc.Refresh()
$h = $proc.MainWindowHandle
if ($h -eq [IntPtr]::Zero) { Stop-Process -Id $proc.Id -Force; throw "window not found" }
[void][WinCapRec]::SetForegroundWindow($h)
Start-Sleep -Milliseconds 300
$r = New-Object WinCapRec+RECT
[void][WinCapRec]::GetWindowRect($h, [ref]$r)
$w = $r.Right - $r.Left; $hh = $r.Bottom - $r.Top
# чётные размеры для кодеков
$w = $w - ($w % 2); $hh = $hh - ($hh % 2)

& ffmpeg -hide_banner -loglevel error -y -f gdigrab -framerate $Fps -offset_x $r.Left -offset_y $r.Top -video_size "${w}x${hh}" -i desktop -t $Seconds -c:v ffv1 $outPath
$ff = $LASTEXITCODE
Stop-Process -Id $proc.Id -Force
"ffmpeg exit=$ff, window=($($r.Left),$($r.Top)) ${w}x${hh}, saved=$Out"
