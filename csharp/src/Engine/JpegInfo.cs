using System;
using System.Collections.Generic;
using System.IO;

namespace PicSaveComp.Engine
{
    /// <summary>JPEG fejléc-elemző: kvantálási táblák, komponensek, almintavételezés, metaadat-szegmensek.</summary>
    // EN: JPEG header parser: quantization tables, components, subsampling, metadata segments.
    public sealed class JpegInfo
    {
        public int Width, Height;
        public int Components;
        public bool Progressive;
        /// <summary>0 = 4:4:4, 1 = 4:2:2, 2 = 4:2:0</summary>
        // EN: subsampling: 0 = 4:4:4, 1 = 4:2:2, 2 = 4:2:0
        public int Subsampling = 2;
        /// <summary>Kvantálási táblák természetes (soronkénti) sorrendben; index = a komponensek sorrendje szerinti tábla (0 = fényerő, 1 = szín).</summary>
        // EN: Quantization tables in natural (row-major) order; index = table in component order (0 = luma, 1 = chroma).
        public readonly Dictionary<int, int[]> QTables = new Dictionary<int, int[]>();
        public bool IsAdobeTransformNone;

        public static readonly int[] ZigZag =
        {
            0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
            12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
            35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
            58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
        };

        /// <summary>Szegmensek bejárása az SOS-ig: (marker, kezdő offset, vég offset).</summary>
        // EN: Walks the segments up to SOS: (marker, start offset, end offset).
        public static IEnumerable<(int marker, int start, int end)> Segments(byte[] d)
        {
            int i = 2;
            while (i + 4 <= d.Length && d[i] == 0xFF)
            {
                int m = d[i + 1];
                if (m == 0xFF) { i++; continue; }
                if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
                int len = (d[i + 2] << 8) | d[i + 3];
                yield return (m, i, i + 2 + len);
                if (m == 0xDA) yield break;
                i += 2 + len;
            }
        }

        public static JpegInfo Parse(byte[] d)
        {
            if (d.Length < 4 || d[0] != 0xFF || d[1] != 0xD8)
                throw new InvalidDataException("nem JPEG");
            var info = new JpegInfo();
            var raw = new Dictionary<int, int[]>();
            var compTq = new List<int>();
            var compHV = new List<(int h, int v)>();
            bool sof = false;
            foreach (var (m, a, b) in Segments(d))
            {
                int p = a + 4;
                if (m == 0xDB)
                {
                    while (p < b)
                    {
                        int pq = d[p] >> 4, tq = d[p] & 15; p++;
                        var t = new int[64];
                        for (int k = 0; k < 64; k++)
                        {
                            int v = pq == 0 ? d[p++] : (d[p++] << 8) | d[p++];
                            t[ZigZag[k]] = v;
                        }
                        raw[tq] = t;
                    }
                }
                else if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC)
                {
                    if (m != 0xC0 && m != 0xC1 && m != 0xC2)
                        throw new InvalidDataException("nem támogatott JPEG típus (aritmetikai/veszteségmentes)");
                    sof = true;
                    info.Progressive = m == 0xC2;
                    info.Height = (d[p + 1] << 8) | d[p + 2];
                    info.Width = (d[p + 3] << 8) | d[p + 4];
                    info.Components = d[p + 5];
                    for (int c = 0; c < info.Components; c++)
                    {
                        int q = p + 6 + c * 3;
                        compHV.Add((d[q + 1] >> 4, d[q + 1] & 15));
                        compTq.Add(d[q + 2]);
                    }
                }
                else if (m == 0xEE && b - a >= 16 && d[a + 4] == (byte)'A' && d[a + 5] == (byte)'d')
                {
                    info.IsAdobeTransformNone = d[a + 15] == 0;
                }
            }
            if (!sof) throw new InvalidDataException("hiányzó SOF szegmens");
            // táblák a komponensek sorrendjében: 0 = fényerő, 1 = szín
            // EN: tables in component order: 0 = luma, 1 = chroma
            if (compTq.Count > 0 && raw.TryGetValue(compTq[0], out var t0)) info.QTables[0] = t0;
            if (compTq.Count > 1 && raw.TryGetValue(compTq[1], out var t1)) info.QTables[1] = t1;
            if (info.Components == 3)
            {
                var (h0, v0) = compHV[0];
                bool chromaOne = compHV[1] == (1, 1) && compHV[2] == (1, 1);
                if (chromaOne && h0 == 1 && v0 == 1) info.Subsampling = 0;
                else if (chromaOne && h0 == 2 && v0 == 1) info.Subsampling = 1;
                else info.Subsampling = 2;
            }
            return info;
        }

        /// <summary>APP1..APP13, APP15 és COM szegmensek (EXIF, XMP, ICC, Photoshop…). APP0 és APP14 kimarad.</summary>
        // EN: APP1..APP13, APP15 and COM segments (EXIF, XMP, ICC, Photoshop…). APP0 and APP14 are skipped.
        public static List<byte[]> MetadataSegments(byte[] d)
        {
            var list = new List<byte[]>();
            foreach (var (m, a, b) in Segments(d))
            {
                if ((m >= 0xE1 && m <= 0xEF && m != 0xEE) || m == 0xFE)
                {
                    var seg = new byte[b - a];
                    Buffer.BlockCopy(d, a, seg, 0, seg.Length);
                    if (m == 0xFE && System.Text.Encoding.ASCII.GetString(seg).Contains("PicSaveComp")) continue;
                    list.Add(seg);
                }
            }
            return list;
        }

        /// <summary>Az új fájl saját APPn/COM szegmenseit lecseréli a megadottakra (APP0 marad).</summary>
        // EN: Replaces the new file's own APPn/COM segments with the given ones (APP0 stays).
        public static byte[] InjectSegments(byte[] d, List<byte[]> segs)
        {
            byte[] app0 = null;
            var body = new MemoryStream();
            int restStart = -1;
            foreach (var (m, a, b) in Segments(d))
            {
                if (m == 0xE0 && app0 == null && restStart < 0)
                {
                    app0 = new byte[b - a];
                    Buffer.BlockCopy(d, a, app0, 0, app0.Length);
                    continue;
                }
                if ((m >= 0xE0 && m <= 0xEF) || m == 0xFE) continue;
                if (restStart < 0) restStart = a;
                if (m == 0xDA) { body.Write(d, a, d.Length - a); break; }
                body.Write(d, a, b - a);
            }
            if (restStart < 0) return d;
            var o = new MemoryStream(d.Length + 65536);
            o.WriteByte(0xFF); o.WriteByte(0xD8);
            if (app0 != null) o.Write(app0, 0, app0.Length);
            foreach (var s in segs) o.Write(s, 0, s.Length);
            body.Position = 0; body.CopyTo(o);
            return o.ToArray();
        }

        public static byte[] Comment(string text)
        {
            var p = System.Text.Encoding.ASCII.GetBytes(text + "\0");
            var seg = new byte[p.Length + 4];
            seg[0] = 0xFF; seg[1] = 0xFE;
            seg[2] = (byte)((p.Length + 2) >> 8); seg[3] = (byte)((p.Length + 2) & 255);
            Buffer.BlockCopy(p, 0, seg, 4, p.Length);
            return seg;
        }
    }
}
