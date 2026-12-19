using System;
using System.IO;
using System.Threading.Tasks;

namespace PicSaveComp.Engine
{
    /// <summary>Nyers RGB (vagy szürkeárnyalatos) kép a memóriában.</summary>
    // EN: Raw RGB (or greyscale) image in memory.
    public sealed class RasterImage
    {
        public int Width, Height, Channels;   // Channels: 3 = RGB, 1 = szürke  EN: 3 = RGB, 1 = grey
        public byte[] Data;                    // soronként, RGB sorrendben  EN: row by row, RGB order
    }

    /// <summary>
    /// Saját JPEG-kódoló, külső könyvtár nélkül: tetszőleges kvantálási táblák, 4:4:4 / 4:2:2 / 4:2:0,
    /// optimalizált (képre szabott) Huffman-táblák, alapvonalas vagy progresszív (spektrális kiválasztás) kimenet.
    /// EN: Own JPEG encoder, no external library: arbitrary quantization tables, 4:4:4 / 4:2:2 / 4:2:0,
    ///     optimized (per-image) Huffman tables, baseline or progressive (spectral selection) output.
    /// </summary>
    public static class JpegEncoder
    {
        static readonly float[] Cos = BuildCos();

        static float[] BuildCos()
        {
            var c = new float[64];
            for (int u = 0; u < 8; u++)
                for (int x = 0; x < 8; x++)
                {
                    double cu = u == 0 ? 1.0 / Math.Sqrt(2) : 1.0;
                    c[u * 8 + x] = (float)(0.5 * cu * Math.Cos((2 * x + 1) * u * Math.PI / 16));
                }
            return c;
        }

        sealed class Comp
        {
            public int Id, H, V, Tq;
            public int BlocksW, BlocksH;          // a kitöltött (MCU-ra kerekített) rács  EN: padded grid (rounded up to whole MCUs)
            public int NiBlocksW, NiBlocksH;      // nem-interleaved szkenben használt blokkok  EN: blocks used in a non-interleaved scan
            public short[] Coef;                  // blokkonként 64 együttható cikcakk sorrendben  EN: 64 coefficients per block, zigzag order
        }

