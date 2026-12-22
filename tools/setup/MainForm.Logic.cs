// What the window does: find the game, check for a mod and watch for its
// download, make the 3DS files, and put them on Azahar, an SD card or a 3DS
// over Wi-Fi.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace NectarSetup
{
    // A stop with a short line for the window's status and the whole story
    // (the message) for the details.
    class SetupStop : Exception
    {
        public readonly string Short;
        public SetupStop(string shortText, string full) : base(full) { Short = shortText; }
    }

    partial class MainForm
    {
        static readonly string[] ArtNames = { "Hp_10th_anniversary_audrey_dry.jpg", "Hp_10th_anniversary_audrey_wet.jpg", "Hp_10th_anniversary_cover.jpg" };

        public static bool TickModAtStart;
        Links links = new Links();
        string data;                 // HuniePop_Data
        bool modInGame, modReady, checkingMod, working;
        // The January 23, 2015 build (the converter says, reading the game's
        // data): its save is HuniePopSaveData.game, on the card too (so it
        // goes back to that PC as it is).
        bool january;
        string SaveName => january ? "HuniePopSaveData.game" : "HuniePopSaveData1.game";
        readonly List<(string From, string To)> saveFiles = new List<(string, string)>();
        string azaharExe, azaharSd, sdRoot, ftpAddress = "";
        bool cleanInstall; // Advanced > Clean install: every file sent again
        FtpSender ftp;
        // The place's checks: a 250 ms timer that looks again while the place
        // isn't found (LookAgain).
        readonly Timer look = new Timer { Interval = 250 };
        int lookTicks, ftpWait;
        bool ftpOk, ftpTrying, sdPicked;
        string ftpTriedFor; // the address the last try was for

        // The conversion step running: its share of the bar, eased by its expected time.
        class Step { public string What; public double From, Span, Expect; public DateTime Started = DateTime.Now; }
        Step step;
        readonly Timer tick = new Timer { Interval = 250 };

        // Watching the Downloads folder for the mod.
        readonly Timer watch = new Timer { Interval = 2000 };
        DateTime watchSince = DateTime.Now;
        readonly Dictionary<string, long> seen = new Dictionary<string, long>(StringComparer.OrdinalIgnoreCase);
        readonly HashSet<string> tried = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        string modMessage;           // the last check's result, shown under the mod
        Color modMessageColor;

        static readonly Color Bad = Color.FromArgb(0xB0, 0x24, 0x2E);

        void Wire()
        {
            Shown += async (s, e) =>
            {
                // (A failure while looking around is shown, not lost.)
                try { await Start(); }
                catch (Exception x) { ShowError(x); }
            };
            FormClosing += (s, e) => { if (ftp != null && !ftp.Done) ftp.Cancel = true; Tool.StopRunning(); };
            tick.Tick += (s, e) => Tick();
            watch.Tick += async (s, e) => await Watch();
            FindGame.Click += async (s, e) => await PickGame();
            ModBox.CheckedChanged += (s, e) => { if (ModBox.Checked) watchSince = DateTime.Now.AddMinutes(-1); ShowMod(); };
            ModDownload.Click += (s, e) => OpenModPage();
            ModPick.Click += async (s, e) => await PickMod();
            WarnButton.Click += async (s, e) => await MoveNectar();
            // The one button: convert, then install where you play; while
            // sending to the 3DS it's Stop.
            Make.Click += async (s, e) =>
            {
                if (ftp != null && !ftp.Done) { ftp.Cancel = true; Make.Enabled = false; Make.Text = "Stopping..."; return; }
                await ConvertAndInstall();
            };
            // Advanced: the files alone, for copying by hand.
            ManualMake.Click += async (s, e) => { if (await MakeFiles()) Done(null); };
            // Advanced: every file sent again.
            CleanInstallItem.Click += async (s, e) =>
            {
                string where = ToWifi.Checked ? "the 3DS (Wi-Fi)" : ToSd.Checked ? "the SD card" : "Azahar";
                if (MessageBox.Show(this, "Convert, then send every one of Nectar's files to " + where + " again, " +
                        "replacing what's there, and remove the old files Nectar no longer has.\n\n" +
                        "Kept: your saves, Settings, the game's logs, and the Kickstarter " +
                        "and uncensored patch files.", "Clean install", MessageBoxButtons.OKCancel) != DialogResult.OK) return;
                cleanInstall = true;
                try { await ConvertAndInstall(); }
                finally { cleanInstall = false; }
            };
            OpenFolderItem.Click += (s, e) => Process.Start(new ProcessStartInfo("explorer.exe", "\"" + Path.Combine(Places.Root, "3ds") + "\"") { UseShellExecute = true });
            DeleteCacheItem.Click += (s, e) => ToggleDeleteCache();
            ViewLogItem.Click += (s, e) => ViewLog();
            OpenLogsItem.Click += (s, e) =>
            {
                Directory.CreateDirectory(Places.Logs);
                Process.Start(new ProcessStartInfo("explorer.exe", "\"" + Places.Logs + "\"") { UseShellExecute = true });
            };
            foreach (Segment g in new[] { ToAzahar, ToSd, ToWifi }) g.CheckedChanged += (s, e) => { if (((Segment)s).Checked) ShowTarget(); };
            WherePick.Click += async (s, e) => await PickWhere();
            WhereBox.TextChanged += (s, e) =>
            {
                if (!ToWifi.Checked || WhereBox.ReadOnly || ftpAddress == WhereBox.Text) return;
                ftpAddress = WhereBox.Text;
                ftpOk = false;
                ftpTriedFor = null;
                ftpWait = 4; // (a second after the typing stops)
                ShowTarget();
            };
            // The SD card and ftpd looked for again while they aren't found.
            look.Tick += async (s, e) => await LookAgain();
            look.Start();
        }

        // A line in the details, and in logs\setup.log (once Start has begun it).
        bool logging;
        void Say(string text)
        {
            Log.AppendText(text + "\r\n");
            if (!logging) return;
            try { File.AppendAllText(Places.SetupLog, text + "\r\n"); }
            catch (Exception) { }
        }

        // setup.log begun for this run: the last one kept as setup-old.log.
        void StartLog()
        {
            try
            {
                Directory.CreateDirectory(Places.Logs);
                string old = Path.Combine(Places.Logs, "setup-old.log");
                if (File.Exists(Places.SetupLog)) File.Move(Places.SetupLog, old, true);
                string version = Places.FirstLine(Path.Combine(Places.Root, "version.txt"));
                File.WriteAllText(Places.SetupLog, string.Format("Nectar Setup's log, {0:yyyy-MM-dd HH:mm}\r\nVersion: {1}\r\nNectar folder: {2}\r\nSetup's files: {3}\r\n\r\n",
                    DateTime.Now, version.Length > 0 ? version : "(no version.txt)", Places.Root, Places.Store));
                logging = true;
            }
            catch (Exception) { }
        }

        // Logs > View latest log: setup.log in the program Windows opens .log
        // files with (Windows asks which, when none is set).
        void ViewLog()
        {
            if (!File.Exists(Places.SetupLog))
            {
                MessageBox.Show(this, "There's no log yet. Setup writes one each time it runs.", "Nectar Setup");
                return;
            }
            try { Process.Start(new ProcessStartInfo(Places.SetupLog) { UseShellExecute = true }); }
            catch (Exception)
            {
                // (No program for .log files: Windows' "Open with" box.)
                try { Process.Start(new ProcessStartInfo("rundll32.exe", "shell32.dll,OpenAs_RunDLL " + Places.SetupLog) { UseShellExecute = false }); }
                catch (Exception e) { MessageBox.Show(this, "The log couldn't be opened: " + e.Message + "\n\n" + Places.SetupLog, "Nectar Setup"); }
            }
        }

        // Advanced > Delete the cache when done: ticking it warns first.
        void ToggleDeleteCache()
        {
            if (!DeleteCacheItem.Checked)
            {
                if (MessageBox.Show(this, "After each convert, Setup deletes its cache, the downloaded art and the mod (about 700 MB, in " +
                        Places.Store + "). Converting again will take about 15 minutes longer, and the mod will need downloading again.",
                        "Delete the cache when done", MessageBoxButtons.OKCancel, MessageBoxIcon.Warning) != DialogResult.OK) return;
                Places.Remember(Places.DeleteCacheFile, "on");
                DeleteCacheItem.Checked = File.Exists(Places.DeleteCacheFile);
            }
            else
            {
                try { File.Delete(Places.DeleteCacheFile); } catch (Exception) { }
                DeleteCacheItem.Checked = File.Exists(Places.DeleteCacheFile);
            }
        }

        // An error nothing else caught: in the status line, the whole of it in the details.
        public void ShowError(Exception x)
        {
            try
            {
                Say("Something went wrong: " + x);
                Status.Text = "Something went wrong: " + x.Message;
                Status.ForeColor = Bad;
                resultShown = true;
                ShowDetails(true);
                if (working) SetWorking(false);
                UpdateMake();
            }
            catch (Exception) { }
        }

        void Note(Label l, string text, Color? color = null) { l.Text = text; l.ForeColor = color ?? Theme.Muted; }

        static string Clock(TimeSpan t) => string.Format("{0}:{1:00}", (int)t.TotalMinutes, t.Seconds);

        void Tick()
        {
            Step st = step;
            if (st == null) return;
            double secs = (DateTime.Now - st.Started).TotalSeconds;
            Status.Text = st.What + "...   " + Clock(DateTime.Now - st.Started);
            // Eased toward the step's end by its expected time, never quite there.
            Bar.Value = st.From + st.Span * 0.95 * (1 - Math.Exp(-secs / st.Expect));
        }

        // ---- Starting ----------------------------------------------------------------
        async Task Start()
        {
            ActiveControl = Make;
            Bar.Value = 0;
            if (!File.Exists(Places.Converter))
            {
                Status.Text = "nectar-convert.exe is missing from the setup folder. Unpack the whole Nectar download again.";
                Status.ForeColor = Bad;
                FindGame.Enabled = Make.Enabled = ManualMake.Enabled = CleanInstallItem.Enabled = false;
                ModDownload.Enabled = ModPick.Enabled = false;
                return;
            }
            StartLog();
            CheckFolder();
            links = Links.Load();
            // What an older Setup wrote in setup\ moved to its own folder
            // first (the remembered paths and the mod's check below look there).
            if (Places.HasOldFiles)
            {
                Status.Text = "Moving Setup's saved files to " + Places.Store + "...";
                int moved = await Task.Run(() => Places.MoveOldFiles());
                if (moved > 0) Say("Setup's saved files (cache, downloads, mod, logs, backups, remembered places) moved to " + Places.Store + ".");
                Status.Text = "";
            }
            DeleteCacheItem.Checked = File.Exists(Places.DeleteCacheFile);
            modReady = File.Exists(Places.ModFile);
            if (modReady || TickModAtStart) ModBox.Checked = true; // (downloaded before: it's wanted)
            ftpAddress = Places.FirstLine(Places.FtpAddressFile);
            ShowMod();
            Note(GameNote, "Looking for HuniePop...");
            WhereBox.Text = "Looking for Azahar and an SD card...";
            string d = await Task.Run(() => Find.Game());
            if (d != null) await UseGame(d);
            else Note(GameNote, "HuniePop was not found on this PC. Press \"Find HuniePop.exe\" and pick it in your game's folder.", Bad);
            var (exe, sd) = await Task.Run(() => (Find.AzaharExe(), Find.SdCard()));
            UseAzahar(exe);
            UseSd(sd);
            // The SD card first when a 3DS card is in a reader, else Azahar if it's here.
            Segment pick = sdRoot != null && Find.Is3dsCard(sdRoot) ? ToSd : azaharExe != null ? ToAzahar : ToSd;
            if (pick.Checked) ShowTarget(); else pick.Checked = true;
            UpdateMake();
            if (Autorun != null) await AutorunSteps();
        }

        // ---- The folder ----------------------------------------------------------
        // In OneDrive: a warning (OneDrive would upload ~800 MB, and can make the
        // files online-only so copying fails). Can't be written (Program Files, a
        // locked folder, ransomware protection): a warning, and Convert waits.
        // Either way the button moves Nectar to the user's own folder.
        bool folderLocked;

        public static string FolderWarning(bool oneDrive) => oneDrive
            ? "⚠  This Nectar folder is in OneDrive. Setup makes about 800 MB of files here, which OneDrive would upload, and it can make them online-only so copying fails."
            : "⚠  Setup can't save files in this folder (Windows doesn't allow it here).";

        public static string MoveButton(string to) => "Move to " + to;

        void CheckFolder()
        {
            folderLocked = !(Places.CanWrite(Places.Store) && Places.CanWrite(Places.Nectar));
            bool oneDrive = Places.OneDriveOf(Places.Root) != null;
            string to = Places.MoveTarget;
            bool canMove = !string.Equals(Path.GetFullPath(to).TrimEnd('\\'), Path.GetFullPath(Places.Root).TrimEnd('\\'), StringComparison.OrdinalIgnoreCase);
            if (folderLocked || oneDrive) ShowWarning(FolderWarning(oneDrive && !folderLocked), canMove ? MoveButton(to) : null);
            else ShowWarning(null, null);
            if (folderLocked) Say("This folder can't be written: " + Places.Root);
            else if (oneDrive) Say("This folder is in OneDrive: " + Places.Root);
        }

        // Nectar copied to the user's own folder (deleting nothing here), then
        // started from there. One already there is opened instead. Left out:
        // the converted game (made again) and the logs. (The converter's cache
        // and the mod are outside it, in Places.Store.)
        async Task MoveNectar()
        {
            string to = Places.MoveTarget, exe = Path.Combine(to, "Nectar Setup.exe");
            if (!File.Exists(exe) && Directory.Exists(to) && Directory.EnumerateFileSystemEntries(to).Any())
            {
                MessageBox.Show(this, to + " already has other files in it. Move the Nectar folder yourself, somewhere outside OneDrive, and start Nectar Setup from there.", "Nectar Setup");
                return;
            }
            SetWorking(true);
            WarnButton.Enabled = false;
            try
            {
                if (!File.Exists(exe))
                {
                    var skip = new[] { Places.Content, Places.Logs }.Select(p => Path.GetFullPath(p).TrimEnd('\\')).ToList();
                    var files = Directory.EnumerateFiles(Places.Root, "*", new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = true })
                        .Where(f => !skip.Any(s => f.StartsWith(s + "\\", StringComparison.OrdinalIgnoreCase))).ToList();
                    long total = files.Sum(f => new FileInfo(f).Length), done = 0;
                    long free = Places.FreeBytes(to);
                    if (free >= 0 && total + (64L << 20) > free)
                        throw new SetupStop("not enough room on " + Places.Drive(to) + " to move Nectar.",
                            string.Format("Moving Nectar needs about {0} on {1}; it has {2}.", Places.Size(total), Places.Drive(to), Places.Size(free)));
                    Say("Moving Nectar to " + to + "...");
                    foreach (string f in files)
                    {
                        Status.Text = string.Format("Moving Nectar to {0}: {1:N0} of {2:N0} MB", to, done / 1048576.0, total / 1048576.0);
                        string dest = Path.Combine(to, Path.GetRelativePath(Places.Root, f));
                        await Task.Run(() =>
                        {
                            Directory.CreateDirectory(Path.GetDirectoryName(dest));
                            File.Copy(f, dest, true);
                        });
                        done += new FileInfo(f).Length;
                        Bar.Value = total > 0 ? (double)done / total : 1;
                    }
                    if (!Places.CanWrite(Path.Combine(to, "setup")))
                        throw new SetupStop("Windows doesn't allow saving in " + to + " either.", "Copied, but " + to + " can't be written either. Move the Nectar folder yourself.");
                    Say("  Moved (" + files.Count + " files). Nothing here was deleted.");
                }
                if (Autorun != null) { Say("  (Testing: " + exe + " not started.)"); SetWorking(false); return; }
                Process.Start(new ProcessStartInfo(exe) { WorkingDirectory = to, UseShellExecute = true });
                Close();
            }
            catch (Exception e)
            {
                Say("Couldn't move Nectar: " + e.Message);
                Status.Text = "Couldn't move Nectar: " + (e is SetupStop s ? s.Short : e.Message);
                resultShown = true;
                SetWorking(false);
                Status.ForeColor = Bad;
                WarnButton.Enabled = true;
            }
        }

        // --autorun make,clean,move,deploy[=azahar|sd|<address>] (testing):
        // presses the buttons in that order, keeps the log in
        // logs\autorun.txt and closes.
        public static string Autorun;

        async Task AutorunSteps()
        {
            foreach (string part in Autorun.Split(','))
            {
                if (part == "make" && ManualMake.Enabled) { if (await MakeFiles()) Done(null); } // (as Advanced's)
                else if (part == "clean") cleanInstall = true; // (for the deploys after it)
                else if (part == "move") await MoveNectar();
                else if (part.StartsWith("deploy"))
                {
                    string where = part.Contains('=') ? part.Substring(part.IndexOf('=') + 1) : "";
                    if (where == "azahar") ToAzahar.Checked = true;
                    else if (where == "sd") ToSd.Checked = true;
                    else if (where.Length > 0)
                    {
                        ToWifi.Checked = true;
                        WhereBox.Text = where;
                        await TryFtp();
                    }
                    if (PlaceReady()) await DeployFiles();
                    else Say("Deploy: not ready (" + WhereNote.Text + ")");
                }
                File.AppendAllText(Path.Combine(Places.Logs, "autorun.txt"), "== " + part + "\r\n" + Log.Text + "Status: " + Status.Text + "\r\n");
            }
            Close();
        }

        // ---- The game ---------------------------------------------------------------------
        async Task PickGame()
        {
            using (var dialog = new OpenFileDialog { Title = "Find HuniePop.exe", Filter = "HuniePop (HuniePop.exe)|HuniePop.exe|Programs (*.exe)|*.exe" })
            {
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                string d = Find.DataDir(Path.GetDirectoryName(dialog.FileName));
                if (d != null) await UseGame(d);
                else MessageBox.Show(this, "There is no HuniePop_Data folder beside that file. Pick the HuniePop.exe in your game's folder.", "Nectar Setup");
            }
        }

        async Task UseGame(string dataDir)
        {
            data = dataDir;
            string gameDir = Path.GetDirectoryName(dataDir);
            GameBox.Text = gameDir;
            Places.Remember(Places.GamePathFile, gameDir);
            Note(GameNote, "Checking your game for a texture mod...");
            FindGame.Enabled = false;
            UpdateMake();
            // The converter compares the girls' art with the game's own checksums.
            modInGame = false;
            january = false;
            try
            {
                RunResult scan = await Tool.Run(Places.Converter, new[] { "mod-scan", dataDir }, Path.Combine(Places.Logs, "mod-scan.log"));
                january = scan.Err.Contains("game build: January 23");
                if (scan.Code == 0)
                    foreach (Match m in Regex.Matches(scan.Out, @"installed crc32=([0-9a-f]+).*game's own crc32=([0-9a-f]+)"))
                        if (m.Groups[1].Value != m.Groups[2].Value) modInGame = true;
            }
            catch (Exception) { }
            FindGame.Enabled = true;
            Note(GameNote, january ? "✔  HuniePop found (the January 23, 2015 version)." : "✔  HuniePop found.", Theme.Good);

            // The PC save, and the official patch and Kickstarter files beside the game.
            saveFiles.Clear();
            string saveFrom = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), @"AppData\LocalLow\HuniePot\HuniePop");
            // (HuniePopSaveData1.game, else the older name; the copy has the
            // build's own name. The January 23 build saves under the older
            // name: its first, then the other.)
            foreach (string n in january ? new[] { "HuniePopSaveData.game", "HuniePopSaveData1.game" }
                                         : new[] { "HuniePopSaveData1.game", "HuniePopSaveData.game" })
            {
                string p = Path.Combine(saveFrom, n);
                if (File.Exists(p)) { saveFiles.Add((p, Path.Combine(Places.Saves, SaveName))); break; }
            }
            foreach (string n in new[] { "huniepop_uncensored_patch.game", "huniepop_kickstarter_bonus_6DAC2798E0.game" })
            {
                string p = Path.Combine(gameDir, n);
                if (File.Exists(p)) saveFiles.Add((p, Path.Combine(Places.Nectar, n)));
            }
            if (saveFiles.Count > 0)
            {
                SaveBox.Enabled = true;
                SaveBox.Text = "Copy my PC save to the 3DS";
                SaveNote.Text = "It replaces the save Nectar has there. Leave this off to keep a save you made on the 3DS.";
            }
            else
            {
                SaveBox.Enabled = false;
                SaveBox.Checked = false;
                SaveBox.Text = "Copy my PC save to the 3DS (no PC save found)";
                SaveNote.Text = "Nectar starts with empty save slots.";
            }
            ShowMod();
        }

        // ---- The mod ------------------------------------------------------------------------
        void ShowMod()
        {
            bool waiting = false;
            if (modInGame)
            {
                ModBox.Checked = true;
                ModBox.Enabled = false;
                ModDownload.Enabled = ModPick.Enabled = false;
                Note(ModNote, "A texture mod is installed in your game: it is included.");
            }
            else
            {
                ModBox.Enabled = !working;
                ModDownload.Enabled = ModPick.Enabled = ModBox.Checked && !working && !checkingMod;
                if (!ModBox.Checked) Note(ModNote, "");
                else if (checkingMod) { }
                else if (modMessage != null) Note(ModNote, modMessage, modMessageColor);
                else if (modReady) Note(ModNote, "✔  Downloaded and checked before: it's ready.", Theme.Good);
                else Note(ModNote, "Waiting for \"" + ModCheck.FileName + "\" in your Downloads folder...");
                waiting = ModBox.Checked && !modReady;
            }
            watch.Enabled = waiting && !working;
            UpdateMake();
        }

        void OpenModPage()
        {
            if (links.Mod.Count == 0)
            {
                MessageBox.Show(this, "setup\\links.txt has no link for the mod. Unpack the whole Nectar download again.", "Nectar Setup");
                return;
            }
            watchSince = DateTime.Now.AddMinutes(-1);
            try { Process.Start(new ProcessStartInfo(links.Mod[0]) { UseShellExecute = true }); }
            catch (Exception e) { MessageBox.Show(this, "Couldn't open your browser (" + e.Message + "). The link: " + links.Mod[0], "Nectar Setup"); }
        }

        async Task PickMod()
        {
            using (var dialog = new OpenFileDialog
            {
                Title = "Pick the mod's file",
                Filter = "The mod (*.rar, *.zip, *.7z, resources.assets)|*.rar;*.zip;*.7z;resources.assets|All files (*.*)|*.*",
                InitialDirectory = Places.UserDownloads(),
            })
            {
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                await CheckMod(dialog.FileName);
            }
        }

        // A new archive in Downloads (since the box was ticked or the page opened),
        // or one named for Zoiney, once its size has settled (the browser is done).
        async Task Watch()
        {
            if (checkingMod || working || modReady || !ModBox.Checked || data == null) return;
            string dir = Places.UserDownloads();
            if (!Directory.Exists(dir)) return;
            foreach (FileInfo f in new DirectoryInfo(dir).EnumerateFiles())
            {
                if (!ModCheck.IsCandidate(f.Name) || tried.Contains(f.FullName)) continue;
                bool named = f.Name.IndexOf("zoiney", StringComparison.OrdinalIgnoreCase) >= 0;
                if (!named && f.LastWriteTime < watchSince && f.CreationTime < watchSince) continue;
                if (f.Length < 1 << 20) continue;
                bool settled = seen.TryGetValue(f.FullName, out long was) && was == f.Length;
                seen[f.FullName] = f.Length;
                if (!settled) continue;
                try { using (f.Open(FileMode.Open, FileAccess.Read, FileShare.None)) { } }
                catch (IOException) { continue; } // (still being written)
                await CheckMod(f.FullName);
                return;
            }
        }

        async Task CheckMod(string file)
        {
            if (data == null)
            {
                modMessage = "Find your game first: the mod is checked against it.";
                modMessageColor = Bad;
                ShowMod();
                return;
            }
            string name = Path.GetFileName(file);
            tried.Add(file);
            checkingMod = true;
            watch.Enabled = false;
            Note(ModNote, "Checking " + name + "...");
            ShowMod();
            string why = await ModCheck.Verify(file, data);
            checkingMod = false;
            if (why == null)
            {
                modReady = true;
                modMessage = "✔  Found and checked: " + name;
                modMessageColor = Theme.Good;
            }
            else
            {
                modMessage = name + " isn't the mod: " + why + "." + (modReady ? "" : " Still watching...");
                modMessageColor = Bad;
            }
            ShowMod();
        }

        // ---- Make the 3DS files -----------------------------------------------------------------
        // "Convert and Install": the game found, the mod ready (or not wanted),
        // and the place found. Advanced's conversion: the place not needed.
        // The line under it says what's still missing.
        string lastHint;
        bool resultShown;
        void UpdateMake()
        {
            if (ftp != null && !ftp.Done) return; // (it's the Stop button)
            bool modWaiting = ModBox.Checked && !modInGame && !modReady;
            bool files = data != null && !working && !checkingMod && !modWaiting && !folderLocked;
            ManualMake.Enabled = files;
            Make.Enabled = files && PlaceReady();
            CleanInstallItem.Enabled = Make.Enabled;
            if (working || data == null) return;
            string hint = folderLocked ? "Move Nectar to go on (the button at the top)."
                        : modWaiting ? (checkingMod ? null : "Download the mod, or untick it, to go on.")
                        : !PlaceReady() ? PlaceHint() : "Ready. Press \"Convert and Install\".";
            if (hint == null) return;
            // A result (Done, Stopped) stays while all is ready; a problem
            // since then replaces it.
            bool ready = hint.StartsWith("Ready.");
            if (resultShown && ready) return;
            if (hint == lastHint && Status.Text.Length > 0) return;
            resultShown = false;
            lastHint = hint;
            Status.Text = hint;
            Status.ForeColor = Theme.Text;
        }

        void SetWorking(bool on)
        {
            working = on;
            if (on) roomRoot = null; // (measured again after: the files there change)
            FindGame.Enabled = !on;
            SaveBox.Enabled = !on && saveFiles.Count > 0;
            ArtBox.Enabled = !on;
            ToAzahar.Enabled = ToSd.Enabled = ToWifi.Enabled = !on;
            WherePick.Enabled = !on;
            WhereBox.ReadOnly = !ToWifi.Checked || on;
            if (on) Make.Enabled = ManualMake.Enabled = CleanInstallItem.Enabled = false;
            ShowMod();
            if (!on) ShowTarget();
            Status.ForeColor = Theme.Text;
        }

        static bool IsJpeg(string path)
        {
            if (!File.Exists(path)) return false;
            byte[] b = File.ReadAllBytes(path);
            return b.Length > 10000 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF;
        }

        // A save in HuniePop3DS's format: it starts "HPBF1".
        static bool IsHpbf(string path)
        {
            byte[] head = new byte[5];
            using (var f = File.OpenRead(path))
                if (f.Read(head, 0, 5) != 5) return false;
            return System.Text.Encoding.ASCII.GetString(head) == "HPBF1";
        }

        // The 3ds folder made; true when it was.
        async Task<bool> MakeFiles()
        {
            SetWorking(true);
            Log.Clear();
            bool ok = false;
            Status.Text = "Working...";
            Bar.Value = 0;
            try
            {
                Directory.CreateDirectory(Places.Logs);
                Directory.CreateDirectory(Places.Downloads);
                // Room on the PC first: the converted game in the Nectar
                // folder (the old one is replaced) and, the first time, the
                // converter's cache in Setup's own folder (each on its drive).
                long contentNeed = Math.Max(0, Places.NectarEstimate - Places.Bytes(Places.Content));
                long cacheNeed = Directory.Exists(Places.Cache) ? 0 : Places.CacheEstimate;
                string nectarDrive = Places.Drive(Places.Root), cacheDrive = Places.Drive(Places.Store);
                if (string.Equals(nectarDrive, cacheDrive, StringComparison.OrdinalIgnoreCase))
                {
                    contentNeed += cacheNeed;
                    cacheNeed = 0;
                }
                long pcFree = Places.FreeBytes(Places.Root);
                if (pcFree >= 0 && contentNeed > pcFree) throw PcRoomStop(nectarDrive, contentNeed, pcFree);
                long cacheFree = Places.FreeBytes(Places.Store);
                if (cacheNeed > 0 && cacheFree >= 0 && cacheNeed > cacheFree) throw PcRoomStop(cacheDrive, cacheNeed, cacheFree);
                // The save first (nothing to download).
                if (SaveBox.Checked)
                {
                    foreach (var (from, to) in saveFiles)
                    {
                        Directory.CreateDirectory(Path.GetDirectoryName(to));
                        if (IsHpbf(from))
                        {
                            // A save in HuniePop3DS's format (the PC can't read it):
                            // the original kept as .HPBF1, the copy converted to the
                            // PC's format. The PC's own file is left as it is.
                            File.Copy(from, to + ".HPBF1", true);
                            RunResult fix = await Tool.Run(Places.Converter, new[] { "fix-save", from, to }, Path.Combine(Places.Logs, "fix-save.log"));
                            if (fix.Code != 0) throw new Exception("Your PC save is in HuniePop3DS's format and couldn't be converted (Logs > Open log folder: fix-save.log).");
                            Say("Your PC save was in HuniePop3DS's format: converted to the PC's.");
                        }
                        else
                        {
                            File.Copy(from, to, true);
                        }
                    }
                    // A copy under the other name there is deleted (the build's own is read first anyway).
                    string old = Path.Combine(Places.Saves, january ? "HuniePopSaveData1.game" : "HuniePopSaveData.game");
                    if (File.Exists(old)) File.Delete(old);
                    Say("Your PC save: copied.");
                }
                // The art.
                var artArgs = new List<string>();
                if (ArtBox.Checked)
                {
                    Say("The 10th anniversary art: downloading...");
                    Status.Text = "Downloading the 10th anniversary art...";
                    using (var http = new HttpClient { Timeout = TimeSpan.FromMinutes(2) })
                    {
                        http.DefaultRequestHeaders.UserAgent.ParseAdd("Nectar-setup");
                        for (int i = 0; i < ArtNames.Length; i++)
                        {
                            string to = Path.Combine(Places.Downloads, ArtNames[i]);
                            if (!IsJpeg(to))
                            {
                                try
                                {
                                    if (!links.Art.TryGetValue(ArtNames[i], out string url)) throw new Exception("no link in setup\\links.txt");
                                    byte[] b = await http.GetByteArrayAsync(url);
                                    await File.WriteAllBytesAsync(to + ".part", b);
                                    File.Move(to + ".part", to, true);
                                }
                                catch (Exception e) { Say(string.Format("  {0}: couldn't download it ({1})", ArtNames[i], e.Message)); }
                            }
                            Bar.Value = 0.05 * (i + 1) / 3;
                        }
                    }
                    string[] art = ArtNames.Select(n => Path.Combine(Places.Downloads, n)).ToArray();
                    if (IsJpeg(art[0]) && IsJpeg(art[1])) artArgs.AddRange(new[] { "--bonus-photo", "audrey=" + art[0].Replace('\\', '/') + "," + art[1].Replace('\\', '/') });
                    if (IsJpeg(art[2])) artArgs.AddRange(new[] { "--bonus-page", "10th Anniversary|audrey|" + art[2].Replace('\\', '/') });
                    Say(string.Format("  {0} of 3 pictures ready.", art.Count(IsJpeg)));
                }
                // The mod (checked when it was found).
                var modArgs = new List<string>();
                if (ModBox.Checked && !modInGame && File.Exists(Places.ModFile))
                {
                    modArgs.AddRange(new[] { "--mod-assets", Places.ModFile });
                    Say("The texture mod: ready.");
                }

                // Converting: everything in content is made here.
                Say("Converting your game (several minutes the first time)...");
                if (Directory.Exists(Places.Content))
                    foreach (FileSystemInfo f in new DirectoryInfo(Places.Content).EnumerateFileSystemInfos())
                    {
                        if (f is DirectoryInfo d) d.Delete(true); else f.Delete();
                    }
                Directory.CreateDirectory(Places.Content);
                var steps = new[] {
                    (Cmd: "convert-title", What: "the title screen", Share: 0.02, Expect: 15.0),
                    (Cmd: "convert-gallery", What: "the photo gallery", Share: 0.23, Expect: 260.0),
                    (Cmd: "convert-location", What: "the girls and places", Share: 0.49, Expect: 570.0),
                    (Cmd: "convert-sounds", What: "the music, voices and sounds", Share: 0.06, Expect: 70.0),
                };
                double at = 0.20;
                tick.Start();
                DateTime convertStarted = DateTime.UtcNow;
                Say("  (the converter's cache: " + Places.Cache + ")");
                foreach (var s in steps)
                {
                    Say("  " + s.What + "...");
                    DateTime started = DateTime.Now;
                    var args = new List<string> { s.Cmd, data, Places.Content };
                    if (s.Cmd != "convert-sounds") { args.AddRange(new[] { "--cache", Places.Cache }); args.AddRange(modArgs); }
                    if (s.Cmd == "convert-gallery" || s.Cmd == "convert-location") args.AddRange(artArgs);
                    string log = Path.Combine(Places.Logs, s.Cmd + ".log");
                    step = new Step { What = "Converting " + s.What, From = at, Span = s.Share, Expect = s.Expect };
                    RunResult r = await Tool.Run(Places.Converter, args, log);
                    step = null;
                    if (r.Code != 0)
                    {
                        Say("  Failed. The log: " + log);
                        foreach (string line in File.ReadAllLines(log).Where(l => l.Trim().Length > 0).TakeLast(6)) Say("    " + line);
                        throw new Exception("Converting failed (send the log above with your report).");
                    }
                    at += s.Share;
                    Bar.Value = at;
                    Say(string.Format("    done ({0:N0} s)", (DateTime.Now - started).TotalSeconds));
                }
                Bar.Value = 1;
                // The cache's pages this convert didn't use (an older
                // Nectar's, or a mod since left out) deleted.
                long freed = await Task.Run(() => Places.PruneCache(convertStarted));
                if (freed > 0) Say("  The converter's cache: " + Places.Size(freed) + " of unused pages deleted.");
                string modTxt = Path.Combine(Places.Content, "mod.txt");
                string mod = File.Exists(modTxt) ? File.ReadAllLines(modTxt).FirstOrDefault(l => !l.StartsWith("#")) ?? "" : "";
                if (mod.StartsWith("mod ")) Say("Texture mod: included (switch it in the hidden settings).");
                Say("Converted: the 3ds folder beside Nectar Setup.exe.");
                ok = true;
            }
            catch (Exception e)
            {
                Say("");
                Say("Stopped: " + e.Message);
                Status.Text = "Stopped: " + (e is SetupStop s ? s.Short : e.Message);
                resultShown = true;
                ShowDetails(true);
            }
            finally
            {
                tick.Stop();
                step = null;
                SetWorking(false);
                if (!ok) Status.ForeColor = Bad;
            }
            return ok;
        }

        // ---- Convert and Install -------------------------------------------------------------------
        async Task ConvertAndInstall()
        {
            if (!PlaceReady()) { UpdateMake(); return; }
            if (!await MakeFiles()) return;
            Say("");
            await DeployFiles();
        }

        // The last line: what to do now (where: null for Advanced's files alone).
        void Done(Segment where)
        {
            // Advanced > Delete the cache when done: everything finished well,
            // so the cache, downloads and mod go.
            if (DeleteCacheItem.Checked)
            {
                long freed = Places.DeleteKept();
                Say("Deleted the cache, downloads and mod (" + Places.Size(freed) + "), as Advanced > Delete the cache when done asks.");
                modReady = File.Exists(Places.ModFile);
                ShowMod();
            }
            Bar.Value = 1;
            Status.ForeColor = Theme.Good;
            lastHint = null;
            resultShown = true;
            if (where == null)
            {
                Status.Text = "✔  Done. Copy the 3ds folder to your SD card (Advanced > Open the 3ds folder).";
                Say("");
                Say("Done! Copy the 3ds folder (beside Nectar Setup.exe) to the root of your SD card,");
                Say("merging it with the 3ds folder already there. Then start Nectar from the Homebrew Launcher.");
            }
            else if (where == ToAzahar) Status.Text = "✔  Done. Start Nectar in Azahar.";
            else if (where == ToSd) Status.Text = "✔  Done. Eject the SD card, put it in your 3DS and start Nectar from the Homebrew Launcher.";
            else Status.Text = "✔  Done. Close ftpd and start Nectar from the Homebrew Launcher.";
            if (where != null) Say(Status.Text);
        }

        // ---- Where it goes ---------------------------------------------------------------------------
        // Each place's note: a green check when it's found, a red X when not, a tip on hover
        // saying what it means and what to do; a red X greys the button.
        // Sound in Azahar (AzaharSound.cs): a placeholder dspfirm.cdc when there's
        // none, and its audio set to HLE (asked to close Azahar first: it writes
        // its settings when it closes). A line in the log either way.
        void AzaharSoundSetup()
        {
            string firm = Path.Combine(azaharSd, "3ds", "dspfirm.cdc");
            try
            {
                if (!File.Exists(firm))
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(firm));
                    File.WriteAllBytes(firm, AzaharSound.Placeholder());
                    Say("  Sound: a placeholder 3ds\\dspfirm.cdc written (Azahar's HLE audio needs only the file).");
                }
                else if (AzaharSound.IsRealFirm(firm)) Say("  Sound: Azahar has the real dspfirm.cdc (kept).");
                else Say("  Sound: Azahar's dspfirm.cdc is a placeholder (kept).");
            }
            catch (Exception e) { Say("  Sound: couldn't write 3ds\\dspfirm.cdc (" + e.Message + ")."); }

            const string howTo = "Azahar's Emulation > Configure > Audio > Emulation: HLE";
            string ini = Find.AzaharIni(azaharExe);
            if (ini == null || !File.Exists(ini))
            {
                Say("  Sound: Azahar has no settings file yet; its audio is HLE by default.");
                return;
            }
            try
            {
                string[] lines = File.ReadAllLines(ini);
                if (AzaharSound.IsHle(lines)) { Say("  Sound: Azahar's audio is HLE already."); return; }
                while (Process.GetProcessesByName("azahar").Length > 0 && Autorun == null)
                {
                    if (MessageBox.Show(this, "Close Azahar so the setup can set its sound to HLE, then press OK. (Cancel: skip it.)",
                            "Nectar Setup", MessageBoxButtons.OKCancel) != DialogResult.OK) break;
                }
                if (Process.GetProcessesByName("azahar").Length > 0)
                {
                    Say("  Sound: Azahar's audio not changed (Azahar was open). For sound, set " + howTo + ".");
                    return;
                }
                File.Copy(ini, ini + ".bak", true);
                string text = File.ReadAllText(ini);
                string newline = text.Contains("\r\n") ? "\r\n" : "\n"; // (Qt's own: kept)
                File.WriteAllText(ini, string.Join(newline, AzaharSound.SetHle(lines)) + newline);
                Say("  Sound: Azahar's audio set to HLE (its settings were kept as qt-config.ini.bak).");
            }
            catch (Exception e) { Say("  Sound: couldn't change Azahar's settings (" + e.Message + "). For sound, set " + howTo + "."); }
        }

        void UseAzahar(string exe)
        {
            azaharExe = exe;
            azaharSd = Find.AzaharSd(exe);
            if (exe != null) Places.Remember(Places.AzaharPathFile, exe);
        }

        void UseSd(string root) { sdRoot = root; }

        (string Host, int Port)? FtpTarget()
        {
            Match m = Regex.Match(ftpAddress ?? "", @"^\s*(?:ftp://)?([A-Za-z0-9.\-]+)(?:\s*[:\s]\s*(\d{1,5}))?\s*/?\s*$");
            if (!m.Success) return null;
            return (m.Groups[1].Value, m.Groups[2].Success ? int.Parse(m.Groups[2].Value) : 5000);
        }

        // The SD card: 0 none, 1 a 3DS's card set up for homebrew, 2 a 3DS's
        // card without the 3ds folder, 3 a drive that isn't a 3DS's card.
        static int SdState(string root)
        {
            if (string.IsNullOrEmpty(root) || !Directory.Exists(root)) return 0;
            bool nintendo = Directory.Exists(Path.Combine(root, "Nintendo 3DS")), homebrew = Directory.Exists(Path.Combine(root, "3ds"));
            return homebrew ? 1 : nintendo ? 2 : 3;
        }

        bool PlaceReady()
        {
            if (ToWifi.Checked) return FtpTarget() != null && ftpOk;
            if (ToSd.Checked) return SdState(sdRoot) == 1 && !roomShort;
            return azaharSd != null && !roomShort;
        }

        // ---- Room at the place --------------------------------------------------
        // Its free space plus Nectar's files already there (replaced), against
        // the converted game's size: a red X when short, and Convert waits.
        // ftpd can't tell the 3DS's free space: a full card is a send error.
        string roomRoot;
        long roomFree = -1, roomThere;
        bool roomShort;

        static long NectarNeed() => Math.Max(Places.NectarEstimate, Places.NectarBytes(Places.Nectar));

        // full: Nectar's files there counted again too (else only the free space).
        void MeasureRoom(string root, bool full)
        {
            if (full || roomRoot != root)
            {
                roomRoot = root;
                roomThere = Places.NectarBytes(Path.Combine(root, "3ds", "nectar"));
            }
            roomFree = Places.FreeBytes(root);
            roomShort = roomFree >= 0 && roomFree + roomThere < NectarNeed();
        }

        public static string RoomNote(string drive, bool azahar, long free, long need) =>
            string.Format("Not enough room on {0}{1} — {2} free, Nectar needs about {3}.", drive, azahar ? " for Azahar" : "", Places.Size(free), Places.Size(need));

        public static string RoomTip(string drive, bool azahar, long need) => azahar
            ? string.Format("Azahar's SD card is a folder on {0}, and Nectar needs about {1} there\n(the files it already has there count as room).\nFree some space on {0}; this is checked again by itself.", drive, Places.Size(need))
            : string.Format("Nectar needs about {0} on the card (the files it already has there count as room).\nFree some space on the card, or use a bigger one; this is checked again by itself.", Places.Size(need));

        public static SetupStop PcRoomStop(string drive, long need, long free) => new SetupStop(
            "not enough room on " + drive + " for Nectar's files (see the details).",
            string.Format("Your PC needs about {0} free on {1} for Nectar's files; it has {2}. Free some space, or move the Nectar folder to another drive.",
                          Places.Size(need), drive, Places.Size(free)));

        public static SetupStop CopyRoomStop(string drive, bool card, long need, long free) => new SetupStop(
            "not enough room on " + drive + " (see the details).",
            string.Format("Not enough room on {0} — {1} free, Nectar needs about {2} more. {3}, then press Convert and Install again. Nothing was copied.",
                          drive, Places.Size(free), Places.Size(need), card ? "Free some space on the card (or use a bigger one)" : "Free some space on " + drive));

        // The line under the button while the place isn't ready.
        string PlaceHint()
        {
            if (ToWifi.Checked) return "Reach the 3DS to go on.";
            if (roomShort) return ToSd.Checked ? "Make room on the SD card to go on." : "Make room on " + Places.Drive(roomRoot) + " to go on.";
            if (ToSd.Checked) return SdState(sdRoot) == 2 ? "Set up homebrew on the SD card to go on." : "Put in the SD card to go on.";
            return "Find Azahar to go on.";
        }

        void PlaceNote(bool found, string text, string tip)
        {
            Note(WhereNote, (found ? "✔  " : "✖  ") + text, found ? Theme.Good : Bad);
            Tips.SetToolTip(WhereNote, tip);
        }

        void ShowTarget()
        {
            bool cia = File.Exists(Places.Cia);
            WherePick.Text = ToWifi.Checked ? "Change..." : ToSd.Checked ? "Pick the SD card" : "Find azahar.exe";
            WhereBox.ReadOnly = !ToWifi.Checked || working;
            WhereBox.TabStop = ToWifi.Checked;
            WhereBox.Parent.BackColor = WhereBox.BackColor = ToWifi.Checked ? Color.White : Theme.Field;
            // The CIA: Azahar's alone.
            CiaBox.Visible = ToAzahar.Checked;
            roomShort = false;
            if (ToWifi.Checked)
            {
                if (WhereBox.Text != ftpAddress) WhereBox.Text = ftpAddress;
                var t = FtpTarget();
                if (t == null)
                    PlaceNote(false, "Type the address ftpd shows at the top of your 3DS's screen.",
                        "Open ftpd on your 3DS. At the top of its screen is an address like 192.168.1.20:5000.\nType it in the box.");
                else if (ftpOk)
                    PlaceNote(true, string.Format("3DS found at {0}.", t.Value.Host),
                        string.Format("ftpd answered at {0}:{1}.\nKeep ftpd open on your 3DS until it's done.", t.Value.Host, t.Value.Port));
                else if (ftpTrying || ftpTriedFor != ftpAddress)
                {
                    Note(WhereNote, string.Format("Looking for the 3DS at {0}:{1}...", t.Value.Host, t.Value.Port));
                    Tips.SetToolTip(WhereNote, null);
                }
                else
                    PlaceNote(false, "Can't reach the 3DS. Open ftpd on it and check the address.",
                        string.Format("Nothing answered at {0}:{1}.\nOpen ftpd on your 3DS, check that the 3DS and this PC are on the same Wi-Fi,\n" +
                                      "and that the address matches the one at the top of ftpd's screen (press Change... to fix it).", t.Value.Host, t.Value.Port));
            }
            else if (ToSd.Checked)
            {
                int st = SdState(sdRoot);
                WhereBox.Text = sdRoot != null ? Find.SdLabel(sdRoot) : "";
                string drive = sdRoot != null ? sdRoot.TrimEnd('\\') : "";
                if (st == 1) MeasureRoom(sdRoot, false);
                if (st == 1 && roomShort)
                    PlaceNote(false, RoomNote(drive, false, roomFree, NectarNeed() - roomThere), RoomTip(drive, false, NectarNeed()));
                else if (st == 1)
                    PlaceNote(true, string.Format("3DS SD card found ({0}).", drive),
                        string.Format("{0}\\ has the 3ds folder: a 3DS's card, set up for homebrew.\nNectar goes in {0}\\3ds\\nectar. Put the card back in your 3DS when it's done.", drive));
                else if (st == 2)
                    PlaceNote(false, "This SD card isn't set up for homebrew (no 3ds folder).",
                        string.Format("{0}\\ is a 3DS's card, but it has no 3ds folder, so the Homebrew Launcher isn't set up on it.\n" +
                                      "Set up homebrew on your 3DS first (3ds.hacks.guide), then come back.", drive));
                else if (st == 3)
                    PlaceNote(false, string.Format("{0} isn't a 3DS's SD card (no Nintendo 3DS or 3ds folder).", drive),
                        "A card your 3DS has used has a Nintendo 3DS folder, and a 3ds folder once homebrew is set up.\n" +
                        "Put your 3DS's card in the PC, or press Pick the SD card and pick its drive.");
                else
                    PlaceNote(false, "No 3DS SD card found. Put your 3DS's SD card in the PC.",
                        "Nectar looks for a removable drive with a Nintendo 3DS folder (every card a 3DS has used has one).\n" +
                        "Put the card in your PC's card reader. If it still isn't found, press Pick the SD card.");
            }
            else
            {
                CiaBox.Text = "Also install Nectar.cia (adds it to Azahar's game list)";
                WhereBox.Text = azaharSd ?? azaharExe ?? "";
                if (azaharSd != null) MeasureRoom(azaharSd, false);
                if (azaharSd != null && roomShort)
                    PlaceNote(false, RoomNote(Places.Drive(azaharSd), true, roomFree, NectarNeed() - roomThere), RoomTip(Places.Drive(azaharSd), true, NectarNeed()));
                else if (azaharSd != null)
                    PlaceNote(true, "Azahar found.", "Nectar goes on Azahar's SD card:\n" + Path.Combine(azaharSd, "3ds", "nectar"));
                else if (azaharExe != null)
                    PlaceNote(false, "Azahar hasn't made its SD card yet. Start Azahar once, close it, then come back.",
                        "Azahar makes its SD card folder (AppData\\Roaming\\Azahar\\sdmc) the first time it starts.\nStart Azahar once and close it; it's found again on its own.");
                else
                    PlaceNote(false, "Azahar not found. Press Find azahar.exe, or start Azahar once first.",
                        "Azahar makes its SD card folder (AppData\\Roaming\\Azahar\\sdmc) the first time it starts.\n" +
                        "Install Azahar, start it once and close it, then press Find azahar.exe.");
                CiaBox.Enabled = azaharExe != null && cia;
            }
            UpdateMake();
        }

        // Every 250 ms while waiting: the SD card looked for again every 2 s
        // (unless one was picked by hand), Azahar's SD card every 2 s, ftpd
        // tried a second after the address changes and every 3 s while it
        // doesn't answer.
        async Task LookAgain()
        {
            if (working) return;
            lookTicks++;
            if (ToSd.Checked && SdState(sdRoot) != 1 && lookTicks % 8 == 0)
            {
                string was = sdRoot;
                if (!sdPicked || SdState(sdRoot) == 0)
                {
                    string found = await Task.Run(() => Find.SdCard());
                    if (found != null || !sdPicked) { sdPicked = false; UseSd(found); }
                }
                if (sdRoot != was || SdState(sdRoot) != 0) ShowTarget();
            }
            // Short of room: the free space looked at again every 2 s.
            if (roomShort && roomRoot != null && (ToSd.Checked || ToAzahar.Checked) && lookTicks % 8 == 0)
            {
                MeasureRoom(roomRoot, false);
                if (!roomShort) ShowTarget();
            }
            if (ToAzahar.Checked && azaharSd == null && lookTicks % 8 == 0)
            {
                string exe = azaharExe ?? await Task.Run(() => Find.AzaharExe());
                if (exe != null && Find.AzaharSd(exe) != null) { UseAzahar(exe); ShowTarget(); }
            }
            if (ToWifi.Checked && !ftpOk && !ftpTrying && FtpTarget() != null)
            {
                if (ftpWait > 0) { ftpWait--; return; }
                if (ftpTriedFor == ftpAddress && lookTicks % 12 != 0) return;
                await TryFtp();
            }
        }

        async Task TryFtp()
        {
            var t = FtpTarget();
            if (t == null || ftpTrying) return;
            string address = ftpAddress;
            ftpTrying = true;
            if (ftpTriedFor != address) ShowTarget();
            string why = await Task.Run(() => FtpSender.Test(t.Value.Host, t.Value.Port, 3000));
            ftpTrying = false;
            if (address != ftpAddress) return; // (typed over meanwhile)
            ftpTriedFor = address;
            ftpOk = why == null;
            if (ftpOk) Places.Remember(Places.FtpAddressFile, ftpAddress);
            if (ToWifi.Checked) ShowTarget();
        }

        async Task PickWhere()
        {
            if (ToWifi.Checked)
            {
                // Change...: into the box, the address chosen to type over.
                WhereBox.Focus();
                WhereBox.SelectAll();
                await Task.CompletedTask;
                return;
            }
            if (ToSd.Checked)
            {
                using (var dialog = new FolderBrowserDialog { Description = "Pick your SD card (its drive).", ShowNewFolderButton = false, UseDescriptionForTitle = true })
                {
                    if (sdRoot != null) dialog.SelectedPath = sdRoot;
                    if (dialog.ShowDialog(this) != DialogResult.OK) return;
                    string chosen = Path.GetPathRoot(dialog.SelectedPath) ?? dialog.SelectedPath;
                    if (string.Equals(chosen, Path.GetPathRoot(Environment.GetFolderPath(Environment.SpecialFolder.Windows)), StringComparison.OrdinalIgnoreCase))
                    {
                        MessageBox.Show(this, "That is on the drive Windows is on, not an SD card. Pick the SD card's drive.", "Nectar Setup");
                        return;
                    }
                    sdPicked = true;
                    UseSd(chosen);
                }
            }
            else
            {
                using (var dialog = new OpenFileDialog { Title = "Find azahar.exe", Filter = "Azahar (azahar.exe)|azahar.exe|Programs (*.exe)|*.exe" })
                {
                    if (dialog.ShowDialog(this) != DialogResult.OK) return;
                    UseAzahar(dialog.FileName);
                }
            }
            ShowTarget();
        }

        // ---- Deploying -----------------------------------------------------------------------------------
        // Azahar -i's exit codes (its InstallStatus + 2; 0 installed).
        static readonly Dictionary<int, string> CiaResults = new Dictionary<int, string> {
            { 3, "it could not open the file" }, { 4, "the file was not found" }, { 5, "the install was stopped" },
            { 6, "the CIA is invalid" }, { 7, "the CIA is encrypted" }, { 8, "it could not check the CIA" } };

        // The 3ds\nectar folder into <sd>\3ds\nectar: what's changed (size or time),
        // the saves last. A save there that the copy would replace is kept as
        // .bak-<time> first (and checked) or nothing is copied.
        async Task CopyNectar(string sd, string what)
        {
            string dest = Path.Combine(sd, "3ds", "nectar");
            Say("Copying to " + dest + "...");
            var files = Directory.GetFiles(Places.Nectar, "*", SearchOption.AllDirectories)
                .Select(f => (From: f, To: Path.Combine(dest, Path.GetRelativePath(Places.Nectar, f))))
                .OrderBy(f => f.From.Contains("\\saves\\") ? 1 : 0).ThenBy(f => f.From, StringComparer.Ordinal).ToList();
            var todo = files.Where(f =>
            {
                if (cleanInstall) return true; // (Advanced > Clean install: all of them)
                var a = new FileInfo(f.From);
                var b = new FileInfo(f.To);
                // (FAT32 keeps times to 2 s: a card's copy is "the same" within that.)
                return !b.Exists || b.Length != a.Length || Math.Abs((b.LastWriteTimeUtc - a.LastWriteTimeUtc).TotalSeconds) > 2;
            }).ToList();
            // Room, exactly this time: what grows, plus a cluster a file
            // (FAT32's are up to 32 KB) and 8 MB over; nothing is copied when
            // it doesn't fit.
            long need = todo.Sum(f => new FileInfo(f.From).Length - (File.Exists(f.To) ? new FileInfo(f.To).Length : 0)) + todo.Count * 32768L + (8L << 20);
            long free = Places.FreeBytes(sd);
            if (free >= 0 && need > free) throw CopyRoomStop(Places.Drive(sd), sd == sdRoot, need, free);
            string stamp = DateTime.Now.ToString("yyyyMMdd-HHmmss");
            if (Directory.Exists(Places.Saves))
                foreach (string f in Directory.GetFiles(Places.Saves, "*.game"))
                {
                    string there = Path.Combine(dest, "saves", Path.GetFileName(f));
                    if (!File.Exists(there)) continue;
                    string kept = there + ".bak-" + stamp;
                    File.Copy(there, kept, true);
                    if (!File.Exists(kept) || new FileInfo(kept).Length != new FileInfo(there).Length)
                        throw new Exception("Couldn't keep a copy of the save there (" + there + "), so nothing was copied.");
                    Say("  The save there kept as " + Path.GetFileName(kept));
                }
            long total = todo.Sum(f => new FileInfo(f.From).Length), done = 0;
            DateTime started = DateTime.Now;
            foreach (var f in todo)
            {
                Status.Text = string.Format("{0}: {1:N1} of {2:N1} MB   {3}", what, done / 1048576.0, total / 1048576.0, Clock(DateTime.Now - started));
                await Task.Run(() =>
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(f.To));
                    File.Copy(f.From, f.To, true);
                });
                done += new FileInfo(f.From).Length;
                Bar.Value = total > 0 ? 0.85 * done / total : 0.85;
            }
            Bar.Value = 0.85;
            Say(string.Format("  Copied ({0} files changed, {1} already there).", todo.Count, files.Count - todo.Count));
            RemoveOld(dest, files.Select(f => Path.GetRelativePath(Places.Nectar, f.From)), sd == sdRoot ? "sd" : "azahar");
        }

        // What the new install doesn't have, out of the place's 3ds\nectar
        // (old files would pile up), except what's kept (Places.KeepOnTarget).
        // Then its folders left empty. Every one listed in
        // logs\removed-<place>.txt; the first few in the window.
        void RemoveOld(string dest, IEnumerable<string> newFiles, string place)
        {
            // (Only a whole install's folder: the new files have the game in them.)
            if (!dest.EndsWith(Path.Combine("3ds", "nectar"), StringComparison.OrdinalIgnoreCase) || !Directory.Exists(dest) ||
                !File.Exists(Path.Combine(Places.Nectar, "nectar.3dsx")))
                return;
            var keep = new HashSet<string>(newFiles.Select(r => r.Replace('\\', '/')), StringComparer.OrdinalIgnoreCase);
            var removed = new List<string>();
            foreach (string f in Directory.GetFiles(dest, "*", SearchOption.AllDirectories))
            {
                string rel = Path.GetRelativePath(dest, f).Replace('\\', '/');
                if (keep.Contains(rel) || Places.KeepOnTarget(rel)) continue;
                try
                {
                    File.SetAttributes(f, FileAttributes.Normal);
                    File.Delete(f);
                    removed.Add(rel);
                }
                catch (Exception e) { Say("  Couldn't remove " + rel + " (" + e.Message + ")"); }
            }
            foreach (string d in Directory.GetDirectories(dest, "*", SearchOption.AllDirectories).OrderByDescending(d => d.Length))
            {
                string rel = Path.GetRelativePath(dest, d).Replace('\\', '/');
                if (Places.KeepOnTarget(rel) || Directory.EnumerateFileSystemEntries(d).Any()) continue;
                try { Directory.Delete(d); removed.Add(rel + "/"); } catch (Exception) { }
            }
            if (removed.Count == 0) return;
            string list = Path.Combine(Places.Logs, "removed-" + place + ".txt");
            try { File.WriteAllLines(list, removed); } catch (Exception) { list = null; }
            Say(string.Format("  Removed {0} old file{1} and folder{1} Nectar no longer has{2}:", removed.Count, removed.Count == 1 ? "" : "s",
                list != null ? " (all of them in " + list + ")" : ""));
            foreach (string r in removed.Take(8)) Say("    " + r);
            if (removed.Count > 8) Say("    ...");
        }

        async Task DeployFiles()
        {
            // (The place is checked before: Convert and Install is greyed until it's found.)
            SetWorking(true);
            Bar.Value = 0;
            bool ok = false;
            try
            {
                Directory.CreateDirectory(Places.Logs);
                string cia = Places.Cia;
                bool withCia = ToAzahar.Checked && CiaBox.Enabled && CiaBox.Checked; // (Azahar's alone)
                if (ToWifi.Checked)
                {
                    var t = FtpTarget().Value;
                    Places.Remember(Places.FtpAddressFile, ftpAddress);
                    Say(string.Format("Sending to the 3DS at {0}:{1} (ftpd)...", t.Host, t.Port));
                    string stateDir = Places.FtpState;
                    Directory.CreateDirectory(stateDir);
                    // (The new Nectar.cia goes to sd:/cias too, the old copies out: Cias.cs.)
                    ftp = new FtpSender { Clean = cleanInstall, RemovedLog = Path.Combine(Places.Logs, "removed-wifi.txt"), CiaCheck = true };
                    bool sendCia = File.Exists(cia);
                    ftp.Start(t.Host, t.Port, Places.Nectar, "3ds/nectar", sendCia ? cia : null, sendCia ? "cias/Nectar.cia" : null,
                        Path.Combine(stateDir, string.Format("{0}_{1}.txt", Regex.Replace(t.Host, @"[^\w.\-]", "_"), t.Port)),
                        Places.Backups);
                    Make.Text = "Stop";
                    Make.Enabled = true;
                    DateTime started = DateTime.Now;
                    while (!ftp.Done)
                    {
                        foreach (string l in ftp.TakeLines()) Say(l);
                        if (ftp.Phase == "Sending" && ftp.BytesTotal > 0)
                        {
                            Bar.Value = (double)ftp.BytesDone / ftp.BytesTotal;
                            Status.Text = string.Format("Sending to the 3DS: {0:N1} of {1:N1} MB   {2}", ftp.BytesDone / 1048576.0, ftp.BytesTotal / 1048576.0, Clock(DateTime.Now - started));
                        }
                        else Status.Text = ftp.Phase + "...";
                        await Task.Delay(100);
                    }
                    foreach (string l in ftp.TakeLines()) Say(l);
                    // The log for a report (with the full error, when there's one).
                    string ftpLog = Path.Combine(Places.Logs, "deploy-ftp.log");
                    File.WriteAllText(ftpLog, Log.Text + (ftp.Error != null ? "Error: " + ftp.Error + "\r\n" : "") + (ftp.Detail ?? ""));
                    if (ftp.Error != null)
                    {
                        Say("");
                        Say("Not finished: " + ftp.Error);
                        Say("Check that ftpd is still open on the 3DS and that the PC and the 3DS are on the");
                        Say("same Wi-Fi, then press Convert and Install again: what was sent is kept, only the rest goes.");
                        Status.Text = "Not finished (see the details). Press Convert and Install to go on.";
                        resultShown = true;
                        ShowDetails(true);
                    }
                    else
                    {
                        Done(ToWifi);
                        Say(string.Format("  {0} files sent, {1} already there.", ftp.Sent, ftp.Skipped));
                        Say("");
                        Say("Done! On the 3DS: close ftpd, then start Nectar from the Homebrew Launcher.");
                        if (ftp.NectarInstalled) { Say(Cias.InstalledNote1); Say(Cias.InstalledNote2); }
                        ok = true;
                    }
                }
                else if (ToSd.Checked)
                {
                    await CopyNectar(sdRoot, "Copying to the SD card");
                    foreach (string line in await Task.Run(() => Cias.PutOnCard(sdRoot, cia))) Say(line);
                    bool installed = Cias.InstalledOn(sdRoot);
                    Done(ToSd);
                    Say("");
                    Say("Done! Eject the SD card safely before taking it out (the drive's Eject in");
                    Say("File Explorer). Then start Nectar from the Homebrew Launcher.");
                    if (installed) { Say(Cias.InstalledNote1); Say(Cias.InstalledNote2); }
                    ok = true;
                }
                else
                {
                    await CopyNectar(azaharSd, "Copying to Azahar");
                    AzaharSoundSetup();
                    if (withCia)
                    {
                        while (Process.GetProcessesByName("azahar").Length > 0 && Autorun == null)
                        {
                            if (MessageBox.Show(this, "Close Azahar to install Nectar.cia in it, then press OK. (Cancel: skip it.)", "Nectar Setup",
                                    MessageBoxButtons.OKCancel) != DialogResult.OK) break;
                        }
                        if (Process.GetProcessesByName("azahar").Length > 0) Say("  Nectar.cia: not installed (Azahar was open).");
                        else
                        {
                            Status.Text = "Installing Nectar.cia in Azahar...";
                            string ciaLog = Path.Combine(Places.Logs, "install-cia.log");
                            RunResult r = await Tool.Run(azaharExe, new[] { "-i", cia }, ciaLog, Path.GetDirectoryName(azaharExe));
                            if (r.Code == 0) Say("  Nectar.cia: installed (in Azahar's game list).");
                            else if (CiaResults.TryGetValue(r.Code, out string why)) Say("  Nectar.cia: not installed: " + why + ". The log: " + ciaLog);
                            else Say("  Nectar.cia: not installed (Azahar said " + r.Code + "). The log: " + ciaLog);
                        }
                    }
                    Done(ToAzahar);
                    Say("");
                    Say("Done! In Azahar: File > Load File... > its sdmc\\3ds\\nectar\\nectar.3dsx,");
                    Say("or Nectar in its game list if the CIA was installed.");
                    ok = true;
                }
            }
            catch (Exception e)
            {
                Say("");
                Say("Stopped: " + e.Message);
                Status.Text = "Stopped: " + (e is SetupStop s ? s.Short : e.Message);
                resultShown = true;
                ShowDetails(true);
            }
            finally
            {
                ftp = ftp != null && ftp.Done ? null : ftp;
                Make.Text = "Convert and Install";
                SetWorking(false);
                Status.ForeColor = ok ? Theme.Good : Bad;
            }
        }
    }
}
