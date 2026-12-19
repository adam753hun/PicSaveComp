using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Threading;

namespace PicSaveComp.Engine
{
    public static class AppInfo
    {
        public const string Name = "PicSaveComp";
        public const string Version = "1.2";
        public const string BuildDate = "2026-12-18";
        public const string Author = "Sarkament Ádám";
        public const string Company = "Dreament";
        public const string Country = "Hungary";
        public const string Edition = "C#";
    }

    public enum EncoderKind { QTune, Jpegli, Auto }

    public sealed class Settings
    {
        public double SsimMin = 0.985;
        public double SsimP1Min = 0.950;
        public EncoderKind Encoder = EncoderKind.QTune;
        public bool Progressive = true;
        public bool KeepMetadata = true;
        public bool KeepTimestamp = true;
        public double MinSaving = 0.01;
        public bool AddComment = true;

        public Settings Clone() => (Settings)MemberwiseClone();

        public static readonly (string name, double ssim, double p1)[] Presets =
        {
            ("Óvatos", 0.990, 0.965),
            ("Normál", 0.985, 0.950),
            ("Erős", 0.978, 0.930),
        };
        public const string DefaultPreset = "Normál";

        public static Settings FromPreset(string name)
        {
            var p = Presets.FirstOrDefault(x => x.name.Equals(name, StringComparison.OrdinalIgnoreCase));
            if (p.name == null) p = Presets[1];
            return new Settings { SsimMin = p.ssim, SsimP1Min = p.p1 };
        }
    }

    public enum Status { Ok, Kept, Skipped, Error }

    public sealed class Result
    {
        public string Src, Dst;
        public long OrigSize, NewSize;
        public double K, Ssim = 1, SsimP1 = 1;
        public Status Status;
        public string Message = "";
        public EncoderKind? UsedEncoder;
        public double Saving => OrigSize == 0 ? 0 : 1.0 - (double)NewSize / OrigSize;
    }

    /// <summary>Az újratömörítő motor: képenként megkeresi a legerősebb még elfogadható tömörítést.</summary>
    // EN: The recompression engine: finds, per image, the strongest still acceptable compression.
    public static class Compressor
    {
        // ---- Q-Tune paraméterek (lásd a fejlesztői jegyzetet)
        // EN: Q-Tune parameters
        static readonly int[] StdLuma =
        {
            16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55,
            14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
            18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92,
            49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99
        };
        static readonly int[] StdChroma = BuildStdChroma();
        const double LumaFloorMul = 1.05;
        const double ChromaKRatio = 0.92;
        const double KMax = 2.0;
        const int SearchSteps = 8;

        static int[] BuildStdChroma()
        {
            var t = Enumerable.Repeat(99, 64).ToArray();
            int[] top = { 17, 18, 24, 47, 18, 21, 26, 66, 24, 26, 56, 99, 47, 66, 99, 99 };
            for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) t[r * 8 + c] = top[r * 4 + c];
            return t;
        }

        static int Clamp(double v) => (int)Math.Max(1, Math.Min(255, v));

        public static (int[] luma, int[] chroma) MakeTables(int[] q0, int[] q1, double k)
        {
            var l = new int[64];
            for (int i = 0; i < 64; i++)
                l[i] = Clamp(Math.Max(Math.Round(q0[i] * (k > 0 ? LumaFloorMul : 1.0)), Math.Round(StdLuma[i] * k)));
            int[] c = null;
            if (q1 != null)
            {
                c = new int[64];
                for (int i = 0; i < 64; i++)
                    c[i] = Clamp(Math.Max(q1[i], Math.Round(StdChroma[i] * k * ChromaKRatio)));
            }
            return (l, c);
        }

        public static string FindCjpegli()
        {
            string baseDir = AppDomain.CurrentDomain.BaseDirectory;
            foreach (var sub in new[] { "bin", "jxl", "" })
            {
                var p = Path.Combine(baseDir, sub, "cjpegli.exe");
                if (File.Exists(p)) return p;
            }
            return null;
        }

        public static string EncoderName(EncoderKind? e) =>
            e == EncoderKind.QTune ? "Q-Tune" : e == EncoderKind.Jpegli ? "jpegli" : e == EncoderKind.Auto ? "Automatikus" : "";

        public sealed class Outcome
        {
            public byte[] Data;
            public double K, Ssim = 1, P1 = 1;
            public string Message = "";
            public EncoderKind? Used;
        }

