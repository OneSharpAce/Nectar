// HuniePop from GOG's installers, without installing: its HuniePop_Data
// unpacked into Setup's own folder (Places.Unpacked) and converted from there.
//   Linux (.sh): a shell script with a zip after it; the zip read in place.
//   Windows (.exe): Inno Setup; innoextract (bundled in setup/) unpacks it,
//     so a Mac or Linux player can use the Windows download.
//   Mac (.dmg): opened read-only with hdiutil (on a Mac only), the data copied.
// An installer unpacked before (the same file, size and date) is reused.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace NectarSetup
{
    static class Installers
    {
        public enum Kind { None, GogLinux, GogWindows, MacDmg }

        public static string Name(Kind k) =>
            k == Kind.GogLinux ? "GOG's Linux installer" : k == Kind.GogWindows ? "GOG's Windows installer" : "GOG's Mac installer";

        // What a picked file is: an installer, or None (the game itself, or
        // anything else).
        public static Kind Of(string path)
        {
            if (string.IsNullOrEmpty(path) || !File.Exists(path)) return Kind.None;
            string ext = Path.GetExtension(path).ToLowerInvariant();
            if (ext == ".sh") return ZipStart(path) >= 0 ? Kind.GogLinux : Kind.None;
            if (ext == ".dmg") return Kind.MacDmg;
            if (ext == ".exe")
            {
                // (HuniePop.exe in the game's folder is the game.)
                string dir = Path.GetDirectoryName(path);
                if (Find.DataDir(dir) != null) return Kind.None;
                return Kind.GogWindows;
            }
            return Kind.None;
        }

        // Where an installer's data goes: Places.Unpacked/<its name>.
        public static string Folder(string installer)
        {
            var name = new StringBuilder();
            foreach (char c in Path.GetFileNameWithoutExtension(installer))
                name.Append(char.IsLetterOrDigit(c) || c == '.' || c == '-' || c == '_' ? c : '_');
            return Path.Combine(Places.Unpacked, name.Length > 0 ? name.ToString() : "game");
        }

        // The installer's file, size and date: an unpacked folder with the
        // same is reused.
        static string Stamp(string installer)
        {
            var f = new FileInfo(installer);
            return Path.GetFullPath(installer) + "\n" + f.Length + "\n" + f.LastWriteTimeUtc.Ticks;
        }

        public static string Unpacked(string installer)
        {
            string dir = Folder(installer), stampFile = Path.Combine(dir, "unpacked-from.txt");
            try
            {
                if (File.Exists(stampFile) && File.ReadAllText(stampFile) == Stamp(installer)) return Find.DataDir(dir);
            }
            catch (Exception) { }
            return null;
        }

        // HuniePop_Data unpacked (or the one unpacked before); its path.
        // progress: 0..1 when it can be told (the .sh), else not called.
        public static async Task<string> Unpack(string installer, Kind kind, Action<double> progress)
        {
            string done = Unpacked(installer);
            if (done != null) return done;
            string dir = Folder(installer), part = dir + ".part";
            long free = Places.FreeBytes(Places.Store);
            if (free >= 0 && free < Places.UnpackEstimate + (64L << 20))
                throw new SetupStop("not enough room to unpack HuniePop.",
                    string.Format("Unpacking HuniePop from the installer needs about {0} in {1}; it has {2}.",
                        Places.Size(Places.UnpackEstimate), Places.Store, Places.Size(free)));
            await Task.Run(() =>
            {
                if (Directory.Exists(part)) Directory.Delete(part, true);
                if (Directory.Exists(dir)) Directory.Delete(dir, true);
                Directory.CreateDirectory(part);
            });
            if (kind == Kind.GogLinux) await Task.Run(() => FromSh(installer, part, progress));
            else if (kind == Kind.GogWindows) await FromInno(installer, part);
            else await FromDmg(installer, part);
            string data = Find.DataDir(part);
            if (data == null)
                throw new SetupStop("HuniePop's files weren't in that installer.",
                    "HuniePop's files weren't in " + installer + ". Is it HuniePop's installer from GOG?");
            await Task.Run(() =>
            {
                // Its HuniePop_Data straight in the folder (innoextract puts it in app/).
                string top = Path.Combine(part, "HuniePop_Data");
                if (!Places.SamePath(data, top)) Directory.Move(data, top);
                foreach (string other in Directory.EnumerateFileSystemEntries(part).Where(p => !Places.SamePath(p, top)).ToList())
                {
                    if (Directory.Exists(other)) Directory.Delete(other, true); else File.Delete(other);
                }
                File.WriteAllText(Path.Combine(part, "unpacked-from.txt"), Stamp(installer));
                Directory.Move(part, dir);
            });
            return Find.DataDir(dir);
        }

        // ---- Linux: a makeself script, then a zip (MojoSetup's) ---------------------------------
        // The zip's start: its end record says how long its directory is and
        // where it starts within the zip, so the zip starts that far before
        // the directory. -1 when there's no zip.
        public static long ZipStart(string path)
        {
            try
            {
                using (var f = File.OpenRead(path))
                {
                    int tail = (int)Math.Min(f.Length, 65536 + 22);
                    var b = new byte[tail];
                    f.Seek(f.Length - tail, SeekOrigin.Begin);
                    f.ReadExactly(b, 0, tail);
                    for (int i = tail - 22; i >= 0; i--)
                    {
                        if (b[i] != 'P' || b[i + 1] != 'K' || b[i + 2] != 5 || b[i + 3] != 6) continue;
                        long cdSize = BitConverter.ToUInt32(b, i + 12), cdOffset = BitConverter.ToUInt32(b, i + 16);
                        long start = f.Length - tail + i - cdSize - cdOffset;
                        if (start < 0) return -1;
                        var sig = new byte[4];
                        f.Seek(start, SeekOrigin.Begin);
                        f.ReadExactly(sig, 0, 4);
                        return sig[0] == 'P' && sig[1] == 'K' && sig[2] == 3 && sig[3] == 4 ? start : -1;
                    }
                }
            }
            catch (Exception) { }
            return -1;
        }

        const string ShData = "data/noarch/game/HuniePop_Data/";

        static void FromSh(string installer, string part, Action<double> progress)
        {
            long start = ZipStart(installer);
            using (var f = File.OpenRead(installer))
            using (var zip = new ZipArchive(new Window(f, start), ZipArchiveMode.Read))
            {
                var entries = zip.Entries.Where(e => e.FullName.StartsWith(ShData, StringComparison.Ordinal) && e.FullName.Length > ShData.Length).ToList();
                long total = Math.Max(1, entries.Sum(e => e.Length)), got = 0;
                string top = Path.GetFullPath(Path.Combine(part, "HuniePop_Data"));
                foreach (ZipArchiveEntry e in entries)
                {
                    string to = Path.GetFullPath(Path.Combine(top, e.FullName.Substring(ShData.Length)));
                    if (!Places.Inside(to, top)) continue; // (a name with ../ in it: not ours)
                    if (e.FullName.EndsWith("/")) { Directory.CreateDirectory(to); continue; }
                    Directory.CreateDirectory(Path.GetDirectoryName(to));
                    e.ExtractToFile(to, true);
                    got += e.Length;
                    progress?.Invoke((double)got / total);
                }
            }
        }

        // A read-only view of a stream from an offset on: the zip as if it
        // were a file of its own.
        sealed class Window : Stream
        {
            readonly Stream s;
            readonly long from;
            long pos;
            public Window(Stream s, long from) { this.s = s; this.from = from; }
            public override bool CanRead => true;
            public override bool CanSeek => true;
            public override bool CanWrite => false;
            public override long Length => s.Length - from;
            public override long Position { get => pos; set => pos = value; }
            public override int Read(byte[] buffer, int offset, int count)
            {
                s.Position = from + pos;
                int n = s.Read(buffer, offset, (int)Math.Min(count, Math.Max(0, Length - pos)));
                pos += n;
                return n;
            }
            public override long Seek(long offset, SeekOrigin origin)
            {
                pos = origin == SeekOrigin.Begin ? offset : origin == SeekOrigin.Current ? pos + offset : Length + offset;
                return pos;
            }
            public override void Flush() { }
            public override void SetLength(long value) => throw new NotSupportedException();
            public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
        }

        // ---- Windows: Inno Setup, by innoextract -------------------------------------------------
        static async Task FromInno(string installer, string part)
        {
            if (!File.Exists(Places.Innoextract))
                throw new SetupStop("innoextract is missing.", "Setup's innoextract is missing (" + Places.Innoextract + "). Download Nectar again.");
            RunResult r = await Tool.Run(Places.Innoextract,
                new[] { "--extract", "--silent", "--include", "HuniePop_Data", "--output-dir", part, installer },
                Path.Combine(Places.Logs, "innoextract.log"));
            if (r.Code != 0)
                throw new SetupStop("the installer couldn't be unpacked.",
                    "innoextract couldn't unpack " + installer + " (the log: " + Path.Combine(Places.Logs, "innoextract.log") + ").");
        }

        // ---- Mac: a disk image, opened read-only ----------------------------------------------------
        static async Task FromDmg(string installer, string part)
        {
            if (!OperatingSystem.IsMacOS())
                throw new SetupStop("a Mac's installer opens only on a Mac.",
                    "GOG's Mac installer (.dmg) can only be opened on a Mac. Pick GOG's installer for this computer, or its Windows installer (.exe).");
            string mount = Path.Combine(Path.GetTempPath(), "nectar-dmg-" + Environment.ProcessId);
            Directory.CreateDirectory(mount);
            try
            {
                // (A licence in the image: hdiutil asks to agree; "Y" answers.)
                int code = await Hdiutil(new[] { "attach", "-nobrowse", "-readonly", "-noautoopen", "-noverify", "-mountpoint", mount, installer }, "Y\n");
                if (code != 0)
                    throw new SetupStop("the installer couldn't be opened.", "macOS couldn't open " + installer + " (hdiutil attach: " + code + ").");
                string data = Find.DataDir(mount);
                if (data == null)
                    foreach (string app in Directory.EnumerateDirectories(mount, "*.app"))
                        if ((data = Find.DataDir(app)) != null) break;
                if (data == null) return; // (Unpack says it wasn't there)
                await Task.Run(() => CopyTree(data, Path.Combine(part, "HuniePop_Data")));
            }
            finally
            {
                await Hdiutil(new[] { "detach", mount, "-force" }, null);
                try { Directory.Delete(mount); } catch (Exception) { }
            }
        }

        static async Task<int> Hdiutil(IEnumerable<string> args, string input)
        {
            var psi = new ProcessStartInfo("/usr/bin/hdiutil")
            {
                UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true,
            };
            foreach (string a in args) psi.ArgumentList.Add(a);
            using (Process p = Process.Start(psi))
            {
                if (input != null) await p.StandardInput.WriteAsync(input);
                p.StandardInput.Close();
                Task<string> o = p.StandardOutput.ReadToEndAsync(), e = p.StandardError.ReadToEndAsync();
                await p.WaitForExitAsync();
                await o;
                await e;
                return p.ExitCode;
            }
        }

        static void CopyTree(string from, string to)
        {
            foreach (string d in Directory.EnumerateDirectories(from, "*", SearchOption.AllDirectories))
                Directory.CreateDirectory(Path.Combine(to, Path.GetRelativePath(from, d)));
            Directory.CreateDirectory(to);
            foreach (string f in Directory.EnumerateFiles(from, "*", SearchOption.AllDirectories))
                File.Copy(f, Path.Combine(to, Path.GetRelativePath(from, f)), true);
        }
    }
}
