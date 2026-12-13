# A3-15: проверка near-plane у земли. Запускает ace.exe, ждёт падения дрона
# на землю, наклоняет камеру вниз (S) и сохраняет скриншоты окна.
param(
    [string]$Exe = "build\ace.exe",
    [string]$OutPrefix = "agents\verification\A3-15_before",
    [int]$WarmupSec = 4,
    [int]$PitchMs = 1200
)

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class WinCam {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint mapType);
}
"@
function Send-Key([IntPtr]$hwnd, [int]$vk, [bool]$down) {
    $scan = [WinCam]::MapVirtualKey([uint32]$vk, 0)
    $extended = ($vk -ge 0x25 -and $vk -le 0x28)
    $l = ($scan -shl 16)
    if ($extended) { $l = $l -bor (1 -shl 24) }
    if ($down) { $l = $l -bor 1 } else { $l = $l -bor 1 -bor (1 -shl 30) -bor (1 -shl 31) }
    [void][WinCam]::PostMessage($hwnd, $(if ($down) { 0x0100 } else { 0x0101 }), [IntPtr]$vk, [IntPtr]$l)
}
function Capture-Window([IntPtr]$hwnd, [string]$path) {
    $r = New-Object WinCam+RECT
    [void][WinCam]::GetWindowRect($hwnd, [ref]$r)
    $w = $r.Right - $r.Left; $h = $r.Bottom - $r.Top
    $bmp = New-Object System.Drawing.Bitmap($w, $h)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size($w, $h)))
    $g.Dispose()
    $bmp.Save((Join-Path (Get-Location) $path), [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
}

$err = Join-Path (Get-Location) "agents\verification\A3-15_stderr.txt"
$p = Start-Process -FilePath (Resolve-Path $Exe) -PassThru -RedirectStandardError $err -RedirectStandardOutput (Join-Path (Get-Location) "agents\verification\A3-15_stdout.txt")
Start-Sleep -Seconds $WarmupSec
$p.Refresh()
$h = $p.MainWindowHandle
[void][WinCam]::SetForegroundWindow($h)
Start-Sleep -Milliseconds 300

Capture-Window $h "$($OutPrefix)_level.png"
# наклон вниз (S = pitch forward/down в Mode 2)
Send-Key $h 0x53 $true
Start-Sleep -Milliseconds $PitchMs
Capture-Window $h "$($OutPrefix)_pitch.png"
Send-Key $h 0x53 $false
Start-Sleep -Milliseconds 300
Capture-Window $h "$($OutPrefix)_release.png"

Stop-Process -Id $p.Id -Force
"saved $($OutPrefix)_{level,pitch,release}.png"
