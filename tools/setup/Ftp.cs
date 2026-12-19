// Sending to the 3DS over Wi-Fi (ftpd), on its own thread: every connect,
// read and write has a time limit; a failed file is tried again on a new
// connection (1, 2, 4 s apart); a file counts as sent only once it's whole
// (recorded at once in the state file), so sending again goes on where it
// stopped. A small FTP client of its own (.NET's FtpWebRequest is obsolete).
using System;
using System.Collections.Generic;
using System.IO;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

namespace NectarSetup
{
    class FtpError : Exception
    {
        public int Code;
        public FtpError(int code, string text) : base(text) { Code = code; }
    }

    // One logged-in connection to ftpd.
    class FtpSession : IDisposable
    {
        readonly string host;
        readonly int timeoutMs, rwMs;
        TcpClient ctl;
        NetworkStream ns;
        StreamReader rd;
        // A RETR or STOR under way (its data connection open): stopped with
        // ABOR before QUIT, so ftpd ends it at once.
        bool transferring;

        FtpSession(string host, int timeoutMs, int rwMs) { this.host = host; this.timeoutMs = timeoutMs; this.rwMs = rwMs; }

        static TcpClient Connect(string host, int port, int timeoutMs, int rwMs)
        {
            var c = new TcpClient();
            try
            {
                using (var cts = new CancellationTokenSource(timeoutMs))
                    c.ConnectAsync(host, port, cts.Token).AsTask().GetAwaiter().GetResult();
            }
            catch (OperationCanceledException)
            {
                c.Dispose();
                throw new TimeoutException("timed out connecting");
            }
            catch
            {
                c.Dispose();
                throw;
            }
            c.ReceiveTimeout = rwMs;
            c.SendTimeout = rwMs;
            return c;
        }

        public static FtpSession Open(string host, int port, int timeoutMs, int rwMs)
        {
            var s = new FtpSession(host, timeoutMs, rwMs);
            try
            {
                s.ctl = Connect(host, port, timeoutMs, rwMs);
                s.ns = s.ctl.GetStream();
                s.rd = new StreamReader(s.ns, new UTF8Encoding(false));
                s.Expect(s.Reply(), 2);
                var (code, text) = s.Cmd("USER anonymous");
                if (code == 331) s.Expect(s.Cmd("PASS nectar@"), 2);
                else s.Expect((code, text), 2);
                s.Expect(s.Cmd("TYPE I"), 2);
                return s;
            }
            catch
            {
                s.Dispose();
                throw;
            }
        }

        public (int, string) Reply()
        {
            string line = rd.ReadLine();
            if (line == null) throw new IOException("ftpd closed the connection");
            if (line.Length < 3 || !int.TryParse(line.Substring(0, 3), out int code)) throw new IOException("ftpd's answer made no sense: " + line);
            var text = new StringBuilder(line.Length > 4 ? line.Substring(4) : "");
            if (line.Length > 3 && line[3] == '-')
            {
                string end = line.Substring(0, 3) + " ";
                while (true)
                {
                    string more = rd.ReadLine();
                    if (more == null) throw new IOException("ftpd closed the connection");
                    if (more.StartsWith(end)) break;
                }
            }
            return (code, text.ToString());
        }

        public (int, string) Cmd(string command)
        {
            byte[] b = Encoding.UTF8.GetBytes(command + "\r\n");
            ns.Write(b, 0, b.Length);
            return Reply();
        }

        // A reply of the wanted class (1, 2 or 3), else ftpd's refusal.
        public void Expect((int code, string text) r, int cls)
        {
            if (r.code / 100 != cls) throw new FtpError(r.code, r.text);
        }

        // A passive data connection (to the same address: the 3DS's).
        TcpClient Data()
        {
            var (code, text) = Cmd("PASV");
            if (code != 227) throw new FtpError(code, text);
            Match m = Regex.Match(text, @"(\d+),(\d+),(\d+),(\d+),(\d+),(\d+)");
            if (!m.Success) throw new IOException("ftpd's passive address made no sense: " + text);
            int port = int.Parse(m.Groups[5].Value) * 256 + int.Parse(m.Groups[6].Value);
            return Connect(host, port, timeoutMs, rwMs);
        }

