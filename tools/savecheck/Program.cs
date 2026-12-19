// savecheck <HuniePop_Data/Managed> <save>...
//
// Deserializes each file with .NET's BinaryFormatter and the game's own
// classes (Assembly-CSharp.dll from your game folder), as the PC game does
// when it loads a save, then prints each slot through those classes. A file
// that loads here is one the PC game can read. Reads only.
using System;
using System.IO;
using System.Reflection;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Formatters.Binary;

class GameBinder : SerializationBinder
{
    readonly Assembly game;
    public GameBinder(Assembly game) { this.game = game; }

    // The save names Mono 2.0's mscorlib and the game's assembly: point each
    // at what's loaded (the PC's own binder does the same for the game).
    Assembly Resolve(AssemblyName name) =>
        name.Name == "Assembly-CSharp" ? game : typeof(object).Assembly;

    public override Type BindToType(string assemblyName, string typeName)
    {
        var type = Type.GetType($"{typeName}, {assemblyName}", Resolve, (asm, name, ignoreCase) =>
            (asm ?? typeof(object).Assembly).GetType(name, false, ignoreCase), true);
        return type;
    }
}

static class Program
{
    static object Field(object o, string name) =>
        o.GetType().GetField(name, BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic)?.GetValue(o);

    static int Main(string[] args)
    {
        if (args.Length < 2)
        {
            Console.Error.WriteLine("usage: savecheck <HuniePop_Data/Managed> <save>...");
            return 2;
        }
        string managed = args[0];
        AppDomain.CurrentDomain.AssemblyResolve += (_, e) =>
        {
            string path = Path.Combine(managed, new AssemblyName(e.Name).Name + ".dll");
            return File.Exists(path) ? Assembly.LoadFrom(path) : null;
        };
        Assembly game = Assembly.LoadFrom(Path.Combine(managed, "Assembly-CSharp.dll"));
        int failed = 0;
        for (int a = 1; a < args.Length; ++a)
        {
            try
            {
                using var stream = File.OpenRead(args[a]);
                var formatter = new BinaryFormatter { Binder = new GameBinder(game) };
                object data = formatter.Deserialize(stream);
                var files = (Array)Field(data, "_saveFiles");
                Console.WriteLine($"{args[a]}: loads as {data.GetType().Name}; censored {Field(data, "settingsCensored")}, " +
                                  $"music {Field(data, "settingsMusicVol")}");
                for (int i = 0; i < files.Length; ++i)
                {
                    object f = files.GetValue(i);
                    var girls = (System.Collections.ICollection)Field(f, "girls");
                    Console.WriteLine($"  slot {i + 1}: started {Field(f, "started")}, minutes {Field(f, "totalMinutesElapsed")}, " +
                                      $"money {Field(f, "money")}, girls {girls?.Count}");
                    if (!(bool)Field(f, "started")) continue;
                    // What Nectar writes too: hunie, trait levels,
                    // the texts read, the first inventory items.
                    var traits = Field(f, "traitLevels") as System.Collections.IDictionary;
                    var levels = new System.Collections.Generic.List<string>();
                    if (traits != null) foreach (System.Collections.DictionaryEntry e in traits) levels.Add($"{e.Key}:{e.Value}");
                    var texts = Field(f, "messages") as System.Collections.IList;
                    int read = 0;
                    if (texts != null) foreach (object m in texts) if ((bool)Field(m, "viewed")) ++read;
                    var inv = Field(f, "inventory") as Array;
                    var items = new System.Collections.Generic.List<string>();
                    for (int k = 0; inv != null && k < inv.Length && k < 4; ++k) items.Add($"{Field(inv.GetValue(k), "itemId")}");
                    Console.WriteLine($"    hunie {Field(f, "hunie")}, traits {string.Join(" ", levels)}, " +
                                      $"texts {read}/{texts?.Count} read, inventory {string.Join(",", items)}...");
                }
            }
            catch (Exception e)
            {
                Console.WriteLine($"{args[a]}: FAILED: {e.GetType().Name}: {e.Message}");
                ++failed;
            }
        }
        return failed == 0 ? 0 : 1;
    }
}
