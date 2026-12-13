# V9-01: финальная ручная проверка управления ace.exe.
# Инжект клавиш через PostMessage(WM_KEYDOWN/WM_KEYUP) напрямую в окно SDL
# (не зависит от фокуса; проверено: Space->ARMED, Up->TILT).
# Захват: CopyFromScreen клиентской области окна (то, что видит пользователь).
# Маркеры стиков: diff кадра против кадра с выключенным HUD (F1), внутри
# интерьера стик-боксов -> центроид = позиция маркера.
param(
    [string]$Exe = "build\ace.exe",
    [string]$OutDir = "agents\verification",
    [int]$HoldMs = 500,
    [int]$SettleMs = 900
)
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @"
using System;
using System.Text;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public class V9Run {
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
    public static void Shot(IntPtr h, string path) {
        RECT r; GetClientRect(h, out r);
        POINT p = new POINT(); p.X = 0; p.Y = 0;
        ClientToScreen(h, ref p);
        int w = r.Right - r.Left, hh = r.Bottom - r.Top;
        using (Bitmap bmp = new Bitmap(w, hh))
        using (Graphics g = Graphics.FromImage(bmp)) {
            g.CopyFromScreen(p.X, p.Y, 0, 0, new Size(w, hh));
            bmp.Save(path, ImageFormat.Png);
        }
    }
    // центроид ЖЁЛТОГО маркера: пиксели, отличающиеся от кадра с HUD off,
    // и жёлтые в самом кадре (рамка/центр бокса тёмно-синие и отсеиваются)
    public static string Marker(string cap, string reference, int x0, int y0, int x1, int y1) {
        using (Bitmap a = new Bitmap(cap)) using (Bitmap b = new Bitmap(reference)) {
            long n = 0; long sx = 0, sy = 0;
            int minx = int.MaxValue, miny = int.MaxValue, maxx = -1, maxy = -1;
            for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
                Color ca = a.GetPixel(x, y), cb = b.GetPixel(x, y);
                int d = Math.Max(Math.Abs(ca.R-cb.R), Math.Max(Math.Abs(ca.G-cb.G), Math.Abs(ca.B-cb.B)));
                bool yellow = ca.R >= 170 && ca.G >= 130 && ca.B <= 150 && (ca.R - ca.B) >= 80;
                if (d > 12 && yellow) {
                    ++n; sx += x; sy += y;
                    if (x < minx) minx = x; if (x > maxx) maxx = x;
                    if (y < miny) miny = y; if (y > maxy) maxy = y;
                }
            }
            if (n == 0) return "none";
            return String.Format("{0:F0},{1:F0} n={2} bbox={3}x{4}", (double)sx/n, (double)sy/n, n, maxx-minx+1, maxy-miny+1);
        }
    }
    public static string Diff(string pa, string pb, int x0, int y0, int x1, int y1, int thr) {
        using (Bitmap a = new Bitmap(pa)) using (Bitmap b = new Bitmap(pb)) {
            if (x1 <= 0) x1 = Math.Min(a.Width, b.Width);
            if (y1 <= 0) y1 = Math.Min(a.Height, b.Height);
            long changed = 0; double sum = 0;
            for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
                Color ca = a.GetPixel(x, y), cb = b.GetPixel(x, y);
                int d = Math.Max(Math.Abs(ca.R-cb.R), Math.Max(Math.Abs(ca.G-cb.G), Math.Abs(ca.B-cb.B)));
                sum += d; if (d > thr) ++changed;
            }
            double area = (double)(x1-x0)*(y1-y0);
            return String.Format("pct={0:F3} mean={1:F3} n={2}", 100.0*changed/area, sum/area, changed);
        }
    }
}
"@
[void][V9Run]::SetProcessDPIAware()

$outDirAbs = Join-Path (Get-Location) $OutDir
$log = New-Object System.Collections.Generic.List[string]
function Log([string]$s) { $log.Add($s); Write-Host $s }

