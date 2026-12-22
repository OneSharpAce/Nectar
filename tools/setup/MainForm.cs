// Nectar Setup's window, one page: the game, where you play, the extras,
// one Convert and Install, Advanced in a menu bar.
// `--mock <state> --shot <png>` draws a state to a picture.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Reflection;
using System.Windows.Forms;

namespace NectarSetup
{
    partial class MainForm : Form
    {
        const int W = 620;      // the window's inside width
        const int Margin16 = 16;
        const int CardW = W - 2 * Margin16;

        readonly Image icon;

        // 1. Your game
        public TextBox GameBox;
        public FlatButton FindGame;
        public Label GameNote;
        // 3. Extras
        public CheckBox SaveBox, ArtBox, ModBox;
        public Label SaveNote, ArtNote, ModNote;
        public FlatButton ModDownload, ModPick;
        // The one button
        public FlatButton Make;
        // 2. Where you play
        public Segment ToAzahar, ToSd, ToWifi;
        public TextBox WhereBox;
        public FlatButton WherePick;
        public Label WhereNote;
        public CheckBox CiaBox;
        // The progress
        public Label Status;
        public HoneyBar Bar;
        public LinkLabel Details;
        // The menu bar
        public MenuStrip MenuBar;
        public ToolStripMenuItem ManualMake, CleanInstallItem, OpenFolderItem, DeleteCacheItem, ViewLogItem, OpenLogsItem;
        // The hover tips: what a found / not found note means.
        public ToolTip Tips = new ToolTip { AutoPopDelay = 20000, InitialDelay = 300, ReshowDelay = 100 };
        public TextBox Log;
        Panel footer;
        // Everything under the menu bar, scrolled when the window is shorter
        // (the window can be resized; at 250% on a 4K screen it doesn't fit).
        Panel body;
        // The warning over the cards: the folder is in OneDrive or
        // can't be written; its button moves Nectar to the user's own folder.
        public WarnPanel Warn;
        public Label WarnText;
        public FlatButton WarnButton;
        int warnShift;

        // live: the real setup; else a mock, filled by Mock.Fill and drawn.
        public MainForm(bool live)
        {
            Text = "Nectar Setup";
            Font = Theme.Body;
            BackColor = Theme.Page;
            // Laid out at 100%, then scaled to the screen by Windows Forms at
            // ResumeLayout (without the Suspend/Resume it never scales, and
            // the text outgrows its boxes on scaled screens).
            SuspendLayout();
            FormBorderStyle = FormBorderStyle.Sizable;
            MaximizeBox = true;
            StartPosition = FormStartPosition.CenterScreen;
            AutoScaleDimensions = new SizeF(96f / Theme.TestScale, 96f / Theme.TestScale);
            AutoScaleMode = AutoScaleMode.Dpi;
            DoubleBuffered = true;
            using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("icon.png"))
                icon = Image.FromStream(s);
            using (var b = new Bitmap(icon, 64, 64)) Icon = Icon.FromHandle(b.GetHicon());

            // The menu bar: Advanced (converting for a manual install, a clean
            // install, opening the 3ds folder, deleting the cache when done) and
            // Logs (the last run's log, the logs' folder).
            MenuBar = new MenuStrip { BackColor = Theme.Page, Dock = DockStyle.Top, Padding = new Padding(6, 2, 0, 2) };
            var advanced = new ToolStripMenuItem("Advanced");
            ManualMake = new ToolStripMenuItem("Convert files for manual installation");
            CleanInstallItem = new ToolStripMenuItem("Clean install (send everything again)");
            OpenFolderItem = new ToolStripMenuItem("Open the 3ds folder");
            DeleteCacheItem = new ToolStripMenuItem("Delete the cache when done");
            advanced.DropDownItems.AddRange(new ToolStripItem[] { ManualMake, CleanInstallItem, OpenFolderItem, DeleteCacheItem });
            var logs = new ToolStripMenuItem("Logs");
            ViewLogItem = new ToolStripMenuItem("View latest log");
            OpenLogsItem = new ToolStripMenuItem("Open log folder");
            logs.DropDownItems.AddRange(new ToolStripItem[] { ViewLogItem, OpenLogsItem });
            MenuBar.Items.Add(advanced);
            MenuBar.Items.Add(logs);
            // (The body first: the menu bar, added last, docks first, at the top.)
            body = new Panel { Dock = DockStyle.Fill, AutoScroll = true, BackColor = Theme.Page, Size = new Size(W, 900) };
            Controls.Add(body);
            Controls.Add(MenuBar);
            MainMenuStrip = MenuBar;
            const AnchorStyles Across = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
            const AnchorStyles Right = AnchorStyles.Top | AnchorStyles.Right;