        public List<string> List(string dir)
        {
            var lines = new List<string>();
            using (TcpClient d = Data())
            {
                Expect(Cmd("LIST " + dir), 1);
                using (var r = new StreamReader(d.GetStream(), new UTF8Encoding(false)))
                {
                    string line;
                    while ((line = r.ReadLine()) != null) lines.Add(line);
                }
            }
            Expect(Reply(), 2);
            return lines;
        }

        public void Mkd(string dir) { Expect(Cmd("MKD " + dir), 2); }
        public void Dele(string file) { Expect(Cmd("DELE " + file), 2); }
        public void Rmd(string dir) { Expect(Cmd("RMD " + dir), 2); }

        public void Store(string remote, string local, Action<int> sent, Func<bool> stop)
        {
            using (TcpClient d = Data())
            {
                Expect(Cmd("STOR " + remote), 1);
                transferring = true;
                using (NetworkStream w = d.GetStream())
                using (FileStream f = File.OpenRead(local))
                {
                    byte[] buf = new byte[65536];
                    int n;
                    while ((n = f.Read(buf, 0, buf.Length)) > 0)
                    {
                        if (stop()) throw new FtpSender.Stop();
                        w.Write(buf, 0, n);
                        sent(n);
                    }
                }
            }
            Expect(Reply(), 2);
            transferring = false;
        }

        // A file's first bytes (a CIA's header): the transfer ended with ABOR
        // once they're in, so ftpd closes it at once (a transfer just cut
        // off waits on the 3DS until ftpd's timeout). The caller
        // closes the session after it.
        public byte[] FetchHead(string remote, int max)
        {
            var buf = new byte[max];
            int got = 0;
            bool whole = false;
            using (TcpClient d = Data())
            {
                Expect(Cmd("RETR " + remote), 1);
                transferring = true;
                NetworkStream r = d.GetStream();
                int n = 1;
                while (got < max && (n = r.Read(buf, got, max - got)) > 0) got += n;
                whole = n <= 0; // (a file smaller than that: its transfer ended by itself)
                if (!whole) Abort();
            }
            transferring = false;
            // ftpd's answers: the transfer's end (226); aborted, one for the
            // transfer and one for ABOR (ftpd's: 225/226, then 425 "Transfer
            // aborted"), so the session's next command reads its own. A few
            // seconds at most, whatever comes.
            int wait = ctl.ReceiveTimeout;
            ctl.ReceiveTimeout = 3000;
            try
            {
                for (int i = 0; i < (whole ? 1 : 2); i++) Reply();
            }
            catch (IOException) { }
            finally { ctl.ReceiveTimeout = wait; }
            Array.Resize(ref buf, got);
            return buf;
        }

        // FTP's ABOR: ftpd ends the transfer in progress (sent on its own: its
        // replies are read by the caller).
        public void Abort()
        {
            try
            {
                byte[] b = Encoding.ASCII.GetBytes("ABOR\r\n");
                ns.Write(b, 0, b.Length);
            }
            catch (Exception) { }
        }

        public void Fetch(string remote, string local)
        {
            using (TcpClient d = Data())
            {
                Expect(Cmd("RETR " + remote), 1);
                transferring = true;
                using (NetworkStream r = d.GetStream())
                using (FileStream f = File.Create(local))
                    r.CopyTo(f);
            }
            Expect(Reply(), 2);
            transferring = false;
        }

        public void Dispose()
        {
            // (A transfer left mid-way, by Stop or a failure: ABOR, then QUIT.)
            try { if (ns != null && ctl.Connected) { byte[] b = Encoding.ASCII.GetBytes((transferring ? "ABOR\r\n" : "") + "QUIT\r\n"); ns.Write(b, 0, b.Length); } } catch (Exception) { }
            try { rd?.Dispose(); } catch (Exception) { }
            try { ctl?.Dispose(); } catch (Exception) { }
        }
    }

    class FtpSender
    {
        public volatile bool Cancel;
        public volatile string Error, Detail, Phase = "";
        public volatile int Sent, Skipped, Retries;
        // Advanced > Clean install: every file sent, whatever was sent before.
        public bool Clean;
        // Every old file removed from the card is listed here (null: not kept).
        public string RemovedLog;
        // Other copies of Nectar's CIA in / and /cias removed, and whether
        // Nectar is installed on the HOME Menu (Cias.cs).
        public bool CiaCheck;
        public volatile bool NectarInstalled;
        public int TimeoutMs = 20000, ReadWriteMs = 30000, Attempts = 4;
        long bytesTotal, bytesDone;
        public long BytesTotal => Interlocked.Read(ref bytesTotal);
        public long BytesDone => Interlocked.Read(ref bytesDone);
        readonly object gate = new object();
        readonly List<string> lines = new List<string>();
        string host, localRoot, remoteRoot, ciaLocal, ciaRemote, statePath, backupDir;
        int port;
        FtpSession session;

