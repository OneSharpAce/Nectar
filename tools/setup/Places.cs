// Where things are: the release's folders, the links file, and finding the
// game, Azahar and the SD card.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace NectarSetup
{
    static class Places
    {
        // The Nectar folder: Nectar Setup.exe's own (or --root <dir>).
        public static string Root = AppContext.BaseDirectory.TrimEnd('\\', '/');
        public static string Here => Path.Combine(Root, "setup");
        public static string Nectar => Path.Combine(Root, "3ds", "nectar");
        public static string Content => Path.Combine(Nectar, "content");
        public static string Saves => Path.Combine(Nectar, "saves");
        public static string Cia => Path.Combine(Root, "Nectar.cia");
        // Everything Setup writes for itself, outside the Nectar folder (which
        // holds only what the zip brought and the converted game), so deleting
        // that folder loses none of it: the converter's cache, the downloads,
        // the checked mod, the remembered paths and address, the save backups,
        // the logs and the Wi-Fi send record. The user's own local app data
        // (%LOCALAPPDATA%\Nectar), which Windows always lets them write and
        // OneDrive doesn't sync; setup\ if it can't be written. (--store <dir>: testing.)
        public static string StoreOverride;
        static string store;
        public static string Store
        {
            get
            {
                if (store != null) return store;
                string s = StoreOverride ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Nectar");
                return store = CanWrite(s) ? s : Here;
            }
        }
        public static string Downloads => Path.Combine(Store, "downloads");
        public static string ModsDir => Path.Combine(Store, "mods");
        public static string ModFile => Path.Combine(ModsDir, "resources.assets");
        public static string Converter => Path.Combine(Here, "nectar-convert.exe");
        public static string Logs => Path.Combine(Store, "logs");
        public static string SetupLog => Path.Combine(Logs, "setup.log"); // the window's details, the last run (Logs > View latest log)
        public static string FtpState => Path.Combine(Store, "ftp-state");
        public static string Backups => Path.Combine(Store, "backups");

        // What an install leaves in the place's 3ds\nectar though it isn't one
        // of the new files (everything else there goes):
        // the saves (any saves... folder), Settings, the game's logs, and the
        // official files players copy by hand. rel: under 3ds\nectar, / or \.
        static readonly string[] KeepFiles = {
            "settings.txt", "nectar-log.txt", "nectar-log-old.txt", "nectar-log-spare.txt",
            "huniepop_kickstarter_bonus_6DAC2798E0.game", "huniepop_uncensored_patch.game" };

        public static bool KeepOnTarget(string rel)
        {
            rel = rel.Replace('\\', '/').Trim('/');
            int slash = rel.IndexOf('/');
            string top = slash < 0 ? rel : rel.Substring(0, slash);
            if (top.StartsWith("saves", StringComparison.OrdinalIgnoreCase) && (slash >= 0 || !top.Contains('.'))) return true;
            return slash < 0 && KeepFiles.Contains(rel, StringComparer.OrdinalIgnoreCase);
        }
        public static string LinksFile => Path.Combine(Here, "links.txt");
        public static string GamePathFile => Path.Combine(Store, "game-path.txt");
        public static string AzaharPathFile => Path.Combine(Store, "azahar-path.txt");
        public static string SdCiaFile => Path.Combine(Store, "sd-cia-folder.txt");
        public static string FtpAddressFile => Path.Combine(Store, "console-address.txt");
        public static string DeleteCacheFile => Path.Combine(Store, "delete-cache-when-done.txt"); // Advanced's option (on while it's there)
        public static string AtlasTable => Path.Combine(Here, "converter", "data", "girl_atlases.txt");

        public static string Cache => Path.Combine(Store, "cache"); // the converter's encoded pages (--cache)

        // Room (checked before, not found out halfway).
        // The converted 3ds\nectar: about 785 MB with the mod, a little less
        // without; the converter's cache about 300-400 MB.
        public const long NectarEstimate = 800L << 20;
        public const long CacheEstimate = 400L << 20;

        // What older Setups wrote in setup\: its folders and remembered files.
        public static readonly string[] OldFolders = { "cache", "downloads", "mods", "logs", "ftp-state", "backups" };
        public static readonly string[] OldFiles = { "game-path.txt", "azahar-path.txt", "sd-cia-folder.txt", "console-address.txt" };

        public static bool StoreIsHere =>
            string.Equals(Path.GetFullPath(Store).TrimEnd('\\'), Path.GetFullPath(Here).TrimEnd('\\'), StringComparison.OrdinalIgnoreCase);

        public static bool HasOldFiles =>
            !StoreIsHere && (OldFolders.Any(n => Directory.Exists(Path.Combine(Here, n))) || OldFiles.Any(n => File.Exists(Path.Combine(Here, n))));

        // An older Setup's files in setup\ moved to Store, so nobody converts or
        // downloads again or loses a save backup. A file already there is kept
        // and the old one deleted. Returns how many moved.
        public static int MoveOldFiles()
        {
            if (StoreIsHere) return 0;
            int moved = 0;
            foreach (string name in OldFiles)
            {
                string from = Path.Combine(Here, name), to = Path.Combine(Store, name);
                try
                {
                    if (!File.Exists(from)) continue;
                    if (File.Exists(to)) File.Delete(from);
                    else
                    {
                        File.Move(from, to);
                        moved++;
                    }
                }
                catch (Exception) { }
            }
            foreach (string name in OldFolders)
            {
                string from = Path.Combine(Here, name), to = Path.Combine(Store, name);
                if (!Directory.Exists(from)) continue;
                try
                {
                    // The same drive with nothing there yet: one rename.
                    if (!Directory.Exists(to) && string.Equals(Drive(from), Drive(to), StringComparison.OrdinalIgnoreCase))
                    {
                        Directory.CreateDirectory(Store);
                        Directory.Move(from, to);
                        moved++;
                        continue;
                    }
                }
                catch (Exception) { }
                foreach (string f in Directory.EnumerateFiles(from, "*", new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = true }).ToList())
                {
                    try
                    {
                        string dest = Path.Combine(to, Path.GetRelativePath(from, f));
                        if (File.Exists(dest)) File.Delete(f);
                        else
                        {
                            Directory.CreateDirectory(Path.GetDirectoryName(dest));
                            File.Move(f, dest); // (another drive: copied, then deleted)
                            moved++;
                        }
                    }
                    catch (Exception) { }
                }
                try { if (!Directory.EnumerateFiles(from, "*", SearchOption.AllDirectories).Any()) Directory.Delete(from, true); } catch (Exception) { }
            }
            return moved;
        }

        // The cache's pages a whole convert didn't use (not read or written
        // since it started: the converter marks the ones it reuses) deleted, so
        // the cache holds one version's pages. Returns the bytes freed.
        public static long PruneCache(DateTime startedUtc)
        {
            long freed = 0;
            if (!Directory.Exists(Cache)) return 0;
            DateTime before = startedUtc.AddSeconds(-5); // (the file system's time steps)
            foreach (FileInfo f in new DirectoryInfo(Cache).EnumerateFiles())
            {
                try
                {
                    if (f.LastWriteTimeUtc >= before) continue;
                    long n = f.Length;
                    f.Delete();
                    freed += n;
                }
                catch (Exception) { }
            }
            return freed;
        }

        // Advanced's "Delete the cache when done": the cache, the downloads and
        // the mod deleted (the remembered paths and address, the option, the
        // save backups, the logs and the send record stay: a few KB). Returns
        // the bytes freed.
        public static long DeleteKept()
        {
            long freed = 0;
            foreach (string dir in new[] { Cache, Downloads, ModsDir })
            {
                long n = Bytes(dir);
                try
                {
                    if (Directory.Exists(dir)) Directory.Delete(dir, true);
                    freed += n;
                }
                catch (Exception) { freed += n - Bytes(dir); }
            }
            return freed;
        }

        // A folder's files, all the way down (0 when it isn't there).
        public static long Bytes(string dir)
        {
            try
            {
                if (!Directory.Exists(dir)) return 0;
                long n = 0;
                foreach (FileInfo f in new DirectoryInfo(dir).EnumerateFiles("*", new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = true }))
                    n += f.Length;
                return n;
            }
            catch (Exception) { return 0; }
        }

        // Nectar's files in <root>\3ds\nectar, its saves aside (they're kept).
        public static long NectarBytes(string nectarDir) => Bytes(nectarDir) - Bytes(Path.Combine(nectarDir, "saves"));

        // The free space on a path's drive (-1 when it can't be read).
        public static long FreeBytes(string path)
        {
            try { return new DriveInfo(Path.GetPathRoot(Path.GetFullPath(path))).AvailableFreeSpace; }
            catch (Exception) { return -1; }
        }

        public static string Drive(string path)
        {
            try { return (Path.GetPathRoot(Path.GetFullPath(path)) ?? path).TrimEnd('\\'); }
            catch (Exception) { return path; }
        }

        public static string Size(long bytes) =>
            bytes >= 1L << 30 ? string.Format("{0:N1} GB", bytes / 1073741824.0) : string.Format("{0:N0} MB", Math.Max(1, bytes / 1048576.0));

        // OneDrive: the folder of a OneDrive account a path is in,
        // else null. Its folders are in the environment and in OneDrive's own
        // registry key (one per account, personal or work).
        public static string OneDriveOf(string path)
        {
            var roots = new List<string>();
            foreach (string v in new[] { "OneDrive", "OneDriveConsumer", "OneDriveCommercial" })
            {
                string r = Environment.GetEnvironmentVariable(v);
                if (!string.IsNullOrEmpty(r)) roots.Add(r);
            }
            try
            {
                using (RegistryKey k = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\OneDrive\Accounts"))
                    if (k != null)
                        foreach (string sub in k.GetSubKeyNames())
                            using (RegistryKey a = k.OpenSubKey(sub))
                                if (a?.GetValue("UserFolder") is string u && u.Length > 0) roots.Add(u);
            }
            catch (Exception) { }
            string full;
            try { full = Path.GetFullPath(path).TrimEnd('\\') + "\\"; } catch (Exception) { return null; }
            foreach (string r in roots)
            {
                string root;
                try { root = Path.GetFullPath(r).TrimEnd('\\') + "\\"; } catch (Exception) { continue; }
                if (full.StartsWith(root, StringComparison.OrdinalIgnoreCase)) return root.TrimEnd('\\');
            }
            return null;
        }

        // Whether Setup can save files in a folder: a small file written and
        // deleted (Program Files, a locked folder, or Windows' ransomware
        // protection, Controlled Folder Access, say no).
        public static bool CanWrite(string dir)
        {
            try
            {
                Directory.CreateDirectory(dir);
                string probe = Path.Combine(dir, "nectar-write-test.tmp");
                File.WriteAllText(probe, "Nectar Setup checks it can save files here.");
                File.Delete(probe);
                return true;
            }
            catch (Exception) { return false; }
        }

        // Where the Move button puts Nectar: the user's own folder, which
        // Windows always lets them write and OneDrive doesn't sync.
        public static string MoveTarget => MoveTargetOverride ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Nectar");
        public static string MoveTargetOverride; // (--move-to <dir>: testing)

        public static string FirstLine(string path)
        {
            try { return File.Exists(path) ? (File.ReadLines(path).FirstOrDefault() ?? "").Trim() : ""; }
            catch (IOException) { return ""; }
        }

        public static void Remember(string path, string value)
        {
            try { File.WriteAllText(path, value + "\r\n"); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }

        // The user's Downloads folder, wherever they moved it.
        [DllImport("shell32.dll")]
        static extern int SHGetKnownFolderPath([MarshalAs(UnmanagedType.LPStruct)] Guid id, uint flags, IntPtr token, out IntPtr path);

        public static string DownloadsOverride; // (--downloads <dir>: testing)

        public static string UserDownloads()
        {
            if (DownloadsOverride != null) return DownloadsOverride;
            try
            {
                if (SHGetKnownFolderPath(new Guid("374DE290-123F-4565-9164-39C4925E467B"), 0, IntPtr.Zero, out IntPtr p) == 0)
                {
                    string s = Marshal.PtrToStringUni(p);
                    Marshal.FreeCoTaskMem(p);
                    if (!string.IsNullOrEmpty(s)) return s;
                }
            }
            catch (Exception) { }
            return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Downloads");
        }
    }

    // setup\links.txt: the downloads' addresses, editable without a rebuild.
    //   mod <url>                 the mod's page (the first one is opened)
    //   art <file name> <url>     a 10th anniversary picture
    class Links
    {
        public readonly List<string> Mod = new List<string>();
        public readonly Dictionary<string, string> Art = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);

        public static Links Load()
        {
            var l = new Links();
            if (!File.Exists(Places.LinksFile)) return l;
            foreach (string raw in File.ReadAllLines(Places.LinksFile))
            {
                string line = raw.Trim();
                if (line.Length == 0 || line.StartsWith("#")) continue;
                if (line.StartsWith("mod ")) l.Mod.Add(line.Substring(4).Trim());
                else if (line.StartsWith("art "))
                {
                    string[] p = line.Substring(4).Trim().Split(new[] { ' ' }, 2, StringSplitOptions.RemoveEmptyEntries);
                    if (p.Length == 2) l.Art[p[0]] = p[1].Trim();
                }
            }
            return l;
        }
    }

    static class Find
    {
        // HuniePop_Data from the game's folder (or HuniePop_Data itself).
        public static string DataDir(string folder)
        {
            if (string.IsNullOrEmpty(folder)) return null;
            foreach (string d in new[] { Path.Combine(folder, "HuniePop_Data"), folder })
            {
                if (File.Exists(Path.Combine(d, "mainData")) &&
                    (File.Exists(Path.Combine(d, "resources.assets")) || File.Exists(Path.Combine(d, "resources.assets.bak"))))
                    return Path.GetFullPath(d);
            }
            return null;
        }

        // The one picked before, GOG's usual folders and registry, Steam's libraries.
        public static string Game()
        {
            var c = new List<string> { Places.FirstLine(Places.GamePathFile),
                @"C:\GOG Games\HuniePop", @"C:\Program Files (x86)\GOG Galaxy\Games\HuniePop", @"C:\Program Files\GOG Galaxy\Games\HuniePop" };
            foreach (string key in new[] { @"SOFTWARE\WOW6432Node\GOG.com\Games", @"SOFTWARE\GOG.com\Games" })
            {
                try
                {
                    using (RegistryKey k = Registry.LocalMachine.OpenSubKey(key))
                    {
                        if (k == null) continue;
                        foreach (string sub in k.GetSubKeyNames())
                        {
                            using (RegistryKey g = k.OpenSubKey(sub))
                            {
                                string name = g?.GetValue("gameName") as string, path = g?.GetValue("path") as string;
                                if (name != null && name.StartsWith("HuniePop", StringComparison.OrdinalIgnoreCase) && !string.IsNullOrEmpty(path)) c.Add(path);
                            }
                        }
                    }
                }
                catch (Exception) { }
            }
            try
            {
                using (RegistryKey k = Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam"))
                {
                    string steam = k?.GetValue("SteamPath") as string;
                    if (!string.IsNullOrEmpty(steam))
                    {
                        var libraries = new List<string> { steam };
                        string vdf = Path.Combine(steam, "steamapps", "libraryfolders.vdf");
                        if (File.Exists(vdf))
                            foreach (Match m in Regex.Matches(File.ReadAllText(vdf), "\"path\"\\s+\"([^\"]+)\""))
                                libraries.Add(m.Groups[1].Value.Replace(@"\\", @"\"));
                        foreach (string l in libraries) c.Add(Path.Combine(l, "steamapps", "common", "HuniePop"));
                    }
                }
            }
            catch (Exception) { }
            foreach (string x in c)
            {
                string d = DataDir(x);
                if (d != null) return d;
            }
            return null;
        }

        // azahar.exe: the one picked before, the one running, the installer's
        // registry entries, shortcuts to it, then the usual folders.
        public static string AzaharExe()
        {
            var c = new List<string> { Places.FirstLine(Places.AzaharPathFile) };
            try
            {
                foreach (var p in System.Diagnostics.Process.GetProcessesByName("azahar"))
                {
                    try { c.Add(p.MainModule?.FileName); } catch (Exception) { }
                }
            }
            catch (Exception) { }
            foreach (RegistryKey hive in new[] { Registry.CurrentUser, Registry.LocalMachine })
            {
                try
                {
                    using (RegistryKey k = hive.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\App Paths\Azahar.exe"))
                        if (k?.GetValue("") is string v) c.Add(v.Trim('"'));
                }
                catch (Exception) { }
            }
            foreach (var (hive, key) in new[] { (Registry.CurrentUser, @"Software\Microsoft\Windows\CurrentVersion\Uninstall"),
                                                (Registry.LocalMachine, @"Software\Microsoft\Windows\CurrentVersion\Uninstall"),
                                                (Registry.LocalMachine, @"Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall") })
            {
                try
                {
                    using (RegistryKey k = hive.OpenSubKey(key))
                    {
                        if (k == null) continue;
                        foreach (string sub in k.GetSubKeyNames())
                        {
                            using (RegistryKey a = k.OpenSubKey(sub))
                            {
                                string name = a?.GetValue("DisplayName") as string, at = a?.GetValue("InstallLocation") as string;
                                if (name != null && name.StartsWith("Azahar", StringComparison.OrdinalIgnoreCase) && !string.IsNullOrEmpty(at))
                                    c.Add(Path.Combine(at.Trim('"'), "azahar.exe"));
                            }
                        }
                    }
                }
                catch (Exception) { }
            }
            c.AddRange(ShortcutTargets("azahar.exe"));
            c.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), "Azahar", "azahar.exe"));
            string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            c.Add(Path.Combine(local, "Azahar", "azahar.exe"));
            c.Add(Path.Combine(local, "Programs", "Azahar", "azahar.exe"));
            foreach (string x in c)
                if (!string.IsNullOrEmpty(x) && File.Exists(x)) return Path.GetFullPath(x);
            return null;
        }

        // Shortcuts in the Start menu, on the desktop and pinned to the taskbar.
        static IEnumerable<string> ShortcutTargets(string exeName)
        {
            var found = new List<string>();
            try
            {
                Type t = Type.GetTypeFromProgID("WScript.Shell");
                if (t == null) return found;
                object shell = Activator.CreateInstance(t);
                var dirs = new[] {
                    Environment.GetFolderPath(Environment.SpecialFolder.StartMenu), Environment.GetFolderPath(Environment.SpecialFolder.CommonStartMenu),
                    Environment.GetFolderPath(Environment.SpecialFolder.Desktop), Environment.GetFolderPath(Environment.SpecialFolder.CommonDesktopDirectory),
                    Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), @"Microsoft\Internet Explorer\Quick Launch\User Pinned\TaskBar") };
                foreach (string d in dirs)
                {
                    if (string.IsNullOrEmpty(d) || !Directory.Exists(d)) continue;
                    IEnumerable<string> links;
                    try { links = Directory.EnumerateFiles(d, "*.lnk", new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = true }); }
                    catch (Exception) { continue; }
                    foreach (string lnk in links)
                    {
                        try
                        {
                            object s = t.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { lnk });
                            string target = s.GetType().InvokeMember("TargetPath", BindingFlags.GetProperty, null, s, null) as string;
                            if (target != null && target.EndsWith(exeName, StringComparison.OrdinalIgnoreCase)) found.Add(target);
                        }
                        catch (Exception) { }
                    }
                }
            }
            catch (Exception) { }
            return found;
        }

        // Azahar's SD card, found as Azahar finds it (its common/file_util.cpp
        // and Qt config): a "user" folder beside azahar.exe (portable) wins,
        // else %APPDATA%\Azahar; its sdmc folder, or the custom one in its
        // settings (Data Storage: use_custom_storage and sdmc_directory).
        public static string AzaharUser(string exe)
        {
            if (!string.IsNullOrEmpty(exe))
            {
                string u = Path.Combine(Path.GetDirectoryName(exe), "user");
                if (Directory.Exists(u)) return u;
            }
            string user = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Azahar");
            return Directory.Exists(user) ? user : null;
        }

        public static string AzaharIni(string exe)
        {
            string user = AzaharUser(exe);
            return user == null ? null : Path.Combine(user, "config", "qt-config.ini");
        }

        public static string AzaharSd(string exe)
        {
            string user = AzaharUser(exe);
            if (user == null) return null;
            string sd = Path.Combine(user, "sdmc");
            string ini = AzaharIni(exe);
            if (File.Exists(ini))
            {
                string section = "", dir = "";
                bool custom = false;
                foreach (string line in File.ReadAllLines(ini))
                {
                    Match m = Regex.Match(line, @"^\[(.+)\]\s*$");
                    if (m.Success) { section = m.Groups[1].Value; continue; }
                    if (section != "Data%20Storage") continue;
                    if (line.StartsWith("use_custom_storage=")) custom = line.Substring(19).Trim() == "true";
                    else if (line.StartsWith("sdmc_directory=")) dir = line.Substring(15).Trim().Trim('"');
                }
                if (custom && dir.Length > 0)
                {
                    // (Qt writes a backslash as two; Azahar mixes in forward slashes.)
                    dir = dir.Replace(@"\\", @"\").Replace('/', '\\');
                    if (Directory.Exists(dir)) sd = dir.TrimEnd('\\');
                }
            }
            return sd;
        }

        public static bool Is3dsCard(string root)
        {
            return !string.IsNullOrEmpty(root) &&
                   (Directory.Exists(Path.Combine(root, "Nintendo 3DS")) || Directory.Exists(Path.Combine(root, "3ds")));
        }

        // A removable drive with the 3DS's folders on it, else the only one there is.
        public static string SdCard()
        {
            var drives = new List<DriveInfo>();
            try { drives = DriveInfo.GetDrives().Where(d => d.DriveType == DriveType.Removable && d.IsReady).ToList(); }
            catch (Exception) { }
            foreach (DriveInfo d in drives) if (Is3dsCard(d.RootDirectory.FullName)) return d.RootDirectory.FullName;
            return drives.Count == 1 ? drives[0].RootDirectory.FullName : null;
        }

        public static string SdLabel(string root)
        {
            try
            {
                var d = new DriveInfo(root);
                if (d.IsReady && d.RootDirectory.FullName == root)
                    return string.Format("{0}  ({1}{2:N1} GB)", root, d.VolumeLabel.Length > 0 ? d.VolumeLabel + ", " : "", d.TotalSize / 1073741824.0);
            }
            catch (Exception) { }
            return root;
        }
    }
}
