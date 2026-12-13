# A3-13: полёт вперёд с инъекцией клавиш и серией кадров для оценки motion blur.
# Клавиши: Space = arm, Up = газ, W = тангаж вперёд. Инъекция через PostMessage
# (SDL читает состояние клавиатуры из оконных сообщений).
param(
    [string]$Exe = "build\ace.exe",
    [string]$OutDir = "agents\verification\A3-13_before",
    [int]$WarmupSec = 2,
    [int]$ThrottleMs = 1200,
    [int]$Frames = 18,
    [int]$IntervalMs = 120
)

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class WinFly {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint mapType);
}
"@

function Send-Key([IntPtr]$hwnd, [int]$vk, [bool]$down) {
    $scan = [WinFly]::MapVirtualKey([uint32]$vk, 0)
    $extended = ($vk -eq 0x25 -or $vk -eq 0x26 -or $vk -eq 0x27 -or $vk -eq 0x28)
    $l = ($scan -shl 16)
    if ($extended) { $l = $l -bor (1 -shl 24) }
    if ($down) { $l = $l -bor 1 } else { $l = $l -bor 1 -bor (1 -shl 30) -bor (1 -shl 31) }
    $msg = if ($down) { 0x0100 } else { 0x0101 }
    [void][WinFly]::PostMessage($hwnd, $msg, [IntPtr]$vk, [IntPtr]$l)
}

if (-not (Test-Path $OutDir)) { New-Item -ItemType Directory -Force -Path $OutDir | Out-Null }

$proc = Start-Process -FilePath (Resolve-Path $Exe) -PassThru `
    -RedirectStandardOutput (Join-Path $OutDir 'stdout.txt') `
    -RedirectStandardError (Join-Path $OutDir 'stderr.txt')
Start-Sleep -Seconds $WarmupSec
$proc.Refresh()
$hwnd = $proc.MainWindowHandle
if ($hwnd -eq [IntPtr]::Zero) { Stop-Process -Id $proc.Id -Force; throw "window not found" }
[void][WinFly]::SetForegroundWindow($hwnd)
Start-Sleep -Milliseconds 300

$rect = New-Object WinFly+RECT
[void][WinFly]::GetWindowRect($hwnd, [ref]$rect)
$w = $rect.Right - $rect.Left; $h = $rect.Bottom - $rect.Top
$bmp = New-Object System.Drawing.Bitmap($w, $h)
$g = [System.Drawing.Graphics]::FromImage($bmp)

# статический кадр до полёта (базовая резкость/яркость)
$g.CopyFromScreen($rect.Left, $rect.Top, 0, 0, (New-Object System.Drawing.Size($w, $h)))
$bmp.Save((Join-Path (Get-Location) "$OutDir\static_00.png"), [System.Drawing.Imaging.ImageFormat]::Png)

# arm
Send-Key $hwnd 0x20 $true; Start-Sleep -Milliseconds 120; Send-Key $hwnd 0x20 $false
Start-Sleep -Milliseconds 400
# газ вверх
Send-Key $hwnd 0x26 $true
Start-Sleep -Milliseconds $ThrottleMs
# тангаж вперёд и захват серии
Send-Key $hwnd 0x57 $true

$rows = @()
for ($i = 0; $i -lt $Frames; $i++) {
    $g.CopyFromScreen($rect.Left, $rect.Top, 0, 0, (New-Object System.Drawing.Size($w, $h)))
    $sum = 0.0; $n = 0; $grad = 0.0; $gn = 0
    for ($y = 60; $y -lt [Math]::Min(660, $h-40); $y += 8) {
        for ($x = 100; $x -lt [Math]::Min(1180, $w-20); $x += 8) {
            $p = $bmp.GetPixel($x, $y)
            $l = ($p.R + $p.G + $p.B) / 3.0
            $sum += $l; $n++
            $px = $bmp.GetPixel($x + 2, $y); $py = $bmp.GetPixel($x, $y + 2)
            $lx = ($px.R + $px.G + $px.B) / 3.0; $ly = ($py.R + $py.G + $py.B) / 3.0
            $grad += [Math]::Abs($l - $lx) + [Math]::Abs($l - $ly); $gn++
        }
    }
    $rows += [pscustomobject]@{
        i = $i
        meanLuma = [Math]::Round($sum / $n, 2)
        sharpness = [Math]::Round($grad / $gn, 3)
    }
    $bmp.Save((Join-Path (Get-Location) ("$OutDir\flight_{0:D2}.jpg" -f $i)), [System.Drawing.Imaging.ImageFormat]::Jpeg)
    Start-Sleep -Milliseconds $IntervalMs
}

Send-Key $hwnd 0x57 $false
Send-Key $hwnd 0x26 $false
Start-Sleep -Milliseconds 200
$g.Dispose(); $bmp.Dispose()
Stop-Process -Id $proc.Id -Force

$rows | Format-Table -AutoSize | Out-String -Width 120 | Write-Output
$rows | Export-Csv -NoTypeInformation -Path (Join-Path $OutDir "stats.csv") -Encoding UTF8
"meanLuma: min={0:N2} max={1:N2}; sharpness: min={2:N3} max={3:N3}" -f `
    ($rows | Measure-Object meanLuma -Minimum).Minimum, ($rows | Measure-Object meanLuma -Maximum).Maximum, `
    ($rows | Measure-Object sharpness -Minimum).Minimum, ($rows | Measure-Object sharpness -Maximum).Maximum
