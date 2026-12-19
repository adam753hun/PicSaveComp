using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using PicSaveComp.Engine;

namespace PicSaveComp.UI
{
    public sealed class MainForm : Form
    {
        const string Custom = "Egyéni";

        sealed class Item
        {
            public string Src, Rel;
            public long Size;
            public Result Result;
            public ListViewItem Row;
        }

        readonly List<Item> items = new List<Item>();
        CancellationTokenSource cts;
        bool running;
        DateTime t0;
        HelpForm helpForm;

        // vezérlők  EN: controls
        CheckBox chkRecursive, chkMeta, chkTime, chkProg;
        RadioButton rbFolder, rbInplace;
        TextBox txtOut;
        Button btnBrowse, btnStart, btnStop;
        ComboBox cbPreset, cbEncoder;
        NumericUpDown numSsim, numP1, numWorkers;
        ListView list;
        ProgressBar progress;
        Label lblSummary;

        public MainForm()
        {
            Text = $"{AppInfo.Name} {AppInfo.Version} – JPEG újratömörítő";
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            Font = new Font("Segoe UI", 9f);
            AutoScaleMode = AutoScaleMode.Dpi;
            Size = new Size(1120, 720);
            MinimumSize = new Size(900, 540);
            StartPosition = FormStartPosition.CenterScreen;
            KeyPreview = true;
            Build();
            ApplyPreset();
        }

        // ------------------------------------------------------------------ felépítés  EN: layout
        void Build()
        {
            var menu = new MenuStrip();
            var mFile = new ToolStripMenuItem("Fájl");
            mFile.DropDownItems.Add(new ToolStripMenuItem("Fájlok hozzáadása…", null, (s, e) => AddFiles()) { ShortcutKeys = Keys.Control | Keys.O });
            mFile.DropDownItems.Add("Mappa hozzáadása…", null, (s, e) => AddFolder());
            mFile.DropDownItems.Add("Lista törlése", null, (s, e) => ClearList());
            mFile.DropDownItems.Add(new ToolStripSeparator());
            mFile.DropDownItems.Add("Kilépés", null, (s, e) => Close());
            var mTools = new ToolStripMenuItem("Eszközök");
            mTools.DropDownItems.Add("Kijelölt kép összehasonlítása", null, (s, e) => CompareSelected());
            mTools.DropDownItems.Add("Két tetszőleges kép összehasonlítása…", null, (s, e) => new CompareForm(null, null, null).Show(this));
            var mHelp = new ToolStripMenuItem("Súgó");
            mHelp.DropDownItems.Add(new ToolStripMenuItem("Segítség", null, (s, e) => ShowHelp()) { ShortcutKeys = Keys.F1 });
            mHelp.DropDownItems.Add(new ToolStripSeparator());
            mHelp.DropDownItems.Add("Névjegy", null, (s, e) => new AboutForm().ShowDialog(this));
            menu.Items.AddRange(new ToolStripItem[] { mFile, mTools, mHelp });
            MainMenuStrip = menu;

            var root = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 6, Padding = new Padding(6) };
            root.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            root.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            root.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            root.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            root.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            root.RowStyles.Add(new RowStyle(SizeType.AutoSize));