$proc = Start-Process -FilePath (Resolve-Path $Exe) -PassThru
$hwnd = [IntPtr]::Zero
for ($i = 0; $i -lt 50 -and $hwnd -eq [IntPtr]::Zero; ++$i) {
    Start-Sleep -Milliseconds 200
    $hwnd = [V9Run]::Find([uint32]$proc.Id)
}
if ($hwnd -eq [IntPtr]::Zero) { Stop-Process -Id $proc.Id -Force; throw "SDL window not found" }
[void][V9Run]::ShowWindow($hwnd, 9)
[void][V9Run]::SetForegroundWindow($hwnd)
Start-Sleep -Milliseconds 1200
Log "hwnd=$hwnd title=`"$([V9Run]::Title($hwnd))`""

function Cap([string]$n) { [V9Run]::Shot($hwnd, (Join-Path $outDirAbs ("V9-01_{0}.png" -f $n))) }
function Post([int]$vk, [int]$scan, [bool]$ext, [bool]$up) { [V9Run]::PostKey($hwnd, $vk, $scan, $ext, $up) }
function Hold([string]$name, [int]$vk, [int]$scan, [bool]$ext = $false) {
    $before = [V9Run]::Title($hwnd)
    Post $vk $scan $ext $false
    Start-Sleep -Milliseconds $HoldMs
    Cap $name
    Post $vk $scan $ext $true
    Start-Sleep -Milliseconds $SettleMs
    $after = [V9Run]::Title($hwnd)
    Log ("KEY {0}: before=`"{1}`"" -f $name, $before)
    Log ("KEY {0}: after =`"{1}`"" -f $name, $after)
}

# --- базовые кадры + HUD off/on ---
Cap "idle_1"; Start-Sleep -Milliseconds 150
Cap "idle_2"; Start-Sleep -Milliseconds 150
Cap "idle_3"
Hold "hudoff_tmp" 0x70 0x3B   # F1 off (кадр снят с выключенным HUD)
Cap "hudoff"
Hold "hudon_tmp" 0x70 0x3B    # F1 on
Cap "hudon"

# --- WASD -> левый стик ---
Hold "W" 0x57 0x11
Hold "A" 0x41 0x1E
Hold "D" 0x44 0x20
# S из поднятого газа: W 500мс, отпустить, кадр preS, затем S
Post 0x57 0x11 $false $false; Start-Sleep -Milliseconds 500
Post 0x57 0x11 $false $true;  Start-Sleep -Milliseconds 100
Cap "S_pre"
Hold "S" 0x53 0x1F
# S при УДЕРЖАННОМ W: если газ падает, хотя W держит цель 2000, значит S работает
Post 0x57 0x11 $false $false; Start-Sleep -Milliseconds 600
Cap "WS_W"
Post 0x53 0x1F $false $false; Start-Sleep -Milliseconds 500
Cap "WS_WS"
Post 0x53 0x1F $false $true
Post 0x57 0x11 $false $true
Start-Sleep -Milliseconds $SettleMs

# --- IJKL -> правый стик ---
Hold "I" 0x49 0x17
Hold "K" 0x4B 0x25
Hold "J" 0x4A 0x24
Hold "L" 0x4C 0x26

# --- старые клавиши Q/E не должны трогать стики ---
Hold "Q_old" 0x51 0x10
Hold "E_old" 0x45 0x12

# --- стрелки: камера; стики не двигаются ---
Hold "UP"    0x26 0x48 $true
Hold "DOWN"  0x28 0x50 $true
Hold "LEFT"  0x25 0x4B $true
Hold "RIGHT" 0x27 0x4D $true

Log ("final_title=`"$([V9Run]::Title($hwnd))`"")
Stop-Process -Id $proc.Id -Force

# --- анализ маркеров относительно кадра с выключенным HUD ---
$boxes = @(
    @("LEFT",  468, 501, 617, 669),
    @("RIGHT", 658, 501, 807, 669)
)
$names = @("idle_1","hudon","W","S_pre","S","WS_W","WS_WS","A","D","I","K","J","L","Q_old","E_old","UP","DOWN","LEFT","RIGHT")
Log "--- marker positions (centroid inside box interior; reference = HUD off) ---"
Log "frame,LEFT_x,LEFT_y,LEFT_n,RIGHT_x,RIGHT_y,RIGHT_n"
foreach ($n in $names) {
    $p = Join-Path $outDirAbs ("V9-01_{0}.png" -f $n)
    if (-not (Test-Path $p)) { continue }
    $vals = @()
    foreach ($b in $boxes) {
        $vals += [V9Run]::Marker($p, (Join-Path $outDirAbs "V9-01_hudoff.png"), $b[1], $b[2], $b[3], $b[4])
    }
    Log ("{0},{1}" -f $n, ($vals -join ","))
}
# мерцание: idle_1 vs idle_2 vs idle_3 + hudon
Log "--- flicker ---"
Log ("idle_1 vs idle_2: " + [V9Run]::Diff((Join-Path $outDirAbs "V9-01_idle_1.png"), (Join-Path $outDirAbs "V9-01_idle_2.png"), 0,0,0,0, 8))
Log ("idle_2 vs idle_3: " + [V9Run]::Diff((Join-Path $outDirAbs "V9-01_idle_2.png"), (Join-Path $outDirAbs "V9-01_idle_3.png"), 0,0,0,0, 8))
Log ("idle_1 vs hudon: " + [V9Run]::Diff((Join-Path $outDirAbs "V9-01_idle_1.png"), (Join-Path $outDirAbs "V9-01_hudon.png"), 0,0,0,0, 8))
Log "--- HUD on/off ---"
Log ("hudoff vs hudon: " + [V9Run]::Diff((Join-Path $outDirAbs "V9-01_hudoff.png"), (Join-Path $outDirAbs "V9-01_hudon.png"), 0,0,0,0, 8))

$log | Set-Content -Path (Join-Path $outDirAbs "V9-01_final.log") -Encoding UTF8
Write-Output "saved log: agents\verification\V9-01_final.log"
