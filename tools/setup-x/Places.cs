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
        // The Nectar folder, where the 3ds folder is made (or --root <dir>):
        // Nectar Setup's own folder; on a Mac ~/Nectar (macOS runs a
        // downloaded app from a hidden read-only copy, so nothing beside the
        // app can be relied on).
        public static string Root = OwnFolder();
        // What the download brought (setup/, 3ds/, Nectar.cia, version.txt):
        // the Nectar folder itself; on a Mac inside the app
        // (Contents/Resources/nectar), copied out to Root by FromBundle.
        public static string Bundle => BundleOverride ?? AppBundle() ?? Root;
        public static string BundleOverride; // (--bundle <dir>: testing)

        static string AppDir => AppContext.BaseDirectory.TrimEnd('\\', '/');

        static string AppBundle()
        {
            const string inApp = ".app/Contents/MacOS";
            if (!OperatingSystem.IsMacOS() || !AppDir.EndsWith(inApp, StringComparison.Ordinal)) return null;
            string res = Path.Combine(Path.GetDirectoryName(AppDir), "Resources", "nectar");
            return Directory.Exists(res) ? res : null;
        }

        static string OwnFolder() => AppBundle() != null ? Path.Combine(Home, "Nectar") : AppDir;

        // The program to start Setup again (moving Nectar).
        public static string SetupProgram => OperatingSystem.IsWindows() ? "Nectar Setup.exe" : "Nectar Setup";

        // The download's files copied to Root when they're new there (the
        // first start, or a newer download: its version.txt differs): the 3ds
        // folder's own files (the converted game and saves there are kept),
        // the CIA and version.txt. Returns how many were copied.
        public static int FromBundle()
        {
            string b = Bundle;
            if (SamePath(b, Root)) return 0;
            string have = Path.Combine(Root, "version.txt");
            if (File.Exists(have) && FirstLine(have) == FirstLine(Path.Combine(b, "version.txt"))) return 0;
            var files = new List<string>();
            if (Directory.Exists(Path.Combine(b, "3ds"))) files.AddRange(Directory.EnumerateFiles(Path.Combine(b, "3ds"), "*", SearchOption.AllDirectories));
            foreach (string f in new[] { "Nectar.cia", "README.txt", "THIRD-PARTY.txt", "version.txt" })
                if (File.Exists(Path.Combine(b, f))) files.Add(Path.Combine(b, f));
            int n = 0;
            foreach (string f in files) // (version.txt last: a copy cut short is tried again)
            {
                string to = Path.Combine(Root, Path.GetRelativePath(b, f));
                Directory.CreateDirectory(Path.GetDirectoryName(to));
                File.Copy(f, to, true);
                n++;
            }
            return n;
        }

        static string Home => Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        static readonly char Sep = Path.DirectorySeparatorChar;
        static StringComparison PathCase => OperatingSystem.IsLinux() ? StringComparison.Ordinal : StringComparison.OrdinalIgnoreCase;
        static string Trim(string path) => path.Length > 1 ? path.TrimEnd('\\', '/') : path;
        public static bool SamePath(string a, string b)
        {
            try { return string.Equals(Trim(Path.GetFullPath(a)), Trim(Path.GetFullPath(b)), PathCase); }
            catch (Exception) { return false; }
        }
        // Whether path is inside folder (or is it).
        public static bool Inside(string path, string folder)
        {
            try
            {
                string p = Trim(Path.GetFullPath(path)) + Sep, f = Trim(Path.GetFullPath(folder));
                f = f.EndsWith(Sep) ? f : f + Sep;
                return p.StartsWith(f, PathCase);
            }
            catch (Exception) { return false; }
        }
        public static string Here => Path.Combine(Bundle, "setup");
        public static string Nectar => Path.Combine(Root, "3ds", "nectar");
        public static string Content => Path.Combine(Nectar, "content");
        public static string Saves => Path.Combine(Nectar, "saves");
        public static string Cia => Path.Combine(Root, "Nectar.cia");
        // Everything Setup writes for itself, outside the Nectar folder (which
        // holds only what the zip brought and the converted game), so deleting
        // that folder loses none of it: the converter's cache, the downloads,
        // the checked mod, the remembered paths and address, the save backups,
        // the logs and the Wi-Fi send record. The user's own local app data
        // (Windows: %LOCALAPPDATA%\Nectar, which OneDrive doesn't sync; Linux:
        // ~/.local/share/Nectar, or $XDG_DATA_HOME's; Mac:
        // ~/Library/Application Support/Nectar); setup/ if it can't be
        // written. (--store <dir>: testing.)
        public static string StoreOverride;
        static string store;
        public static string Store
        {
            get
            {
                if (store != null) return store;
                string s = StoreOverride ?? Path.Combine(UserData(), "Nectar");
                return store = CanWrite(s) ? s : Path.Combine(Root, "setup");
            }
        }

        static string UserData()
        {
            if (OperatingSystem.IsWindows()) return Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            if (OperatingSystem.IsMacOS()) return Path.Combine(Home, "Library", "Application Support");
            string xdg = Environment.GetEnvironmentVariable("XDG_DATA_HOME");
            return !string.IsNullOrEmpty(xdg) && Path.IsPathRooted(xdg) ? xdg : Path.Combine(Home, ".local", "share");
        }
        public static string Downloads => Path.Combine(Store, "downloads");
        public static string ModsDir => Path.Combine(Store, "mods");
        public static string ModFile => Path.Combine(ModsDir, "resources.assets");
        // The helper programs (the converter, innoextract): in setup/; in a
        // Mac app copied to Setup's folder first (MacTools: macOS won't run an
        // unsigned program that came in a download). Run in setup/ either way
        // (the converter reads its data from there).
        static string ToolDir => AppBundle() != null ? Path.Combine(Store, "bin") : Here;
        public static string Converter => Path.Combine(ToolDir, OperatingSystem.IsWindows() ? "nectar-convert.exe" : "nectar-convert");
        public static string Innoextract => Path.Combine(ToolDir, OperatingSystem.IsWindows() ? "innoextract.exe" : "innoextract");

        // (A Mac app: its helpers copied out when they're new or changed, can
        // run, and without the download's quarantine mark.)
        public static void MacTools()
        {
            if (AppBundle() == null || !OperatingSystem.IsMacOS()) return;
            foreach (string to in new[] { Converter, Innoextract })
            {
                string from = Path.Combine(Here, Path.GetFileName(to));
                if (!File.Exists(from)) continue;
                var a = new FileInfo(from);
                var b = new FileInfo(to);
                if (b.Exists && b.Length == a.Length && b.LastWriteTimeUtc == a.LastWriteTimeUtc) continue;
                Directory.CreateDirectory(Path.GetDirectoryName(to));
                File.Copy(from, to, true);
                File.SetLastWriteTimeUtc(to, a.LastWriteTimeUtc);
                File.SetUnixFileMode(to, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute |
                                         UnixFileMode.GroupRead | UnixFileMode.GroupExecute | UnixFileMode.OtherRead | UnixFileMode.OtherExecute);
                try
                {
                    var psi = new System.Diagnostics.ProcessStartInfo("/usr/bin/xattr") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardError = true };
                    psi.ArgumentList.Add("-d");
                    psi.ArgumentList.Add("com.apple.quarantine");
                    psi.ArgumentList.Add(to);
                    using (var p = System.Diagnostics.Process.Start(psi)) p.WaitForExit();
                }
                catch (Exception) { } // (no mark: nothing to clear)
            }
        }
        // HuniePop unpacked from GOG's installers (Installers.cs), one folder each.
        public static string Unpacked => Path.Combine(Store, "game");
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
        public const long UnpackEstimate = 900L << 20; // (HuniePop_Data: 888 MB)

        // What older Setups wrote in setup\: its folders and remembered files.
        public static readonly string[] OldFolders = { "cache", "downloads", "mods", "logs", "ftp-state", "backups" };
        public static readonly string[] OldFiles = { "game-path.txt", "azahar-path.txt", "sd-cia-folder.txt", "console-address.txt" };

        public static bool StoreIsHere => SamePath(Store, Here);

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
            foreach (string dir in new[] { Cache, Downloads, ModsDir, Unpacked })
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

        // The drive a path is on: on Windows its letter's; elsewhere the
        // mount it's under (the longest one that holds it), null if none.
        public static DriveInfo DriveOf(string path)
        {
            try
            {
                string full = Path.GetFullPath(path);
                if (OperatingSystem.IsWindows()) return new DriveInfo(Path.GetPathRoot(full));
                DriveInfo best = null;
                foreach (DriveInfo d in DriveInfo.GetDrives())
                {
                    string root = d.RootDirectory.FullName;
                    if ((root == "/" || Inside(full, root)) && (best == null || root.Length > best.RootDirectory.FullName.Length)) best = d;
                }
                return best;
            }
            catch (Exception) { return null; }
        }

        // The free space on a path's drive (-1 when it can't be read).
        public static long FreeBytes(string path)
        {
            try { return DriveOf(path)?.AvailableFreeSpace ?? -1; }
            catch (Exception) { return -1; }
        }

        // A drive's name for the window: "C:" on Windows, else its mount
        // ("/media/you/NINTENDO", or "/" for the computer's own drive).
        public static string Drive(string path)
        {
            try
            {
                if (OperatingSystem.IsWindows()) return (Path.GetPathRoot(Path.GetFullPath(path)) ?? path).TrimEnd('\\');
                return DriveOf(path)?.RootDirectory.FullName ?? path;
            }
            catch (Exception) { return path; }
        }

        // Where HuniePop keeps the PC save (Unity's own folder for it): on
        // Windows AppData\LocalLow\HuniePot\HuniePop; on Linux
        // ~/.config/unity3d/HuniePot/HuniePop, or Proton's copy of the Windows
        // one under Steam's compatdata; on a Mac, Library's (both places
        // Unity has used).
        public static IEnumerable<string> SaveFolders(string gameDir)
        {
            if (OperatingSystem.IsWindows())
            {
                yield return Path.Combine(Home, "AppData", "LocalLow", "HuniePot", "HuniePop");
                yield break;
            }
            if (OperatingSystem.IsMacOS())
            {
                yield return Path.Combine(Home, "Library", "Application Support", "HuniePot", "HuniePop");
                yield return Path.Combine(Home, "Library", "Caches", "HuniePot", "HuniePop");
                yield return Path.Combine(Home, "Library", "Application Support", "unity.HuniePot.HuniePop");
                yield break;
            }
            string config = Environment.GetEnvironmentVariable("XDG_CONFIG_HOME");
            if (string.IsNullOrEmpty(config)) config = Path.Combine(Home, ".config");
            yield return Path.Combine(config, "unity3d", "HuniePot", "HuniePop");
            // Proton: steamapps/common/HuniePop -> steamapps/compatdata/339800/...
            if (gameDir != null)
            {
                string steamapps = Path.GetDirectoryName(Path.GetDirectoryName(Trim(gameDir)));
                if (steamapps != null)
                    yield return Path.Combine(steamapps, "compatdata", "339800", "pfx", "drive_c", "users", "steamuser", "AppData", "LocalLow", "HuniePot", "HuniePop");
            }
        }

        public static string Size(long bytes) =>
            bytes >= 1L << 30 ? string.Format("{0:N1} GB", bytes / 1073741824.0) : string.Format("{0:N0} MB", Math.Max(1, bytes / 1048576.0));

        // OneDrive: the folder of a OneDrive account a path is in,
        // else null. Its folders are in the environment and in OneDrive's own
        // registry key (one per account, personal or work).
        public static string OneDriveOf(string path)
        {
            if (!OperatingSystem.IsWindows()) return null;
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

        // (Linux: the XDG_DOWNLOAD_DIR in ~/.config/user-dirs.dirs, for a
        // Downloads folder in another language or place.)
        public static string UserDownloads()
        {
            if (DownloadsOverride != null) return DownloadsOverride;
            try
            {
                if (OperatingSystem.IsWindows())
                {
                    if (SHGetKnownFolderPath(new Guid("374DE290-123F-4565-9164-39C4925E467B"), 0, IntPtr.Zero, out IntPtr p) == 0)
                    {
                        string s = Marshal.PtrToStringUni(p);
                        Marshal.FreeCoTaskMem(p);
                        if (!string.IsNullOrEmpty(s)) return s;
                    }
                }
                else if (OperatingSystem.IsLinux())
                {
                    string dirs = Path.Combine(Home, ".config", "user-dirs.dirs");
                    if (File.Exists(dirs))
                        foreach (string line in File.ReadAllLines(dirs))
                        {
                            Match m = Regex.Match(line, "^XDG_DOWNLOAD_DIR=\"(.+)\"\\s*$");
                            if (!m.Success) continue;
                            string d = m.Groups[1].Value.Replace("$HOME", Home);
                            if (Directory.Exists(d)) return d;
                        }
                }
            }
            catch (Exception) { }
            return Path.Combine(Home, "Downloads");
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
}