            // The header: the banner's plum with the honey heart and the title.
            body.Controls.Add(new Header(icon) { Location = new Point(0, 0), Size = new Size(W, 88), Anchor = Across });

            int y = 104; // under the header

            Warn = new WarnPanel { Location = new Point(Margin16, y), Size = new Size(CardW, 96), Visible = false, Anchor = Across };
            WarnText = new Label { Location = new Point(16, 12), Size = new Size(CardW - 32, 40), ForeColor = WarnPanel.Ink, Font = Theme.Body, Anchor = Across };
            WarnButton = new FlatButton("") { Location = new Point(16, 56), Size = new Size(CardW - 32, 28), Anchor = Across };
            Warn.Controls.AddRange(new Control[] { WarnText, WarnButton });
            body.Controls.Add(Warn);

            // ---- 1. Your game ----
            var game = new CardPanel(1, "Your game") { Location = new Point(Margin16, y), Size = new Size(CardW, 122), Anchor = Across };
            GameBox = Field(game, 20, 52, 400);
            FindGame = new FlatButton("Find HuniePop.exe") { Location = new Point(432, 52), Size = new Size(136, 30), Anchor = Right };
            GameNote = Note("", 20, 88, 548);
            game.Controls.AddRange(new Control[] { FindGame, GameNote });
            body.Controls.Add(game);
            y += game.Height + 12;

            // ---- 2. Where you play ----
            var put = new CardPanel(2, "Where do you play?") { Location = new Point(Margin16, y), Size = new Size(CardW, 190), Anchor = Across };
            ToAzahar = new Segment("Azahar (emulator)") { Checked = true };
            ToSd = new Segment("3DS (SD card)");
            ToWifi = new Segment("3DS (Wi-Fi, ftpd)");
            var places = new SegmentRow { Location = new Point(20, 52), Size = new Size(548, 32), Anchor = Across };
            places.Controls.AddRange(new Control[] { ToAzahar, ToSd, ToWifi });
            WhereBox = Field(put, 20, 96, 400);
            WherePick = new FlatButton("Find azahar.exe") { Location = new Point(432, 96), Size = new Size(136, 30), Anchor = Right };
            WhereNote = Note("", 20, 130, 548);
            WhereNote.AutoEllipsis = true;
            CiaBox = Check("Also install Nectar.cia (adds it to Azahar's game list)", 20, 154);
            put.Controls.AddRange(new Control[] { places, WherePick, WhereNote, CiaBox });
            body.Controls.Add(put);
            y += put.Height + 12;

            // ---- 3. Extras ----
            var extras = new CardPanel(3, "Extras") { Location = new Point(Margin16, y), Size = new Size(CardW, 262), Anchor = Across };
            SaveBox = Check("Copy my PC save to the 3DS", 20, 52);
            SaveNote = Note("It replaces the save Nectar has there. Leave this off to keep a save you made on the 3DS.", 40, 76, 520, 34);
            ArtBox = Check("Add the 10th anniversary art by Ninamo and Kopianget (3 pictures)", 20, 116);
            ArtNote = Note("Downloaded from the HuniePop wiki and HuniePot's Google Drive.", 40, 140, 520);
            ModBox = Check("Add the \"Nude During Sex (Enhanced Art)\" mod by Zoiney (about 73 MB)", 20, 168);
            ModDownload = new FlatButton("Download from mega.nz") { Location = new Point(40, 194), Size = new Size(176, 30) };
            ModPick = new FlatButton("Pick the file...") { Location = new Point(224, 194), Size = new Size(120, 30) };
            ModNote = Note("", 40, 230, 520);
            extras.Controls.AddRange(new Control[] { SaveBox, SaveNote, ArtBox, ArtNote, ModBox, ModDownload, ModPick, ModNote });
            // A button grown to fit its text (FlatButton.Fit): the ones at a
            // row's end grow left and narrow the field beside them; Pick the
            // file... keeps its gap after Download from mega.nz.
            FindGame.GrowLeft = WherePick.GrowLeft = true;
            FindGame.Grew += (s, e) => Narrow(GameBox, FindGame);
            WherePick.Grew += (s, e) => Narrow(WhereBox, WherePick);
            ModDownload.Grew += (s, e) => ModPick.Left = ModDownload.Right + Theme.S(this, 8);
            body.Controls.Add(extras);
            y += extras.Height + 14;

