// Sound in Azahar: Nectar's ndspInit needs sdmc:/3ds/dspfirm.cdc,
// and Azahar has no Home Menu for the game to make it from. Azahar's HLE
// audio ignores the file's contents, so a placeholder does there; the setup
// writes one only when there's no file (a real dump is never touched), and
// sets Azahar's audio to HLE ([Audio] audio_emulation=0 in qt-config.ini).
// On a real 3DS the game replaces a placeholder with the real firmware
// (platform/backends/3ds/dsp_dump.cpp: no "DSP1" at 0x100).

using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace NectarSetup
{
    static class AzaharSound
    {
        // The real firmware: a 0x100-byte signature, then "DSP1".
        public static bool IsRealFirm(string path)
        {
            try
            {
                using (var f = File.OpenRead(path))
                {
                    if (f.Length < 0x108) return false;
                    var b = new byte[4];
                    f.Seek(0x100, SeekOrigin.Begin);
                    return f.Read(b, 0, 4) == 4 && b[0] == 'D' && b[1] == 'S' && b[2] == 'P' && b[3] == '1';
                }
            }
            catch (Exception) { return false; }
        }

        // 1 KB: a line saying what it is, then zeros (no "DSP1" at 0x100).
        public static byte[] Placeholder()
        {
            var b = new byte[1024];
            byte[] text = Encoding.ASCII.GetBytes(
                "Nectar placeholder for Azahar's HLE audio, which ignores this file. " +
                "Not the 3DS's DSP firmware: on a real 3DS, Nectar replaces it with the real one.\n");
            Array.Copy(text, b, Math.Min(text.Length, 0x100));
            return b;
        }

        // [Audio] audio_emulation: 0 HLE (Azahar's default), 1 LLE, 2 LLE multi-core.
        public static bool IsHle(string[] lines)
        {
            string section = "", value = null;
            bool byDefault = true;
            foreach (string line in lines)
            {
                string t = line.Trim();
                if (t.StartsWith("[") && t.EndsWith("]")) { section = t; continue; }
                if (section != "[Audio]") continue;
                if (t.StartsWith(@"audio_emulation\default=")) byDefault = t.Substring(24).Trim() == "true";
                else if (t.StartsWith("audio_emulation=")) value = t.Substring(16).Trim();
            }
            return byDefault || value == null || value == "0";
        }

        // The same lines with audio_emulation=0 (not by default) in [Audio].
        public static string[] SetHle(string[] lines)
        {
            var output = new List<string>();
            string section = "";
            bool inAudio = false, done = false;
            foreach (string line in lines)
            {
                string t = line.Trim();
                if (t.StartsWith("[") && t.EndsWith("]"))
                {
                    if (inAudio && !done) { output.Add(@"audio_emulation\default=false"); output.Add("audio_emulation=0"); done = true; }
                    section = t;
                    inAudio = section == "[Audio]";
                    output.Add(line);
                    continue;
                }
                if (inAudio && t.StartsWith(@"audio_emulation\default="))
                {
                    if (!done) { output.Add(@"audio_emulation\default=false"); output.Add("audio_emulation=0"); done = true; }
                    continue;
                }
                if (inAudio && t.StartsWith("audio_emulation=")) continue;
                output.Add(line);
            }
            if (!done)
            {
                if (!inAudio) output.Add("[Audio]");
                output.Add(@"audio_emulation\default=false");
                output.Add("audio_emulation=0");
            }
            return output.ToArray();
        }
    }
}
