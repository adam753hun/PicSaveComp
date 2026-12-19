using System;
using System.Drawing;
using System.Text;
using System.Windows.Forms;
using PicSaveComp.Engine;

namespace PicSaveComp.UI
{
    /// <summary>Kereshető súgó ablak (a HelpText jelölését RTF-re alakítja).</summary>
    // EN: Searchable help window (converts the HelpText markup to RTF).
    public sealed class HelpForm : Form
    {
        readonly RichTextBox box;
        readonly TextBox search;
        int lastPos;

        public HelpForm()
        {
            Text = $"{AppInfo.Name} – Segítség";
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            Font = new Font("Segoe UI", 9f);
            Size = new Size(780, 760);
            StartPosition = FormStartPosition.CenterParent;
            KeyPreview = true;

            var top = new FlowLayoutPanel { Dock = DockStyle.Top, Height = 34, Padding = new Padding(6, 5, 6, 0), WrapContents = false };
            top.Controls.Add(new Label { Text = "Keresés:", AutoSize = true, Margin = new Padding(3, 5, 3, 0) });
            search = new TextBox { Width = 260 };
            search.KeyDown += (s, e) => { if (e.KeyCode == Keys.Enter) { Find(true); e.SuppressKeyPress = true; } };
            search.TextChanged += (s, e) => { lastPos = 0; Find(false); };
            top.Controls.Add(search);
            var next = new Button { Text = "Következő", AutoSize = true };
            next.Click += (s, e) => Find(true);
            top.Controls.Add(next);
            var close = new Button { Text = "Bezárás", AutoSize = true };
            close.Click += (s, e) => Close();
            top.Controls.Add(close);

            box = new RichTextBox { Dock = DockStyle.Fill, ReadOnly = true, BorderStyle = BorderStyle.None, BackColor = Color.White, DetectUrls = false };
            var pad = new Panel { Dock = DockStyle.Fill, Padding = new Padding(16, 8, 8, 8), BackColor = Color.White };
            pad.Controls.Add(box);
            var foot = new Label
            {
                Dock = DockStyle.Bottom, Height = 22, TextAlign = ContentAlignment.MiddleCenter, ForeColor = Color.Gray,
                Text = $"{AppInfo.Name} {AppInfo.Version} · {AppInfo.Country} · By {AppInfo.Author} (AI segítségével) | © 2026"
            };
            Controls.Add(pad);
            Controls.Add(foot);
            Controls.Add(top);
            box.Rtf = BuildRtf();
            KeyDown += (s, e) =>
            {
                if (e.KeyCode == Keys.Escape) Close();
                else if (e.KeyCode == Keys.F3) Find(true);
                else if (e.Control && e.KeyCode == Keys.F) { search.Focus(); search.SelectAll(); }
            };
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            // csak elrejtjük, így legközelebb gyorsan nyílik
            // EN: only hidden, so it opens quickly next time
            if (e.CloseReason == CloseReason.UserClosing) { e.Cancel = true; Hide(); }
            base.OnFormClosing(e);
        }

        void Find(bool advance)
        {
            var q = search.Text;
            if (string.IsNullOrEmpty(q)) return;
            int start = advance ? lastPos + 1 : lastPos;
            if (start >= box.TextLength) start = 0;
            int i = box.Find(q, start, RichTextBoxFinds.None);
            if (i < 0 && start > 0) i = box.Find(q, 0, RichTextBoxFinds.None);
            if (i >= 0) { lastPos = i; box.ScrollToCaret(); search.BackColor = SystemColors.Window; }
            else search.BackColor = Color.FromArgb(255, 220, 220);
        }

        static string Esc(string s)
        {
            var sb = new StringBuilder();
            foreach (char c in s)
            {
                if (c == '\\' || c == '{' || c == '}') sb.Append('\\').Append(c);
                else if (c > 127) sb.Append("\\u").Append((int)c).Append('?');
                else sb.Append(c);
            }
            return sb.ToString();
        }

        static string BuildRtf()
        {
            var sb = new StringBuilder();
            sb.Append(@"{\rtf1\ansi\deff0{\fonttbl{\f0 Segoe UI;}{\f1 Consolas;}}");
            sb.Append(@"{\colortbl;\red32\green64\blue128;\red40\green40\blue40;\red90\green90\blue90;}");
            sb.Append(@"\f0\fs20\cf2 ");
            foreach (var raw in HelpText.Help.Replace("\r", "").Trim('\n').Split('\n'))
            {
                var line = raw.TrimEnd();
                if (line.StartsWith("# "))
                    sb.Append(@"\pard\sb120\sa120\b\fs32\cf1 ").Append(Esc(line.Substring(2))).Append(@"\b0\fs20\cf2\par ");
                else if (line.StartsWith("## "))
                    sb.Append(@"\pard\sb220\sa80\b\fs24\cf1 ").Append(Esc(line.Substring(3))).Append(@"\b0\fs20\cf2\par ");
                else if (line.StartsWith("- "))
                {
                    var item = line.Substring(2);
                    bool numbered = item.Length > 1 && char.IsDigit(item[0]) && item[1] == '.';
                    sb.Append(numbered ? @"\pard\li360\fi-200\sa40 " : @"\pard\li360\fi-200\sa40 \u8226? ").Append(Esc(item)).Append(@"\par ");
                }
                else if (line.StartsWith("  "))
                    sb.Append(@"\pard\li480\sa40\f1\fs18\cf3 ").Append(Esc(line.Trim())).Append(@"\f0\fs20\cf2\par ");
                else if (line.Length == 0)
                    sb.Append(@"\pard\sa0\fs10\par\fs20 ");
                else
                    sb.Append(@"\pard\sa80 ").Append(Esc(line)).Append(@"\par ");
            }
            sb.Append(@"\pard\sb220\sa80\b\fs24\cf1 ").Append(Esc("Változások")).Append(@"\b0\fs20\cf2\par ");
            foreach (var (ver, text) in HelpText.Changelog)
                sb.Append(@"\pard\li360\fi-200\sa40 \u8226? \b ").Append(Esc(ver)).Append(@"\b0  \endash  ").Append(Esc(text)).Append(@"\par ");
            sb.Append("}");
            return sb.ToString();
        }
    }
}
