# V9-02: ручная приёмка мира Open Space в ace.exe.
# Инжект клавиш через PostMessage(WM_KEYDOWN/WM_KEYUP) в окно SDL (без фокуса).
# Захват: CopyFromScreen клиентской области окна (то, что видит пользователь).
param(
    [string]$Exe = "build\ace.exe",
    [string]$OutDir = "agents\verification",
    [int]$HoldMs = 500,
    [int]$SettleMs = 900,
    [switch]$Fly
)
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @"
using System;
using System.Text;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public class V9W {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder sb, int n);
    [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr h, StringBuilder sb, int n);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
    public static IntPtr Find(uint pid) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, l) => {
            uint p; GetWindowThreadProcessId(h, out p);
            if (p == pid && IsWindowVisible(h)) {
                StringBuilder c = new StringBuilder(256); GetClassName(h, c, 256);
                if (c.ToString() == "SDL_app") { found = h; return false; }
            }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static string Title(IntPtr h) {
        StringBuilder sb = new StringBuilder(512); GetWindowText(h, sb, 512); return sb.ToString();
    }
    public static void PostKey(IntPtr h, ushort vk, ushort scan, bool extended, bool up) {
        IntPtr lp = (IntPtr)(1 | (scan << 16) | (extended ? (1 << 24) : 0) | (up ? (1 << 30) | (1 << 31) : 0));
        PostMessage(h, up ? 0x0101u : 0x0100u, (IntPtr)vk, lp);
    }
    public static string Shot(IntPtr h, string path) {
        RECT r; GetClientRect(h, out r);
        int w = r.Right - r.Left, hh = r.Bottom - r.Top;
        using (Bitmap bmp = new Bitmap(w, hh))
        using (Graphics g = Graphics.FromImage(bmp)) {
            // PW_RENDERFULLCONTENT=2: содержимое окна даже если оно перекрыто
            // другим окном (CopyFromScreen снимает то, что на экране сверху).
            IntPtr hdc = g.GetHdc();
            bool ok = PrintWindow(h, hdc, 2);
            g.ReleaseHdc(hdc);
            bmp.Save(path, ImageFormat.Png);
            return ok ? "printwindow" : "printwindow-failed";
        }
    }
    public static string Stats(string path) {
        using (Bitmap a = new Bitmap(path)) {
            long n = 0; double sum = 0; int minx = int.MaxValue, maxx = -1, miny = int.MaxValue, maxy = -1;
            int w = a.Width, h = a.Height;
            for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) {
                Color c = a.GetPixel(x, y);
                int l = (c.R + c.G + c.B) / 3;
                sum += l; ++n;
                if (l > 24) { if (x < minx) minx = x; if (x > maxx) maxx = x; if (y < miny) miny = y; if (y > maxy) maxy = y; }
            }
            return String.Format("{0}x{1} meanL={2:F1} lit_bbox=({3},{4})-({5},{6})", w, h, sum/n, minx, miny, maxx, maxy);
        }
    }
    public static string Diff(string pa, string pb, int thr) {
        using (Bitmap a = new Bitmap(pa)) using (Bitmap b = new Bitmap(pb)) {
            int w = Math.Min(a.Width, b.Width), h = Math.Min(a.Height, b.Height);
            long changed = 0; double sum = 0;
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                Color ca = a.GetPixel(x, y), cb = b.GetPixel(x, y);
                int d = Math.Max(Math.Abs(ca.R-cb.R), Math.Max(Math.Abs(ca.G-cb.G), Math.Abs(ca.B-cb.B)));
                sum += d; if (d > thr) ++changed;
            }
            double area = (double)w*h;
            return String.Format("pct={0:F3} mean={1:F3} n={2}", 100.0*changed/area, sum/area, changed);
        }
    }
}
"@
[void][V9W]::SetProcessDPIAware()

$outDirAbs = Join-Path (Get-Location) $OutDir
$log = New-Object System.Collections.Generic.List[string]
function Log([string]$s) { $log.Add($s); Write-Host $s }

