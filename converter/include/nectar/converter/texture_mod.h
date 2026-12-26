#pragma once
// A texture mod: Nectar ships none of a mod's art. Nectar Setup downloads
// the mod and passes its resources.assets with --mod-assets (the game's own
// stays untouched); or the player installed it over
// HuniePop_Data/resources.assets, keeping the original as resources.assets.bak. The converter tells them apart
// by checksums of the 12 girl atlases (converter/data/girl_atlases.txt:
// numbers, not art), so it can say which mod it found and convert both.

#include "nectar/converter/unity_assets.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace nectar::converter {

struct AtlasTable {
    struct Atlas {
        std::string girl;           // e.g. "aiko"
        std::string file;           // "resources.assets"
        std::int32_t path_id = 0;
        std::uint32_t original = 0; // CRC-32 of the game's stored pixels
        std::vector<std::uint32_t> also; // the same atlas in other builds of the game (January 23's Audrey)
        bool own(std::uint32_t crc) const;  // one of the game's own (any build)
    };
    struct Mod {
        std::string id;     // sheet suffix: <scene>.<collection>+<id>.sht
        std::string name;   // shown in the report and the game's settings
        std::string author; // credited only when the mod is found
        std::map<std::string, std::uint32_t> crcs; // girl -> its atlas's CRC-32
    };
    // A piece placed differently by the game's builds (sprite-place): its
    // art's x, y in each build (GameBuild order: 1.2.0, January 23).
    struct SpritePlace {
        std::string collection, sprite;
        float x[2] = {}, y[2] = {};
    };
    std::vector<Atlas> atlases;
    std::vector<Mod> mods;
    std::vector<SpritePlace> places;
};
bool parse_atlas_table(const std::string& text, AtlasTable* out, std::string* error);

// CRC-32 of a texture's stored pixels (its last width x height x 4 bytes;
// the girls' atlases are ARGB32), or 0 if it can't be read.
std::uint32_t atlas_crc(const AssetSet& set, const std::string& file, std::int32_t path_id);

struct ModFound {
    enum class State {
        None, // the game's own atlases (or ones we can't place)
        Both, // a mod installed and resources.assets.bak the game's own: both converted
        Only, // a mod installed, no backup of the original: its art is the only art
    };
    State state = State::None;
    std::string id, name, author;     // the mod (id "texture_mod" if not a known one)
    std::vector<std::string> changed; // girls whose atlas it changes
    std::vector<std::string> notes;   // for the report
    std::vector<AtlasTable::SpritePlace> places; // the table's sprite-place lines (for a mod made on the other build)
};
// `installed`: the game folder as it is. `backup`: the same with
// resources.assets.bak in place of resources.assets, or nullptr if there's
// no .bak.
ModFound find_texture_mod(const AtlasTable& table, const AssetSet& installed, const AssetSet* backup);

} // namespace nectar::converter
