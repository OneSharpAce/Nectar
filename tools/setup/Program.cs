// Nectar Setup: the setup window, in the Nectar folder beside
// setup\ and 3ds\. `--root <dir>`: another Nectar folder (testing);
// `--store <dir>`: another folder for what Setup keeps (testing).
// The mock: `--mock <state> --shot <png>` fills the window as in that state
// (ready, working, done and the others in Mock.Fill) and draws it to a
// picture (nothing runs).
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Windows.Forms;

namespace NectarSetup
{
    static class Program
    {
        [STAThread]
        static int Main(string[] args)
        {
            Application.SetHighDpiMode(HighDpiMode.PerMonitorV2);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            string mock = null, shot = null;
            int shotAfter = 20;
            for (int i = 0; i + 1 < args.Length; i++)
            {
                if (args[i] == "--mock") mock = args[i + 1];
                if (args[i] == "--shot") shot = args[i + 1];
                if (args[i] == "--root") Places.Root = System.IO.Path.GetFullPath(args[i + 1]);
                if (args[i] == "--shot-after") shotAfter = int.Parse(args[i + 1]);
                if (args[i] == "--downloads") Places.DownloadsOverride = System.IO.Path.GetFullPath(args[i + 1]);
                if (args[i] == "--autorun") MainForm.Autorun = args[i + 1];
                if (args[i] == "--move-to") Places.MoveTargetOverride = System.IO.Path.GetFullPath(args[i + 1]);
                if (args[i] == "--store") Places.StoreOverride = System.IO.Path.GetFullPath(args[i + 1]);
            }
            if (Array.IndexOf(args, "--tick-mod") >= 0) MainForm.TickModAtStart = true; // (testing the mod's watch)
            // No Windows "unhandled exception" box: an error the window
            // didn't expect goes to its status and details. (Set before the
            // first window, as Windows requires.)
            MainForm form = null;
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
            Application.ThreadException += (s, e) => form?.ShowError(e.Exception);
            form = new MainForm(mock == null);
            if (mock != null) Mock.Fill(form, mock);
            if (MainForm.Autorun != null && shot == null)
            {
                form.StartPosition = FormStartPosition.Manual;
                form.Location = new Point(-4000, -4000); // (out of the way while it runs)
            }
            if (shot != null)
            {
                form.StartPosition = FormStartPosition.Manual;
                form.Location = new Point(-4000, -4000); // drawn off screen
                // (Without --mock, the real setup is drawn once it has looked
                // around: after --shot-after seconds, 20 by default.)
                int wait = mock == null ? shotAfter * 1000 : 1;
                // --tip: the place's note hovered, its tip shown. A tip can't be
                // drawn off screen, so the window shows for a moment and the
                // screen is copied.
                bool tip = Array.IndexOf(args, "--tip") >= 0;
                if (tip)
                {
                    form.Location = new Point(40, 40);
                    form.TopMost = true;
                }
                form.Shown += async (s, e) =>
                {
                    await System.Threading.Tasks.Task.Delay(wait);
                    Application.DoEvents();
                    if (tip)
                    {
                        form.WindowState = FormWindowState.Normal;
                        form.Location = new Point(40, 40);
                        form.TopMost = true;
                        form.BringToFront();
                        form.Activate();
                        await System.Threading.Tasks.Task.Delay(800);
                        Application.DoEvents();
                        form.Tips.Show(form.Tips.GetToolTip(form.WhereNote), form.WhereNote, 16, form.WhereNote.Height + 6);
                        await System.Threading.Tasks.Task.Delay(900);
                        var inside = form.RectangleToScreen(form.ClientRectangle);
                        using (var bmp = new Bitmap(inside.Width, inside.Height))
                        {
                            using (var g = Graphics.FromImage(bmp)) g.CopyFromScreen(inside.Location, Point.Empty, inside.Size);
                            bmp.Save(shot, ImageFormat.Png);
                        }
                        form.Close();
                        return;
                    }
                    using (var bmp = new Bitmap(form.Width, form.Height))
                    {
                        form.DrawToBitmap(bmp, new Rectangle(0, 0, form.Width, form.Height));
                        // The window's inside only (Windows draws its own frame).
                        var inside = form.RectangleToScreen(form.ClientRectangle);
                        var crop = new Rectangle(inside.X - form.Left, inside.Y - form.Top, inside.Width, inside.Height);
                        using (var c = bmp.Clone(crop, bmp.PixelFormat)) c.Save(shot, ImageFormat.Png);
                    }
                    form.Close();
                };
            }
            Application.Run(form);
            return 0;
        }
    }