            // ---- The one button: convert, then put it where you play ----
            Make = new FlatButton("Convert and Install", true) { Location = new Point(Margin16, y), Size = new Size(CardW, 44), Anchor = Across };
            body.Controls.Add(Make);
            y += 44 + 14;

            // ---- The progress (making and deploying) ----
            footer = new Panel { Location = new Point(Margin16, y), Size = new Size(CardW, 44), BackColor = Theme.Page, Anchor = Across };
            Status = new Label { Location = new Point(2, 0), Size = new Size(440, 20), ForeColor = Theme.Text, Font = Theme.Body, Anchor = Across };
            Details = new LinkLabel { Text = "Show details", Location = new Point(CardW - 100, 0), Size = new Size(100, 20), TextAlign = ContentAlignment.TopRight, LinkColor = Theme.Plum, ActiveLinkColor = Theme.Honey, LinkBehavior = LinkBehavior.HoverUnderline, Anchor = Right };
            Bar = new HoneyBar { Location = new Point(0, 26), Size = new Size(CardW, 10), Anchor = Across };
            Log = new TextBox { Location = new Point(0, 46), Size = new Size(CardW, 110), Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, BackColor = Color.White, BorderStyle = BorderStyle.FixedSingle, Font = new Font("Consolas", 9f * Theme.TestScale), Visible = false, Anchor = Across };
            footer.Controls.AddRange(new Control[] { Status, Details, Bar, Log });
            body.Controls.Add(footer);
            ClientSize = new Size(W, 24 + footer.Bottom + 12);
            Details.LinkClicked += (s, e) => ShowDetails(!Log.Visible);
            // At the start the art and the CIA are ticked, the save and the
            // mod not.
            ArtBox.Checked = true;
            CiaBox.Checked = true;
            ResumeLayout(false);
            // (From here on, lengths are scaled: Theme.S.)
            body.AutoScrollMargin = new Size(0, Theme.S(this, 12));
            MinimumSize = new Size(Width, Theme.S(this, 320));
            if (live) Wire();
        }

        // The whole window on the screen: as tall as everything, but no taller
        // than the screen's free area (the rest scrolls).
        protected override void OnLoad(EventArgs e)
        {
            base.OnLoad(e);
            ClientSize = new Size(ClientSize.Width, MenuBar.Height + ContentBottom());
            FitScreen();
        }

        int ContentBottom() => footer.Bottom - body.AutoScrollPosition.Y + Theme.S(this, 12);

        void FitScreen()
        {
            var area = Screen.FromControl(this).WorkingArea;
            if (Height > area.Height) Height = area.Height;
            if (Bottom > area.Bottom) Top = Math.Max(area.Top, area.Bottom - Height);
        }

        // The window grows or shrinks with what's added or taken away in it.
        void GrowBy(int delta)
        {
            if (delta == 0 || WindowState != FormWindowState.Normal) return;
            Height += delta;
            FitScreen();
        }

        // The warning shown (text) or hidden (null); everything under it moves down.
        public void ShowWarning(string text, string button)
        {
            bool on = text != null;
            int shift = on ? Warn.Height + Theme.S(this, 12) : 0, delta = shift - warnShift;
            if (delta != 0)
            {
                foreach (Control c in body.Controls)
                    if (c != Warn && !(c is Header)) c.Top += delta;
                warnShift = shift;
            }
            Warn.Visible = on;
            WarnText.Text = text ?? "";
            WarnButton.Text = button ?? "";
            WarnButton.Visible = button != null;
            GrowBy(delta);
        }

        public void ShowDetails(bool on)
        {
            Log.Visible = on;
            Details.Text = on ? "Hide details" : "Show details";
            int was = footer.Height;
            footer.Height = Theme.S(this, on ? 160 : 44);
            GrowBy(footer.Height - was);
            if (on) body.ScrollControlIntoView(Log);
        }