        public class Stop : Exception { public Stop() : base("stopped") { } }
        class Fail : Exception { public int Code; public Fail(string m, int code) : base(m) { Code = code; } }

        void Say(string s) { lock (gate) lines.Add(s); }
        public string[] TakeLines() { lock (gate) { string[] a = lines.ToArray(); lines.Clear(); return a; } }

        // ftpd answers at the address (the Test button): null, or why not.
        public static string Test(string host, int port, int timeoutMs)
        {
            try { using (FtpSession.Open(host, port, timeoutMs, timeoutMs)) { } return null; }
            catch (Exception e) { return Describe(e); }
        }

        static int Code(Exception e) => e is FtpError f ? f.Code : 0;

        static SocketException Socket(Exception e)
        {
            for (Exception x = e; x != null; x = x.InnerException) if (x is SocketException s) return s;
            return null;
        }

        public static string Describe(Exception e)
        {
            if (e is FtpError f)
            {
                if (f.Code == 452 || f.Code == 552) return "the SD card is full";
                return "ftpd said: " + f.Code + " " + f.Message.Trim();
            }
            if (e is TimeoutException) return "the 3DS didn't answer in time (timed out)";
            SocketException s = Socket(e);
            if (s != null)
            {
                switch (s.SocketErrorCode)
                {
                    case SocketError.TimedOut: return "the 3DS didn't answer in time (timed out)";
                    case SocketError.ConnectionRefused:
                    case SocketError.HostUnreachable:
                    case SocketError.NetworkUnreachable: return "couldn't connect (is ftpd open on the 3DS, and is the address right?)";
                    case SocketError.HostNotFound:
                    case SocketError.NoData: return "that address isn't on this network";
                }
                return "the connection stalled or broke (" + s.SocketErrorCode + ")";
            }
            if (e is IOException) return "the connection broke (" + e.Message + ")";
            return e.Message;
        }

        // Worth another try: a timeout or a broken connection, not "no such file" or a full card.
        static bool Transient(Exception e)
        {
            if (e is FtpError f) return f.Code == 421 || f.Code == 425 || f.Code == 426 || f.Code == 450 || f.Code == 451;
            SocketException s = Socket(e);
            if (s != null) return s.SocketErrorCode != SocketError.HostNotFound && s.SocketErrorCode != SocketError.NoData;
            return e is IOException || e is TimeoutException;
        }

        public void Start(string host, int port, string localRoot, string remoteRoot, string ciaLocal, string ciaRemote,
                          string statePath, string backupDir)
        {
            this.host = host; this.port = port; this.localRoot = localRoot.TrimEnd('\\'); this.remoteRoot = remoteRoot.Trim('/');
            this.ciaLocal = ciaLocal; this.ciaRemote = ciaRemote; this.statePath = statePath; this.backupDir = backupDir;
            new Thread(Run) { IsBackground = true }.Start();
        }

        public volatile bool Done;

        FtpSession S() => session ?? (session = FtpSession.Open(host, port, TimeoutMs, ReadWriteMs));
        void Reset() { try { session?.Dispose(); } catch (Exception) { } session = null; }

        void Retry(string what, Action<FtpSession> work)
        {
            for (int a = 1; ; a++)
            {
                if (Cancel) throw new Stop();
                try { work(S()); return; }
                catch (Stop) { throw; }
                catch (Exception e)
                {
                    if (!(e is FtpError || e is IOException || e is SocketException || e is TimeoutException)) throw;
                    if (Cancel) throw new Stop();
                    if (a >= Attempts || !Transient(e)) throw new Fail(what + ": " + Describe(e), Code(e));
                    Retries++;
                    Say("  " + what + ": " + Describe(e) + "; trying again...");
                    Reset();
                    for (int w = 0; w < (1000 << (a - 1)) / 100 && !Cancel; w++) Thread.Sleep(100);
                }
            }
        }

