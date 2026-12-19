// Nectar's CIA on a 3DS's card (an old CIA installed on the HOME Menu would
// run on new files). Setup puts the new Nectar.cia in
// sd:/cias, removes other copies of Nectar's CIA in sd:/ and sd:/cias (known
// by the title ID in their TMD, whatever their name; other CIAs are never
// touched), and says when Nectar is installed on the HOME Menu, since only a
// CIA installer such as FBI can replace an installed title (its files there
// are encrypted).

using System;
using System.Collections.Generic;
using System.IO;

namespace NectarSetup
{
    static class Cias
    {
        // app/nectar-cia.rsf: UniqueId 0xEC7A2.
        public const ulong NectarTitle = 0x000400000EC7A200;
        public const int HeadBytes = 0x8000; // enough for a CIA's header, certificates, ticket and TMD's start

        static long Align(long x) => (x + 63) / 64 * 64;

        // The title ID in a CIA's TMD, from the file's first bytes; 0 if they
        // aren't a CIA's (or don't reach its TMD).
        public static ulong TitleId(byte[] b, int length)
        {
            try
            {
                if (length < 0x20) return 0;
                long header = BitConverter.ToUInt32(b, 0), cert = BitConverter.ToUInt32(b, 8), ticket = BitConverter.ToUInt32(b, 12);
                if (header != 0x2020) return 0;
                long tmd = Align(header) + Align(cert) + Align(ticket);
                if (tmd + 4 > length) return 0;
                uint sig = (uint)(b[tmd] << 24 | b[tmd + 1] << 16 | b[tmd + 2] << 8 | b[tmd + 3]);
                long sigSize;
                switch (sig)
                {
                    case 0x10000: case 0x10003: sigSize = 0x200 + 0x3C; break;
                    case 0x10001: case 0x10004: sigSize = 0x100 + 0x3C; break;
                    case 0x10002: case 0x10005: sigSize = 0x3C + 0x40; break;
                    default: return 0;
                }
                long at = tmd + 4 + sigSize + 0x4C;
                if (at + 8 > length) return 0;
                ulong id = 0;
                for (int i = 0; i < 8; i++) id = id << 8 | b[at + i];
                return id;
            }
            catch (Exception) { return 0; }
        }

        public static bool IsNectar(string path)
        {
            try
            {
                using (var f = File.OpenRead(path))
                {
                    var b = new byte[HeadBytes];
                    int n = 0, r;
                    while (n < b.Length && (r = f.Read(b, n, b.Length - n)) > 0) n += r;
                    return TitleId(b, n) == NectarTitle;
                }
            }
            catch (Exception) { return false; }
        }

        // Where an installed title lives on the card: Nintendo 3DS\<id0>\<id1>\title\00040000\0ec7a200.
        public static string TitleFolder => "title/00040000/" + (NectarTitle & 0xFFFFFFFF).ToString("x8");

        public static bool InstalledOn(string sdRoot)
        {
            try
            {
                string n3ds = Path.Combine(sdRoot, "Nintendo 3DS");
                if (!Directory.Exists(n3ds)) return false;
                foreach (string id0 in Directory.GetDirectories(n3ds))
                    foreach (string id1 in Directory.GetDirectories(id0))
                        if (Directory.Exists(Path.Combine(id1, TitleFolder.Replace('/', '\\')))) return true;
            }
            catch (Exception) { }
            return false;
        }

        public const string InstalledNote1 = "Nectar is installed on your HOME Menu. To update it, open FBI > SD > cias >";
        public const string InstalledNote2 = "Nectar.cia > Install, or its HOME Menu icon keeps running the old version.";

        // The card (SD in this PC): the new CIA into sd:/cias, the other
        // copies of Nectar's CIA in sd:/ and sd:/cias removed. Lines for the log.
        public static List<string> PutOnCard(string sdRoot, string newCia)
        {
            var said = new List<string>();
            string target = Path.Combine(sdRoot, "cias", "Nectar.cia");
            foreach (string dir in new[] { sdRoot, Path.Combine(sdRoot, "cias") })
            {
                if (!Directory.Exists(dir)) continue;
                string[] found;
                try { found = Directory.GetFiles(dir, "*.cia"); } catch (Exception) { continue; }
                foreach (string f in found)
                {
                    if (string.Equals(Path.GetFullPath(f), Path.GetFullPath(target), StringComparison.OrdinalIgnoreCase)) continue;
                    if (!IsNectar(f)) continue;
                    try
                    {
                        File.SetAttributes(f, FileAttributes.Normal);
                        File.Delete(f);
                        said.Add("  An old copy of Nectar's CIA removed: " + f);
                    }
                    catch (Exception e) { said.Add("  Couldn't remove an old copy of Nectar's CIA (" + f + "): " + e.Message); }
                }
            }
            if (File.Exists(newCia))
            {
                Directory.CreateDirectory(Path.GetDirectoryName(target));
                File.Copy(newCia, target, true);
                said.Add("  The new Nectar.cia put in " + target);
            }
            return said;
        }
    }
}