$proc = Start-Process -FilePath (Resolve-Path $Exe) -PassThru
$hwnd = [IntPtr]::Zero
for ($i = 0; $i -lt 50 -and $hwnd -eq [IntPtr]::Zero; ++$i) {
    Start-Sleep -Milliseconds 200
    $hwnd = [V9W]::Find([uint32]$proc.Id)
}
if ($hwnd -eq [IntPtr]::Zero) { Stop-Process -Id $proc.Id -Force; throw "SDL window not found" }
[void][V9W]::ShowWindow($hwnd, 9)
[void][V9W]::SetForegroundWindow($hwnd)
Start-Sleep -Milliseconds 1500
Log "hwnd=$hwnd title=`"$([V9W]::Title($hwnd))`""

function Cap([string]$n) {
    if ($proc.HasExited) { Log "CAP ${n}: process exited"; return $false }
    [V9W]::Shot($hwnd, (Join-Path $outDirAbs ("V9-02_{0}.png" -f $n)))
    Log ("CAP {0}: title=`"{1}`"" -f $n, [V9W]::Title($hwnd))
    return $true
}
function Post([int]$vk, [int]$scan, [bool]$ext, [bool]$up) { [void][V9W]::PostKey($hwnd, $vk, $scan, $ext, $up) }
function Hold([string]$name, [int]$vk, [int]$scan, [bool]$ext = $false, [int]$ms = -1) {
    if ($ms -lt 0) { $ms = $HoldMs }
    Post $vk $scan $ext $false
    Start-Sleep -Milliseconds $ms
    Cap $name | Out-Null
    Post $vk $scan $ext $true
    Start-Sleep -Milliseconds $SettleMs
}

# --- базовые кадры: мерцание, HUD on/off ---
Start-Sleep -Milliseconds 2500
Cap "warmup" | Out-Null; Start-Sleep -Milliseconds 600
Cap "idle_1" | Out-Null; Start-Sleep -Milliseconds 150
Cap "idle_2" | Out-Null; Start-Sleep -Milliseconds 150
Cap "idle_3" | Out-Null
Hold "hudoff_tmp" 0x70 0x3B
Cap "hudoff" | Out-Null; Start-Sleep -Milliseconds 150
Cap "hudoff_2" | Out-Null; Start-Sleep -Milliseconds 150
Cap "hudoff_3" | Out-Null
Hold "hudon_tmp" 0x70 0x3B
Cap "hudon" | Out-Null

# --- инжект клавиш: W газ, D yaw, L roll, I pitch, стрелки FOV/TILT ---
Hold "W" 0x57 0x11
Hold "D" 0x44 0x20
Hold "L" 0x4C 0x26
Hold "I" 0x49 0x17
Hold "UP"    0x26 0x48 $true
Hold "DOWN"  0x28 0x50 $true
Hold "LEFT"  0x25 0x4B $true
Hold "RIGHT" 0x27 0x4D $true

if ($Fly) {
    # --- полёт: ARM, взлёт, наклон вперёд, кадры у ворот ---
    Post 0x20 0x39 $false $false; Start-Sleep -Milliseconds 120; Post 0x20 0x39 $false $true
    Start-Sleep -Milliseconds 500
    Cap "armed" | Out-Null
    Post 0x57 0x11 $false $false          # W down (газ)
    Start-Sleep -Milliseconds 900
    Cap "lift_1" | Out-Null
    Start-Sleep -Milliseconds 250
    Cap "lift_2" | Out-Null
    Post 0x4B 0x25 $false $false          # K down (pitch)
    Start-Sleep -Milliseconds 700
    Cap "fwd_1" | Out-Null
    Start-Sleep -Milliseconds 700
    Cap "fwd_2" | Out-Null
    Post 0x4B 0x25 $false $true
    Post 0x57 0x11 $false $true           # W up
    Start-Sleep -Milliseconds 800
    Cap "coast" | Out-Null
    Post 0x20 0x39 $false $false; Start-Sleep -Milliseconds 120; Post 0x20 0x39 $false $true
    Start-Sleep -Milliseconds 400
    Cap "disarmed" | Out-Null
}

$finalTitle = if ($proc.HasExited) { "process exited" } else { [V9W]::Title($hwnd) }
Log "final_title=`"$finalTitle`""
if (-not $proc.HasExited) { Stop-Process -Id $proc.Id -Force }

# --- анализ ---
function P([string]$n) { Join-Path $outDirAbs ("V9-02_{0}.png" -f $n) }
foreach ($n in @("idle_1","hudon","hudoff","hudoff_2","hudoff_3","W","D","L","I","UP","DOWN","LEFT","RIGHT","armed","lift_1","lift_2","fwd_1","fwd_2","coast","disarmed")) {
    if (Test-Path (P $n)) { Log ("STATS {0}: {1}" -f $n, [V9W]::Stats((P $n))) }
}
Log "--- flicker: HUD on vs HUD off (два кадра подряд, thr 8) ---"
Log ("HUD on : idle_2 vs idle_3: " + [V9W]::Diff((P "idle_2"), (P "idle_3"), 8))
Log ("HUD off: hudoff_2 vs hudoff_3: " + [V9W]::Diff((P "hudoff_2"), (P "hudoff_3"), 8))

$log | Set-Content -Path (Join-Path $outDirAbs "V9-02_final.log") -Encoding UTF8
Write-Output "saved log: agents\verification\V9-02_final.log"
