using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows.Forms;
using PicSaveComp.Engine;

namespace PicSaveComp.UI
{
    /// <summary>Két kép összehasonlítása: szinkron nagyítás/mozgatás; egymás mellett, osztott és különbség nézet.</summary>
    // EN: Compares two images: synchronized zoom/pan; side-by-side, split and difference views.
    public sealed class CompareForm : Form
    {
        static readonly double[] ZoomSteps = { 0.05, 0.0625, 0.083, 0.1, 0.125, 0.167, 0.25, 0.333, 0.5, 0.667, 0.75, 1, 1.5, 2, 3, 4, 6, 8, 12, 16 };
        enum Mode { SideBySide, Split, Diff }

        static readonly Color Bg = Color.FromArgb(30, 30, 30), Bar = Color.FromArgb(43, 43, 43);

        string pathA, pathB;
        Bitmap imgA, imgB, imgDiff;
        readonly (string enc, double ssim)? info;
        double zoom = 1, cx, cy, split = 0.5;
        bool fitMode = true;
        Mode mode = Mode.SideBySide;
        Point lastMouse; bool dragging, draggingSplit;

        ViewPanel paneA, paneB;
        TableLayoutPanel body;
        Label nameA, metaA, nameB, metaB, saveBig, saveSmall, zoomLbl, status;
        RadioButton[] modeButtons;

        sealed class ViewPanel : Panel
        {
            public ViewPanel() { DoubleBuffered = true; ResizeRedraw = true; BackColor = Bg; Cursor = Cursors.SizeAll; }
        }

        public CompareForm(string a, string b, (string enc, double ssim)? info)
        {
            this.info = info;
            Text = "Összehasonlítás";
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            Font = new Font("Segoe UI", 9f);
            Size = new Size(1300, 820);
            MinimumSize = new Size(780, 480);
            StartPosition = FormStartPosition.CenterParent;
            BackColor = Bg;
            KeyPreview = true;
            Build();
            if (a != null && b != null) Shown += (s, e) => Load2(a, b);
        }

