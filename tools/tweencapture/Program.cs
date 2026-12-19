// tweencapture: the easing values of the installed game's HOTween.dll.
//
//   dotnet run -c Release --project tools/tweencapture -- <out.csv> [managed_dir]
//
// Calls HOTween's static easing functions (Holoville.HOTween.Core.Easing.*,
// pure math) at 101 points of a 1 s tween with HOTween's default overshoot
// (1.70158) and period (0), plus one custom overshoot/period, and writes
// "ease,time,overshoot,period,value" rows in Nectar's Ease order.

using System.Globalization;
using System.Reflection;
using System.Text;

static class Program {
    static int Main(string[] args) {
        if (args.Length < 1) {
            Console.Error.WriteLine("usage: tweencapture <out.csv> [managed_dir]");
            return 2;
        }
        string managed = args.Length > 1 ? args[1] : @"C:\GOG Games\HuniePop\HuniePop_Data\Managed";
        AppDomain.CurrentDomain.AssemblyResolve += (s, e) => {
            var p = Path.Combine(managed, new AssemblyName(e.Name).Name + ".dll");
            return File.Exists(p) ? Assembly.LoadFrom(p) : null;
        };
        var hot = Assembly.LoadFrom(Path.Combine(managed, "HOTween.dll"));

        // Nectar's Ease order = HOTween's EaseType order.
        var curves = new List<(string cls, string method)> { ("Linear", "EaseNone") };
        foreach (var cls in new[] { "Sine", "Quad", "Cubic", "Quart", "Quint", "Expo", "Circ", "Elastic", "Back", "Bounce" }) {
            curves.Add((cls, "EaseIn"));
            curves.Add((cls, "EaseOut"));
            curves.Add((cls, "EaseInOut"));
        }

        var inv = CultureInfo.InvariantCulture;
        var sb = new StringBuilder("ease,time,overshoot,period,value\n");
        var shapes = new[] { (1.70158f, 0f), (2.5f, 0.4f) };
        for (int e = 0; e < curves.Count; e++) {
            var type = hot.GetType("Holoville.HOTween.Core.Easing." + curves[e].cls, throwOnError: true);
            var m = type.GetMethod(curves[e].method, new[] { typeof(float), typeof(float), typeof(float), typeof(float), typeof(float), typeof(float) });
            if (m == null) {
                Console.Error.WriteLine($"no {curves[e].cls}.{curves[e].method}");
                return 1;
            }
            foreach (var (overshoot, period) in shapes) {
                for (int i = 0; i <= 100; i++) {
                    float t = i / 100f;
                    float v = (float)m.Invoke(null, new object[] { t, 0f, 1f, 1f, overshoot, period });
                    sb.Append(e).Append(',').Append(t.ToString("R", inv)).Append(',')
                      .Append(overshoot.ToString("R", inv)).Append(',').Append(period.ToString("R", inv)).Append(',')
                      .Append(v.ToString("R", inv)).Append('\n');
                }
            }
        }
        File.WriteAllText(args[0], sb.ToString());
        Console.WriteLine($"{curves.Count} curves -> {args[0]}");
        return 0;
    }
}
