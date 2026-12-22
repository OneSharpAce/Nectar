#include "nectar/converter/unity_scene.h"

#include <cstring>

namespace nectar::converter {

ScriptRead read_mono_behaviour(const AssetSet& set, const UnityRef& ref, const std::vector<std::uint8_t>& bytes) {
    ScriptRead out;
    ByteReader r(bytes.data(), bytes.size());
    if (!read_mono_behaviour_header(r, &out.header)) {
        out.error = "header";
        return out;
    }
    if (out.header.script.null()) {
        // A component whose script was missing from the build: header only.
        out.script = "(missing script)";
        out.left = r.remaining();
        out.exact = r.at_end();
        return out;
    }
    UnityRef script_ref = set.resolve(ref.file, out.header.script);
    std::vector<std::uint8_t> script_bytes;
    MonoScript script;
    if (!set.read(script_ref, &script_bytes)) {
        out.error = "script reference doesn't resolve";
        return out;
    }
    ByteReader sr(script_bytes.data(), script_bytes.size());
    if (!read_mono_script(sr, &script)) {
        out.error = "MonoScript doesn't parse";
        return out;
    }
    out.script = script.full_name();
    std::string assembly = script.assembly_name;
    if (assembly.size() > 4 && assembly.compare(assembly.size() - 4, 4, ".dll") == 0) {
        assembly.resize(assembly.size() - 4);
    }
    out.schema = find_schema_type(out.script, assembly);
    if (out.schema < 0) {
        out.error = "no schema for " + out.script + " (" + assembly + ")";
        return out;
    }
    if (!read_script_fields(r, out.schema, &out.fields, &out.error)) return out;
    out.left = r.remaining();
    out.exact = r.at_end();
    return out;
}

ScriptRead read_mono_behaviour(const AssetSet& set, const UnityRef& ref) {
    std::vector<std::uint8_t> bytes;
    if (!set.read(ref, &bytes)) {
        ScriptRead out;
        out.error = "can't read the object";
        return out;
    }
    return read_mono_behaviour(set, ref, bytes);
}

GameBuild detect_game_build(const AssetSet& set) {
    // The build whose fields read the game's build-settings object (in
    // mainData) exactly, to its last byte: each build's has its own fields (the
    // January 23 build's lacks steamBuild and buildVersion), so this
    // tells them apart by the game's own data wherever it came from.
    const GameBuild was = game_build();
    const int main = set.find_file("mainData");
    if (main >= 0) {
        for (int b = 0; b < kGameBuildCount; ++b) {
            set_game_build(static_cast<GameBuild>(b));
            for (const UnityObject& o : set.file(main).objects()) {
                if (o.class_id != unity_class::kMonoBehaviour) continue;
                ScriptRead s = read_mono_behaviour(set, {main, &o});
                if (s.script != "GameManagerHook") continue;
                if (s.exact && s.error.empty()) {
                    set_game_build(was);
                    return static_cast<GameBuild>(b);
                }
                break;
            }
        }
    }
    set_game_build(was);
    return GameBuild::Current;
}

const PrefabComponent* PrefabNode::script(const char* name) const {
    for (const PrefabComponent& c : components) {
        if (c.script == name) return &c;
    }
    return nullptr;
}

namespace {

bool walk(const AssetSet& set, const UnityRef& go_ref, int parent, const std::string& parent_path,
          std::vector<PrefabNode>* out, std::string* error) {
    std::vector<std::uint8_t> bytes;
    GameObject go;
    if (!set.read(go_ref, &bytes)) return (*error = "can't read a GameObject"), false;
    ByteReader r(bytes.data(), bytes.size());
    if (!read_game_object(r, &go)) return (*error = "GameObject doesn't parse"), false;

    PrefabNode node;
    node.name = go.name;
    node.path = parent_path.empty() ? go.name : parent_path + "/" + go.name;
    node.parent = parent;
    node.active = go.active;

    Transform transform;
    bool has_transform = false;
    for (const auto& c : go.components) {
        UnityRef cref = set.resolve(go_ref.file, c.second);
        if (!cref.valid()) continue;
        if (c.first == unity_class::kTransform) {
            std::vector<std::uint8_t> tb;
            if (!set.read(cref, &tb)) continue;
            ByteReader tr(tb.data(), tb.size());
            has_transform = read_transform(tr, &transform);
            continue;
        }
        PrefabComponent pc;
        pc.class_id = c.first;
        pc.file = cref.file;
        if (c.first == 65) {
            // BoxCollider (Unity 4.2): m_GameObject, m_Material (PPtrs, 8
            // bytes each), m_IsTrigger, m_Enabled (bytes, aligned to 4),
            // m_Size, m_Center (3 floats each): 44 bytes.
            std::vector<std::uint8_t> bb;
            if (set.read(cref, &bb) && bb.size() == 44) {
                std::memcpy(pc.box_size, &bb[20], 12);
                std::memcpy(pc.box_center, &bb[32], 12);
                pc.has_box = true;
            }
        }
        if (c.first == unity_class::kMonoBehaviour) {
            ScriptRead s = read_mono_behaviour(set, cref);
            if (!s.error.empty()) {
                *error = node.path + ": " + s.error;
                return false;
            }
            pc.script = s.script;
            pc.fields = std::move(s.fields);
        }
        node.components.push_back(std::move(pc));
    }
    if (!has_transform) return (*error = node.path + ": no Transform"), false;
    for (int i = 0; i < 3; ++i) node.position[i] = transform.position[i];
    for (int i = 0; i < 4; ++i) node.rotation[i] = transform.rotation[i];
    for (int i = 0; i < 3; ++i) node.scale[i] = transform.scale[i];

    const int index = static_cast<int>(out->size());
    const std::string path = node.path;
    out->push_back(std::move(node));
    for (const PPtr& child : transform.children) {
        UnityRef tref = set.resolve(go_ref.file, child);
        std::vector<std::uint8_t> tb;
        Transform ct;
        if (!set.read(tref, &tb)) return (*error = path + ": child transform missing"), false;
        ByteReader tr(tb.data(), tb.size());
        if (!read_transform(tr, &ct)) return (*error = path + ": child transform doesn't parse"), false;
        if (!walk(set, set.resolve(tref.file, ct.game_object), index, path, out, error)) return false;
    }
    return true;
}

} // namespace

bool load_prefab(const AssetSet& set, const UnityRef& root, std::vector<PrefabNode>* out, std::string* error) {
    out->clear();
    if (!root.valid() || root.object->class_id != unity_class::kGameObject) {
        *error = "not a GameObject";
        return false;
    }
    return walk(set, root, -1, "", out, error);
}

} // namespace nectar::converter