        public static byte[] Encode(RasterImage img, int[] qLuma, int[] qChroma, int subsampling, bool progressive)
        {
            int W = img.Width, H = img.Height;
            bool gray = img.Channels == 1;
            int hy = 1, vy = 1;
            if (!gray) { if (subsampling == 1) hy = 2; else if (subsampling == 2) { hy = 2; vy = 2; } }
            int hmax = hy, vmax = vy;
            int mcuW = 8 * hmax, mcuH = 8 * vmax;
            int mcusX = (W + mcuW - 1) / mcuW, mcusY = (H + mcuH - 1) / mcuH;
            int PW = mcusX * mcuW, PH = mcusY * mcuH;

            // --- színtér-konverzió (JFIF) kitöltött síkokra, szél-ismétléssel
            // EN: colour conversion (JFIF) into padded planes, with edge replication
            var Y = new float[PW * PH];
            float[] Cb = null, Cr = null;
            if (!gray) { Cb = new float[PW * PH]; Cr = new float[PW * PH]; }
            Parallel.For(0, PH, y =>
            {
                int sy = Math.Min(y, H - 1);
                int row = y * PW;
                for (int x = 0; x < PW; x++)
                {
                    int sx = Math.Min(x, W - 1);
                    if (gray)
                    {
                        Y[row + x] = img.Data[sy * W + sx];
                    }
                    else
                    {
                        int p = (sy * W + sx) * 3;
                        float r = img.Data[p], g = img.Data[p + 1], b = img.Data[p + 2];
                        Y[row + x] = 0.299f * r + 0.587f * g + 0.114f * b;
                        Cb[row + x] = -0.168736f * r - 0.331264f * g + 0.5f * b + 128f;
                        Cr[row + x] = 0.5f * r - 0.418688f * g - 0.081312f * b + 128f;
                    }
                }
            });

            var comps = gray
                ? new[] { new Comp { Id = 1, H = 1, V = 1, Tq = 0 } }
                : new[] { new Comp { Id = 1, H = hy, V = vy, Tq = 0 }, new Comp { Id = 2, H = 1, V = 1, Tq = 1 }, new Comp { Id = 3, H = 1, V = 1, Tq = 1 } };
            var planes = gray ? new[] { Y } : new[] { Y, Cb, Cr };
            var qt = new[] { qLuma, qChroma ?? qLuma };

            for (int ci = 0; ci < comps.Length; ci++)
            {
                var c = comps[ci];
                int fx = hmax / c.H, fy = vmax / c.V;
                int cw = PW / fx, ch = PH / fy;
                float[] plane = planes[ci];
                if (fx > 1 || fy > 1)
                {
                    var ds = new float[cw * ch];
                    float inv = 1f / (fx * fy);
                    Parallel.For(0, ch, y =>
                    {
                        for (int x = 0; x < cw; x++)
                        {
                            float s = 0;
                            for (int dy = 0; dy < fy; dy++)
                                for (int dx = 0; dx < fx; dx++)
                                    s += plane[(y * fy + dy) * PW + x * fx + dx];
                            ds[y * cw + x] = s * inv;
                        }
                    });
                    plane = ds;
                }
                c.BlocksW = cw / 8; c.BlocksH = ch / 8;
                int compW = (W * c.H + hmax - 1) / hmax, compH = (H * c.V + vmax - 1) / vmax;
                c.NiBlocksW = (compW + 7) / 8; c.NiBlocksH = (compH + 7) / 8;
                c.Coef = new short[c.BlocksW * c.BlocksH * 64];
                FdctQuantize(plane, cw, c, qt[c.Tq]);
            }

            var o = new MemoryStream(W * H / 2 + 4096);
            WriteMarkers(o, W, H, comps, qt, gray, progressive);
            if (!progressive)
            {
                EncodeScan(o, comps, new[] { 0, 1, 2 }.AsSpanSafe(comps.Length), 0, 63, mcusX, mcusY, interleavedDcAc: true);
            }
            else
            {
                // DC (minden komponens együtt), majd AC sávok komponensenként
                // EN: DC (all components together), then AC bands per component
                EncodeScan(o, comps, new[] { 0, 1, 2 }.AsSpanSafe(comps.Length), 0, 0, mcusX, mcusY, interleavedDcAc: true);
                if (gray)
                {
                    EncodeScan(o, comps, new[] { 0 }, 1, 5, mcusX, mcusY, false);
                    EncodeScan(o, comps, new[] { 0 }, 6, 63, mcusX, mcusY, false);
                }
                else
                {
                    EncodeScan(o, comps, new[] { 0 }, 1, 5, mcusX, mcusY, false);
                    EncodeScan(o, comps, new[] { 1 }, 1, 63, mcusX, mcusY, false);
                    EncodeScan(o, comps, new[] { 2 }, 1, 63, mcusX, mcusY, false);
                    EncodeScan(o, comps, new[] { 0 }, 6, 63, mcusX, mcusY, false);
                }
            }
            o.WriteByte(0xFF); o.WriteByte(0xD9);
            return o.ToArray();
        }

        static int[] AsSpanSafe(this int[] a, int n)
        {
            var r = new int[n];
            Array.Copy(a, r, n);
            return r;
        }

        static void FdctQuantize(float[] plane, int stride, Comp c, int[] q)
        {
            var cos = Cos;
            var zz = JpegInfo.ZigZag;
            Parallel.For(0, c.BlocksH, by =>
            {
                var blk = new float[64];
                var tmp = new float[64];
                for (int bx = 0; bx < c.BlocksW; bx++)
                {
                    int baseIdx = by * 8 * stride + bx * 8;
                    for (int y = 0; y < 8; y++)
                        for (int x = 0; x < 8; x++)
                            blk[y * 8 + x] = plane[baseIdx + y * stride + x] - 128f;
                    // sorok: tmp[y,u] = sum_x C[u,x] * blk[y,x]
                    // EN: rows: tmp[y,u] = sum_x C[u,x] * blk[y,x]
                    for (int y = 0; y < 8; y++)
                        for (int u = 0; u < 8; u++)
                        {
                            float s = 0;
                            int cu = u * 8, ry = y * 8;
                            for (int x = 0; x < 8; x++) s += cos[cu + x] * blk[ry + x];
                            tmp[y * 8 + u] = s;
                        }
                    // oszlopok: F[v,u] = sum_y C[v,y] * tmp[y,u]
                    // EN: columns: F[v,u] = sum_y C[v,y] * tmp[y,u]
                    int off = (by * c.BlocksW + bx) * 64;
                    for (int k = 0; k < 64; k++)
                    {
                        int n = zz[k];
                        int v = n >> 3, u = n & 7;
                        float s = 0;
                        int cv = v * 8;
                        for (int y = 0; y < 8; y++) s += cos[cv + y] * tmp[y * 8 + u];
                        float f = s / q[n];
                        int iq = (int)(f >= 0 ? f + 0.5f : f - 0.5f);
                        int lim = k == 0 ? 2047 : 1023;   // 8 bites JPEG: DC ≤ 11 bit, AC ≤ 10 bit  EN: 8-bit JPEG: DC ≤ 11 bits, AC ≤ 10 bits
                        if (iq > lim) iq = lim; else if (iq < -lim) iq = -lim;
                        c.Coef[off + k] = (short)iq;
                    }
                }
            });
        }