        // A read-only path in a box as tall as the buttons beside it.
        TextBox Field(Control parent, int x, int y, int w)
        {
            var frame = new BorderPanel { Location = new Point(x, y), Size = new Size(w, 30), Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right };
            var box = new TextBox { Location = new Point(8, 6), Size = new Size(w - 16, 20), ReadOnly = true, TabStop = false, BorderStyle = BorderStyle.None, BackColor = Theme.Field, ForeColor = Theme.Text, Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right };
            frame.Controls.Add(box);
            parent.Controls.Add(frame);
            frame.BackColor = Theme.Field;
            return box;
        }

        // The field (its frame and box) ends its gap before the button that grew.
        void Narrow(TextBox box, FlatButton button)
        {
            Control frame = box.Parent;
            int w = button.Left - Theme.S(this, 12) - frame.Left;
            if (w >= frame.Width || w <= 0) return;
            int d = frame.Width - w;
            frame.Width = w;
            box.Width -= d;
        }

        Label Note(string text, int x, int y, int w, int h = 20)
        {
            return new Label { Text = text, Location = new Point(x, y), Size = new Size(w, h), ForeColor = Theme.Muted, Font = Theme.Small, Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right };
        }

        CheckBox Check(string text, int x, int y)
        {
            return new CheckBox { Text = text, Location = new Point(x, y), Size = new Size(548, 24), ForeColor = Theme.Text, Cursor = Cursors.Hand, Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right };
        }

    }

    // The header: the banner's plum with the honey heart and the title.
    class Header : Control
    {
        readonly Image icon;
        public Header(Image icon) { this.icon = icon; DoubleBuffered = true; ResizeRedraw = true; }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            var band = new Rectangle(0, 0, Width, Height);
            using (var b = new LinearGradientBrush(band, Theme.Plum, Theme.PlumDark, LinearGradientMode.Horizontal)) g.FillRectangle(b, band);
            int line = Theme.S(this, 2);
            using (var p = new Pen(Theme.Honey, line)) g.DrawLine(p, 0, Height - (line + 1) / 2, Width, Height - (line + 1) / 2);
            g.DrawImage(icon, new Rectangle(Theme.S(this, 14), Theme.S(this, 8), Theme.S(this, 72), Theme.S(this, 72)));
            TextRenderer.DrawText(g, "Nectar Setup", Theme.Title, new Point(Theme.S(this, 88), Theme.S(this, 12)), Theme.HoneyLight);
            TextRenderer.DrawText(g, "Makes the 3DS files from your own copy of HuniePop.\nNo files or assets from HuniePop come with Nectar.",
                Theme.Small, new Rectangle(Theme.S(this, 91), Theme.S(this, 48), Width - Theme.S(this, 105), Theme.S(this, 36)), Color.FromArgb(0xF3, 0xDF, 0xEC), TextFormatFlags.WordBreak);
        }

    }

    // A field's frame: a 1 px edge in the cards' edge color.
    class BorderPanel : Panel
    {
        public BorderPanel() { DoubleBuffered = true; ResizeRedraw = true; }
        protected override void OnPaint(PaintEventArgs e)
        {
            base.OnPaint(e);
            using (var p = new Pen(Theme.CardEdge)) e.Graphics.DrawRectangle(p, 0, 0, Width - 1, Height - 1);
        }
    }

    // A thin rounded bar in honey on a pale track.
    class HoneyBar : Control
    {
        double value;
        [System.ComponentModel.DesignerSerializationVisibility(System.ComponentModel.DesignerSerializationVisibility.Hidden)]
        public double Value { get { return value; } set { this.value = Math.Max(0, Math.Min(1, value)); Invalidate(); } }

        public HoneyBar() { DoubleBuffered = true; ResizeRedraw = true; BackColor = Theme.Page; }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            var r = new Rectangle(0, 0, Width - 1, Height - 1);
            using (var path = Theme.Rounded(r, Height / 2 - 1))
            using (var b = new SolidBrush(Color.FromArgb(0xEA, 0xDE, 0xE6))) g.FillPath(b, path);
            int w = (int)Math.Round((Width - 1) * value);
            if (w >= Height)
            {
                var f = new Rectangle(0, 0, w, Height - 1);
                using (var path = Theme.Rounded(f, Height / 2 - 1))
                using (var b = new LinearGradientBrush(f, Theme.HoneyLight, Theme.Honey, LinearGradientMode.Horizontal)) g.FillPath(b, path);
            }
        }
    }
}