            // felső gombsor  EN: top button row
            var top = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, ColumnCount = 2 };
            top.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            top.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            var left = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, WrapContents = false };
            left.Controls.Add(Btn("Fájlok hozzáadása…", AddFiles));
            left.Controls.Add(Btn("Mappa hozzáadása…", AddFolder));
            left.Controls.Add(Btn("Lista törlése", ClearList));
            chkRecursive = new CheckBox { Text = "Almappákkal együtt", Checked = true, AutoSize = true, Margin = new Padding(12, 7, 3, 3) };
            left.Controls.Add(chkRecursive);
            var right = new FlowLayoutPanel { AutoSize = true, WrapContents = false };
            right.Controls.Add(Btn("Összehasonlítás", CompareSelected));
            right.Controls.Add(Btn("Súgó", ShowHelp));
            right.Controls.Add(Btn("Névjegy", () => new AboutForm().ShowDialog(this)));
            top.Controls.Add(left, 0, 0);
            top.Controls.Add(right, 1, 0);
            root.Controls.Add(top);

            // kimenet  EN: output
            var gOut = new GroupBox { Text = "Kimenet", Dock = DockStyle.Fill, AutoSize = true, Padding = new Padding(8, 4, 8, 6) };
            var tOut = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, ColumnCount = 3 };
            tOut.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            tOut.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            tOut.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            rbFolder = new RadioButton { Text = "Külön mappába:", Checked = true, AutoSize = true, Margin = new Padding(3, 6, 3, 3) };
            rbInplace = new RadioButton { Text = "Eredeti fájlok felülírása", AutoSize = true };
            txtOut = new TextBox { Dock = DockStyle.Fill, Margin = new Padding(3, 4, 3, 3) };
            btnBrowse = Btn("Tallózás…", PickOut);
            rbFolder.CheckedChanged += (s, e) => { txtOut.Enabled = btnBrowse.Enabled = rbFolder.Checked; };
            tOut.Controls.Add(rbFolder, 0, 0); tOut.Controls.Add(txtOut, 1, 0); tOut.Controls.Add(btnBrowse, 2, 0);
            tOut.Controls.Add(rbInplace, 0, 1); tOut.SetColumnSpan(rbInplace, 3);
            gOut.Controls.Add(tOut);
            root.Controls.Add(gOut);

            // beállítások  EN: settings
            var gSet = new GroupBox { Text = "Beállítások", Dock = DockStyle.Fill, AutoSize = true, Padding = new Padding(8, 4, 8, 6) };
            var fSet = new FlowLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, FlowDirection = FlowDirection.LeftToRight };
            cbPreset = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = 90 };
            cbPreset.Items.AddRange(Settings.Presets.Select(p => (object)p.name).ToArray());
            cbPreset.Items.Add(Custom);
            cbPreset.SelectedItem = Settings.DefaultPreset;
            cbPreset.SelectedIndexChanged += (s, e) => ApplyPreset();
            numSsim = new NumericUpDown { DecimalPlaces = 3, Minimum = 0.900m, Maximum = 0.999m, Increment = 0.001m, Width = 65 };
            numP1 = new NumericUpDown { DecimalPlaces = 3, Minimum = 0.800m, Maximum = 0.999m, Increment = 0.005m, Width = 65 };
            cbEncoder = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = 250 };
            cbEncoder.Items.Add("Q-Tune (saját)");
            bool hasJ = Compressor.FindCjpegli() != null;
            if (hasJ) { cbEncoder.Items.Add("jpegli (cjpegli.exe)"); cbEncoder.Items.Add("Automatikus (Q-Tune + jpegli, a kisebb)"); }
            cbEncoder.SelectedIndex = cbEncoder.Items.Count - 1;
            chkMeta = new CheckBox { Text = "Metaadatok megőrzése (EXIF, ICC, XMP)", Checked = true, AutoSize = true };
            chkTime = new CheckBox { Text = "Dátum megőrzése", Checked = true, AutoSize = true };
            chkProg = new CheckBox { Text = "Progresszív JPEG", Checked = true, AutoSize = true };
            numWorkers = new NumericUpDown { Minimum = 1, Maximum = Environment.ProcessorCount, Value = Math.Max(1, Environment.ProcessorCount - 1), Width = 50 };
            fSet.Controls.AddRange(new Control[]
            {
                Lbl("Erősség:"), cbPreset, Lbl("   SSIM min.:"), numSsim, Lbl("   Legrosszabb 1% csempe min.:"), numP1,
                Lbl("   Kódoló:"), cbEncoder,
            });
            fSet.SetFlowBreak(cbEncoder, true);
            fSet.Controls.AddRange(new Control[] { chkMeta, chkTime, chkProg, Lbl("   Párhuzamos szálak:"), numWorkers });
            if (!hasJ) fSet.Controls.Add(new Label { Text = "(jpegli-hez: bin\\cjpegli.exe)", ForeColor = Color.Gray, AutoSize = true, Margin = new Padding(12, 6, 3, 3) });
            gSet.Controls.Add(fSet);
            root.Controls.Add(gSet);

            // lista  EN: list
            list = new ListView { Dock = DockStyle.Fill, View = View.Details, FullRowSelect = true, GridLines = false, HideSelection = false, AllowDrop = true };
            list.Columns.Add("Fájl", 420);
            list.Columns.Add("Eredeti", 85, HorizontalAlignment.Right);
            list.Columns.Add("Új", 85, HorizontalAlignment.Right);
            list.Columns.Add("Megtakarítás", 90, HorizontalAlignment.Right);
            list.Columns.Add("SSIM / p1", 110, HorizontalAlignment.Right);
            list.Columns.Add("Kódoló", 70);
            list.Columns.Add("Állapot", 200);
            list.DoubleClick += (s, e) => CompareSelected();
            list.DragEnter += (s, e) => e.Effect = e.Data.GetDataPresent(DataFormats.FileDrop) ? DragDropEffects.Copy : DragDropEffects.None;
            list.DragDrop += (s, e) => { if (e.Data.GetData(DataFormats.FileDrop) is string[] p) AddPaths(p); };
            root.Controls.Add(list);

            // alsó sáv  EN: bottom bar
            var bot = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, ColumnCount = 3 };
            bot.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            bot.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            bot.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            progress = new ProgressBar { Dock = DockStyle.Fill, Margin = new Padding(3, 6, 3, 6) };
            btnStart = Btn("Indítás", Start); btnStart.Width = 100;
            btnStop = Btn("Leállítás", Stop); btnStop.Width = 100; btnStop.Enabled = false;
            bot.Controls.Add(progress, 0, 0); bot.Controls.Add(btnStart, 1, 0); bot.Controls.Add(btnStop, 2, 0);
            root.Controls.Add(bot);
            lblSummary = new Label { Dock = DockStyle.Fill, AutoSize = true, Text = "Adj hozzá JPEG fájlokat vagy mappát (behúzással is). Dupla kattintás egy kész sorra: összehasonlítás.", Padding = new Padding(2, 2, 2, 4) };
            root.Controls.Add(lblSummary);

            Controls.Add(root);
            Controls.Add(menu);
        }

        static Button Btn(string text, Action a)
        {
            var b = new Button { Text = text, AutoSize = true, Padding = new Padding(4, 0, 4, 0) };
            b.Click += (s, e) => a();
            return b;
        }

        static Label Lbl(string t) => new Label { Text = t, AutoSize = true, Margin = new Padding(3, 6, 3, 3) };

        void ApplyPreset()
        {
            bool custom = (string)cbPreset.SelectedItem == Custom;
            numSsim.Enabled = numP1.Enabled = custom;
            if (!custom)
            {
                var st = Settings.FromPreset((string)cbPreset.SelectedItem);
                numSsim.Value = (decimal)st.SsimMin;
                numP1.Value = (decimal)st.SsimP1Min;
            }
        }

        // ------------------------------------------------------------------ lista  EN: list
        void AddPaths(IList<string> paths)
        {
            var known = new HashSet<string>(items.Select(i => i.Src), StringComparer.OrdinalIgnoreCase);
            int n = 0;
            list.BeginUpdate();
            foreach (var (src, rel) in Compressor.FindJpegs(paths, chkRecursive.Checked))
            {
                if (!known.Add(src)) continue;
                var it = new Item { Src = src, Rel = rel, Size = new FileInfo(src).Length };
                it.Row = new ListViewItem(new[] { rel, Program.Fmt(it.Size), "", "", "", "", "Vár" }) { Tag = it };
                list.Items.Add(it.Row);
                items.Add(it);
                n++;
            }
            list.EndUpdate();
            if (string.IsNullOrWhiteSpace(txtOut.Text) && paths.Count > 0)
            {
                var first = Directory.Exists(paths[0]) ? paths[0] : Path.GetDirectoryName(paths[0]);
                txtOut.Text = first.TrimEnd('\\') + "_comp";
            }
            lblSummary.Text = $"{items.Count} fájl a listán (+{n}).";
        }

        void AddFiles()
        {
            using (var d = new OpenFileDialog { Multiselect = true, Title = "JPEG fájlok", Filter = "JPEG|*.jpg;*.jpeg;*.jpe;*.jfif|Minden fájl|*.*" })
                if (d.ShowDialog(this) == DialogResult.OK) AddPaths(d.FileNames);
        }

        void AddFolder()
        {
            using (var d = new FolderBrowserDialog { Description = "Mappa kiválasztása" })
                if (d.ShowDialog(this) == DialogResult.OK) AddPaths(new[] { d.SelectedPath });
        }

        void PickOut()
        {
            using (var d = new FolderBrowserDialog { Description = "Kimeneti mappa" })
                if (d.ShowDialog(this) == DialogResult.OK) txtOut.Text = d.SelectedPath;
        }

        void ClearList()
        {
            if (running) return;
            items.Clear(); list.Items.Clear();
            lblSummary.Text = "A lista üres.";
        }

        // ------------------------------------------------------------------ futtatás  EN: running
        Settings CurrentSettings()
        {
            var st = new Settings
            {
                SsimMin = (double)numSsim.Value,
                SsimP1Min = (double)numP1.Value,
                Progressive = chkProg.Checked,
                KeepMetadata = chkMeta.Checked,
                KeepTimestamp = chkTime.Checked,
            };
            st.Encoder = cbEncoder.SelectedIndex == 0 ? EncoderKind.QTune : cbEncoder.SelectedIndex == 1 ? EncoderKind.Jpegli : EncoderKind.Auto;
            return st;
        }

        void Start()
        {
            if (running) return;
            var todo = items.Where(i => i.Result == null || i.Result.Status == Status.Error || i.Result.Status == Status.Skipped).ToList();
            if (todo.Count == 0) { MessageBox.Show(this, "Nincs feldolgozandó fájl.", AppInfo.Name); return; }
            bool inplace = rbInplace.Checked;
            if (inplace)
            {
                if (MessageBox.Show(this, $"{todo.Count} eredeti fájl felülíródik a tömörített változattal.\nEz nem vonható vissza. Folytatod?",
                        AppInfo.Name, MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes) return;
            }
            else if (string.IsNullOrWhiteSpace(txtOut.Text))
            {
                MessageBox.Show(this, "Adj meg kimeneti mappát.", AppInfo.Name); return;
            }
            var st = CurrentSettings();
            string outDir = txtOut.Text.Trim();
            foreach (var it in todo) it.Row.SubItems[6].Text = "Sorban áll";
            running = true;
            btnStart.Enabled = false; btnStop.Enabled = true;
            progress.Maximum = todo.Count; progress.Value = 0;
            t0 = DateTime.Now;
            cts = new CancellationTokenSource();
            var token = cts.Token;
            int workers = (int)numWorkers.Value;
            Task.Run(() =>
            {
                try
                {
                    Parallel.ForEach(todo, new ParallelOptions { MaxDegreeOfParallelism = workers }, (it, state) =>
                    {
                        if (token.IsCancellationRequested)
                        {
                            BeginInvoke((Action)(() => { it.Row.SubItems[6].Text = "Kihagyva"; Step(); }));
                            return;
                        }
                        BeginInvoke((Action)(() => it.Row.SubItems[6].Text = "Feldolgozás…"));
                        string dst = inplace ? it.Src : Path.Combine(outDir, it.Rel);
                        var r = Compressor.CompressFile(it.Src, dst, st, token);
                        BeginInvoke((Action)(() => Done(it, r)));
                    });
                }
                finally { BeginInvoke((Action)Finished); }
            });
        }

        void Step() { if (progress.Value < progress.Maximum) progress.Value++; }

        void Done(Item it, Result r)
        {
            it.Result = r;
            var s = it.Row.SubItems;
            s[1].Text = Program.Fmt(r.OrigSize);
            if (r.Status == Status.Ok || r.Status == Status.Kept)
            {
                s[2].Text = Program.Fmt(r.NewSize);
                s[3].Text = r.Saving.ToString("P1");
            }
            if (r.Status == Status.Ok)
            {
                s[4].Text = $"{r.Ssim:0.0000} / {r.SsimP1:0.000}";
                s[5].Text = Compressor.EncoderName(r.UsedEncoder);
            }
            string txt = r.Status == Status.Ok ? "Kész" : r.Status == Status.Kept ? "Eredeti marad" : r.Status == Status.Skipped ? "Kihagyva" : "Hiba";
            if (r.Status != Status.Ok && !string.IsNullOrEmpty(r.Message)) txt += " – " + r.Message;
            s[6].Text = txt;
            it.Row.ForeColor = r.Status == Status.Error ? Color.FromArgb(176, 0, 32) : r.Status == Status.Kept ? Color.Gray : SystemColors.WindowText;
            Step();
            UpdateSummary(false);
        }

        void Finished()
        {
            running = false;
            btnStart.Enabled = true; btnStop.Enabled = false;
            UpdateSummary(true);
        }

        void Stop()
        {
            cts?.Cancel();
            btnStop.Enabled = false;
            lblSummary.Text = "Leállítás… (a már futó képek még befejeződnek)";
        }

        void UpdateSummary(bool final)
        {
            var rs = items.Where(i => i.Result != null && (i.Result.Status == Status.Ok || i.Result.Status == Status.Kept)).Select(i => i.Result).ToList();
            if (rs.Count == 0) { if (final) lblSummary.Text = "Kész."; return; }
            long o = rs.Sum(r => r.OrigSize), n = rs.Sum(r => r.NewSize);
            int errs = items.Count(i => i.Result != null && i.Result.Status == Status.Error);
            var s = $"{rs.Count} kép: {Program.Fmt(o)} → {Program.Fmt(n)}  |  megtakarítás: {Program.Fmt(o - n)} ({1 - (double)n / o:P1})  |  {(DateTime.Now - t0).TotalSeconds:0} mp";
            if (errs > 0) s += $"  |  {errs} hiba";
            lblSummary.Text = (final ? "Kész. " : "") + s;
        }

        // ------------------------------------------------------------------ összehasonlítás, súgó  EN: comparison, help
        void CompareSelected()
        {
            if (list.SelectedItems.Count == 0)
            {
                MessageBox.Show(this, "Jelölj ki egy feldolgozott sort a listában,\nvagy használd az Eszközök → Két tetszőleges kép összehasonlítása menüt.", AppInfo.Name);
                return;
            }
            var it = (Item)list.SelectedItems[0].Tag;
            if (it.Result == null || it.Result.Status != Status.Ok)
            {
                MessageBox.Show(this, "Ehhez a sorhoz még nincs tömörített kép.", AppInfo.Name); return;
            }
            if (Compressor.PathsEqual(it.Src, it.Result.Dst))
            {
                MessageBox.Show(this, "A fájl helyben felül lett írva, nincs mihez hasonlítani.", AppInfo.Name); return;
            }
            new CompareForm(it.Src, it.Result.Dst, (Compressor.EncoderName(it.Result.UsedEncoder), it.Result.Ssim)).Show(this);
        }

        void ShowHelp()
        {
            if (helpForm == null || helpForm.IsDisposed) helpForm = new HelpForm();
            if (!helpForm.Visible) helpForm.Show(this);
            helpForm.Activate();
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            cts?.Cancel();
            base.OnFormClosing(e);
        }
    }
}