        // ------------------------------------------------------------------ UI
        void Build()
        {
            var top = new TableLayoutPanel { Dock = DockStyle.Top, Height = 74, ColumnCount = 3, BackColor = Bar, Padding = new Padding(8, 6, 8, 4) };
            top.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50));
            top.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 230));
            top.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50));
            top.Controls.Add(Card("EREDETI", Color.FromArgb(58, 123, 213), out nameA, out metaA), 0, 0);
            var mid = new Panel { Dock = DockStyle.Fill };
            saveBig = new Label { Text = "–", Dock = DockStyle.Top, Height = 36, TextAlign = ContentAlignment.MiddleCenter, Font = new Font("Segoe UI", 19f, FontStyle.Bold), ForeColor = Color.White };
            saveSmall = new Label { Text = "megtakarítás", Dock = DockStyle.Fill, TextAlign = ContentAlignment.TopCenter, ForeColor = Color.FromArgb(187, 187, 187) };
            mid.Controls.Add(saveSmall); mid.Controls.Add(saveBig);
            top.Controls.Add(mid, 1, 0);
            top.Controls.Add(Card("FELDOLGOZOTT", Color.FromArgb(224, 160, 48), out nameB, out metaB), 2, 0);

            var bar = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 36, BackColor = SystemColors.Control, Padding = new Padding(4, 4, 4, 0), WrapContents = false };
            bar.Controls.Add(TB("Eredeti…", () => Pick(true)));
            bar.Controls.Add(TB("Feldolgozott…", () => Pick(false)));
            bar.Controls.Add(new Label { Text = "   Nézet:", AutoSize = true, Margin = new Padding(3, 7, 3, 0) });
            modeButtons = new RadioButton[3];
            string[] names = { "Egymás mellett", "Osztott", "Különbség" };
            for (int i = 0; i < 3; i++)
            {
                int m = i;
                var rb = new RadioButton { Text = names[i], AutoSize = true, Checked = i == 0, Margin = new Padding(3, 6, 3, 0) };
                rb.CheckedChanged += (s, e) => { if (rb.Checked) SetMode((Mode)m); };
                modeButtons[i] = rb;
                bar.Controls.Add(rb);
            }
            bar.Controls.Add(new Label { Text = " ", Width = 16 });
            bar.Controls.Add(TB("Illesztés", Fit));
            bar.Controls.Add(TB("1:1", () => SetZoom(1, null)));
            bar.Controls.Add(TB("2×", () => SetZoom(2, null)));
            bar.Controls.Add(TB("4×", () => SetZoom(4, null)));
            bar.Controls.Add(TB("−", () => StepZoom(-1, null)));
            bar.Controls.Add(TB("+", () => StepZoom(1, null)));
            zoomLbl = new Label { Text = "100%", AutoSize = true, Margin = new Padding(8, 7, 3, 0) };
            bar.Controls.Add(zoomLbl);

            status = new Label
            {
                Dock = DockStyle.Bottom, Height = 22, BackColor = SystemColors.Control, TextAlign = ContentAlignment.MiddleLeft,
                Text = "Görgő: nagyítás  •  Húzás: mozgatás  •  Dupla katt.: illesztés/1:1  •  Billentyűk: F illesztés, 1 = 100%, +/− nagyítás, Szóköz: nézetváltás"
            };

            body = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 2, RowCount = 1, BackColor = Bg, Padding = new Padding(0), Margin = new Padding(0) };
            body.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50));
            body.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50));
            body.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            paneA = new ViewPanel { Dock = DockStyle.Fill, Margin = new Padding(0, 0, 2, 0) };
            paneB = new ViewPanel { Dock = DockStyle.Fill, Margin = new Padding(2, 0, 0, 0) };
            foreach (var p in new[] { paneA, paneB })
            {
                var pane = p;
                pane.Paint += (s, e) => PaintPane(pane, e.Graphics);
                pane.MouseDown += MouseDownH;
                pane.MouseMove += MouseMoveH;
                pane.MouseUp += (s, e) => { dragging = draggingSplit = false; };
                pane.MouseWheel += (s, e) => StepZoom(e.Delta > 0 ? 1 : -1, e.Location);
                pane.MouseEnter += (s, e) => pane.Focus();
                pane.DoubleClick += (s, e) => { if (fitMode) SetZoom(1, pane.PointToClient(MousePosition)); else Fit(); };
                pane.Resize += (s, e) => { if (fitMode) Fit(); };
            }
            body.Controls.Add(paneA, 0, 0);
            body.Controls.Add(paneB, 1, 0);

            Controls.Add(body);
            Controls.Add(status);
            Controls.Add(bar);
            Controls.Add(top);
            KeyDown += KeyH;
        }

        static Control Card(string title, Color color, out Label name, out Label meta)
        {
            var p = new Panel { Dock = DockStyle.Fill };
            meta = new Label { Dock = DockStyle.Top, Height = 20, ForeColor = Color.FromArgb(187, 187, 187), AutoEllipsis = true };
            name = new Label { Dock = DockStyle.Top, Height = 22, ForeColor = Color.White, Font = new Font("Segoe UI", 10f), Text = "(nincs kép)", AutoEllipsis = true };
            var t = new Label { Dock = DockStyle.Top, Height = 18, ForeColor = color, Font = new Font("Segoe UI", 8.5f, FontStyle.Bold), Text = title };
            p.Controls.Add(meta); p.Controls.Add(name); p.Controls.Add(t);
            return p;
        }

        static Button TB(string text, Action a)
        {
            var b = new Button { Text = text, Size = new Size(34, 26), AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, Padding = new Padding(6, 0, 6, 0), Margin = new Padding(2, 1, 2, 0) };
            b.Click += (s, e) => a();
            return b;
        }

        // ------------------------------------------------------------------ betöltés  EN: loading
        void Pick(bool first)
        {
            using (var d = new OpenFileDialog { Title = "Kép kiválasztása", Filter = "Képek|*.jpg;*.jpeg;*.png;*.bmp;*.tif;*.tiff|Minden fájl|*.*" })
            {
                if (d.ShowDialog(this) != DialogResult.OK) return;
                if (first) pathA = d.FileName; else pathB = d.FileName;
                if (pathA != null && pathB != null) Load2(pathA, pathB);
                else { var bmp = LoadBitmap(d.FileName); SetCard(first ? nameA : nameB, first ? metaA : metaB, d.FileName, bmp); bmp.Dispose(); }
            }
        }

        static Bitmap LoadBitmap(string path)
        {
            var img = ImageIO.Load(path, forceRgb: true);
            return ImageIO.ToBitmap(img);
        }

        void Load2(string a, string b)
        {
            Cursor = Cursors.WaitCursor;
            try
            {
                imgA?.Dispose(); imgB?.Dispose(); imgDiff?.Dispose(); imgDiff = null;
                pathA = a; pathB = b;
                imgA = LoadBitmap(a); imgB = LoadBitmap(b);
            }
            finally { Cursor = Cursors.Default; }
            Text = "Összehasonlítás – " + Path.GetFileName(a);
            SetCard(nameA, metaA, a, imgA);
            SetCard(nameB, metaB, b, imgB);
            long sa = new FileInfo(a).Length, sb = new FileInfo(b).Length, diff = sa - sb;
            double pct = sa > 0 ? (double)diff / sa : 0;
            saveBig.Text = diff >= 0 ? "−" + pct.ToString("P1") : "+" + (-pct).ToString("P1");
            saveBig.ForeColor = diff >= 0 ? Color.FromArgb(76, 217, 100) : Color.FromArgb(255, 107, 107);
            saveSmall.Text = (diff >= 0 ? $"{Program.Fmt(diff)} megtakarítás" : $"{Program.Fmt(-diff)} növekedés") + $"\n{Program.Fmt(sa)} → {Program.Fmt(sb)}";
            if (info.HasValue)
                AppendMeta(info.Value.enc, info.Value.ssim);
            else if (imgA.Size == imgB.Size)
                Task.Run(() =>
                {
                    var ia = ImageIO.Load(a); var ib = ImageIO.Load(b);
                    var (s, _) = new SsimRef(ImageIO.Luma(ia), ia.Width, ia.Height).Compare(ImageIO.Luma(ib));
                    BeginInvoke((Action)(() => AppendMeta(null, s)));
                });
            cx = imgA.Width / 2.0; cy = imgA.Height / 2.0;
            Fit();
        }

        void SetCard(Label name, Label meta, string path, Image img)
        {
            name.Text = Path.GetFileName(path);
            meta.Text = $"{img.Width}×{img.Height} px   •   {Program.Fmt(new FileInfo(path).Length)}";
        }

        void AppendMeta(string enc, double ssim)
        {
            var t = metaB.Text.Split(new[] { "   •   kódoló", "   •   SSIM" }, StringSplitOptions.None)[0];
            if (!string.IsNullOrEmpty(enc)) t += $"   •   kódoló: {enc}";
            t += $"   •   SSIM {ssim:0.0000}";
            metaB.Text = t;
        }

        // ------------------------------------------------------------------ nézet  EN: view
        void SetMode(Mode m)
        {
            mode = m;
            body.ColumnStyles[1].Width = m == Mode.SideBySide ? 50 : 0;
            paneB.Visible = m == Mode.SideBySide;
            body.PerformLayout();
            if (fitMode) Fit(); else Redraw();
        }

        Size PaneSize => paneA.ClientSize;

        void Fit()
        {
            if (imgA == null) return;
            var s = PaneSize;
            if (s.Width < 10 || s.Height < 10) return;
            zoom = Math.Min((double)s.Width / imgA.Width, (double)s.Height / imgA.Height);
            cx = imgA.Width / 2.0; cy = imgA.Height / 2.0;
            fitMode = true;
            Redraw();
        }

        void SetZoom(double z, Point? at)
        {
            if (imgA == null) return;
            if (at.HasValue)
            {
                var s = PaneSize;
                double ix = cx + (at.Value.X - s.Width / 2.0) / zoom, iy = cy + (at.Value.Y - s.Height / 2.0) / zoom;
                cx = ix - (at.Value.X - s.Width / 2.0) / z;
                cy = iy - (at.Value.Y - s.Height / 2.0) / z;
            }
            zoom = z; fitMode = false;
            Redraw();
        }

        void StepZoom(int dir, Point? at)
        {
            double next = dir > 0 ? Array.Find(ZoomSteps, z => z > zoom * 1.001) : Array.FindLast(ZoomSteps, z => z < zoom / 1.001);
            if (next == 0) next = dir > 0 ? ZoomSteps[ZoomSteps.Length - 1] : ZoomSteps[0];
            SetZoom(next, at);
        }

        void ClampCenter()
        {
            var s = PaneSize;
            double hw = s.Width / 2.0 / zoom, hh = s.Height / 2.0 / zoom;
            cx = Math.Min(Math.Max(cx, Math.Min(hw, imgA.Width / 2.0)), Math.Max(imgA.Width - hw, imgA.Width / 2.0));
            cy = Math.Min(Math.Max(cy, Math.Min(hh, imgA.Height / 2.0)), Math.Max(imgA.Height - hh, imgA.Height / 2.0));
        }

        void Redraw()
        {
            if (imgA == null) return;
            ClampCenter();
            zoomLbl.Text = zoom.ToString("P0");
            paneA.Invalidate(); paneB.Invalidate();
        }

        void MouseDownH(object sender, MouseEventArgs e)
        {
            lastMouse = e.Location;
            if (mode == Mode.Split && Math.Abs(e.X - split * PaneSize.Width) < 10) draggingSplit = true;
            else dragging = true;
        }

        void MouseMoveH(object sender, MouseEventArgs e)
        {
            if (imgA == null) return;
            var pane = (Control)sender;
            if (draggingSplit)
            {
                split = Math.Min(Math.Max((double)e.X / PaneSize.Width, 0), 1);
                Redraw();
            }
            else if (dragging)
            {
                cx -= (e.X - lastMouse.X) / zoom;
                cy -= (e.Y - lastMouse.Y) / zoom;
                fitMode = false;
                lastMouse = e.Location;
                Redraw();
            }
            if (mode == Mode.Split)
                pane.Cursor = Math.Abs(e.X - split * PaneSize.Width) < 10 ? Cursors.SizeWE : Cursors.SizeAll;
            var s = PaneSize;
            int ix = (int)(cx + (e.X - s.Width / 2.0) / zoom), iy = (int)(cy + (e.Y - s.Height / 2.0) / zoom);
            if (ix >= 0 && iy >= 0 && ix < imgA.Width && iy < imgA.Height)
            {
                var pa = imgA.GetPixel(ix, iy);
                var pb = imgB.GetPixel(Math.Min(ix, imgB.Width - 1), Math.Min(iy, imgB.Height - 1));
                status.Text = $"x={ix}  y={iy}   •   eredeti RGB({pa.R}, {pa.G}, {pa.B})   feldolgozott RGB({pb.R}, {pb.G}, {pb.B})   •   nagyítás {zoom:P0}";
            }
        }

        void KeyH(object sender, KeyEventArgs e)
        {
            switch (e.KeyCode)
            {
                case Keys.F: Fit(); break;
                case Keys.D1: case Keys.NumPad1: SetZoom(1, null); break;
                case Keys.Add: case Keys.Oemplus: StepZoom(1, null); break;
                case Keys.Subtract: case Keys.OemMinus: StepZoom(-1, null); break;
                case Keys.Space:
                    modeButtons[((int)mode + 1) % 3].Checked = true;
                    e.SuppressKeyPress = true;
                    break;
                case Keys.Escape: Close(); break;
            }
        }

        // ------------------------------------------------------------------ rajzolás  EN: drawing
        Bitmap DiffImage()
        {
            if (imgDiff != null) return imgDiff;
            int w = imgA.Width, h = imgA.Height;
            using (var b = imgB.Size == imgA.Size ? null : new Bitmap(imgB, imgA.Size))
            {
                var src2 = b ?? imgB;
                var rect = new Rectangle(0, 0, w, h);
                var da = imgA.LockBits(rect, ImageLockMode.ReadOnly, PixelFormat.Format24bppRgb);
                var db = src2.LockBits(rect, ImageLockMode.ReadOnly, PixelFormat.Format24bppRgb);
                var res = new Bitmap(w, h, PixelFormat.Format24bppRgb);
                var dr = res.LockBits(rect, ImageLockMode.WriteOnly, PixelFormat.Format24bppRgb);
                var ra = new byte[da.Stride]; var rb = new byte[db.Stride]; var ro = new byte[dr.Stride];
                for (int y = 0; y < h; y++)
                {
                    Marshal.Copy(da.Scan0 + y * da.Stride, ra, 0, ra.Length);
                    Marshal.Copy(db.Scan0 + y * db.Stride, rb, 0, rb.Length);
                    for (int x = 0; x < w; x++)
                    {
                        int i = x * 3;
                        int d = (Math.Abs(ra[i] - rb[i]) * 114 + Math.Abs(ra[i + 1] - rb[i + 1]) * 587 + Math.Abs(ra[i + 2] - rb[i + 2]) * 299) / 1000;
                        byte v = (byte)Math.Min(255, d * 10);
                        ro[i] = ro[i + 1] = ro[i + 2] = v;
                    }
                    Marshal.Copy(ro, 0, dr.Scan0 + y * dr.Stride, ro.Length);
                }
                imgA.UnlockBits(da); src2.UnlockBits(db); res.UnlockBits(dr);
                imgDiff = res;
                return res;
            }
        }

        void DrawImageView(Graphics g, Image img, Size s)
        {
            g.InterpolationMode = zoom >= 1 ? InterpolationMode.NearestNeighbor : InterpolationMode.HighQualityBilinear;
            g.PixelOffsetMode = PixelOffsetMode.Half;
            double x0 = cx - s.Width / 2.0 / zoom, y0 = cy - s.Height / 2.0 / zoom;
            var dest = new RectangleF((float)(-x0 * zoom), (float)(-y0 * zoom), (float)(img.Width * zoom), (float)(img.Height * zoom));
            if (zoom >= 1)
            {
                // csak a látható rész rajzolása (gyors nagy nagyításnál)
                // EN: draw only the visible part (fast at high zoom)
                int sx = Math.Max(0, (int)Math.Floor(x0)), sy = Math.Max(0, (int)Math.Floor(y0));
                int ex = Math.Min(img.Width, (int)Math.Ceiling(x0 + s.Width / zoom) + 1), ey = Math.Min(img.Height, (int)Math.Ceiling(y0 + s.Height / zoom) + 1);
                if (ex <= sx || ey <= sy) return;
                var srcR = new RectangleF(sx, sy, ex - sx, ey - sy);
                var dstR = new RectangleF((float)((sx - x0) * zoom), (float)((sy - y0) * zoom), (float)((ex - sx) * zoom), (float)((ey - sy) * zoom));
                g.DrawImage(img, dstR, srcR, GraphicsUnit.Pixel);
            }
            else g.DrawImage(img, dest);
        }

        void Label(Graphics g, string text, float x, float y, bool alignRight = false)
        {
            using (var f = new Font("Segoe UI", 9.5f, FontStyle.Bold))
            {
                var sz = g.MeasureString(text, f);
                float lx = alignRight ? x - sz.Width - 10 : x;
                using (var br = new SolidBrush(Color.FromArgb(150, 0, 0, 0))) g.FillRectangle(br, lx, y, sz.Width + 10, sz.Height + 4);
                g.DrawString(text, f, Brushes.White, lx + 5, y + 2);
            }
        }

        void PaintPane(ViewPanel pane, Graphics g)
        {
            g.Clear(Bg);
            if (imgA == null)
            {
                if (pane == paneA)
                    g.DrawString("Válassz két képet az „Eredeti…” és „Feldolgozott…” gombokkal.", Font, Brushes.Gray, 12, 12);
                return;
            }
            var s = pane.ClientSize;
            if (mode == Mode.SideBySide)
            {
                DrawImageView(g, pane == paneA ? imgA : imgB, s);
                Label(g, pane == paneA ? "Eredeti" : "Feldolgozott", 8, 8);
            }
            else if (mode == Mode.Split && pane == paneA)
            {
                int lx = (int)(split * s.Width);
                g.SetClip(new Rectangle(0, 0, lx, s.Height));
                DrawImageView(g, imgA, s);
                g.SetClip(new Rectangle(lx, 0, s.Width - lx, s.Height));
                DrawImageView(g, imgB, s);
                g.ResetClip();
                g.SmoothingMode = SmoothingMode.AntiAlias;
                using (var pen = new Pen(Color.White, 2)) g.DrawLine(pen, lx, 0, lx, s.Height);
                g.FillEllipse(Brushes.White, lx - 10, s.Height / 2 - 10, 20, 20);
                g.DrawString("⇔", new Font("Segoe UI", 9f, FontStyle.Bold), Brushes.DimGray, lx - 9, s.Height / 2 - 9);
                Label(g, "Eredeti", 8, 8);
                Label(g, "Feldolgozott", s.Width - 8, 8, true);
            }
            else if (mode == Mode.Diff && pane == paneA)
            {
                DrawImageView(g, DiffImage(), s);
                Label(g, "Különbség ×10 (világos = ahol a tömörítés változtatott)", 8, 8);
            }
        }

        protected override void OnFormClosed(FormClosedEventArgs e)
        {
            imgA?.Dispose(); imgB?.Dispose(); imgDiff?.Dispose();
            base.OnFormClosed(e);
        }
    }
}
