using System;
using System.Drawing;
using System.Windows.Forms;
using PicSaveComp.Engine;

namespace PicSaveComp.UI
{
    public sealed class AboutForm : Form
    {
        public AboutForm()
        {
            Text = "Névjegy";
            Font = new Font("Segoe UI", 9f);
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = MinimizeBox = false;
            ShowInTaskbar = false;
            StartPosition = FormStartPosition.CenterParent;
            AutoSize = true;
            AutoSizeMode = AutoSizeMode.GrowAndShrink;
            BackColor = Color.White;

            var t = new TableLayoutPanel { AutoSize = true, ColumnCount = 2, Padding = new Padding(26, 20, 26, 12), Dock = DockStyle.Fill };
            var title = new Label { Text = AppInfo.Name, Font = new Font("Segoe UI", 20f, FontStyle.Bold), ForeColor = Color.FromArgb(32, 64, 128), AutoSize = true };
            var sub = new Label { Text = "Érzékelés-alapú JPEG újratömörítő", ForeColor = Color.DimGray, AutoSize = true, Margin = new Padding(3, 0, 3, 14) };
            var pic = new PictureBox { Image = Icon.ExtractAssociatedIcon(Application.ExecutablePath).ToBitmap(), SizeMode = PictureBoxSizeMode.AutoSize, Margin = new Padding(3, 8, 16, 3) };
            t.Controls.Add(pic, 0, 0); t.SetRowSpan(pic, 2);
            t.Controls.Add(title, 1, 0);
            t.Controls.Add(sub, 1, 1);
            string[,] rows =
            {
                { "Verzió:", $"{AppInfo.Version} ({AppInfo.Edition})" },
                { "Dátum:", AppInfo.BuildDate },
                { "Készítette:", $"{AppInfo.Author} (AI segítségével)" },
                { "Cég:", AppInfo.Company },
                { "Ország:", AppInfo.Country },
                { "Kódolók:", "Q-Tune (saját) • jpegli (Google, BSD licenc)" },
            };
            for (int i = 0; i < rows.GetLength(0); i++)
            {
                t.Controls.Add(new Label { Text = rows[i, 0], AutoSize = true, Font = new Font(Font, FontStyle.Bold), Margin = new Padding(3, 3, 12, 3) }, 0, i + 2);
                t.Controls.Add(new Label { Text = rows[i, 1], AutoSize = true }, 1, i + 2);
            }
            var foot = new Label
            {
                Text = $"{AppInfo.Country} · By {AppInfo.Author} (AI segítségével) | © 2026",
                AutoSize = true, ForeColor = Color.Gray, Margin = new Padding(3, 18, 3, 6)
            };
            t.Controls.Add(foot, 0, rows.GetLength(0) + 2); t.SetColumnSpan(foot, 2);
            var ok = new Button { Text = "OK", DialogResult = DialogResult.OK, Width = 90, Anchor = AnchorStyles.Right };
            t.Controls.Add(ok, 0, rows.GetLength(0) + 3); t.SetColumnSpan(ok, 2);
            AcceptButton = CancelButton = ok;
            Controls.Add(t);
        }
    }
}
