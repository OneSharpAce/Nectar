// unityschema: the field table for the game's MonoBehaviour/ScriptableObject
// data.
//
//   dotnet run -c Release --project tools/unityschema -- <out_header> [managed_dir] [version]
//
// version: the game build the table is for, as a C++ namespace inside
// unity_schema (e.g. january23 for converter/.../unity_schema_january23.h);
// none for the current build (1.2.0, unity_schema.h).
//
// The packed Unity 4.2 files have no type trees, so a script's data is its
// serialized fields back to back, in the order Unity's serializer writes
// them. This tool reproduces that list from the installed assemblies:
//  - fields of the base classes first (from the first class below
//    MonoBehaviour / ScriptableObject), then the class's own, in
//    declaration order;
//  - a field is written if it is an instance field, not const or readonly,
//    not [NonSerialized], and public or [SerializeField];
//  - its type must be serializable: primitives, string, enums (int32),
//    UnityEngine.Object references (PPtr), Unity's built-in structs,
//    [Serializable] non-generic classes from the game's assemblies
//    (Unity 4.2 doesn't serialize custom structs), or T[] / List<T> of those.
// Only type and field names and kinds are written (no game code).

using System.Reflection;
using System.Text;

// Resolves references by simple name from the game's Managed folder. Unity's
// own mscorlib doesn't carry the exact version/key the assemblies reference,
// which the stock PathAssemblyResolver insists on.
sealed class NameResolver : MetadataAssemblyResolver {
    readonly string _dir;
    public NameResolver(string dir) => _dir = dir;
    public override Assembly Resolve(MetadataLoadContext context, AssemblyName name) {
        string path = Path.Combine(_dir, name.Name + ".dll");
        return File.Exists(path) ? context.LoadFromAssemblyPath(path) : null;
    }
}

static class Program {
    static readonly string[] ScriptAssemblies = {
        "Assembly-CSharp-firstpass", "Assembly-UnityScript-firstpass", "Assembly-CSharp",
    };

    static readonly Dictionary<string, string> BuiltinKinds = new() {
        ["System.Boolean"] = "Bool", ["System.SByte"] = "Int8", ["System.Byte"] = "UInt8",
        ["System.Char"] = "Char", ["System.Int16"] = "Int16", ["System.UInt16"] = "UInt16",
        ["System.Int32"] = "Int32", ["System.UInt32"] = "UInt32", ["System.Int64"] = "Int64",
        ["System.UInt64"] = "UInt64", ["System.Single"] = "Float", ["System.Double"] = "Double",
        ["System.String"] = "String",
        ["UnityEngine.Vector2"] = "Vector2", ["UnityEngine.Vector3"] = "Vector3",
        ["UnityEngine.Vector4"] = "Vector4", ["UnityEngine.Quaternion"] = "Quaternion",
        ["UnityEngine.Rect"] = "Rect", ["UnityEngine.Color"] = "Color",
        ["UnityEngine.Color32"] = "Color32", ["UnityEngine.Matrix4x4"] = "Matrix4x4",
        ["UnityEngine.LayerMask"] = "LayerMask", ["UnityEngine.Bounds"] = "Bounds",
        ["UnityEngine.AnimationCurve"] = "AnimationCurve", ["UnityEngine.Gradient"] = "Gradient",
        ["UnityEngine.RectOffset"] = "RectOffset", ["UnityEngine.GUIStyle"] = "GUIStyle",
    };

    static readonly HashSet<string> StopBases = new() {
        "UnityEngine.MonoBehaviour", "UnityEngine.ScriptableObject", "UnityEngine.Behaviour",
        "UnityEngine.Component", "UnityEngine.Object", "System.Object",
    };

    record FieldRow(string Name, string Kind, bool Array, int Nested);
    record TypeRow(string Assembly, string Name, bool Script) {
        public int First;
        public int Count;
    }

    static readonly List<TypeRow> Types = new();
    static readonly List<FieldRow> Fields = new();
    static readonly Dictionary<Type, int> Index = new();
    static HashSet<Assembly> GameAssemblies;

    static int Main(string[] args) {
        if (args.Length < 1) {
            Console.Error.WriteLine("usage: unityschema <out_header> [managed_dir] [version]");
            return 2;
        }
        string managed = args.Length > 1 ? args[1] : @"C:\GOG Games\HuniePop\HuniePop_Data\Managed";
        using var mlc = new MetadataLoadContext(new NameResolver(managed), "mscorlib");

        var assemblies = ScriptAssemblies
            .Select(n => Path.Combine(managed, n + ".dll"))
            .Where(File.Exists)
            .Select(mlc.LoadFromAssemblyPath)
            .ToList();
        GameAssemblies = assemblies.ToHashSet();

        foreach (var asm in assemblies) {
            foreach (var t in asm.GetTypes().OrderBy(t => t.FullName, StringComparer.Ordinal)) {
                if (t.IsAbstract || t.IsGenericTypeDefinition || !IsScript(t)) continue;
                Register(t, script: true);
            }
        }

        string version = args.Length > 2 ? args[2] : null;
        File.WriteAllText(args[0], Emit(managed, version), new UTF8Encoding(false));
        Console.WriteLine($"{Types.Count} types ({Types.Count(t => t.Script)} scripts), {Fields.Count} fields -> {args[0]}");
        return 0;
    }