    // The mock's states: the window's controls set as the real setup sets them.
    static class Mock
    {
        // A place chosen (0 Azahar, 1 SD card, 2 Wi-Fi), its box and its note:
        // a green check when found, a red X when not, the tip on hover.
        static void Place(MainForm f, int which, string box, bool found, string note, string tip)
        {
            f.ToAzahar.Checked = which == 0;
            f.ToSd.Checked = which == 1;
            f.ToWifi.Checked = which == 2;
            f.WhereBox.Text = box;
            f.WherePick.Text = which == 0 ? "Find azahar.exe" : which == 1 ? "Pick the SD card" : "Change...";
            f.CiaBox.Visible = which == 0;
            f.WhereNote.Text = (found ? "✔  " : "✖  ") + note;
            f.WhereNote.ForeColor = found ? Theme.Good : Color.FromArgb(0xB0, 0x24, 0x2E);
            f.Tips.SetToolTip(f.WhereNote, tip);
        }

        public static void Fill(MainForm f, string state)
        {
            f.GameBox.Text = @"C:\GOG Games\HuniePop\HuniePop.exe";
            f.GameNote.Text = "\u2714  HuniePop found (GOG).";
            f.GameNote.ForeColor = Theme.Good;
            f.SaveBox.Checked = true;
            f.ArtBox.Checked = true;
            f.CiaBox.Checked = true;
            f.ModBox.Checked = false;
            f.ModDownload.Enabled = f.ModPick.Enabled = false; // (shown greyed: the card keeps its size)
            f.Bar.Value = 0;
            f.Status.Text = "Ready. Press \"Convert and Install\".";
            // The place: Azahar found, unless a state below says otherwise.
            Place(f, 0, @"C:\Users\you\AppData\Roaming\Azahar\sdmc", true, "Azahar found.",
                  "Nectar goes on Azahar's SD card:\nC:\\Users\\you\\AppData\\Roaming\\Azahar\\sdmc\\3ds\\nectar");
            switch (state)
            {
                case "ready":
                    break;
                case "azahar-missing":
                    Place(f, 0, "", false, "Azahar not found. Press Find azahar.exe, or start Azahar once first.",
                          "Azahar makes its SD card folder (AppData\\Roaming\\Azahar\\sdmc) the first time it starts.\n" +
                          "Install Azahar, start it once and close it, then press Find azahar.exe.");
                    f.Make.Enabled = false;
                    f.Status.Text = "Find Azahar to go on.";
                    break;
                case "sd-found":
                    Place(f, 1, @"E:\", true, "3DS SD card found (E:).",
                          "E:\\ has the Nintendo 3DS and 3ds folders: a 3DS's card, set up for homebrew.\n" +
                          "Nectar goes in E:\\3ds\\nectar. Put the card back in your 3DS when it's done.");
                    break;
                case "sd-none":
                    Place(f, 1, "", false, "No 3DS SD card found. Put your 3DS's SD card in the PC.",
                          "Nectar looks for a removable drive with a Nintendo 3DS folder (every card a 3DS has used has one).\n" +
                          "Put the card in your PC's card reader. If it still isn't found, press Pick the SD card.");
                    f.Make.Enabled = false;
                    f.Status.Text = "Put in the SD card to go on.";
                    break;
                case "sd-nohomebrew":
                    Place(f, 1, @"E:\", false, "This SD card isn't set up for homebrew (no 3ds folder).",
                          "E:\\ is a 3DS's card, but it has no 3ds folder, so the Homebrew Launcher isn't set up on it.\n" +
                          "Set up homebrew on your 3DS first (3ds.hacks.guide), then come back.");
                    f.Make.Enabled = false;
                    f.Status.Text = "Set up homebrew on the SD card to go on.";
                    break;
                case "wifi-ok":
                    Place(f, 2, "192.168.1.20:5000", true, "3DS found at 192.168.1.20.",
                          "ftpd answered at 192.168.1.20:5000.\nKeep ftpd open on your 3DS until it's done.");
                    break;
                case "wifi-bad":
                    Place(f, 2, "192.168.1.20:5000", false, "Can't reach the 3DS. Open ftpd on it and check the address.",
                          "Nothing answered at 192.168.1.20:5000.\nOpen ftpd on your 3DS, check that the 3DS and this PC are on the same Wi-Fi,\n" +
                          "and that the address matches the one at the top of ftpd's screen (press Change... to fix it).");
                    f.Make.Enabled = false;
                    f.Status.Text = "Reach the 3DS to go on.";
                    break;
                case "working":
                    f.ModBox.Checked = true;
                    f.ModNote.Text = "\u2714  Found and checked: sprites by Zoiney.rar";
                    f.ModNote.ForeColor = Theme.Good;
                    f.Make.Enabled = false;
                    f.FindGame.Enabled = f.ModDownload.Enabled = f.ModPick.Enabled = false;
                    f.Status.Text = "Converting the girls' art...   2:14";
                    f.Bar.Value = 0.42;
                    f.ShowDetails(true);
                    f.Log.Text = "HuniePop: C:\\GOG Games\\HuniePop\\HuniePop_Data\r\n" +
                                 "Downloading the 10th anniversary art... done (3 pictures)\r\n" +
                                 "Texture mod: sprites by Zoiney.rar (checked)\r\n" +
                                 "Converting the title... done\r\n" +
                                 "Converting the gallery... done\r\n" +
                                 "Converting the girls' art...";
                    break;
                // The folder and room checks: the real texts.
                case "onedrive":
                    f.ShowWarning(MainForm.FolderWarning(true), MainForm.MoveButton(@"C:\Users\you\Nectar"));
                    Place(f, 1, @"F:\  (NINTENDO, 7.4 GB)", true, "3DS SD card found (F:).",
                          "F:\\ has the 3ds folder: a 3DS's card, set up for homebrew.\nNectar goes in F:\\3ds\\nectar. Put the card back in your 3DS when it's done.");
                    break;
                case "readonly":
                    f.ShowWarning(MainForm.FolderWarning(false), MainForm.MoveButton(@"C:\Users\you\Nectar"));
                    f.Make.Enabled = f.ManualMake.Enabled = false;
                    f.Status.Text = "Move Nectar to go on (the button at the top).";
                    break;
                case "sd-full":
                    Place(f, 1, @"F:\  (NINTENDO, 7.4 GB)", false, MainForm.RoomNote("F:", false, 312L << 20, 800L << 20),
                          MainForm.RoomTip("F:", false, 800L << 20));
                    f.Make.Enabled = false;
                    f.Status.Text = "Make room on the SD card to go on.";
                    break;
                case "azahar-full":
                    Place(f, 0, @"C:\Users\you\AppData\Roaming\Azahar\sdmc", false, MainForm.RoomNote("C:", true, 312L << 20, 800L << 20),
                          MainForm.RoomTip("C:", true, 800L << 20));
                    f.Make.Enabled = false;
                    f.Status.Text = "Make room on C: to go on.";
                    break;
                case "pc-full":
                case "copy-full":
                {
                    SetupStop s = state == "pc-full" ? MainForm.PcRoomStop("C:", (1200L << 20), (900L << 20))
                                                     : MainForm.CopyRoomStop("F:", true, (790L << 20), (312L << 20));
                    if (state == "copy-full")
                        Place(f, 1, @"F:\  (NINTENDO, 7.4 GB)", true, "3DS SD card found (F:).", "");
                    f.Status.Text = "Stopped: " + s.Short;
                    f.Status.ForeColor = Color.FromArgb(0xB0, 0x24, 0x2E);
                    f.ShowDetails(true);
                    f.Log.Text = "HuniePop: C:\\GOG Games\\HuniePop\\HuniePop_Data\r\n" +
                                 (state == "copy-full" ? "Converting... done\r\n\r\nCopying to F:\\3ds\\nectar...\r\n" : "") +
                                 "\r\nStopped: " + s.Message + "\r\n";
                    break;
                }
                case "done":
                    f.ModBox.Checked = true;
                    f.ModNote.Text = "\u2714  Found and checked: sprites by Zoiney.rar";
                    f.ModNote.ForeColor = Theme.Good;
                    f.Status.Text = "✔  Done. Start Nectar in Azahar.";
                    f.Status.ForeColor = Theme.Good;
                    f.Bar.Value = 1;
                    break;
            }
        }
    }
}
