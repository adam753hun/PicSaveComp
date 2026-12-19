using System;
using System.Threading.Tasks;

namespace PicSaveComp.Engine
{
    /// <summary>
    /// SSIM minőségmérés a fényerő-csatornán: Gauss-ablak (σ = 1,5, sugár 6, tükrözött szél),
    /// globális átlag + a 32×32-es csempék legrosszabb 1%-a. A referencia statisztikái előre számolva.
    /// EN: SSIM quality metric on the luma channel: Gaussian window (σ = 1.5, radius 6, reflected edges),
    ///     global mean + worst 1% of the 32×32 tiles. Reference statistics are precomputed.
    /// </summary>
    public sealed class SsimRef
    {
        const float C1 = (0.01f * 255) * (0.01f * 255);
        const float C2 = (0.03f * 255) * (0.03f * 255);
        public const int Tile = 32;
        static readonly float[] K = Kernel();

        readonly int w, h;
        readonly float[] a, ma, va;

        static float[] Kernel()
        {
            const double sigma = 1.5; const int r = 6;
            var k = new float[2 * r + 1];
            double s = 0;
            for (int i = -r; i <= r; i++) { double v = Math.Exp(-0.5 * i * i / (sigma * sigma)); k[i + r] = (float)v; s += v; }
            for (int i = 0; i < k.Length; i++) k[i] = (float)(k[i] / s);
            return k;
        }

        public SsimRef(float[] luma, int width, int height)
        {
            w = width; h = height; a = luma;
            var aa = new float[a.Length];
            for (int i = 0; i < a.Length; i++) aa[i] = a[i] * a[i];
            ma = Blur(a); var maa = Blur(aa);
            va = new float[a.Length];
            for (int i = 0; i < a.Length; i++) va[i] = maa[i] - ma[i] * ma[i];
        }

        static int Reflect(int i, int n)
        {
            // scipy 'reflect': d c b a | a b c d | d c b a  EN: scipy 'reflect' boundary
            while (i < 0 || i >= n)
            {
                if (i < 0) i = -i - 1;
                if (i >= n) i = 2 * n - i - 1;
            }
            return i;
        }

        float[] Blur(float[] src) => Blur3(src, null, null)[0];

        /// <summary>Egyszerre 1–3 sík elmosása (szeparábilis, többszálú).</summary>
        // EN: Blurs 1–3 planes at once (separable, multi-threaded).
        float[][] Blur3(float[] s0, float[] s1, float[] s2)
        {
            int n = s1 == null ? 1 : 3;
            var src = n == 1 ? new[] { s0 } : new[] { s0, s1, s2 };
            var tmp = new float[n][]; var dst = new float[n][];
            for (int c = 0; c < n; c++) { tmp[c] = new float[w * h]; dst[c] = new float[w * h]; }
            int r = K.Length / 2;
            var k = K;
            // vízszintes  EN: horizontal
            Parallel.For(0, h, y =>
            {
                int o = y * w;
                for (int c = 0; c < n; c++)
                {
                    var s = src[c]; var t = tmp[c];
                    for (int x = 0; x < w; x++)
                    {
                        float acc = 0;
                        if (x >= r && x < w - r)
                        {
                            int b = o + x - r;
                            for (int i = 0; i < k.Length; i++) acc += k[i] * s[b + i];
                        }
                        else
                            for (int i = -r; i <= r; i++) acc += k[i + r] * s[o + Reflect(x + i, w)];
                        t[o + x] = acc;
                    }
                }
            });
            // függőleges  EN: vertical
            Parallel.For(0, h, y =>
            {
                int o = y * w;
                bool inner = y >= r && y < h - r;
                var rows = new int[k.Length];
                for (int i = -r; i <= r; i++) rows[i + r] = (inner ? y + i : Reflect(y + i, h)) * w;
                for (int c = 0; c < n; c++)
                {
                    var t = tmp[c]; var d = dst[c];
                    for (int x = 0; x < w; x++)
                    {
                        float acc = 0;
                        for (int i = 0; i < k.Length; i++) acc += k[i] * t[rows[i] + x];
                        d[o + x] = acc;
                    }
                }
            });
            return dst;
        }

        /// <summary>(globális SSIM, legrosszabb 1% csempe átlagos SSIM-je)</summary>
        // EN: (global SSIM, mean SSIM of the worst 1% of tiles)
        public (double ssim, double p1) Compare(float[] b)
        {
            var bb = new float[b.Length];
            var ab = new float[b.Length];
            for (int i = 0; i < b.Length; i++) { bb[i] = b[i] * b[i]; ab[i] = a[i] * b[i]; }
            var bl = Blur3(b, bb, ab);
            float[] mb = bl[0], mbb = bl[1], mab = bl[2];
            int tw = w / Tile, th = h / Tile;
            var tileSum = new double[Math.Max(1, tw * th)];
            var rowSums = new double[h];
            Parallel.For(0, h, y =>
            {
                int o = y * w;
                double rs = 0;
                int ty = y / Tile;
                double[] local = (ty < th) ? new double[Math.Max(1, tw)] : null;
                for (int x = 0; x < w; x++)
                {
                    int i = o + x;
                    float m1 = ma[i], m2 = mb[i];
                    float vb = mbb[i] - m2 * m2;
                    float cov = mab[i] - m1 * m2;
                    float s = ((2 * m1 * m2 + C1) * (2 * cov + C2)) / ((m1 * m1 + m2 * m2 + C1) * (va[i] + vb + C2));
                    rs += s;
                    if (local != null && x / Tile < tw) local[x / Tile] += s;
                }
                rowSums[y] = rs;
                if (local != null)
                    lock (tileSum)
                        for (int tx = 0; tx < tw; tx++) tileSum[ty * tw + tx] += local[tx];
            });
            double total = 0;
            for (int y = 0; y < h; y++) total += rowSums[y];
            double mean = total / (w * (double)h);
            if (tw == 0 || th == 0) return (mean, mean);
            var tiles = new double[tw * th];
            double inv = 1.0 / (Tile * Tile);
            for (int i = 0; i < tiles.Length; i++) tiles[i] = tileSum[i] * inv;
            Array.Sort(tiles);
            // numpy percentile (lineáris interpoláció)  EN: numpy percentile (linear interpolation)
            double pos = 0.01 * (tiles.Length - 1);
            int lo = (int)Math.Floor(pos);
            int hi = Math.Min(lo + 1, tiles.Length - 1);
            double p1 = tiles[lo] + (tiles[hi] - tiles[lo]) * (pos - lo);
            return (mean, p1);
        }
    }
}