        static readonly Regex ListLine = new Regex(@"^([\-dl])\S*\s+\d+\s+\S+\s+\S+\s+(\d+)\s+\w{3}\s+\d{1,2}\s+(?:\d{4}|\d{1,2}:\d{2})\s(.+)$");

        // A folder's files and sizes on the card (none if it isn't there).
        void ListInto(string dir, Dictionary<string, long> into)
        {
            List<string> got = null;
            try { Retry("Looking at " + dir, s => got = s.List("/" + dir)); }
            catch (Fail f) { if (f.Code == 550 || f.Code == 450) return; throw; }
            foreach (string line in got)
            {
                Match m = ListLine.Match(line.TrimEnd());
                if (m.Success && m.Groups[1].Value == "-") into[dir + "/" + m.Groups[3].Value] = long.Parse(m.Groups[2].Value);
            }
        }

        // The other copies of Nectar's CIA in / and /cias (by the title ID in
        // their first bytes) removed, and Nectar's installed title looked for.
        void CheckCias()
        {
            Phase = "Looking for Nectar's CIA";
            foreach (string dir in new[] { "", "cias" })
            {
                List<string> got = null;
                try { Retry("Looking at /" + dir, s => got = s.List("/" + dir)); }
                catch (Fail) { continue; }
                foreach (string line in got)
                {
                    if (Cancel) throw new Stop();
                    Match m = ListLine.Match(line.TrimEnd());
                    if (!m.Success || m.Groups[1].Value != "-") continue;
                    string name = m.Groups[3].Value, path = (dir.Length > 0 ? dir + "/" : "") + name;
                    if (!name.EndsWith(".cia", StringComparison.OrdinalIgnoreCase)) continue;
                    if (string.Equals(path, ciaRemote, StringComparison.OrdinalIgnoreCase)) continue; // (the new one)
                    byte[] head = null;
                    try
                    {
                        Retry("Reading " + path, s => head = s.FetchHead("/" + path, Cias.HeadBytes));
                    }
                    catch (Fail) { continue; }
                    finally { Reset(); } // (after a cut-short transfer: a new session)
                    if (Cias.TitleId(head, head.Length) != Cias.NectarTitle) continue;
                    Retry("Removing " + path, s => s.Dele("/" + path));
                    Say("  An old copy of Nectar's CIA removed: /" + path);
                }
            }
            // Nintendo 3DS/<id0>/<id1>/title/00040000/0ec7a200
            foreach (string id0 in Dirs("Nintendo 3DS"))
                foreach (string id1 in Dirs("Nintendo 3DS/" + id0))
                    foreach (string t in Dirs("Nintendo 3DS/" + id0 + "/" + id1 + "/title/00040000"))
                        if (string.Equals(t, Cias.TitleFolder.Substring(Cias.TitleFolder.LastIndexOf('/') + 1), StringComparison.OrdinalIgnoreCase))
                            NectarInstalled = true;
        }

        // A folder's subfolders on the card (none if it isn't there).
        List<string> Dirs(string dir)
        {
            var dirs = new List<string>();
            List<string> got = null;
            try { Retry("Looking at /" + dir, s => got = s.List("/" + dir)); }
            catch (Fail) { return dirs; }
            foreach (string line in got)
            {
                Match m = ListLine.Match(line.TrimEnd());
                if (m.Success && m.Groups[1].Value == "d" && m.Groups[3].Value != "." && m.Groups[3].Value != "..") dirs.Add(m.Groups[3].Value);
            }
            return dirs;
        }

        // Every file and folder under dir on the card (dir itself not listed).
        void ListTree(string dir, List<string> files, List<string> dirs)
        {
            List<string> got = null;
            try { Retry("Looking at " + dir, s => got = s.List("/" + dir)); }
            catch (Fail f) { if (f.Code == 550 || f.Code == 450) return; throw; }
            foreach (string line in got)
            {
                Match m = ListLine.Match(line.TrimEnd());
                if (!m.Success) continue;
                string name = m.Groups[3].Value, path = dir + "/" + name;
                if (m.Groups[1].Value == "-") files.Add(path);
                else if (m.Groups[1].Value == "d" && name != "." && name != "..")
                {
                    dirs.Add(path);
                    ListTree(path, files, dirs);
                }
            }
        }

