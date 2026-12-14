# V9-02: анализ скриншотов мира Open Space (мерцание, HUD, цвета ворот).
# Пиксельные метрики вместо глаз: mean/std яркости, регион-диффы, счётчики
# зелёных/красных/жёлтых пикселей, bbox и колоночный профиль текстовой строки HUD.
param([string]$Dir = "agents\verification")
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @"
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public class V9A {
    public class Img {
        public int W, H;
        public byte[] P; // BGRA
        public Img(string path) {
            using (Bitmap b = new Bitmap(path)) {
                W = b.Width; H = b.Height;
                BitmapData d = b.LockBits(new Rectangle(0,0,W,H), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
                P = new byte[d.Stride * H];
                Marshal.Copy(d.Scan0, P, 0, P.Length);
                b.UnlockBits(d);
            }
        }
        public int Idx(int x, int y) { return y * W * 4 + x * 4; }
    }
    public static string Stats(string path) {
        Img a = new Img(path);
        double sum = 0, sum2 = 0; long n = 0;
        for (int y = 0; y < a.H; y += 2) for (int x = 0; x < a.W; x += 2) {
            int i = a.Idx(x,y);
            double l = (a.P[i] + a.P[i+1] + a.P[i+2]) / 3.0;
            sum += l; sum2 += l*l; ++n;
        }
        double mean = sum/n, sd = Math.Sqrt(Math.Max(0.0, sum2/n - mean*mean));
        return String.Format("{0}x{1} meanL={2:F1} sd={3:F1}", a.W, a.H, mean, sd);
    }
    public static string RegionDiff(string pa, string pb, int x0, int y0, int x1, int y1, int thr) {
        Img a = new Img(pa), b = new Img(pb);
        if (x1 <= 0) x1 = Math.Min(a.W, b.W);
        if (y1 <= 0) y1 = Math.Min(a.H, b.H);
        long changed = 0; double sum = 0; long n = 0;
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            int i = a.Idx(x,y);
            int d = Math.Max(Math.Abs(a.P[i]-b.P[i]), Math.Max(Math.Abs(a.P[i+1]-b.P[i+1]), Math.Abs(a.P[i+2]-b.P[i+2])));
            sum += d; ++n; if (d > thr) ++changed;
        }
        return String.Format("pct={0:F3} mean={1:F2} n={2} of {3}", 100.0*changed/n, sum/n, changed, n);
    }
    // mode: green / red / yellow / sky / ground
    public static long ColorCount(string path, int x0, int y0, int x1, int y1, string mode) {
        Img a = new Img(path);
        if (x1 <= 0) x1 = a.W;
        if (y1 <= 0) y1 = a.H;
        long n = 0;
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            int i = a.Idx(x,y);
            int B = a.P[i], G = a.P[i+1], R = a.P[i+2];
            bool ok = false;
            switch (mode) {
                case "green":  ok = G >= 110 && G > R + 40 && G > B + 40; break;
                case "red":    ok = R >= 110 && R > G + 40 && R > B + 40; break;
                case "yellow": ok = R >= 140 && G >= 110 && B <= 140 && R - B >= 60; break;
                case "sky":    ok = B > R && B >= 90 && G >= 70; break;
                case "ground": ok = R >= G - 20 && G >= B && R < 210 && R > 40; break;
            }
            if (ok) ++n;
        }
        return n;
    }
    // число пикселей в регионе, близких к точному цвету HUD (±tol по каналам)
    public static long NearColor(string path, int x0, int y0, int x1, int y1, int r, int g, int b, int tol) {
        Img a = new Img(path);
        if (x1 <= 0) x1 = a.W;
        if (y1 <= 0) y1 = a.H;
        long n = 0;
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            int i = a.Idx(x,y);
            if (Math.Abs(a.P[i+2]-r) <= tol && Math.Abs(a.P[i+1]-g) <= tol && Math.Abs(a.P[i]-b) <= tol) ++n;
        }
        return n;
    }
    // пиксели, стабильные между кадрами (|diff|<=thr) и яркие (max>=minLum):
    // HUD статичен в экранных координатах, 3D-сцена дрожит от камеры.
    public static string StableBright(string pa, string pb, int x0, int y0, int x1, int y1, int thr, int minLum) {
        Img a = new Img(pa), b = new Img(pb);
        if (x1 <= 0) x1 = Math.Min(a.W, b.W);
        if (y1 <= 0) y1 = Math.Min(a.H, b.H);
        long n = 0; double sr = 0, sg = 0, sb = 0;
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            int i = a.Idx(x,y);
            int d = Math.Max(Math.Abs(a.P[i]-b.P[i]), Math.Max(Math.Abs(a.P[i+1]-b.P[i+1]), Math.Abs(a.P[i+2]-b.P[i+2])));
            int mx = Math.Max(a.P[i], Math.Max(a.P[i+1], a.P[i+2]));
            if (d <= thr && mx >= minLum) {
                ++n; sb += a.P[i]; sg += a.P[i+1]; sr += a.P[i+2];
            }
        }
        if (n == 0) return "n=0";
        return String.Format("n={0} meanRGB={1:F0}/{2:F0}/{3:F0}", n, sr/n, sg/n, sb/n);
    }
    // bbox и колоночный профиль отличий двух кадров в регионе (текст HUD)
    public static string TextProfile(string pa, string pb, int x0, int y0, int x1, int y1, int thr) {
        Img a = new Img(pa), b = new Img(pb);
        int minx = int.MaxValue, maxx = -1, miny = int.MaxValue, maxy = -1;
        bool[] col = new bool[x1 - x0];
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            int i = a.Idx(x,y);
            int d = Math.Max(Math.Abs(a.P[i]-b.P[i]), Math.Max(Math.Abs(a.P[i+1]-b.P[i+1]), Math.Abs(a.P[i+2]-b.P[i+2])));
            if (d > thr) {
                col[x-x0] = true;
                if (x < minx) minx = x; if (x > maxx) maxx = x;
                if (y < miny) miny = y; if (y > maxy) maxy = y;
            }
        }
        if (maxx < 0) return "empty";
        System.Text.StringBuilder runs = new System.Text.StringBuilder();
        int runStart = -1;
        for (int c = 0; c <= col.Length; ++c) {
            bool on = c < col.Length && col[c];
            if (on && runStart < 0) runStart = c;
            if (!on && runStart >= 0) { runs.AppendFormat("[{0}..{1}]", x0+runStart, x0+c-1); runStart = -1; }
        }
        return String.Format("bbox=({0},{1})-({2},{3}) w={4} h={5} runs={6}", minx, miny, maxx, maxy, maxx-minx+1, maxy-miny+1, runs);
    }
}
"@

