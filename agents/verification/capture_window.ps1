# A3-10/A3-23: захват окна native ace.exe для отчёта (до/после фикса).
# Использование: powershell -ExecutionPolicy Bypass -File agents/verification/capture_window.ps1 -Out agents/verification/A3-10_before.png
# A3-23: SetForegroundWindow сам по себе часто отклоняется Windows (окно остаётся
# за терминалом, и CopyFromScreen снимает чужую область / чёрный кадр). Трюк с
# имитацией Alt разрешает смену foreground; дополнительно окно поднимается topmost.
param(
    [string]$Exe = "build\ace.exe",
    [string]$Out = "agents\verification\A3-10_before.png",
    [int]$WaitSec = 4,
    [int]$RunMs = 1500,
    [string[]]$AppArgs = @(),
    [switch]$UseScreen
)

Add-Type -AssemblyName System.Drawing

Add-Type @"
using System;
using System.Runtime.InteropServices;
public class Win32Cap {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT lpRect);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint nFlags);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
}
"@

function Force-Foreground([IntPtr]$hWnd) {
    for ($try = 0; $try -lt 10; ++$try) {
        # HWND_TOPMOST = -1, SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW
        [void][Win32Cap]::SetWindowPos($hWnd, [IntPtr](-1), 0, 0, 0, 0, 0x43)
        [Win32Cap]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero)   # Alt down
        [void][Win32Cap]::SetForegroundWindow($hWnd)
        [Win32Cap]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)   # Alt up
        Start-Sleep -Milliseconds 250
        if ([Win32Cap]::GetForegroundWindow() -eq $hWnd) { return $true }
    }
    return $false
}

$outDir = Split-Path -Parent $Out
if ($outDir -and -not (Test-Path $outDir)) { New-Item -ItemType Directory -Force -Path $outDir | Out-Null }

if ($AppArgs -and $AppArgs.Count -gt 0) {
    $proc = Start-Process -FilePath (Resolve-Path $Exe) -ArgumentList $AppArgs -PassThru
} else {
    $proc = Start-Process -FilePath (Resolve-Path $Exe) -PassThru
}
Start-Sleep -Seconds $WaitSec
$proc.Refresh()
$hwnd = $proc.MainWindowHandle
if ($hwnd -eq [IntPtr]::Zero) { Stop-Process -Id $proc.Id -Force; throw "window not found" }

# Даём приложению поработать, чтобы проявилось наслоение HUD
Start-Sleep -Milliseconds $RunMs

$rect = New-Object Win32Cap+RECT
[void][Win32Cap]::GetWindowRect($hwnd, [ref]$rect)
$w = $rect.Right - $rect.Left
$h = $rect.Bottom - $rect.Top

$bmp = New-Object System.Drawing.Bitmap($w, $h)
$g = [System.Drawing.Graphics]::FromImage($bmp)
if ($UseScreen) {
    # Копия экранной области окна (то, что реально видит пользователь)
    if (-not (Force-Foreground $hwnd)) {
        Stop-Process -Id $proc.Id -Force
        throw "не удалось вывести окно на передний план"
    }
    Start-Sleep -Milliseconds 500
    $g.CopyFromScreen($rect.Left, $rect.Top, 0, 0, (New-Object System.Drawing.Size($w, $h)))
    $ok = "screen"
} else {
    $hdc = $g.GetHdc()
    # PW_RENDERFULLCONTENT = 2: захват через DWM (работает и для OpenGL-окон)
    $ok = [Win32Cap]::PrintWindow($hwnd, $hdc, 2)
    $g.ReleaseHdc($hdc)
}
$g.Dispose()

$bmp.Save((Join-Path (Get-Location) $Out), [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()

Stop-Process -Id $proc.Id -Force
Write-Output "PrintWindow=$ok size=${w}x${h} saved=$Out"