        class Entry { public long Size, Ticks; public string Sha; }

        Dictionary<string, Entry> LoadState()
        {
            var d = new Dictionary<string, Entry>(StringComparer.OrdinalIgnoreCase);
            if (!File.Exists(statePath)) return d;
            foreach (string line in File.ReadAllLines(statePath))
            {
                string[] p = line.Split('\t');
                if (p.Length != 4) continue;
                var e = new Entry { Sha = p[3] };
                if (!long.TryParse(p[1], out e.Size) || !long.TryParse(p[2], out e.Ticks)) continue;
                d[p[0]] = e;
            }
            return d;
        }

        static string Sha1(string path)
        {
            using (SHA1 h = SHA1.Create())
            using (FileStream f = File.OpenRead(path))
                return Convert.ToHexString(h.ComputeHash(f));
        }

        void MakeDirs(string dir, HashSet<string> made)
        {
            string at = "";
            foreach (string part in dir.Split('/'))
            {
                at = at.Length == 0 ? part : at + "/" + part;
                if (made.Contains(at)) continue;
                string target = at;
                try { Retry("Making " + target, s => s.Mkd("/" + target)); }
                catch (Fail f) { if (f.Code != 550 && f.Code != 521) throw; } // (it's there already)
                made.Add(at);
            }
        }

        void Upload(string local, string remote)
        {
            Retry("Sending " + remote, s =>
            {
                long sent = 0;
                try
                {
                    s.Store("/" + remote, local, n => { sent += n; Interlocked.Add(ref bytesDone, n); }, () => Cancel);
                }
                catch
                {
                    Interlocked.Add(ref bytesDone, -sent); // (sent again whole)
                    throw;
                }
            });
        }

        void Download(string remote, string local, long size)
        {
            Retry("Keeping " + remote, s => s.Fetch("/" + remote, local));
            if (new FileInfo(local).Length != size) throw new Fail("The copy of " + remote + " came back incomplete, so nothing was sent.", 0);
        }

