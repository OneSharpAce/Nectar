#include "nectar/converter/texture_mod.h"

#include "nectar/converter/byte_reader.h"

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <sstream>

namespace nectar::converter {
namespace {

std::uint32_t crc32_of(const std::uint8_t* data, std::size_t n) {
    static std::uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = true;
    }
    std::uint32_t c = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

// The rest of a line after `ls`'s position, one "quoted" or bare word.
std::string word(std::istringstream& ls) {
    ls >> std::ws;
    std::string out;
    if (ls.peek() == '"') {
        ls.get();
        std::getline(ls, out, '"');
    } else {
        ls >> out;
    }
    return out;
}

bool crc_value(const std::string& token, std::uint32_t* out) {
    if (token.rfind("crc32=", 0) != 0) return false;
    char* end = nullptr;
    *out = static_cast<std::uint32_t>(std::strtoul(token.c_str() + 6, &end, 16));
    return end && *end == 0 && token.size() > 6;
}

} // namespace

bool parse_atlas_table(const std::string& text, AtlasTable* out, std::string* error) {
    std::istringstream in(text);
    int line_no = 0;
    for (std::string line; std::getline(in, line);) {
        ++line_no;
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ls(line);
        std::string kind;
        ls >> kind;
        auto bad = [&] {
            if (error) *error = "girl_atlases.txt line " + std::to_string(line_no) + ": can't read it";
            return false;
        };
        if (kind == "atlas") {
            // atlas <girl> <file>:<path id> crc32=<hex> [crc32=<hex>...]
            // (the first the current build's, then other builds' where theirs differs)
            AtlasTable::Atlas a;
            std::string ref, crc;
            ls >> a.girl >> ref >> crc;
            const std::size_t colon = ref.rfind(':');
            if (colon == std::string::npos || !crc_value(crc, &a.original)) return bad();
            for (std::string more; ls >> more;) {
                if (more[0] == '#') break;
                std::uint32_t v = 0;
                if (!crc_value(more, &v)) return bad();
                a.also.push_back(v);
            }
            a.file = ref.substr(0, colon);
            a.path_id = static_cast<std::int32_t>(std::strtol(ref.c_str() + colon + 1, nullptr, 10));
            out->atlases.push_back(a);
        } else if (kind == "mod") {
            // mod <id> "<name>" "<author>"
            AtlasTable::Mod m;
            ls >> m.id;
            m.name = word(ls);
            m.author = word(ls);
            if (m.id.empty() || m.name.empty()) return bad();
            out->mods.push_back(m);
        } else if (kind == "sprite-place") {
            // sprite-place <collection> <sprite> <x>,<y> <x>,<y> (1.2.0, January 23)
            AtlasTable::SpritePlace sp;
            std::string a, b;
            ls >> sp.collection >> sp.sprite >> a >> b;
            if (std::sscanf(a.c_str(), "%f,%f", &sp.x[0], &sp.y[0]) != 2 || std::sscanf(b.c_str(), "%f,%f", &sp.x[1], &sp.y[1]) != 2) {
                return bad();
            }
            out->places.push_back(sp);
        } else if (kind == "mod-atlas") {
            // mod-atlas <id> <girl> crc32=<hex>
            std::string id, girl, crc;
            ls >> id >> girl >> crc;
            std::uint32_t v = 0;
            if (!crc_value(crc, &v)) return bad();
            for (AtlasTable::Mod& m : out->mods) {
                if (m.id == id) m.crcs[girl] = v;
            }
        }
    }
    return true;
}

bool AtlasTable::Atlas::own(std::uint32_t crc) const {
    return crc == original || std::find(also.begin(), also.end(), crc) != also.end();
}

std::uint32_t atlas_crc(const AssetSet& set, const std::string& file, std::int32_t path_id) {
    const UnityRef r = set.ref(set.find_file(file), path_id);
    std::vector<std::uint8_t> bytes;
    if (!r.valid() || !set.read(r, &bytes)) return 0;
    ByteReader br(bytes.data(), bytes.size());
    Texture2D t;
    if (!read_texture2d(br, &t)) return 0;
    const std::size_t px = static_cast<std::size_t>(t.width) * static_cast<std::size_t>(t.height) * 4;
    if (bytes.size() < px) return 0;
    return crc32_of(bytes.data() + bytes.size() - px, px);
}

ModFound find_texture_mod(const AtlasTable& table, const AssetSet& installed, const AssetSet* backup) {
    ModFound found;
    found.places = table.places;
    std::map<std::string, std::uint32_t> crcs;
    for (const AtlasTable::Atlas& a : table.atlases) {
        const std::uint32_t c = atlas_crc(installed, a.file, a.path_id);
        crcs[a.girl] = c;
        if (!a.own(c)) found.changed.push_back(a.girl);
    }
    if (found.changed.empty()) {
        if (backup) found.notes.push_back("resources.assets is the game's own: resources.assets.bak isn't used");
        return found;
    }
    // A known mod when every changed atlas is that mod's.
    found.id = "texture_mod";
    found.name = "Texture mod";
    for (const AtlasTable::Mod& m : table.mods) {
        bool all = true;
        for (const std::string& girl : found.changed) {
            const auto it = m.crcs.find(girl);
            all = all && it != m.crcs.end() && it->second == crcs[girl];
        }
        if (all) {
            found.id = m.id;
            found.name = m.name;
            found.author = m.author;
            break;
        }
    }
    if (found.id == "texture_mod") {
        found.notes.push_back("the girls' atlases aren't the game's own (a mod we don't know, or another version of the game)");
    }
    // The game's own art from the backup, if it is the game's own.
    bool backup_original = backup != nullptr;
    if (backup) {
        for (const AtlasTable::Atlas& a : table.atlases) {
            backup_original = backup_original && a.own(atlas_crc(*backup, a.file, a.path_id));
        }
        if (!backup_original) found.notes.push_back("resources.assets.bak isn't the game's own resources.assets: not used");
    }
    found.state = backup_original ? ModFound::State::Both : ModFound::State::Only;
    if (!backup) {
        found.notes.push_back("no resources.assets.bak: the mod's art is converted as the only art (save the original "
                              "resources.assets as resources.assets.bak to have both)");
    }
    return found;
}

} // namespace nectar::converter
