# V9-01: анализ маркеров по финальным скриншотам (V9-01_final.ps1).
# Маркер = жёлтые пиксели внутри бокса, отличающиеся от кадра с выключенным HUD.
# Выводит CSV и таблицу «клавиша: LEFT -> RIGHT».
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @"
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public class V9Mark {
    static Bitmap Load(string p) { return new Bitmap(p); }
    public static string Marker(Bitmap a, Bitmap b, int x0, int y0, int x1, int y1) {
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
        if (n == 0) return "none,,,0,0";
        return String.Format("{0:F0},{1:F0},{2},{3},{4}", (double)sx/n, (double)sy/n, n, maxx-minx+1, maxy-miny+1);
    }
    public static string Scene(string p) {
        using (Bitmap bmp = new Bitmap(p)) {
            int w = bmp.Width, h = bmp.Height;
            BitmapData d = bmp.LockBits(new Rectangle(0,0,w,h), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
            int stride = d.Stride;
            byte[] buf = new byte[stride*h];
            Marshal.Copy(d.Scan0, buf, 0, buf.Length);
            bmp.UnlockBits(d);
            long nb = 0; double luma = 0;
            for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
                int i=y*stride+x*4;
                if (buf[i]+buf[i+1]+buf[i+2] > 40) ++nb;
                luma += 0.2126*buf[i+2] + 0.7152*buf[i+1] + 0.0722*buf[i];
            }
            return String.Format("nonblack={0:F1}% luma={1:F1}", 100.0*nb/(w*h), luma/(w*h));
        }
    }
}
"@
$d = "agents\verification"
$ref = [System.Drawing.Bitmap]::FromFile((Join-Path (Get-Location) "$d\V9-01_hudoff.png"))
$names = @("idle_1","hudon","W","S_pre","S","WS_W","WS_WS","A","D","I","K","J","L","Q_old","E_old","UP","DOWN","LEFT","RIGHT")
$rows = New-Object System.Collections.Generic.List[string]
$rows.Add("frame,left_x,left_y,left_n,left_w,left_h,right_x,right_y,right_n,right_w,right_h")
foreach ($n in $names) {
    $p = Join-Path (Get-Location) ("$d\V9-01_{0}.png" -f $n)
    if (-not (Test-Path $p)) { continue }
    $bmp = [System.Drawing.Bitmap]::FromFile($p)
    # интерьер рамок боксов: canvas (185,176)-(249,240) и (261,176)-(325,240) -> x2.5, y2.8125
    $l = [V9Mark]::Marker($bmp, $ref, 466, 499, 620, 672)
    $r = [V9Mark]::Marker($bmp, $ref, 656, 499, 810, 672)
    $rows.Add(("{0},{1},{2}" -f $n, $l, $r))
    $bmp.Dispose()
}
$ref.Dispose()
$rows | Set-Content -Path (Join-Path (Get-Location) "$d\V9-01_markers.csv") -Encoding UTF8
$rows | ForEach-Object { Write-Output $_ }
Write-Output "--- scene (idle_1) ---"
Write-Output ([V9Mark]::Scene((Join-Path (Get-Location) "$d\V9-01_idle_1.png")))
