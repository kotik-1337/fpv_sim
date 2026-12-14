# V9-02: ASCII-карта кадра и сетка средних яркостей — «увидеть» скриншот без глаз.
param([string]$File = "agents\verification\V9-02_hudon.png", [int]$Cols = 80, [int]$Rows = 30, [int]$Grid = 6)
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @"
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
public class V9M {
    public static byte[] Load(string path, out int W, out int H) {
        using (Bitmap b = new Bitmap(path)) {
            W = b.Width; H = b.Height;
            BitmapData d = b.LockBits(new Rectangle(0,0,W,H), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
            byte[] p = new byte[d.Stride * H];
            Marshal.Copy(d.Scan0, p, 0, p.Length);
            b.UnlockBits(d);
            return p;
        }
    }
    public static string Ascii(string path, int cols, int rows) {
        int W, H; byte[] p = Load(path, out W, out H);
        string ramp = " .:-=+*#%@";
        System.Text.StringBuilder sb = new System.Text.StringBuilder();
        for (int ry = 0; ry < rows; ++ry) {
            for (int rx = 0; rx < cols; ++rx) {
                int x0 = rx * W / cols, x1 = (rx+1) * W / cols;
                int y0 = ry * H / rows, y1 = (ry+1) * H / rows;
                double sum = 0; int n = 0;
                for (int y = y0; y < y1; y += 2) for (int x = x0; x < x1; x += 2) {
                    int i = (y * W + x) * 4;
                    sum += (p[i] + p[i+1] + p[i+2]) / 3.0; ++n;
                }
                int k = (int)(sum / n * (ramp.Length - 1) / 255.0 + 0.5);
                sb.Append(ramp[k]);
            }
            sb.AppendLine();
        }
        return sb.ToString();
    }
    public static string HueMap(string path, int cols, int rows) {
        int W, H; byte[] p = Load(path, out W, out H);
        string[] names = { "C", "G", "R", "A", "P", "L", "Y", "S", "W" };
        int[,] refc = { {120,200,230}, {26,191,46}, {217,20,13}, {255,220,120}, {255,120,200},
                        {160,220,255}, {255,210,60}, {70,150,190}, {255,255,255} };
        System.Text.StringBuilder sb = new System.Text.StringBuilder();
        for (int ry = 0; ry < rows; ++ry) {
            for (int rx = 0; rx < cols; ++rx) {
                int x0 = rx * W / cols, x1 = (rx+1) * W / cols;
                int y0 = ry * H / rows, y1 = (ry+1) * H / rows;
                int[] cnt = new int[names.Length];
                for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
                    int i = (y * W + x) * 4;
                    double b = p[i], g = p[i+1], r = p[i+2];
                    double mx = Math.Max(r, Math.Max(g, b)), mn = Math.Min(r, Math.Min(g, b));
                    if (mx < 90 || mx - mn < 40) continue;   // тусклое/серое пропускаем
                    double len = Math.Sqrt(r*r + g*g + b*b);
                    int best = -1; double bestSim = 0.93;
                    for (int k = 0; k < names.Length; ++k) {
                        double rl = Math.Sqrt(refc[k,0]*refc[k,0] + refc[k,1]*refc[k,1] + refc[k,2]*refc[k,2]);
                        double sim = (r*refc[k,0] + g*refc[k,1] + b*refc[k,2]) / (len * rl);
                        if (sim > bestSim) { bestSim = sim; best = k; }
                    }
                    if (best >= 0) ++cnt[best];
                }
                int top = 0;
                for (int k = 1; k < names.Length; ++k) if (cnt[k] > cnt[top]) top = k;
                sb.Append(cnt[top] > 0 ? names[top] : ".");
            }
            sb.AppendLine();
        }
        return sb.ToString();
    }
    public static string Grid(string path, int gx, int gy) {
        int W, H; byte[] p = Load(path, out W, out H);
        System.Text.StringBuilder sb = new System.Text.StringBuilder();
        for (int ry = 0; ry < gy; ++ry) {
            for (int rx = 0; rx < gx; ++rx) {
                int x0 = rx * W / gx, x1 = (rx+1) * W / gx;
                int y0 = ry * H / gy, y1 = (ry+1) * H / gy;
                double sr = 0, sg = 0, sb2 = 0; int n = 0;
                for (int y = y0; y < y1; y += 2) for (int x = x0; x < x1; x += 2) {
                    int i = (y * W + x) * 4;
                    sb2 += p[i]; sg += p[i+1]; sr += p[i+2]; ++n;
                }
                sb.AppendFormat("{0,3:F0}/{1,3:F0}/{2,3:F0}", sr/n, sg/n, sb2/n);
            }
            sb.AppendLine();
        }
        return sb.ToString();
    }
}
"@
$path = Join-Path (Get-Location) $File
Write-Output "== $File =="
Write-Output ([V9M]::Ascii($path, $Cols, $Rows))
Write-Output "--- meanL grid $Grid x $Grid ---"
Write-Output ([V9M]::Grid($path, $Grid, $Grid))
Write-Output "--- hue map (C cyan G green R red A amber P pink L light-blue Y yellow S stick-blue W white) ---"
Write-Output ([V9M]::HueMap($path, 128, 45))