        public static Outcome CompressBytes(byte[] data, Settings st, CancellationToken ct)
        {
            if (st.Encoder == EncoderKind.Auto)
            {
                Outcome best = null;
                var encs = new List<EncoderKind> { EncoderKind.QTune };
                if (FindCjpegli() != null) encs.Add(EncoderKind.Jpegli);
                foreach (var e in encs)
                {
                    var s2 = st.Clone(); s2.Encoder = e;
                    var r = CompressBytes(data, s2, ct);
                    if (r.Message == "megszakítva") return r;
                    if (r.Data != null && (best == null || best.Data == null || r.Data.Length < best.Data.Length)) best = r;
                    else if (best == null) best = r;
                }
                return best;
            }

            JpegInfo info;
            try { info = JpegInfo.Parse(data); }
            catch (Exception e) { return new Outcome { Message = e.Message }; }
            if (info.Components != 1 && info.Components != 3) return new Outcome { Message = $"nem támogatott színmód ({info.Components} csatorna, pl. CMYK)" };
            if (info.IsAdobeTransformNone && info.Components == 3) return new Outcome { Message = "nem támogatott színmód (RGB JPEG)" };
            if (!info.QTables.ContainsKey(0)) return new Outcome { Message = "nincs kvantálási tábla" };

            RasterImage img = ImageIO.Decode(data);
            bool gray = img.Channels == 1;
            int[] q0 = info.QTables[0];
            int[] q1 = gray ? null : (info.QTables.TryGetValue(1, out var t1) ? t1 : q0);
            var refSsim = new SsimRef(ImageIO.Luma(img), img.Width, img.Height);

            string tmpDir = null;
            Func<double, byte[]> encode;
            double lo, hi; double? first;
            if (st.Encoder == EncoderKind.Jpegli)
            {
                var exe = FindCjpegli();
                if (exe == null) return new Outcome { Message = "cjpegli.exe nem található (bin mappa)" };
                tmpDir = Path.Combine(Path.GetTempPath(), "pscomp_" + Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(tmpDir);
                string inTmp = Path.Combine(tmpDir, "in.jpg"), outTmp = Path.Combine(tmpDir, "out.jpg");
                File.WriteAllBytes(inTmp, data);
                string cs = gray ? null : (info.Subsampling == 0 ? "444" : info.Subsampling == 1 ? "422" : "420");
                encode = d =>
                {
                    var args = $"\"{inTmp}\" \"{outTmp}\" --distance={d.ToString("0.000", System.Globalization.CultureInfo.InvariantCulture)} --progressive_level=2"
                               + (cs != null ? $" --chroma_subsampling={cs}" : "");
                    var psi = new ProcessStartInfo(exe, args) { CreateNoWindow = true, UseShellExecute = false, RedirectStandardError = true, RedirectStandardOutput = true };
                    using (var p = Process.Start(psi))
                    {
                        p.StandardOutput.ReadToEnd(); p.StandardError.ReadToEnd();
                        p.WaitForExit();
                        if (p.ExitCode != 0) throw new Exception("cjpegli hiba: " + p.ExitCode);
                    }
                    return File.ReadAllBytes(outTmp);
                };
                lo = 0.3; hi = 4.0; first = null;
            }
            else
            {
                encode = k =>
                {
                    var (l, c) = MakeTables(q0, q1, k);
                    return JpegEncoder.Encode(img, l, c, info.Subsampling, st.Progressive);
                };
                lo = 0.0; hi = KMax; first = 0.0;
            }

            try
            {
                Func<double, (byte[] enc, double s, double p1)> trial = x =>
                {
                    var enc = encode(x);
                    var dec = ImageIO.Decode(enc, forceRgb: true);
                    var (s, p1) = refSsim.Compare(ImageIO.Luma(dec));
                    return (enc, s, p1);
                };
                Func<double, double, bool> ok = (s, p1) => s >= st.SsimMin && p1 >= st.SsimP1Min;

                (byte[] enc, double x, double s, double p1)? best = null;
                double ls = 1, lp = 1;
                if (first.HasValue)
                {
                    var t = trial(first.Value); ls = t.s; lp = t.p1;
                    if (ok(t.s, t.p1)) best = (t.enc, first.Value, t.s, t.p1);
                }
                else
                {
                    var t = trial(lo); ls = t.s; lp = t.p1;
                    if (!ok(t.s, t.p1)) return new Outcome { Ssim = t.s, P1 = t.p1, Message = "a minőségi küszöb a legjobb minőségen sem tartható" };
                    best = (t.enc, lo, t.s, t.p1);
                }
                for (int i = 0; i < SearchSteps; i++)
                {
                    if (ct.IsCancellationRequested) return new Outcome { Message = "megszakítva" };
                    double mid = (lo + hi) / 2;
                    var t = trial(mid); ls = t.s; lp = t.p1;
                    if (ok(t.s, t.p1))
                    {
                        lo = mid;
                        if (best == null || t.enc.Length < best.Value.enc.Length) best = (t.enc, mid, t.s, t.p1);
                    }
                    else hi = mid;
                }
                if (best == null) return new Outcome { Ssim = ls, P1 = lp, Message = "a minőségi küszöb újrakódolással sem tartható" };
                var b = best.Value;
                var segs = st.KeepMetadata ? JpegInfo.MetadataSegments(data) : new List<byte[]>();
                if (st.AddComment)
                {
                    string tag = st.Encoder == EncoderKind.Jpegli ? "jpegli d" : "Q-Tune k";
                    segs.Add(JpegInfo.Comment($"Optimized by {AppInfo.Name} {AppInfo.Version} {tag}={b.x.ToString("0.000", System.Globalization.CultureInfo.InvariantCulture)}"));
                }
                return new Outcome { Data = JpegInfo.InjectSegments(b.enc, segs), K = b.x, Ssim = b.s, P1 = b.p1, Used = st.Encoder };
            }
            finally
            {
                if (tmpDir != null) try { Directory.Delete(tmpDir, true); } catch { }
            }
        }

        public static Result CompressFile(string src, string dst, Settings st, CancellationToken ct)
        {
            var r = new Result { Src = src, Dst = dst };
            try
            {
                var data = File.ReadAllBytes(src);
                r.OrigSize = data.Length;
                var o = CompressBytes(data, st, ct);
                r.K = o.K; r.Ssim = o.Ssim; r.SsimP1 = o.P1; r.UsedEncoder = o.Used;
                if (o.Message == "megszakítva") { r.Status = Status.Skipped; r.Message = o.Message; return r; }
                var dir = Path.GetDirectoryName(Path.GetFullPath(dst));
                if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
                if (o.Data == null || o.Data.Length > data.Length * (1 - st.MinSaving))
                {
                    r.Status = Status.Kept;
                    r.Message = string.IsNullOrEmpty(o.Message) ? "nincs érdemi nyereség – eredeti megtartva" : o.Message;
                    if (!PathsEqual(src, dst)) File.Copy(src, dst, true);
                    r.NewSize = r.OrigSize;
                    return r;
                }
                var tmp = dst + ".pscomp.tmp";
                File.WriteAllBytes(tmp, o.Data);
                if (st.KeepTimestamp)
                {
                    File.SetLastWriteTimeUtc(tmp, File.GetLastWriteTimeUtc(src));
                    File.SetCreationTimeUtc(tmp, File.GetCreationTimeUtc(src));
                }
                if (File.Exists(dst)) File.Delete(dst);
                File.Move(tmp, dst);
                r.NewSize = o.Data.Length;
                r.Status = Status.Ok;
            }
            catch (Exception e)
            {
                r.Status = Status.Error;
                r.Message = e.GetType().Name + ": " + e.Message;
            }
            return r;
        }

        public static bool PathsEqual(string a, string b) =>
            string.Equals(Path.GetFullPath(a).TrimEnd('\\'), Path.GetFullPath(b).TrimEnd('\\'), StringComparison.OrdinalIgnoreCase);

        static readonly string[] Exts = { ".jpg", ".jpeg", ".jpe", ".jfif" };
        public static bool IsJpeg(string p) => Exts.Contains(Path.GetExtension(p).ToLowerInvariant());

        /// <summary>(forrás, a választott gyökérhez viszonyított útvonal) párok.</summary>
        // EN: (source, path relative to the chosen root) pairs.
        public static IEnumerable<(string src, string rel)> FindJpegs(IEnumerable<string> paths, bool recursive)
        {
            foreach (var p in paths)
            {
                if (File.Exists(p))
                {
                    if (IsJpeg(p)) yield return (p, Path.GetFileName(p));
                }
                else if (Directory.Exists(p))
                {
                    var root = Path.GetFullPath(p).TrimEnd('\\');
                    var baseName = Path.GetFileName(root);
                    var files = Directory.EnumerateFiles(root, "*.*", recursive ? SearchOption.AllDirectories : SearchOption.TopDirectoryOnly)
                                         .Where(IsJpeg).OrderBy(f => f, StringComparer.OrdinalIgnoreCase);
                    foreach (var f in files)
                        yield return (f, Path.Combine(baseName, f.Substring(root.Length + 1)));
                }
            }
        }
    }
}