    static bool DerivesFrom(Type t, string fullName) {
        for (var b = t; b != null; b = b.BaseType) {
            if (b.FullName == fullName) return true;
        }
        return false;
    }

    static bool IsScript(Type t) =>
        t.IsClass && (DerivesFrom(t, "UnityEngine.MonoBehaviour") || DerivesFrom(t, "UnityEngine.ScriptableObject"));

    static bool IsUnityObject(Type t) => DerivesFrom(t, "UnityEngine.Object");

    static bool IsList(Type t) =>
        t.IsGenericType && t.GetGenericTypeDefinition().FullName == "System.Collections.Generic.List`1";

    // The kind a single (non-array) value of type t is written as, or null.
    static string KindOf(Type t, out Type nested) {
        nested = null;
        if (t.IsEnum) return "Int32";
        if (t.FullName != null && BuiltinKinds.TryGetValue(t.FullName, out var k)) return k;
        if (IsUnityObject(t)) return "PPtr";
        if (t.IsClass && !t.IsAbstract && !t.IsGenericType && t.IsSerializable &&
            GameAssemblies.Contains(t.Assembly)) {
            nested = t;
            return "Class";
        }
        return null;
    }

    static string FieldKind(Type ft, out bool array, out Type nested) {
        array = false;
        nested = null;
        Type element = null;
        if (ft.IsArray && ft.GetArrayRank() == 1) element = ft.GetElementType();
        else if (IsList(ft)) element = ft.GetGenericArguments()[0];
        if (element != null) {
            if (element.IsArray || IsList(element)) return null;
            array = true;
            return KindOf(element, out nested);
        }
        return KindOf(ft, out nested);
    }

    static bool HasAttribute(MemberInfo m, string fullName) =>
        m.CustomAttributes.Any(a => a.AttributeType.FullName == fullName);

    static IEnumerable<FieldInfo> SerializedFields(Type t) {
        var chain = new List<Type>();
        for (var b = t; b != null && !StopBases.Contains(b.FullName); b = b.BaseType) chain.Insert(0, b);
        const BindingFlags flags = BindingFlags.DeclaredOnly | BindingFlags.Instance |
                                   BindingFlags.Public | BindingFlags.NonPublic;
        foreach (var c in chain) {
            foreach (var f in c.GetFields(flags)) {
                if (f.IsLiteral || f.IsInitOnly || f.IsNotSerialized) continue;
                if (!f.IsPublic && !HasAttribute(f, "UnityEngine.SerializeField")) continue;
                yield return f;
            }
        }
    }

    static int Register(Type t, bool script) {
        if (Index.TryGetValue(t, out int existing)) return existing;
        var row = new TypeRow(t.Assembly.GetName().Name, t.FullName, script);
        int index = Types.Count;
        Index[t] = index;
        Types.Add(row);

        var rows = new List<FieldRow>();
        foreach (var f in SerializedFields(t)) {
            string kind = FieldKind(f.FieldType, out bool array, out Type nested);
            if (kind == null) continue;
            int nestedIndex = nested != null ? Register(nested, script: false) : -1;
            rows.Add(new FieldRow(f.Name, kind, array, nestedIndex));
        }
        // Nested types registered above have appended their own fields first,
        // so this type's fields stay contiguous.
        row.First = Fields.Count;
        row.Count = rows.Count;
        Fields.AddRange(rows);
        return index;
    }

    static string Emit(string managed, string version) {
        string ns = "nectar::converter::unity_schema" + (version != null ? "::" + version : "");
        var sb = new StringBuilder();
        sb.AppendLine("#pragma once");
        sb.AppendLine("// Generated by tools/unityschema from the installed game's Managed/*.dll");
        sb.AppendLine("// (names and kinds only). Do not edit; rerun the tool instead:");
        sb.AppendLine("//   dotnet run -c Release --project tools/unityschema -- <this file>" + (version != null ? " <its Managed folder> " + version : ""));
        sb.AppendLine();
        sb.AppendLine("#include \"nectar/converter/unity_schema_types.h\"");
        sb.AppendLine();
        sb.AppendLine("namespace " + ns + " {");
        sb.AppendLine();
        sb.AppendLine("inline constexpr Field kFields[] = {");
        for (int i = 0; i < Fields.Count; i++) {
            var f = Fields[i];
            sb.AppendLine($"    {{\"{f.Name}\", Kind::{f.Kind}, {(f.Array ? "true" : "false")}, {f.Nested}}}, // {i}");
        }
        sb.AppendLine("};");
        sb.AppendLine();
        sb.AppendLine("inline constexpr Type kTypes[] = {");
        for (int i = 0; i < Types.Count; i++) {
            var t = Types[i];
            sb.AppendLine($"    {{\"{t.Assembly}\", \"{t.Name}\", {t.First}, {t.Count}, {(t.Script ? "true" : "false")}}}, // {i}");
        }
        sb.AppendLine("};");
        sb.AppendLine();
        sb.AppendLine("} // namespace " + ns);
        return sb.ToString();
    }
}
