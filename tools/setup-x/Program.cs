// Nectar Setup for Windows, Linux and Mac.
// `--mock <state> --shot <png>` draws a state to a picture (nothing runs).
// Testing: `--root <dir>` another Nectar folder, `--bundle <dir>` the
// download's files (a Mac app's), `--store <dir>` another
// folder for Setup's own files, `--downloads <dir>`, `--move-to <dir>`,
// `--autorun <steps>` (MainWindow.AutorunSteps: game=<file>, make, deploy...), `--tick-mod`.
using System;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Headless;
using Avalonia.Media;
using Avalonia.Styling;
using Avalonia.Themes.Fluent;
using Avalonia.Threading;

namespace NectarSetup
{
    class App : Application
    {
        public override void Initialize()
        {
            Styles.Add(new FluentTheme());
            RequestedThemeVariant = ThemeVariant.Light;
            // The checkboxes and the menu's ticks in plum.
            Resources["SystemAccentColor"] = Look.Plum;
            Resources["SystemAccentColorDark1"] = Look.PlumDark;
            Resources["SystemAccentColorLight1"] = Color.FromRgb(0x74, 0x22, 0x63);
        }

        public override void OnFrameworkInitializationCompleted()
        {
            if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime d)
            {
                var w = new MainWindow(true);
                if (MainWindow.Autorun != null)
                {
                    w.WindowStartupLocation = WindowStartupLocation.Manual;
                    w.Position = new PixelPoint(-4000, -4000); // (out of the way while it runs)
                }
                d.MainWindow = w;
                // (An error the window didn't expect goes to its status and
                // details, not a crash.)
                Dispatcher.UIThread.UnhandledException += (s, e) => { w.ShowError(e.Exception); e.Handled = true; };
            }
            base.OnFrameworkInitializationCompleted();
        }
    }

    static class Program
    {
        [STAThread]
        static int Main(string[] args)
        {
            string mock = null, shot = null;
            for (int i = 0; i + 1 < args.Length; i++)
            {
                if (args[i] == "--mock") mock = args[i + 1];
                if (args[i] == "--shot") shot = args[i + 1];
                if (args[i] == "--root") Places.Root = System.IO.Path.GetFullPath(args[i + 1]);
                if (args[i] == "--store") Places.StoreOverride = System.IO.Path.GetFullPath(args[i + 1]);
                if (args[i] == "--bundle") Places.BundleOverride = System.IO.Path.GetFullPath(args[i + 1]);
                if (args[i] == "--downloads") Places.DownloadsOverride = System.IO.Path.GetFullPath(args[i + 1]);
                if (args[i] == "--move-to") Places.MoveTargetOverride = System.IO.Path.GetFullPath(args[i + 1]);
                if (args[i] == "--autorun") MainWindow.Autorun = args[i + 1];
            }
            if (Array.IndexOf(args, "--tick-mod") >= 0) MainWindow.TickModAtStart = true;
            // (Testing: --check-mod <file> checks a file as the mod against the
            // game found, writes the answer to logs/check-mod.txt and stops.)
            int at = Array.IndexOf(args, "--check-mod");
            if (at >= 0 && at + 1 < args.Length)
            {
                string data = Find.Game();
                string why = data == null ? "no game found" : ModCheck.Verify(args[at + 1], data).GetAwaiter().GetResult();
                System.IO.Directory.CreateDirectory(Places.Logs);
                System.IO.File.WriteAllText(System.IO.Path.Combine(Places.Logs, "check-mod.txt"), (why ?? "the mod: ok, in " + Places.ModFile) + "\n");
                return why == null ? 0 : 1;
            }
            if (mock != null && shot != null) return Shot(mock, shot);
            return BuildApp().UsePlatformDetect().StartWithClassicDesktopLifetime(args);
        }

        static AppBuilder BuildApp() => AppBuilder.Configure<App>().WithInterFont()
            .With(new FontManagerOptions { DefaultFamilyName = "fonts:Inter#Inter" });

        // The window in a state, drawn off screen by Avalonia's own renderer.
        static int Shot(string state, string path)
        {
            BuildApp().UseSkia().UseHeadless(new AvaloniaHeadlessPlatformOptions { UseHeadlessDrawing = false }).SetupWithoutStarting();
            var w = new MainWindow();
            Mock.Fill(w, state);
            w.Show();
            Dispatcher.UIThread.RunJobs();
            var frame = w.CaptureRenderedFrame();
            if (frame == null) return 1;
            frame.Save(path);
            w.Close();
            return 0;
        }
    }

    // The mock's states: the window's controls set as the real setup sets them.
    static class Mock
    {
        static void Place(MainWindow f, int which, string box, bool found, string note)
        {
            f.ToAzahar.IsChecked = which == 0;
            f.ToSd.IsChecked = which == 1;
            f.ToWifi.IsChecked = which == 2;
            f.WhereBox.Text = box;
            f.WherePick.Content = which == 0 ? "Find Azahar..." : which == 1 ? "Pick the SD card" : "Change...";
            f.CiaBox.IsVisible = which == 0;
            f.WhereNote.Text = (found ? "✓  " : "✗  ") + note;
            f.WhereNote.Foreground = Look.B(found ? Look.Good : Look.Bad);
        }

        static void Game(MainWindow f, string path, string note)
        {
            f.GameBox.Text = path;
            f.GameNote.Text = "✓  " + note;
            f.GameNote.Foreground = Look.B(Look.Good);
        }

        public static void Fill(MainWindow f, string state)
        {
            Game(f, @"C:\GOG Games\HuniePop", "HuniePop found (GOG).");
            f.SaveBox.IsChecked = true;
            f.ArtBox.IsChecked = true;
            f.CiaBox.IsChecked = true;
            f.ModBox.IsChecked = false;
            f.ModDownload.IsEnabled = f.ModPick.IsEnabled = false;
            f.Bar.Value = 0;
            f.Status.Text = "Ready. Press \"Convert and Install\".";
            Place(f, 0, @"C:\Users\you\AppData\Roaming\Azahar\sdmc", true, "Azahar found.");
            switch (state)
            {
                case "ready":
                    break;
                case "ready-linux":
                    Game(f, "/home/you/.local/share/Steam/steamapps/common/HuniePop", "HuniePop found (Steam).");
                    Place(f, 0, "/home/you/.local/share/azahar-emu/sdmc", true, "Azahar found.");
                    break;
                case "ready-mac":
                    // (On a Mac the menus are in the screen's menu bar.)
                    f.MenuBar.IsVisible = false;
                    Game(f, "/Volumes/HuniePop/HuniePop.app", "HuniePop found (GOG's Mac installer, opened).");
                    Place(f, 1, "/Volumes/NINTENDO3DS", true, "3DS SD card found (NINTENDO3DS).");
                    break;
                case "working":
                    f.ModBox.IsChecked = true;
                    f.ModNote.Text = "✓  Found and checked: sprites by Zoiney.rar";
                    f.ModNote.Foreground = Look.B(Look.Good);
                    f.Make.IsEnabled = false;
                    f.FindGame.IsEnabled = false;
                    f.Status.Text = "Converting the girls and places...   2:14";
                    f.Bar.Value = 0.42;
                    f.ShowDetails(true);
                    f.Log.Text = "HuniePop: C:\\GOG Games\\HuniePop\\HuniePop_Data\n" +
                                 "The 10th anniversary art: downloading...\n  3 of 3 pictures ready.\n" +
                                 "The texture mod: ready.\nConverting your game (several minutes the first time)...\n" +
                                 "  the title screen...\n    done (14 s)\n  the photo gallery...\n    done (28 s)\n  the girls and places...";
                    break;
                case "done":
                    f.ModBox.IsChecked = true;
                    f.ModNote.Text = "✓  Found and checked: sprites by Zoiney.rar";
                    f.ModNote.Foreground = Look.B(Look.Good);
                    f.ModDownload.IsEnabled = f.ModPick.IsEnabled = true;
                    f.Status.Text = "✓  Done. Start Nectar in Azahar.";
                    f.Status.Foreground = Look.B(Look.Good);
                    f.Bar.Value = 1;
                    break;
                case "onedrive":
                    f.ShowWarning("⚠  This Nectar folder is in OneDrive. Setup makes about 800 MB of files here, which OneDrive would upload, and it can make them online-only so copying fails.",
                                  @"Move to C:\Users\you\Nectar");
                    break;
            }
        }
    }
}
