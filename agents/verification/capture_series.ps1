# A3-11: серия кадров окна native ace.exe для анализа мерцания.
# Захват через CopyFromScreen (PrintWindow для GL-окна отдаёт чёрный кадр).
# Сохраняет статистику по кадрам и крайние кадры (самый тёмный/светлый).
param(
    [string]$Exe = "build\ace.exe",
    [string]$OutDir = "agents\verification\A3-11_series",
    [int]$WarmupSec = 3,
    [int]$Frames = 30,
    [int]$IntervalMs = 100
)

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class WinCapSeries {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
}
"@

if (-not (Test-Path $OutDir)) { New-Item -ItemType Directory -Force -Path $OutDir | Out-Null }

$proc = Start-Process -FilePath (Resolve-Path $Exe) -PassThru
Start-Sleep -Seconds $WarmupSec
$proc.Refresh()
$hwnd = $proc.MainWindowHandle
if ($hwnd -eq [IntPtr]::Zero) { Stop-Process -Id $proc.Id -Force; throw "window not found" }
[void][WinCapSeries]::SetForegroundWindow($hwnd)
Start-Sleep -Milliseconds 300

$rect = New-Object WinCapSeries+RECT
[void][WinCapSeries]::GetWindowRect($hwnd, [ref]$rect)
$w = $rect.Right - $rect.Left
$h = $rect.Bottom - $rect.Top
$bmp = New-Object System.Drawing.Bitmap($w, $h)
$g = [System.Drawing.Graphics]::FromImage($bmp)

# области (относительно окна): клиент начинается ~8,31
$sceneX = 200; $sceneY = 60; $sceneW = [Math]::Min(900, $w-220); $sceneH = [Math]::Min(500, $h-100)
$hudX = 4; $hudY = 34; $hudW = [Math]::Min(330, $w-10); $hudH = [Math]::Min(150, $h-40)

$rows = @()
for ($i = 0; $i -lt $Frames; ++$i) {
    $g.CopyFromScreen($rect.Left, $rect.Top, 0, 0, (New-Object System.Drawing.Size($w, $h)))
    $sceneSum = 0.0; $sceneN = 0; $sceneMax = 0
    for ($y = $sceneY; $y -lt ($sceneY + $sceneH); $y += 8) {
        for ($x = $sceneX; $x -lt ($sceneX + $sceneW); $x += 8) {
            $p = $bmp.GetPixel($x, $y); $l = ($p.R + $p.G + $p.B) / 3.0
            $sceneSum += $l; $sceneN++
            if ($l -gt $sceneMax) { $sceneMax = $l }
        }
    }
    $hudSum = 0.0; $hudN = 0; $hudMax = 0
    for ($y = $hudY; $y -lt ($hudY + $hudH); $y += 2) {
        for ($x = $hudX; $x -lt ($hudX + $hudW); $x += 2) {
            $p = $bmp.GetPixel($x, $y); $l = ($p.R + $p.G + $p.B) / 3.0
            $hudSum += $l; $hudN++
            if ($l -gt $hudMax) { $hudMax = $l }
        }
    }
    $frame = $bmp.Clone()
    $rows += [pscustomobject]@{
        i = $i
        sceneMean = [Math]::Round($sceneSum / $sceneN, 2)
        sceneMax = $sceneMax
        hudMean = [Math]::Round($hudSum / $hudN, 2)
        hudMax = $hudMax
        bmp = $frame
    }
    Start-Sleep -Milliseconds $IntervalMs
}
$g.Dispose(); $bmp.Dispose()
Stop-Process -Id $proc.Id -Force

$csv = $rows | Select-Object i, sceneMean, sceneMax, hudMean, hudMax
$csv | Format-Table -AutoSize | Out-String -Width 200 | Write-Output
$csv | Export-Csv -NoTypeInformation -Path (Join-Path $OutDir "stats.csv") -Encoding UTF8

$minS = ($rows | Sort-Object sceneMean | Select-Object -First 1)
$maxS = ($rows | Sort-Object sceneMean | Select-Object -Last 1)
$minS.bmp.Save((Join-Path (Get-Location) "$OutDir\darkest_frame_$($minS.i).png"), [System.Drawing.Imaging.ImageFormat]::Png)
$maxS.bmp.Save((Join-Path (Get-Location) "$OutDir\brightest_frame_$($maxS.i).png"), [System.Drawing.Imaging.ImageFormat]::Png)
$rows | ForEach-Object { $_.bmp.Dispose() }
"sceneMean min=$($minS.sceneMean) (frame $($minS.i)), max=$($maxS.sceneMean) (frame $($maxS.i))"
