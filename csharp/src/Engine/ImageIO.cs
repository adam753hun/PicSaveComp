using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading.Tasks;

namespace PicSaveComp.Engine
{
    /// <summary>Képbeolvasás a Windows beépített (GDI+) dekóderével – külső könyvtár nélkül.</summary>
    // EN: Image loading with the built-in Windows (GDI+) decoder – no external library.
    public static class ImageIO
    {
        public static RasterImage Decode(byte[] data, bool forceRgb = false)
        {
            using (var ms = new MemoryStream(data))
            using (var src = Image.FromStream(ms, false, false))
            {
                bool gray = !forceRgb && (src.PixelFormat == PixelFormat.Format8bppIndexed && IsGrayPalette(src.Palette));
                return FromImage(src, gray);
            }
        }

        public static RasterImage Load(string path, bool forceRgb = true) => Decode(File.ReadAllBytes(path), forceRgb);

        static bool IsGrayPalette(ColorPalette p)
        {
            if (p.Entries.Length != 256) return false;
            for (int i = 0; i < 256; i++)
            {
                var c = p.Entries[i];
                if (c.R != i || c.G != i || c.B != i) return false;
            }
            return true;
        }

        static RasterImage FromImage(Image src, bool gray)
        {
            int w = src.Width, h = src.Height;
            using (var bmp = new Bitmap(w, h, PixelFormat.Format24bppRgb))
            {
                using (var g = Graphics.FromImage(bmp))
                {
                    g.CompositingMode = System.Drawing.Drawing2D.CompositingMode.SourceCopy;
                    g.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.NearestNeighbor;
                    g.PixelOffsetMode = System.Drawing.Drawing2D.PixelOffsetMode.Half;
                    g.DrawImage(src, new Rectangle(0, 0, w, h), 0, 0, w, h, GraphicsUnit.Pixel);
                }
                var bd = bmp.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.ReadOnly, PixelFormat.Format24bppRgb);
                try
                {
                    var row = new byte[Math.Abs(bd.Stride)];
                    var img = new RasterImage { Width = w, Height = h, Channels = gray ? 1 : 3, Data = new byte[w * h * (gray ? 1 : 3)] };
                    for (int y = 0; y < h; y++)
                    {
                        Marshal.Copy(bd.Scan0 + y * bd.Stride, row, 0, row.Length);
                        if (gray)
                            for (int x = 0; x < w; x++) img.Data[y * w + x] = row[x * 3];
                        else
                            for (int x = 0; x < w; x++)
                            {
                                int d = (y * w + x) * 3, s = x * 3;
                                img.Data[d] = row[s + 2]; img.Data[d + 1] = row[s + 1]; img.Data[d + 2] = row[s];  // BGR -> RGB
                            }
                    }
                    return img;
                }
                finally { bmp.UnlockBits(bd); }
            }
        }

        // Fényerő táblák: round(együttható × 64 × i), összeg >> 6 – bitre egyezik a kalibrációkor használt számítással.
        // EN: Luma tables: round(coefficient × 64 × i), sum >> 6 – bit-exact with the calibration reference.
        static readonly int[] YR = Tab(0.299), YG = Tab(0.587), YB = Tab(0.114);
        static int[] Tab(double c)
        {
            var t = new int[256];
            for (int i = 0; i < 256; i++) t[i] = (int)Math.Floor(c * 64 * i + 0.5);
            return t;
        }

        /// <summary>Fényerő-csatorna (ITU-R BT.601), egész értékekre (6 bites fixpontos táblákkal),
        /// EN: Luma channel (ITU-R BT.601) as integers (6-bit fixed-point tables),
        ///     so that the quality metric matches the calibration reference exactly.
        /// hogy a minőségmérés pontosan egyezzen a kalibrációkor használt számítással.</summary>
        public static float[] Luma(RasterImage img)
        {
            var y = new float[img.Width * img.Height];
            if (img.Channels == 1)
            {
                for (int i = 0; i < y.Length; i++) y[i] = img.Data[i];
                return y;
            }
            var d = img.Data;
            Parallel.For(0, img.Height, r =>
            {
                int o = r * img.Width;
                for (int x = 0; x < img.Width; x++)
                {
                    int p = (o + x) * 3;
                    y[o + x] = (YR[d[p]] + YG[d[p + 1]] + YB[d[p + 2]]) >> 6;
                }
            });
            return y;
        }

        public static Bitmap ToBitmap(RasterImage img)
        {
            var bmp = new Bitmap(img.Width, img.Height, PixelFormat.Format24bppRgb);
            var bd = bmp.LockBits(new Rectangle(0, 0, img.Width, img.Height), ImageLockMode.WriteOnly, PixelFormat.Format24bppRgb);
            try
            {
                var row = new byte[bd.Stride];
                for (int y = 0; y < img.Height; y++)
                {
                    for (int x = 0; x < img.Width; x++)
                    {
                        int s = img.Channels == 3 ? (y * img.Width + x) * 3 : y * img.Width + x;
                        byte r = img.Data[s], g = img.Channels == 3 ? img.Data[s + 1] : r, b = img.Channels == 3 ? img.Data[s + 2] : r;
                        row[x * 3] = b; row[x * 3 + 1] = g; row[x * 3 + 2] = r;
                    }
                    Marshal.Copy(row, 0, bd.Scan0 + y * bd.Stride, row.Length);
                }
            }
            finally { bmp.UnlockBits(bd); }
            return bmp;
        }
    }
}
