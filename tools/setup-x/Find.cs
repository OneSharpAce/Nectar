// Finding the game, Azahar and the SD card, on Windows, Linux and Mac.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace NectarSetup
{
    static class Find
    {
        static string Home => Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);

        // HuniePop's data folder from a folder picked or found: the game's
        // folder (HuniePop_Data in it: Windows, Linux, GOG's Linux game/), the
        // data folder itself, or on a Mac a HuniePop.app (Steam's has
        // Contents/Data; GOG's is an app inside a wrapper app), or the folder
        // with one in it.
        public static string DataDir(string folder)
        {
            if (string.IsNullOrEmpty(folder)) return null;
            var c = new List<string> { Path.Combine(folder, "HuniePop_Data"), folder, Path.Combine(folder, "game", "HuniePop_Data") };
            foreach (string app in new[] { folder, Path.Combine(folder, "HuniePop.app") })
            {
                c.Add(Path.Combine(app, "Contents", "Data"));
                c.Add(Path.Combine(app, "Contents", "Resources", "Data"));
                c.Add(Path.Combine(app, "Contents", "Resources", "game", "HuniePop.app", "Contents", "Data"));
            }
            foreach (string d in c)
            {
                if (File.Exists(Path.Combine(d, "mainData")) &&
                    (File.Exists(Path.Combine(d, "resources.assets")) || File.Exists(Path.Combine(d, "resources.assets.bak"))))
                    return Path.GetFullPath(d);
            }
            return null;
        }

        // The game's own folder from its data folder (where the official
        // patch and Kickstarter files sit beside it): HuniePop_Data's parent,
        // or on a Mac the folder the app is in.
        public static string GameDir(string dataDir)
        {
            string d = Path.GetDirectoryName(dataDir);
            if (Path.GetFileName(dataDir) == "Data" && d != null && Path.GetFileName(d) == "Contents")
            {
                string app = Path.GetDirectoryName(d);
                // (GOG's inner app: up to the wrapper app.)
                string up = Path.GetDirectoryName(Path.GetDirectoryName(Path.GetDirectoryName(app) ?? "") ?? "");
                if (up != null && up.EndsWith(".app", StringComparison.OrdinalIgnoreCase) && Path.GetFileName(Path.GetDirectoryName(app)) == "game") app = up;
                return Path.GetDirectoryName(app);
            }
            return d;
        }

        // Steam's libraries: its own folder and the others in libraryfolders.vdf.
        static IEnumerable<string> SteamLibraries(string steam)
        {
            if (string.IsNullOrEmpty(steam) || !Directory.Exists(steam)) yield break;
            yield return steam;
            string vdf = Path.Combine(steam, "steamapps", "libraryfolders.vdf");
            if (!File.Exists(vdf)) yield break;
            string text;
            try { text = File.ReadAllText(vdf); } catch (Exception) { yield break; }
            foreach (Match m in Regex.Matches(text, "\"path\"\\s+\"([^\"]+)\""))
                yield return m.Groups[1].Value.Replace(@"\\", @"\");
        }

        // The one picked before, then the usual places: GOG's (its folders
        // and, on Windows, its registry), Steam's libraries, and on a Mac the
        // Applications folders and a GOG installer that's open.
        public static string Game()
        {
            var c = new List<string> { Places.FirstLine(Places.GamePathFile) };
            var steams = new List<string>();
            if (OperatingSystem.IsWindows())
            {
                c.AddRange(new[] { @"C:\GOG Games\HuniePop", @"C:\Program Files (x86)\GOG Galaxy\Games\HuniePop", @"C:\Program Files\GOG Galaxy\Games\HuniePop" });
                foreach (string key in new[] { @"SOFTWARE\WOW6432Node\GOG.com\Games", @"SOFTWARE\GOG.com\Games" })
                {
                    try
                    {
                        using (RegistryKey k = Registry.LocalMachine.OpenSubKey(key))
                        {
                            if (k == null) continue;
                            foreach (string sub in k.GetSubKeyNames())
                                using (RegistryKey g = k.OpenSubKey(sub))
                                {
                                    string name = g?.GetValue("gameName") as string, path = g?.GetValue("path") as string;
                                    if (name != null && name.StartsWith("HuniePop", StringComparison.OrdinalIgnoreCase) && !string.IsNullOrEmpty(path)) c.Add(path);
                                }
                        }
                    }
                    catch (Exception) { }
                }
                try
                {
                    using (RegistryKey k = Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam"))
                        if (k?.GetValue("SteamPath") is string steam && steam.Length > 0) steams.Add(steam);
                }
                catch (Exception) { }
            }
            else if (OperatingSystem.IsMacOS())
            {
                c.Add("/Applications");
                c.Add(Path.Combine(Home, "Applications"));
                c.Add("/Volumes/HuniePop");
                c.Add(Path.Combine(Home, "GOG Games", "HuniePop"));
                steams.Add(Path.Combine(Home, "Library", "Application Support", "Steam"));
            }
            else
            {
                c.Add(Path.Combine(Home, "GOG Games", "HuniePop"));
                c.Add(Path.Combine(Home, "Games", "HuniePop"));
                c.Add(Path.Combine(Home, "Games", "Heroic", "HuniePop"));
                steams.Add(Path.Combine(Home, ".steam", "steam"));
                steams.Add(Path.Combine(Home, ".local", "share", "Steam"));
                steams.Add(Path.Combine(Home, ".var", "app", "com.valvesoftware.Steam", ".local", "share", "Steam"));
            }
            foreach (string steam in steams)
                foreach (string l in SteamLibraries(steam))
                    c.Add(Path.Combine(l, "steamapps", "common", "HuniePop"));
            foreach (string x in c)
            {
                string d = DataDir(x);
                if (d != null) return d;
            }
            return null;
        }

        // ---- Azahar ----------------------------------------------------------------------------
        // Its program: the one picked before, the one running, then where it
        // installs (Windows: its registry entries, shortcuts and folders;
        // Linux: on the PATH or an AppImage in the usual folders; Mac: its app).
        public static string AzaharExe()
        {
            var c = new List<string> { Places.FirstLine(Places.AzaharPathFile) };
            try
            {
                foreach (string n in ProcessNames)
                    foreach (var p in Process.GetProcessesByName(n))
                        try { c.Add(p.MainModule?.FileName); } catch (Exception) { }
            }
            catch (Exception) { }
            if (OperatingSystem.IsWindows())
            {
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
                                using (RegistryKey a = k.OpenSubKey(sub))
                                {
                                    string name = a?.GetValue("DisplayName") as string, at = a?.GetValue("InstallLocation") as string;
                                    if (name != null && name.StartsWith("Azahar", StringComparison.OrdinalIgnoreCase) && !string.IsNullOrEmpty(at))
                                        c.Add(Path.Combine(at.Trim('"'), "azahar.exe"));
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
            }
            else if (OperatingSystem.IsMacOS())
            {
                foreach (string apps in new[] { "/Applications", Path.Combine(Home, "Applications") })
                    c.Add(Path.Combine(apps, "Azahar.app", "Contents", "MacOS", "azahar"));
            }
            else
            {
                foreach (string dir in (Environment.GetEnvironmentVariable("PATH") ?? "").Split(':', StringSplitOptions.RemoveEmptyEntries))
                    foreach (string n in new[] { "azahar", "azahar-qt" }) c.Add(Path.Combine(dir, n));
                foreach (string dir in new[] { Path.Combine(Home, "Applications"), Path.Combine(Home, "AppImages"), Path.Combine(Home, ".local", "bin"), Path.Combine(Home, "Downloads") })
                {
                    try
                    {
                        if (Directory.Exists(dir))
                            c.AddRange(Directory.EnumerateFiles(dir, "*.AppImage").Where(f => Path.GetFileName(f).StartsWith("azahar", StringComparison.OrdinalIgnoreCase)));
                    }
                    catch (Exception) { }
                }
            }
            foreach (string x in c)
                if (!string.IsNullOrEmpty(x) && File.Exists(x)) return Path.GetFullPath(x);
            return null;
        }

        static readonly string[] ProcessNames = { "azahar", "azahar-qt", "Azahar" };

        public static bool AzaharRunning()
        {
            try { return ProcessNames.Any(n => Process.GetProcessesByName(n).Length > 0); }
            catch (Exception) { return false; }
        }

        // What "Find Azahar..." offers: its program (a Mac's Azahar.app, a
        // Linux AppImage or program).
        public static string[] AzaharPickPatterns =>
            OperatingSystem.IsWindows() ? new[] { "azahar.exe", "*.exe" } : OperatingSystem.IsMacOS() ? new[] { "*.app" } : new[] { "azahar*", "*.AppImage" };

        public static string AzaharFromPick(string picked)
        {
            if (picked != null && picked.TrimEnd('/').EndsWith(".app", StringComparison.OrdinalIgnoreCase))
                return Path.Combine(picked.TrimEnd('/'), "Contents", "MacOS", "azahar");
            return picked;
        }

        // Shortcuts in the Start menu, on the desktop and pinned to the taskbar (Windows).
        static IEnumerable<string> ShortcutTargets(string exeName)
        {
            var found = new List<string>();
            if (!OperatingSystem.IsWindows()) return found;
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

        // Azahar's own folder, found as Azahar finds it: a "user" folder beside
        // its program (portable) wins; else Windows %APPDATA%\Azahar, Linux
        // ~/.local/share/azahar-emu (or its Flatpak's), Mac
        // ~/Library/Application Support/Azahar.
        public static string AzaharUser(string exe)
        {
            if (!string.IsNullOrEmpty(exe))
            {
                string u = Path.Combine(Path.GetDirectoryName(exe), "user");
                if (Directory.Exists(u)) return u;
            }
            var c = new List<string>();
            if (OperatingSystem.IsWindows()) c.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Azahar"));
            else if (OperatingSystem.IsMacOS()) c.Add(Path.Combine(Home, "Library", "Application Support", "Azahar"));
            else
            {
                string data = Environment.GetEnvironmentVariable("XDG_DATA_HOME");
                c.Add(Path.Combine(string.IsNullOrEmpty(data) ? Path.Combine(Home, ".local", "share") : data, "azahar-emu"));
                c.Add(Path.Combine(Home, ".var", "app", "org.azahar_emu.Azahar", "data", "azahar-emu"));
            }
            return c.FirstOrDefault(Directory.Exists);
        }

        // Its settings (qt-config.ini): in user\config on Windows, a Mac and
        // a portable folder; Linux keeps them in ~/.config/azahar-emu.
        public static string AzaharIni(string exe)
        {
            string user = AzaharUser(exe);
            if (user == null) return null;
            string inside = Path.Combine(user, "config", "qt-config.ini");
            if (OperatingSystem.IsLinux() && !File.Exists(inside))
            {
                string config = Environment.GetEnvironmentVariable("XDG_CONFIG_HOME");
                foreach (string ini in new[] {
                    Path.Combine(string.IsNullOrEmpty(config) ? Path.Combine(Home, ".config") : config, "azahar-emu", "qt-config.ini"),
                    Path.Combine(Home, ".var", "app", "org.azahar_emu.Azahar", "config", "azahar-emu", "qt-config.ini") })
                    if (File.Exists(ini)) return ini;
            }
            return inside;
        }

        // Its SD card: user\sdmc, or the custom one in its settings
        // (Data Storage: use_custom_storage and sdmc_directory).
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
                    // (Qt writes a backslash as two; on Windows Azahar mixes in forward slashes.)
                    dir = dir.Replace(@"\\", @"\");
                    if (OperatingSystem.IsWindows()) dir = dir.Replace('/', '\\');
                    if (Directory.Exists(dir)) sd = dir.TrimEnd('\\', '/');
                }
            }
            return sd;
        }

        // ---- The SD card ---------------------------------------------------------------------
        public static bool Is3dsCard(string root)
        {
            return !string.IsNullOrEmpty(root) &&
                   (Directory.Exists(Path.Combine(root, "Nintendo 3DS")) || Directory.Exists(Path.Combine(root, "3ds")));
        }

        // The drives an SD card can be: Windows' removable drives; on Linux
        // what's mounted under /media or /run/media; on a Mac, /Volumes
        // (but the Mac's own drive).
        static List<string> CardDrives()
        {
            var roots = new List<string>();
            try
            {
                foreach (DriveInfo d in DriveInfo.GetDrives())
                {
                    if (!d.IsReady) continue;
                    string r = d.RootDirectory.FullName;
                    if (OperatingSystem.IsWindows()) { if (d.DriveType == DriveType.Removable) roots.Add(r); }
                    else if (OperatingSystem.IsMacOS()) { if (r.StartsWith("/Volumes/") && !IsMacSystemVolume(r)) roots.Add(r); }
                    else if (r.StartsWith("/media/") || r.StartsWith("/run/media/")) roots.Add(r);
                }
            }
            catch (Exception) { }
            return roots;
        }

        // (/Volumes/Macintosh HD and the like: links back to the system's own drive.)
        static bool IsMacSystemVolume(string r)
        {
            try { return new DirectoryInfo(r).LinkTarget == "/" || Directory.Exists(Path.Combine(r, "System", "Library")); }
            catch (Exception) { return false; }
        }

        // A card with the 3DS's folders on it, else the only one there is.
        public static string SdCard()
        {
            List<string> drives = CardDrives();
            foreach (string r in drives) if (Is3dsCard(r)) return r;
            return drives.Count == 1 ? drives[0] : null;
        }

        // The card's root from a folder picked on it; null when it's the
        // computer's own drive.
        public static string CardRoot(string picked)
        {
            if (OperatingSystem.IsWindows())
            {
                string root = Path.GetPathRoot(picked) ?? picked;
                return string.Equals(root, Path.GetPathRoot(Environment.GetFolderPath(Environment.SpecialFolder.Windows)), StringComparison.OrdinalIgnoreCase) ? null : root;
            }
            string mount = Places.DriveOf(picked)?.RootDirectory.FullName;
            if (mount == null || mount == "/" || Places.Inside(Home, mount) || (OperatingSystem.IsMacOS() && !mount.StartsWith("/Volumes/"))) return null;
            return mount;
        }

        public static string SdLabel(string root)
        {
            try
            {
                var d = Places.DriveOf(root);
                if (d != null && d.IsReady && Places.SamePath(d.RootDirectory.FullName, root))
                {
                    string label = OperatingSystem.IsWindows() ? d.VolumeLabel : "";
                    return string.Format("{0}  ({1}{2:N1} GB)", root, label.Length > 0 ? label + ", " : "", d.TotalSize / 1073741824.0);
                }
            }
            catch (Exception) { }
            return root;
        }
    }
}