$base = Join-Path (Get-Location) $Dir
function P([string]$n) { Join-Path $base ("V9-02_{0}.png" -f $n) }
function Has([string]$n) { Test-Path (P $n) }

foreach ($n in @("idle_1","idle_2","idle_3","hudoff","hudon","W","D","L","I","UP","DOWN","LEFT","RIGHT")) {
    if (Has $n) { Write-Output ("STATS {0}: {1}" -f $n, [V9A]::Stats((P $n))) }
}
Write-Output "--- flicker (idle 3 frames) ---"
Write-Output ("idle_1 vs idle_2 world: " + [V9A]::RegionDiff((P "idle_1"), (P "idle_2"), 0, 120, 1280, 500, 8))
Write-Output ("idle_2 vs idle_3 world: " + [V9A]::RegionDiff((P "idle_2"), (P "idle_3"), 0, 120, 1280, 500, 8))
Write-Output ("idle_2 vs idle_3 HUD_L: " + [V9A]::RegionDiff((P "idle_2"), (P "idle_3"), 0, 0, 260, 120, 8))
Write-Output ("idle_2 vs idle_3 HUD_R: " + [V9A]::RegionDiff((P "idle_2"), (P "idle_3"), 290, 0, 640, 90, 8))
Write-Output ("hudoff_2 vs hudoff_3 HUD_L: " + [V9A]::RegionDiff((P "hudoff_2"), (P "hudoff_3"), 0, 0, 260, 120, 8))
Write-Output ("hudoff_2 vs hudoff_3 HUD_R: " + [V9A]::RegionDiff((P "hudoff_2"), (P "hudoff_3"), 290, 0, 640, 90, 8))
Write-Output "--- HUD on/off ---"
Write-Output ("hudoff vs hudon full:  " + [V9A]::RegionDiff((P "hudoff"), (P "hudon"), 0, 0, 0, 0, 8))
Write-Output ("hudoff vs hudon HUD_L: " + [V9A]::RegionDiff((P "hudoff"), (P "hudon"), 0, 0, 260, 120, 8))
Write-Output ("hudoff vs hudon HUD_R: " + [V9A]::RegionDiff((P "hudoff"), (P "hudon"), 290, 0, 640, 90, 8))
Write-Output "--- gate/HUD colors ---"
foreach ($n in @("hudon","hudoff","armed","lift_1","lift_2","fwd_1","fwd_2","coast")) {
    if (-not (Has $n)) { continue }
    Write-Output ("{0} world green={1} red={2} yellow={3}" -f $n,
        [V9A]::ColorCount((P $n), 0, 120, 1280, 500, "green"),
        [V9A]::ColorCount((P $n), 0, 120, 1280, 500, "red"),
        [V9A]::ColorCount((P $n), 0, 120, 1280, 500, "yellow"))
    Write-Output ("{0} sky={1} ground={2}" -f $n,
        [V9A]::ColorCount((P $n), 0, 120, 1280, 500, "sky"),
        [V9A]::ColorCount((P $n), 0, 120, 1280, 500, "ground"))
}
Write-Output "--- HUD race line profile (diff vs hudoff) ---"
Write-Output ("GATE line:    " + [V9A]::TextProfile((P "hudon"), (P "hudoff"), 745, 40, 1200, 62, 8))
Write-Output ("LAP line:     " + [V9A]::TextProfile((P "hudon"), (P "hudoff"), 745, 10, 1200, 30, 8))
Write-Output ("SPLIT/delta:  " + [V9A]::TextProfile((P "hudon"), (P "hudoff"), 745, 62, 1200, 90, 8))
Write-Output ("left top:     " + [V9A]::TextProfile((P "hudon"), (P "hudoff"), 0, 0, 260, 120, 8))
Write-Output ("sticks:       " + [V9A]::TextProfile((P "hudon"), (P "hudoff"), 460, 495, 815, 675, 8))
Write-Output "--- stable-between-frames bright pixels (HUD isolate; thr 3, lum 120) ---"
foreach ($pair in @(@("idle_1","idle_2"), @("idle_2","idle_3"))) {
    Write-Output ("[{0} vs {1}]" -f $pair[0], $pair[1])
    Write-Output ("  HUD_R   : " + [V9A]::StableBright((P $pair[0]), (P $pair[1]), 745, 8, 1210, 95, 3, 120))
    Write-Output ("  HUD_L   : " + [V9A]::StableBright((P $pair[0]), (P $pair[1]), 0, 0, 300, 300, 3, 120))
    Write-Output ("  sticks  : " + [V9A]::StableBright((P $pair[0]), (P $pair[1]), 455, 490, 820, 680, 3, 120))
    Write-Output ("  world   : " + [V9A]::StableBright((P $pair[0]), (P $pair[1]), 0, 120, 1280, 500, 3, 120))
}
Write-Output "--- GATE line hue band (window y 44..72, x 745..1205) ---"
foreach ($n in @("hudon","hudoff")) {
    if (-not (Has $n)) { continue }
    Write-Output ("{0}: green={1} red={2} yellow={3}" -f $n,
        [V9A]::ColorCount((P $n), 745, 44, 1205, 72, "green"),
        [V9A]::ColorCount((P $n), 745, 44, 1205, 72, "red"),
        [V9A]::ColorCount((P $n), 745, 44, 1205, 72, "yellow"))
}
Write-Output "--- LAP line hue band (window y 10..34, x 745..1205) ---"
foreach ($n in @("hudon","hudoff")) {
    if (-not (Has $n)) { continue }
    Write-Output ("{0}: yellow={1}" -f $n, [V9A]::ColorCount((P $n), 745, 10, 1205, 34, "yellow"))
}
Write-Output "--- HUD exact-color audit (tol 2; regions in 1280x720 window coords) ---"
$lines = @(
    @("GATE line NEXT green",    745,  44, 1205,  72,  26, 191,  46),
    @("GATE line WRONG red",     745,  44, 1205,  72, 217,  20,  13),
    @("GATE line LOCKED yellow", 745,  44, 1205,  72, 115,  97,  26),
    @("LAP line amber",          745,  10, 1205,  34, 255, 220, 120),
    @("left labels cyan",          0,  10,  260, 120, 120, 200, 230),
    @("THR yellow",               0, 210,  260, 240, 255, 210,  60),
    @("ATT light blue",           0, 245,  260, 265, 160, 220, 255),
    @("DISARMED pink",            0, 280,  260, 300, 255, 120, 200),
    @("stick frame blue",       455, 490,  820, 680,  70, 150, 190),
    @("stick marker yellow",    455, 490,  820, 680, 255, 210,  60)
)
foreach ($n in @("idle_1","idle_2","idle_3","hudon","hudoff")) {
    if (-not (Has $n)) { continue }
    Write-Output ("[{0}]" -f $n)
    foreach ($l in $lines) {
        $c = [V9A]::NearColor((P $n), [int]$l[1], [int]$l[2], [int]$l[3], [int]$l[4], [int]$l[5], [int]$l[6], [int]$l[7], 2)
        Write-Output ("  {0}: {1}" -f $l[0], $c)
    }
}