        void Run()
        {
            try
            {
                // What's here, and what was sent before.
                Phase = "Checking your files";
                var files = new List<string[]>();
                foreach (string f in Directory.GetFiles(localRoot, "*", SearchOption.AllDirectories))
                {
                    string rel = f.Substring(localRoot.Length).TrimStart('\\').Replace('\\', '/');
                    files.Add(new[] { f, remoteRoot + "/" + rel });
                }
                // Saves after everything else (the game's files first), the CIA last.
                files.Sort((a, b) =>
                {
                    bool sa = a[1].Contains("/saves/"), sb = b[1].Contains("/saves/");
                    return sa == sb ? string.CompareOrdinal(a[1], b[1]) : (sa ? 1 : -1);
                });
                if (!string.IsNullOrEmpty(ciaLocal)) files.Add(new[] { ciaLocal, ciaRemote });
                Dictionary<string, Entry> state = LoadState();

                // What's on the card now (a file counts as there only at its whole size).
                Phase = "Looking at the 3DS's SD card";
                var there = new Dictionary<string, long>(StringComparer.OrdinalIgnoreCase);
                var dirs = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                foreach (string[] f in files) dirs.Add(f[1].Substring(0, f[1].LastIndexOf('/')));
                var made = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                foreach (string d in dirs)
                {
                    if (Cancel) throw new Stop();
                    ListInto(d, there);
                }

                // What to send: changed since it was last sent, or not whole on the card.
                var todo = new List<string[]>();
                var shas = new List<string>();
                long total = 0;
                foreach (string[] f in files)
                {
                    if (Cancel) throw new Stop();
                    var fi = new FileInfo(f[0]);
                    string sha = state.TryGetValue(f[1], out Entry e) && e.Size == fi.Length && e.Ticks == fi.LastWriteTimeUtc.Ticks ? e.Sha : Sha1(f[0]);
                    if (!Clean && e != null && e.Sha == sha && there.TryGetValue(f[1], out long size) && size == fi.Length) { Skipped++; continue; }
                    todo.Add(f);
                    shas.Add(sha);
                    total += fi.Length;
                }
                Interlocked.Exchange(ref bytesTotal, total);
                Say(string.Format("  {0} files to send ({1:N1} MB); {2} already there.", todo.Count, total / 1048576.0, Skipped));

                // A save there that this will replace: kept on the PC first, or nothing is sent.
                string stamp = DateTime.Now.ToString("yyyyMMdd-HHmmss");
                foreach (string[] f in todo)
                {
                    if (!f[1].Contains("/saves/") || !f[1].EndsWith(".game", StringComparison.OrdinalIgnoreCase)) continue;
                    if (!there.TryGetValue(f[1], out long size)) continue;
                    Directory.CreateDirectory(backupDir);
                    string keep = Path.Combine(backupDir, Path.GetFileName(f[1]) + ".bak-" + stamp);
                    Download(f[1], keep, size);
                    Say("  The save on the 3DS kept on this PC: " + keep);
                }

                Phase = "Sending";
                for (int i = 0; i < todo.Count; i++)
                {
                    if (Cancel) throw new Stop();
                    string[] f = todo[i];
                    var fi = new FileInfo(f[0]);
                    MakeDirs(f[1].Substring(0, f[1].LastIndexOf('/')), made);
                    Upload(f[0], f[1]);
                    File.AppendAllText(statePath, f[1] + "\t" + fi.Length + "\t" + fi.LastWriteTimeUtc.Ticks + "\t" + shas[i] + "\r\n");
                    Sent++;
                }

                // The old files the new install doesn't have, except what's
                // kept (Places.KeepOnTarget), then the folders left empty.
                // Only for a whole install (nectar.3dsx among the files).
                if (files.Exists(f => f[1] == remoteRoot + "/nectar.3dsx"))
                {
                    Phase = "Removing old files";
                    var mine = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                    foreach (string[] f in files) mine.Add(f[1]);
                    var remoteFiles = new List<string>();
                    var remoteDirs = new List<string>();
                    ListTree(remoteRoot, remoteFiles, remoteDirs);
                    var removed = new List<string>();
                    foreach (string r in remoteFiles)
                    {
                        if (Cancel) throw new Stop();
                        string rel = r.Substring(remoteRoot.Length + 1);
                        if (mine.Contains(r) || Places.KeepOnTarget(rel)) continue;
                        Retry("Removing " + r, s => s.Dele("/" + r));
                        removed.Add(rel);
                    }
                    var newDirs = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                    foreach (string[] f in files)
                        for (string d = f[1].Substring(0, f[1].LastIndexOf('/')); d.Contains('/'); d = d.Substring(0, d.LastIndexOf('/'))) newDirs.Add(d);
                    remoteDirs.Sort((a, b) => b.Length.CompareTo(a.Length)); // deepest first
                    foreach (string d in remoteDirs)
                    {
                        string rel = d.Substring(remoteRoot.Length + 1);
                        if (newDirs.Contains(d) || Places.KeepOnTarget(rel)) continue;
                        try { S().Rmd("/" + d); removed.Add(rel + "/"); }
                        catch (FtpError) { } // (not empty: something kept is in it)
                    }
                    if (removed.Count > 0)
                    {
                        string list = RemovedLog;
                        try { if (list != null) File.WriteAllLines(list, removed); } catch (Exception) { list = null; }
                        Say(string.Format("  Removed {0} old file{1} and folder{1} Nectar no longer has{2}:", removed.Count,
                            removed.Count == 1 ? "" : "s", list != null ? " (all of them in " + list + ")" : ""));
                        for (int i = 0; i < removed.Count && i < 8; i++) Say("    " + removed[i]);
                        if (removed.Count > 8) Say("    ...");
                    }
                }
                if (CiaCheck)
                {
                    // Not part of the install (every file is sent by now): a
                    // problem here is a note, never "Not finished".
                    try { CheckCias(); }
                    catch (Stop) { throw; }
                    catch (Exception e)
                    {
                        Say("  Couldn't check the card for old copies of Nectar's CIA (" + (e is Fail ? e.Message : Describe(e)) + ").");
                        Say("  Nectar is installed all the same; the new Nectar.cia is in the cias folder.");
                        Reset();
                    }
                }
                Phase = "Done";
            }
            catch (Stop)
            {
                Error = "Stopped. Press Convert and Install again to go on: what was sent is kept.";
            }
            catch (Fail f)
            {
                Error = f.Message;
            }
            catch (Exception e)
            {
                Error = Describe(e);
                Detail = e.ToString();
            }
            finally
            {
                Reset();
                Done = true;
            }
        }
    }
}
