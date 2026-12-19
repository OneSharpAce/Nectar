// The setup window's look: the banner's plum and honey, white cards on a
// pale plum page.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

namespace NectarSetup
{
    static class Theme
    {
        public static readonly Color Page = Color.FromArgb(0xF6, 0xF1, 0xF5);
        public static readonly Color Card = Color.White;
        public static readonly Color CardEdge = Color.FromArgb(0xE6, 0xDA, 0xE3);
        public static readonly Color Plum = Color.FromArgb(0x5A, 0x16, 0x4C);
        public static readonly Color PlumDark = Color.FromArgb(0x33, 0x0B, 0x2B);
        public static readonly Color Honey = Color.FromArgb(0xF2, 0xA2, 0x2C);
        public static readonly Color HoneyLight = Color.FromArgb(0xFF, 0xD7, 0x7A);
        public static readonly Color Text = Color.FromArgb(0x2B, 0x22, 0x29);
        public static readonly Color Muted = Color.FromArgb(0x7A, 0x6E, 0x77);
        public static readonly Color Good = Color.FromArgb(0x2E, 0x8B, 0x57);
        public static readonly Color Field = Color.FromArgb(0xFA, 0xF7, 0xF9);

        // Testing only (NECTAR_SETUP_TEXT_SCALE, e.g. 1.25): the text drawn
        // that much larger than the layout, as after a change of the screen's
        // scale without signing out (with --mock, --shot).
        static readonly float TextScale = float.TryParse(Environment.GetEnvironmentVariable("NECTAR_SETUP_TEXT_SCALE"),
                                                         System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture,
                                                         out float t) && t > 0.5f && t < 4 ? t : 1f;

        // Testing only (NECTAR_SETUP_SCALE, e.g. 2.5): the whole window drawn as
        // on a screen at that scale, its layout and its text (a 4K screen at
        // 250% shows the text 2.5x; the boxes must grow with it).
        public static readonly float TestScale = float.TryParse(Environment.GetEnvironmentVariable("NECTAR_SETUP_SCALE"),
                                                                System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture,
                                                                out float s) && s > 0.5f && s < 4 ? s : 1f;

        // A length laid out at 100%, at the control's screen scale (for what
        // the window draws itself; its controls are scaled by Windows Forms).
        public static int S(Control c, float v) => (int)Math.Round(v * c.DeviceDpi / 96f * TestScale);

        public static readonly Font Body = new Font("Segoe UI", 9.75f * TextScale * TestScale);
        public static readonly Font Small = new Font("Segoe UI", 9f * TextScale * TestScale);
        public static readonly Font Heading = new Font("Segoe UI Semibold", 11.25f * TextScale * TestScale);
        public static readonly Font Button = new Font("Segoe UI Semibold", 9.75f * TextScale * TestScale);
        public static readonly Font Title = new Font("Segoe UI Semibold", 18f * TextScale * TestScale);

        public static GraphicsPath Rounded(Rectangle r, int radius)
        {
            int d = radius * 2;
            var p = new GraphicsPath();
            p.AddArc(r.X, r.Y, d, d, 180, 90);
            p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
            p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
            p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
            p.CloseFigure();
            return p;
        }
    }

    // A white card with a numbered heading.
    class CardPanel : Panel
    {
        public int Number;
        public string Heading;

        public CardPanel(int number, string heading)
        {
            Number = number;
            Heading = heading;
            DoubleBuffered = true;
            ResizeRedraw = true;
            BackColor = Theme.Page;
            Padding = new Padding(20, 52, 20, 16);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            var r = new Rectangle(0, 0, Width - 1, Height - 1);
            using (var path = Theme.Rounded(r, Theme.S(this, 10)))
            using (var fill = new SolidBrush(Theme.Card))
            using (var edge = new Pen(Theme.CardEdge))
            {
                g.FillPath(fill, path);
                g.DrawPath(edge, path);
            }
            // The number in a honey circle, the heading beside it.
            var c = new Rectangle(Theme.S(this, 18), Theme.S(this, 16), Theme.S(this, 24), Theme.S(this, 24));
            using (var b = new SolidBrush(Theme.Honey)) g.FillEllipse(b, c);
            TextRenderer.DrawText(g, Number.ToString(), Theme.Button, c, Theme.PlumDark,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
            TextRenderer.DrawText(g, Heading, Theme.Heading, new Point(Theme.S(this, 50), Theme.S(this, 17)), Theme.Plum);
        }

        // Child controls sit on the card's white.
        protected override void OnControlAdded(ControlEventArgs e)
        {
            base.OnControlAdded(e);
            if (!(e.Control is FlatButton) && !(e.Control is TextBox)) e.Control.BackColor = Theme.Card;
        }
    }

    // The warning at the top: pale honey with an orange edge.
    class WarnPanel : Panel
    {
        public static readonly Color Fill = Color.FromArgb(0xFF, 0xF4, 0xE0);
        public static readonly Color Edge = Color.FromArgb(0xE0, 0x8A, 0x1E);
        public static readonly Color Ink = Color.FromArgb(0x8A, 0x4B, 0x00);

