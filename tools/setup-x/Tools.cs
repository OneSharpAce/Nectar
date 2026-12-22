// Running the converter hidden, and checking the mod.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using SharpCompress.Archives;

namespace NectarSetup
{
    class RunResult
    {
        public int Code;
        public string Out = "", Err = "";
    }

    static class Tool
    {
        // The program running now (stopped if the window closes).
        public static volatile Process Running;

        // A program run hidden; its output (and errors after it) in a log when one is given.
        public static async Task<RunResult> Run(string exe, IEnumerable<string> args, string log = null, string workDir = null)
        {
            var psi = new ProcessStartInfo(exe)
            {
                WorkingDirectory = workDir ?? Places.Here,
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8,
                StandardErrorEncoding = Encoding.UTF8,
            };
            foreach (string a in args) psi.ArgumentList.Add(a);
            var r = new RunResult();
            using (Process p = Process.Start(psi))
            {
                Running = p;
                Task<string> o = p.StandardOutput.ReadToEndAsync(), e = p.StandardError.ReadToEndAsync();
                await p.WaitForExitAsync();
                r.Out = await o;
                r.Err = await e;
                r.Code = p.ExitCode;
                Running = null;
            }
            // (The log is kept when it can be: a folder Windows won't let Setup
            // write mustn't stop the window looking around.)
            if (log != null)
            {
                try
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(log));
                    File.WriteAllText(log, r.Out + (r.Err.Length > 0 ? "\r\n" + r.Err : ""), new UTF8Encoding(false));
                }
                catch (Exception) { }
            }
            return r;
        }

        public static void StopRunning()
        {
            try { Process p = Running; if (p != null && !p.HasExited) p.Kill(true); } catch (Exception) { }
        }

    }

    // The mod is checked by what's inside it, not by the file it came in: its
    // resources.assets (in any .rar, .zip or .7z, or on its own) must give
    // every one of the mod's girl sheets, by their checksums in
    // converter\data\girl_atlases.txt (numbers only). So any copy of the mod
    // works, wherever it was downloaded from.
    static class ModCheck
    {
        public const string Id = "nude_during_sex_ea";
        public const string FileName = "sprites by Zoiney.rar";

        public static bool IsCandidate(string path)
        {
            string n = Path.GetFileName(path);
            return n.EndsWith(".rar", StringComparison.OrdinalIgnoreCase) || n.EndsWith(".zip", StringComparison.OrdinalIgnoreCase) ||
                   n.EndsWith(".7z", StringComparison.OrdinalIgnoreCase) || n.Equals("resources.assets", StringComparison.OrdinalIgnoreCase);
        }

        // The mod's sheets as the converter knows them: girl -> crc32.
        static Dictionary<string, string> Expected()
        {
            var d = new Dictionary<string, string>();
            foreach (string line in File.ReadAllLines(Places.AtlasTable))
            {
                Match m = Regex.Match(line, @"^mod-atlas\s+" + Id + @"\s+(\w+)\s+crc32=([0-9a-f]{8})");
                if (m.Success) d[m.Groups[1].Value] = m.Groups[2].Value;
            }
            return d;
        }

        // The archive's resources.assets (at its top or in a folder) written
        // to `to`; null when it was, else why not.
        static string Unpack(string file, string to)
        {
            try
            {
                using (IArchive archive = ArchiveFactory.OpenArchive(file))
                {
                    IArchiveEntry entry = archive.Entries.FirstOrDefault(e => !e.IsDirectory &&
                        Path.GetFileName((e.Key ?? "").Replace('\\', '/')).Equals("resources.assets", StringComparison.OrdinalIgnoreCase));
                    if (entry == null) return "there's no resources.assets in it";
                    using (Stream from = entry.OpenEntryStream())
                    using (FileStream f = File.Create(to))
                        from.CopyTo(f);
                    return null;
                }
            }
            catch (Exception) { return "it couldn't be unpacked"; }
        }

        // Unpacks and checks `file`; when it's the mod, its resources.assets
        // goes to Places.ModsDir. Null when it's the mod, else why not.
        public static async Task<string> Verify(string file, string dataDir)
        {
            string work = Path.Combine(Places.Downloads, "mod-check");
            try
            {
                if (Directory.Exists(work)) Directory.Delete(work, true);
                Directory.CreateDirectory(work);
                string assets;
                bool own = Path.GetFileName(file).Equals("resources.assets", StringComparison.OrdinalIgnoreCase);
                if (own)
                {
                    assets = file;
                }
                else
                {
                    // Its resources.assets alone unpacked (SharpCompress reads
                    // .rar, .zip and .7z the same on every system).
                    assets = Path.Combine(work, "resources.assets");
                    string why = await Task.Run(() => Unpack(file, assets));
                    if (why != null) return why;
                }
                RunResult scan = await Tool.Run(Places.Converter, new[] { "mod-scan", dataDir, "--mod-assets", assets },
                    Path.Combine(Places.Logs, "mod-check.log"));
                if (scan.Code != 0) return "the converter couldn't read it";
                var got = new Dictionary<string, string>();
                foreach (Match m in Regex.Matches(scan.Out, @"^(\w+)\s+installed crc32=([0-9a-f]{8})", RegexOptions.Multiline))
                    got[m.Groups[1].Value] = m.Groups[2].Value;
                Dictionary<string, string> want = Expected();
                int same = want.Count(w => got.TryGetValue(w.Key, out string c) && c == w.Value);
                if (want.Count == 0 || same != want.Count)
                    return string.Format("its girls' art isn't the mod's ({0} of {1} sheets match)", same, want.Count);
                Directory.CreateDirectory(Places.ModsDir);
                if (own) File.Copy(assets, Places.ModFile, true);
                else File.Move(assets, Places.ModFile, true);
                return null;
            }
            catch (Exception e)
            {
                return e.Message;
            }
            finally
            {
                try { if (Directory.Exists(work)) Directory.Delete(work, true); } catch (Exception) { }
            }
        }
    }
}
