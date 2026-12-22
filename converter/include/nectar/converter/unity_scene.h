#pragma once
// Reads MonoBehaviours with their script fields, and whole prefabs (a
// GameObject tree with transforms and components), from an AssetSet.

#include "nectar/converter/unity_assets.h"
#include "nectar/converter/unity_script.h"

#include <string>
#include <vector>

namespace nectar::converter {

// A MonoBehaviour: header, its script's class name and fields. `exact` is
// whether the fields used up the object exactly.
struct ScriptRead {
    MonoBehaviourHeader header;
    std::string script; // full class name; "(missing script)" for a null script
    int schema = -1;
    ScriptValue fields;
    bool exact = false;
    std::size_t left = 0;
    std::string error;
};
ScriptRead read_mono_behaviour(const AssetSet& set, const UnityRef& ref, const std::vector<std::uint8_t>& bytes);
ScriptRead read_mono_behaviour(const AssetSet& set, const UnityRef& ref);

// The game build the files are from (unity_script.h's GameBuild), by which
// build's fields read its build-settings object exactly; Current if none does.
// Doesn't change the build in use: set_game_build(detect_game_build(set)).
GameBuild detect_game_build(const AssetSet& set);

struct PrefabComponent {
    int class_id = 0;
    std::string script;     // MonoBehaviours only
    ScriptValue fields;     // MonoBehaviours only
    int file = -1;          // the file the component is in (for its references)
    UnityRef collection;    // sprites added by a layout: their collection, directly
    UnityRef font;          // text added by a layout: its tk2dFontData, directly
    // A BoxCollider (class 65; a button's click burst spreads over it):
    // its size and center, local units.
    bool has_box = false;
    float box_size[3] = {}, box_center[3] = {};
};

struct PrefabNode {
    std::string name, path; // path: names from the root, joined with '/'
    int parent = -1;
    bool active = true;
    float position[3] = {}; // Unity local, y up
    float rotation[4] = {0, 0, 0, 1};
    float scale[3] = {1, 1, 1};
    std::vector<PrefabComponent> components;

    const PrefabComponent* script(const char* name) const;
};

// Depth-first, parents before children, children in transform order.
bool load_prefab(const AssetSet& set, const UnityRef& root_game_object, std::vector<PrefabNode>* out,
                 std::string* error);

} // namespace nectar::converter