        public WarnPanel() { DoubleBuffered = true; ResizeRedraw = true; BackColor = Theme.Page; }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            var r = new Rectangle(0, 0, Width - 1, Height - 1);
            using (var path = Theme.Rounded(r, Theme.S(this, 10)))
            using (var fill = new SolidBrush(Fill))
            using (var edge = new Pen(Edge, 1.5f * Theme.S(this, 100) / 100f))
            {
                g.FillPath(fill, path);
                g.DrawPath(edge, path);
            }
        }

        protected override void OnControlAdded(ControlEventArgs e)
        {
            base.OnControlAdded(e);
            if (!(e.Control is FlatButton)) e.Control.BackColor = Fill;
        }
    }

    // A flat button: plum (the main action), or outlined.
    class FlatButton : Button
    {
        public bool Primary;
        // A button at a row's right end: it grows to the left, its right edge kept.
        public bool GrowLeft;
        // It grew to fit its text (its row's neighbours move or narrow).
        public event EventHandler Grew;

        public FlatButton(string text, bool primary = false)
        {
            Text = text;
            Primary = primary;
            FlatStyle = FlatStyle.Flat;
            Font = Theme.Button;
            Cursor = Cursors.Hand;
            UseVisualStyleBackColor = false;
            AutoEllipsis = true; // (one line: "..." at worst, never its first word alone)
            Restyle();
        }

        // Wide enough for its text at the screen's scale (with the text
        // scaled more than the button, after a change of resolution or scale
        // without signing out, "Download from mega.nz" would wrap and show
        // "Download"). It only grows: as laid out at least.
        void Fit()
        {
            if (!IsHandleCreated || string.IsNullOrEmpty(Text)) return;
            int need = TextRenderer.MeasureText(Text, Font).Width + Theme.S(this, 16);
            if (Width >= need) return;
            int grow = need - Width;
            if (GrowLeft) Left -= grow;
            Width = need;
            Grew?.Invoke(this, EventArgs.Empty);
        }

        protected override void OnLayout(LayoutEventArgs e) { base.OnLayout(e); Fit(); }
        protected override void OnTextChanged(EventArgs e) { base.OnTextChanged(e); Fit(); }
        protected override void OnFontChanged(EventArgs e) { base.OnFontChanged(e); Fit(); }
        protected override void OnHandleCreated(EventArgs e) { base.OnHandleCreated(e); Fit(); }

        public void Restyle()
        {
            FlatAppearance.BorderSize = Primary ? 0 : 1;
            FlatAppearance.BorderColor = Theme.CardEdge;
            BackColor = !Enabled ? Color.FromArgb(0xE8, 0xE2, 0xE6) : Primary ? Theme.Plum : Color.White;
            ForeColor = !Enabled ? Theme.Muted : Primary ? Color.White : Theme.Plum;
            FlatAppearance.MouseOverBackColor = Primary ? Color.FromArgb(0x74, 0x22, 0x63) : Color.FromArgb(0xFB, 0xF3, 0xF8);
            FlatAppearance.MouseDownBackColor = Primary ? Theme.PlumDark : Color.FromArgb(0xF3, 0xE6, 0xEF);
        }

        protected override void OnEnabledChanged(EventArgs e)
        {
            base.OnEnabledChanged(e);
            Restyle();
        }
    }

    // The row of joined tabs: they share its width, edge on edge (the window
    // can be widened).
    class SegmentRow : Panel
    {
        protected override void OnLayout(LayoutEventArgs e)
        {
            base.OnLayout(e);
            int n = Controls.Count;
            if (n == 0) return;
            int w = (Width + n - 1) / n; // (each overlaps the next by a pixel)
            for (int i = 0; i < n; i++)
            {
                int x = i * (w - 1);
                Controls[i].SetBounds(x, 0, i == n - 1 ? Width - x : w, Height);
            }
        }
    }

    // One of a row of choices drawn as joined tabs (where the files go).
    class Segment : RadioButton
    {
        public Segment(string text)
        {
            Text = text;
            Appearance = Appearance.Button;
            FlatStyle = FlatStyle.Flat;
            TextAlign = ContentAlignment.MiddleCenter;
            Font = Theme.Button;
            Cursor = Cursors.Hand;
            FlatAppearance.BorderColor = Theme.CardEdge;
            FlatAppearance.CheckedBackColor = Theme.Plum;
            FlatAppearance.MouseOverBackColor = Color.FromArgb(0xFB, 0xF3, 0xF8);
            Restyle();
        }

        void Restyle()
        {
            BackColor = Checked ? Theme.Plum : Color.White;
            ForeColor = Checked ? Color.White : Theme.Plum;
        }

        protected override void OnCheckedChanged(EventArgs e)
        {
            base.OnCheckedChanged(e);
            Restyle();
        }
    }
}
