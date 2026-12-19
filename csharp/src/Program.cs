using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using PicSaveComp.Engine;

namespace PicSaveComp
{
    static class Program
    {
        [DllImport("kernel32.dll")] static extern bool AttachConsole(int pid);

        [STAThread]
        static int Main(string[] args)
        {
            if (args.Length == 3 && args[0] == "--ssim")
            {
                AttachConsole(-1);
                var ia = ImageIO.Load(args[1]); var ib = ImageIO.Load(args[2]);
                var (s, p1) = new SsimRef(ImageIO.Luma(ia), ia.Width, ia.Height).Compare(ImageIO.Luma(ib));
                Console.WriteLine($"\nssim={s:0.000000} p1={p1:0.000000}");
                return 0;
            }
            if (args.Contains("--batch") || args.Contains("--bench"))
            {
                AttachConsole(-1);
                try
                {
                    Console.OutputEncoding = Encoding.UTF8;
                }
                catch { }
                Console.WriteLine();
                return args.Contains("--bench") ? Bench(args) : Batch(args);
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
#if DEBUG
            if (args.Length >= 2 && args[0] == "--uishot") { UiShot(args); return 0; }
#endif
            Application.Run(new UI.MainForm());
            return 0;
        }

        static string Opt(string[] a, string name, string def = null)
        {
            int i = Array.IndexOf(a, name);
            return i >= 0 && i + 1 < a.Length ? a[i + 1] : def;
        }

        static List<string> Positional(string[] a)
        {
            var withValue = new HashSet<string> { "--out", "--preset", "--encoder", "--workers", "--log" };
            var res = new List<string>();
            for (int i = 0; i < a.Length; i++)
            {
                if (withValue.Contains(a[i])) { i++; continue; }
                if (a[i].StartsWith("--")) continue;
                res.Add(a[i]);
            }
            return res;
        }

        static Settings SettingsFromArgs(string[] a)
        {
            var st = Settings.FromPreset(Opt(a, "--preset", Settings.DefaultPreset));
            var enc = (Opt(a, "--encoder", "auto") ?? "auto").ToLowerInvariant();
            st.Encoder = enc == "qtune" ? EncoderKind.QTune : enc == "jpegli" ? EncoderKind.Jpegli
                       : (Compressor.FindCjpegli() != null ? EncoderKind.Auto : EncoderKind.QTune);
            return st;
        }

        /// <summary>PicSaveComp.exe --batch BEMENET… --out MAPPA [--preset Normál] [--encoder auto|qtune|jpegli] [--workers N] [--log naplo.txt]</summary>
        // EN: Command-line batch mode: --batch INPUT… --out FOLDER [options]
        static int Batch(string[] a)
        {
            var outDir = Opt(a, "--out");
            if (outDir == null) { Console.WriteLine("Hiányzik: --out MAPPA"); return 2; }
            var st = SettingsFromArgs(a);
            int workers = int.TryParse(Opt(a, "--workers"), out var w) ? w : Math.Max(1, Environment.ProcessorCount - 1);
            var jobs = Compressor.FindJpegs(Positional(a), true).ToList();
            var lines = new List<string> { $"{AppInfo.Name} {AppInfo.Version} ({AppInfo.Edition}) – {jobs.Count} fájl, {Opt(a, "--preset", Settings.DefaultPreset)}, {Compressor.EncoderName(st.Encoder)}" };
            var results = new Result[jobs.Count];
            var t0 = DateTime.Now;
            Parallel.For(0, jobs.Count, new ParallelOptions { MaxDegreeOfParallelism = workers }, i =>
            {
                results[i] = Compressor.CompressFile(jobs[i].src, Path.Combine(outDir, jobs[i].rel), st, CancellationToken.None);
            });
            long o = 0, n = 0;
            foreach (var r in results)
            {
                if (r.Status == Status.Ok || r.Status == Status.Kept) { o += r.OrigSize; n += r.NewSize; }
                lines.Add($"{r.Status,-7} {Compressor.EncoderName(r.UsedEncoder),-7} {r.OrigSize,10} -> {r.NewSize,10}  {r.Saving,6:P1}  {r.Src}  {r.Message}");
            }
            lines.Add($"Összesen: {Fmt(o)} -> {Fmt(n)}  ({(o > 0 ? 1 - (double)n / o : 0):P1} megtakarítás)  {(DateTime.Now - t0).TotalSeconds:0} mp");
            var text = string.Join(Environment.NewLine, lines);
            var log = Opt(a, "--log");
            if (log != null) File.WriteAllText(log, text + Environment.NewLine, new UTF8Encoding(false));
            Console.WriteLine(text);
            return 0;
        }

        /// <summary>Belső összemérés (fejlesztéshez): --bench NYERS_MAPPA ÖSSZEVETENDŐ_MAPPA [--preset] [--encoder] [--log]</summary>
        // EN: Internal benchmark (development): --bench RAW_FOLDER REFERENCE_FOLDER [--preset] [--encoder] [--log]
        static int Bench(string[] a)
        {
            var pos = Positional(a);
            string raw = pos[0], other = pos[1];
            var st = SettingsFromArgs(a);
            int workers = int.TryParse(Opt(a, "--workers"), out var w) ? w : Math.Max(1, Environment.ProcessorCount - 1);
            var pairs = Directory.EnumerateFiles(raw, "*.jpg", SearchOption.AllDirectories)
                .Select(f => (f, m: Path.Combine(other, f.Substring(raw.TrimEnd('\\').Length + 1))))
                .Where(p => File.Exists(p.m)).ToList();
            var rows = new (string grp, long raw, long oth, long ours, double s, double p1, double os, double op1)[pairs.Count];
            var t0 = DateTime.Now;
            Parallel.For(0, pairs.Count, new ParallelOptions { MaxDegreeOfParallelism = workers }, i =>
            {
                var data = File.ReadAllBytes(pairs[i].f);
                var oc = Compressor.CompressBytes(data, st, CancellationToken.None);
                bool good = oc.Data != null && oc.Data.Length < data.Length;
                var img = ImageIO.Decode(data, true);
                var rf = new SsimRef(ImageIO.Luma(img), img.Width, img.Height);
                var (os, op1) = rf.Compare(ImageIO.Luma(ImageIO.Load(pairs[i].m)));
                string grp = pairs[i].f.Substring(raw.TrimEnd('\\').Length + 1).Split('\\')[0];
                rows[i] = (grp, data.Length, new FileInfo(pairs[i].m).Length, good ? oc.Data.Length : data.Length,
                           good ? oc.Ssim : 1, good ? oc.P1 : 1, os, op1);
            });
            var sb = new StringBuilder();
            sb.AppendLine($"{pairs.Count} pár, {Compressor.EncoderName(st.Encoder)}, SSIM>={st.SsimMin} p1>={st.SsimP1Min}, {(DateTime.Now - t0).TotalSeconds:0} mp");
            sb.AppendLine($"{"csoport",-12}{"db",5}{"nyers MB",10}{"másik MB",10}{"C# MB",9}{"más SSIM",10}{"C# SSIM",9}{"más p1",8}{"C# p1",8}  megtakarítás másik / C#");
            foreach (var g in rows.GroupBy(r => r.grp).Concat(new[] { rows.GroupBy(r => "ÖSSZES").First() }))
            {
                double R = g.Sum(r => r.raw) / 1e6, O = g.Sum(r => r.oth) / 1e6, U = g.Sum(r => r.ours) / 1e6;
                sb.AppendLine($"{g.Key,-12}{g.Count(),5}{R,10:0.0}{O,10:0.0}{U,9:0.0}{g.Average(r => r.os),10:0.0000}{g.Average(r => r.s),9:0.0000}{g.Average(r => r.op1),8:0.000}{g.Average(r => r.p1),8:0.000}  {1 - O / R,6:P1} / {1 - U / R,6:P1}");
            }
            Console.WriteLine(sb.ToString());
            var log = Opt(a, "--log");
            if (log != null) File.WriteAllText(log, sb.ToString(), new UTF8Encoding(false));
            return 0;
        }

#if DEBUG
        // Fejlesztői ellenőrzés: --uishot KIMENETI_MAPPA [eredeti.jpg tömörített.jpg]
        // EN: Developer check (Debug build only): --uishot OUTPUT_FOLDER [original.jpg compressed.jpg]
        static void UiShot(string[] a)
        {
            string dir = a[1];
            Directory.CreateDirectory(dir);
            void Shot(Form f, string name, Action after = null)
            {
                f.StartPosition = FormStartPosition.Manual;
                f.Location = new System.Drawing.Point(-4000, 0);
                f.ShowInTaskbar = false;
                f.Show();
                for (int i = 0; i < 20; i++) { Application.DoEvents(); Thread.Sleep(30); }
                after?.Invoke();
                for (int i = 0; i < 20; i++) { Application.DoEvents(); Thread.Sleep(30); }
                using (var bmp = new System.Drawing.Bitmap(f.Width, f.Height))
                {
                    f.DrawToBitmap(bmp, new System.Drawing.Rectangle(0, 0, f.Width, f.Height));
                    bmp.Save(Path.Combine(dir, name + ".png"));
                }
                f.Hide();
            }
            Shot(new UI.MainForm(), "main");
            Shot(new UI.AboutForm(), "about");
            Shot(new UI.HelpForm(), "help");
            if (a.Length >= 4)
            {
                var c = new UI.CompareForm(a[2], a[3], ("Q-Tune", 0.9851));
                Shot(c, "compare");
                var c2 = new UI.CompareForm(a[2], a[3], null);
                Shot(c2, "compare_split", () => SendKeysTo(c2, Keys.Space));
            }
        }
        static void SendKeysTo(Form f, Keys k)
        {
            var m = typeof(Control).GetMethod("OnKeyDown", System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance);
            m.Invoke(f, new object[] { new KeyEventArgs(k) });
        }
#endif

        public static string Fmt(long n) => n >= 1024 * 1024 ? $"{n / 1024.0 / 1024.0:0.00} MB" : $"{n / 1024.0:0} KB";
    }
}