        // ------------------------------------------------------------------ markerek  EN: markers
        static void W16(Stream o, int v) { o.WriteByte((byte)(v >> 8)); o.WriteByte((byte)v); }

        static void WriteMarkers(Stream o, int W, int H, Comp[] comps, int[][] qt, bool gray, bool progressive)
        {
            o.WriteByte(0xFF); o.WriteByte(0xD8);
            // APP0 JFIF
            o.Write(new byte[] { 0xFF, 0xE0, 0, 16, (byte)'J', (byte)'F', (byte)'I', (byte)'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0 }, 0, 18);
            int nt = gray ? 1 : 2;
            for (int t = 0; t < nt; t++)
            {
                o.WriteByte(0xFF); o.WriteByte(0xDB); W16(o, 67); o.WriteByte((byte)t);
                for (int k = 0; k < 64; k++) o.WriteByte((byte)Math.Max(1, Math.Min(255, qt[t][JpegInfo.ZigZag[k]])));
            }
            o.WriteByte(0xFF); o.WriteByte(progressive ? (byte)0xC2 : (byte)0xC0);
            W16(o, 8 + 3 * comps.Length); o.WriteByte(8); W16(o, H); W16(o, W); o.WriteByte((byte)comps.Length);
            foreach (var c in comps) { o.WriteByte((byte)c.Id); o.WriteByte((byte)((c.H << 4) | c.V)); o.WriteByte((byte)c.Tq); }
        }

        // ------------------------------------------------------------------ entrópia-kódolás  EN: entropy coding
        interface ISink
        {
            void Sym(int slot, int sym);
            void Bits(int value, int n);
        }

        sealed class Counter : ISink
        {
            public readonly long[][] Freq = { new long[257], new long[257], new long[257], new long[257] };
            public void Sym(int slot, int sym) => Freq[slot][sym]++;
            public void Bits(int value, int n) { }
        }

        sealed class Writer : ISink
        {
            readonly Stream o;
            readonly Huff[] tables;
            ulong acc; int nbits;
            public Writer(Stream o, Huff[] tables) { this.o = o; this.tables = tables; }
            public void Sym(int slot, int sym) { var t = tables[slot]; Bits(t.Code[sym], t.Size[sym]); }
            public void Bits(int value, int n)
            {
                if (n == 0) return;
                acc = (acc << n) | ((uint)value & ((1u << n) - 1));
                nbits += n;
                while (nbits >= 8)
                {
                    byte b = (byte)(acc >> (nbits - 8));
                    o.WriteByte(b);
                    if (b == 0xFF) o.WriteByte(0);
                    nbits -= 8;
                }
                acc &= (1UL << nbits) - 1;
            }
            public void Flush()
            {
                int pad = (8 - nbits % 8) % 8;
                if (pad > 0) Bits((1 << pad) - 1, pad);
            }
        }

        sealed class Huff
        {
            public byte[] BitsCount = new byte[17];
            public byte[] Vals;
            public int[] Code = new int[256];
            public int[] Size = new int[256];
        }

        /// <summary>Optimális Huffman-tábla (az IJG libjpeg jpeg_gen_optimal_table algoritmusa, 16 bites korláttal).</summary>
        // EN: Optimal Huffman table (IJG libjpeg jpeg_gen_optimal_table algorithm, 16-bit length limit).
        static Huff BuildHuff(long[] freqIn)
        {
            var freq = new long[257];
            Array.Copy(freqIn, freq, 256);
            bool any = false;
            for (int i = 0; i < 256; i++) if (freq[i] != 0) { any = true; break; }
            if (!any) freq[0] = 1;
            freq[256] = 1;
            var codesize = new int[257];
            var others = new int[257];
            for (int i = 0; i < 257; i++) others[i] = -1;
            while (true)
            {
                int c1 = -1; long v = long.MaxValue;
                for (int i = 0; i <= 256; i++) if (freq[i] != 0 && freq[i] <= v) { v = freq[i]; c1 = i; }
                int c2 = -1; v = long.MaxValue;
                for (int i = 0; i <= 256; i++) if (freq[i] != 0 && freq[i] <= v && i != c1) { v = freq[i]; c2 = i; }
                if (c2 < 0) break;
                freq[c1] += freq[c2]; freq[c2] = 0;
                codesize[c1]++;
                while (others[c1] >= 0) { c1 = others[c1]; codesize[c1]++; }
                others[c1] = c2;
                codesize[c2]++;
                while (others[c2] >= 0) { c2 = others[c2]; codesize[c2]++; }
            }
            var bits = new int[33];
            for (int i = 0; i <= 256; i++)
                if (codesize[i] > 0) bits[Math.Min(codesize[i], 32)]++;
            for (int i = 32; i > 16; i--)
                while (bits[i] > 0)
                {
                    int j = i - 2;
                    while (bits[j] == 0) j--;
                    bits[i] -= 2; bits[i - 1]++; bits[j + 1] += 2; bits[j]--;
                }
            int top = 16;
            while (bits[top] == 0) top--;
            bits[top]--;   // a lefoglalt kódpont eltávolítása  EN: remove the reserved code point
            var h = new Huff();
            for (int i = 1; i <= 16; i++) h.BitsCount[i] = (byte)bits[i];
            var vals = new System.Collections.Generic.List<byte>();
            for (int len = 1; len <= 32; len++)
                for (int s = 0; s < 256; s++)
                    if (codesize[s] == len) vals.Add((byte)s);
            int total = 0;
            for (int i = 1; i <= 16; i++) total += bits[i];
            h.Vals = vals.GetRange(0, total).ToArray();
            int code = 0, k = 0;
            for (int len = 1; len <= 16; len++)
            {
                for (int i = 0; i < bits[len]; i++) { h.Code[h.Vals[k]] = code; h.Size[h.Vals[k]] = len; code++; k++; }
                code <<= 1;
            }
            return h;
        }

        static void WriteDht(Stream o, int tc, int th, Huff h)
        {
            o.WriteByte(0xFF); o.WriteByte(0xC4);
            W16(o, 2 + 1 + 16 + h.Vals.Length);
            o.WriteByte((byte)((tc << 4) | th));
            for (int i = 1; i <= 16; i++) o.WriteByte(h.BitsCount[i]);
            o.Write(h.Vals, 0, h.Vals.Length);
        }

        static int NBits(int v)
        {
            if (v < 0) v = -v;
            int n = 0;
            while (v != 0) { n++; v >>= 1; }
            return n;
        }

        /// <summary>
        /// Egy szken: interleavedDcAc = true esetén MCU-sorrend (alapvonalas teljes szken, vagy progresszív DC szken);
        /// különben egy komponens Ss..Se sávja EOB-futamokkal (progresszív AC első szken, Al = 0).
        /// Huffman-rés (slot): 0/1 = DC fényerő/szín, 2/3 = AC fényerő/szín; egykomponensű AC szkenben 2.
        /// EN: One scan: with interleavedDcAc = true in MCU order (full baseline scan or progressive DC scan);
        ///     otherwise the Ss..Se band of one component with EOB runs (progressive first AC scan, Al = 0).
        ///     Huffman slot: 0/1 = DC luma/chroma, 2/3 = AC luma/chroma; 2 in a single-component AC scan.
        /// </summary>
        static void EncodeScan(Stream o, Comp[] comps, int[] idx, int ss, int se, int mcusX, int mcusY, bool interleavedDcAc)
        {
            bool progressiveAc = !interleavedDcAc;
            bool dcOnly = interleavedDcAc && se == 0;
            // 1. menet: statisztika  EN: pass 1: statistics
            var cnt = new Counter();
            RunScan(cnt, comps, idx, ss, se, mcusX, mcusY, progressiveAc);
            var tables = new Huff[4];
            for (int s = 0; s < 4; s++)
            {
                bool used = false;
                for (int i = 0; i < 257; i++) if (cnt.Freq[s][i] != 0) { used = true; break; }
                if (used) tables[s] = BuildHuff(cnt.Freq[s]);
            }
            if (tables[0] != null) WriteDht(o, 0, 0, tables[0]);
            if (tables[1] != null) WriteDht(o, 0, 1, tables[1]);
            if (tables[2] != null) WriteDht(o, 1, 0, tables[2]);
            if (tables[3] != null) WriteDht(o, 1, 1, tables[3]);
            // SOS
            o.WriteByte(0xFF); o.WriteByte(0xDA);
            W16(o, 6 + 2 * idx.Length);
            o.WriteByte((byte)idx.Length);
            foreach (int ci in idx)
            {
                var c = comps[ci];
                int td = progressiveAc ? 0 : (c.Tq == 0 ? 0 : 1);
                int ta = dcOnly ? 0 : (progressiveAc ? 0 : (c.Tq == 0 ? 0 : 1));
                o.WriteByte((byte)c.Id);
                o.WriteByte((byte)((td << 4) | ta));
            }
            o.WriteByte((byte)ss); o.WriteByte((byte)se); o.WriteByte(0);
            // 2. menet: kiírás  EN: pass 2: output
            var w = new Writer(o, tables);
            RunScan(w, comps, idx, ss, se, mcusX, mcusY, progressiveAc);
            w.Flush();
        }

        static void RunScan(ISink sink, Comp[] comps, int[] idx, int ss, int se, int mcusX, int mcusY, bool progressiveAc)
        {
            if (progressiveAc)
            {
                var c = comps[idx[0]];
                int eobrun = 0;
                const int slot = 2;
                for (int by = 0; by < c.NiBlocksH; by++)
                    for (int bx = 0; bx < c.NiBlocksW; bx++)
                    {
                        int off = (by * c.BlocksW + bx) * 64;
                        int r = 0;
                        for (int k = ss; k <= se; k++)
                        {
                            int v = c.Coef[off + k];
                            if (v == 0) { r++; continue; }
                            if (eobrun > 0) { EmitEobrun(sink, slot, eobrun); eobrun = 0; }
                            while (r > 15) { sink.Sym(slot, 0xF0); r -= 16; }
                            int n = NBits(v);
                            sink.Sym(slot, (r << 4) | n);
                            sink.Bits(v < 0 ? v - 1 : v, n);
                            r = 0;
                        }
                        if (r > 0)
                        {
                            eobrun++;
                            if (eobrun == 0x7FFF) { EmitEobrun(sink, slot, eobrun); eobrun = 0; }
                        }
                    }
                if (eobrun > 0) EmitEobrun(sink, slot, eobrun);
                return;
            }

            var pred = new int[comps.Length];
            bool single = idx.Length == 1;
            if (single)
            {
                var c = comps[idx[0]];
                for (int by = 0; by < c.NiBlocksH; by++)
                    for (int bx = 0; bx < c.NiBlocksW; bx++)
                        EncodeBlock(sink, c, (by * c.BlocksW + bx) * 64, ref pred[idx[0]], se);
                return;
            }
            for (int my = 0; my < mcusY; my++)
                for (int mx = 0; mx < mcusX; mx++)
                    foreach (int ci in idx)
                    {
                        var c = comps[ci];
                        for (int v = 0; v < c.V; v++)
                            for (int h = 0; h < c.H; h++)
                            {
                                int bx = mx * c.H + h, by = my * c.V + v;
                                EncodeBlock(sink, c, (by * c.BlocksW + bx) * 64, ref pred[ci], se);
                            }
                    }
        }

        static void EmitEobrun(ISink sink, int slot, int eobrun)
        {
            int n = NBits(eobrun) - 1;
            sink.Sym(slot, n << 4);
            if (n > 0) sink.Bits(eobrun, n);
        }

        static void EncodeBlock(ISink sink, Comp c, int off, ref int pred, int se)
        {
            int dcSlot = c.Tq == 0 ? 0 : 1, acSlot = c.Tq == 0 ? 2 : 3;
            int dc = c.Coef[off];
            int diff = dc - pred; pred = dc;
            int n = NBits(diff);
            sink.Sym(dcSlot, n);
            if (n > 0) sink.Bits(diff < 0 ? diff - 1 : diff, n);
            if (se == 0) return;
            int r = 0;
            for (int k = 1; k <= 63; k++)
            {
                int v = c.Coef[off + k];
                if (v == 0) { r++; continue; }
                while (r > 15) { sink.Sym(acSlot, 0xF0); r -= 16; }
                n = NBits(v);
                sink.Sym(acSlot, (r << 4) | n);
                sink.Bits(v < 0 ? v - 1 : v, n);
                r = 0;
            }
            if (r > 0) sink.Sym(acSlot, 0);
        }
    }
}
