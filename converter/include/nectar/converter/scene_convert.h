#pragma once
// Converts one PC prefab (a screen like the title) into a Nectar scene plus
// the sprite sheets it uses, for every variant.

#include "nectar/converter/unity_assets.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>

namespace nectar::converter {

struct SceneConvertOptions {
    std::string resource_path;    // e.g. "prefabs/ui/titlescreen", or "<file>:<path ID>"
    std::string scene_name;       // e.g. "title": scenes/<name>.scn
    std::string out_dir;          // the content folder
    std::string layout_text;      // layouts/<scene>.txt
    std::string art_classes_text; // converter/data/art_classes.txt
    std::string dump_dir;         // optional: each page as PNG + its encoded bytes
    // Prefabs the game adds at runtime, made part of this scene: each
    // {node path under the root, Resources path} puts that prefab's tree
    // under the node (the title's settings panel holds the phone's Settings
    // app, prefabs/ui/uicellapps/settingscellapp).
    std::vector<std::pair<std::string, std::string>> attach;
    // Encoded pages kept between runs (empty: none): a page whose pixels and
    // format are unchanged is read back instead of encoded again. The bytes
    // are the same either way.
    std::string cache_dir;
    // Pictures from outside the game added to its sprite collections, cut
    // and scaled like their template sprite (its size, anchor and place):
    // Audrey's 10th-anniversary photos and their thumbnail. The
    // image is cropped to the template's shape from the middle, then scaled.
    struct ExtraSprite {
        std::string collection; // e.g. PhotosAudreySpriteCollection
        std::string name;       // the new sprite, e.g. cg_photo_audrey_bonus_1
        std::string like;       // the template sprite in that collection
        std::string file;       // a JPEG or PNG
        // fit: the whole picture inside the template's box (centered, its
        // own shape kept; the rest left empty) instead of cropped to it:
        // the 2:1 anniversary cover in a photo's 4:3 place.
        bool fit = false;
        // With fit: a wider box than the template's (game units, centered on
        // it), e.g. the whole top screen for a page of its own.
        float fit_width = 0;
        // No file: a rectangle (x, y, w, h; the template's units from its
        // top-left corner, y down) cut from the template itself (layout
        // sprite crop=).
        bool cut = false;
        float rect[4] = {};
        // With cut: then stretched to slice_size as a tk2d sliced sprite
        // (layout sprite slice=): border = left, right, top, bottom as
        // fractions of the cut (rect w 0: the whole template).
        bool slice = false;
        float slice_size[2] = {};
        float border[4] = {};
        // No file: the template as the game's own files have it, in the same
        // place, even in a mod pass (whose atlases are the mod's): the game's
        // bra and panties kept under the mod's art for the bonus round's
        // reveal.
        bool original = false;
        // A file at its own size (layout file=): its pixels the
        // screen's pixels at scale 1 (that screen's view), anchored at its
        // top-left corner, not cut or scaled to the template. -1: not.
        int own_screen = -1;
        // With a file: the template's own frame drawn over the picture (the
        // light border every gallery thumbnail has), its width
        // measured from the template's edges.
        bool frame = false;
        // With cut (layout darkkey= tint= outline= extend=, see
        // formats/layout.h): applied in the order extend, darkkey, tint, outline.
        bool has_darkkey = false;
        float darkkey[2] = {};
        bool has_tint = false;
        std::uint8_t tint[6] = {};
        bool has_outline = false;
        std::uint8_t outline_color[3] = {};
        float outline_width = 0;
        bool has_extend = false;
        float extend[6] = {};
        // Nectar's own art made from the game's (derived_art.h), after
        // the others: checker=, fillshade=, phone=.
        bool has_checker = false;
        float checker[6] = {};
        bool has_fillshade = false;
        std::uint8_t fillshade[6] = {};
        bool has_phone = false;
        float phone_scale = 0;
        std::uint8_t phone_colors[6] = {};
    };
    std::vector<ExtraSprite> extra_sprites;
    // A mod pass: the player's installed
    // texture mod (`mod_set`: the game folder as it is, while the scene is
    // converted from the game's own files, resources.assets.bak) gives the
    // textures it changed; only the collections it changed are written, as
    // <scene>.<collection>+<mod_name>.sht; no scene file.
    std::string mod_name;
    const AssetSet* mod_set = nullptr;
    // Pieces the game's builds place differently ("<collection>/<sprite>" ->
    // x, y in 1.2.0, then x, y in the January 23 build; girl_atlases.txt's
    // sprite-place): a mod made on the other build has its art there.
    std::map<std::string, std::array<float, 4>> mod_sprite_places;
    // A collection pass: only this collection's sheets are
    // written, no scene file. The caller puts it in the layout in place of
    // the collection the scene was converted with (every girl in Audrey's
    // place, every location's backgrounds in the beach's), so its sprites
    // are cut and scaled the same way.
    std::string only_collection;
    // Font glyphs' unsharp amount, in place of the art's (0: the art's).
    // 2.0, twice the art's (at the art's, the fonts look soft on the console).
    float font_sharpen = 2.0f;
    // The glyphs' unsharp radius (the art's is 0.7) and a coverage contrast
    // about 1/2 (1: none), set by --font-sigma and --font-contrast.
    float font_sigma = 0.7f;
    float font_contrast = 1.0f;
    std::uint32_t budget_old = 24u << 20; // texture bytes per scene (textures.md §6)
    std::uint32_t budget_new = 48u << 20;
};

// `report` gets a readable summary (also written to <out>/report-<scene>.txt).
bool convert_scene(const AssetSet& set, const SceneConvertOptions& options, std::string* report,
                   std::string* error);

// content/manifest.bin: converter version, game file hashes, the build's
// censored-version flag.
bool write_manifest(const AssetSet& set, const std::string& out_dir, std::string* report, std::string* error);

// The game's tk2d fonts by the names layouts give them (their textures'), sorted.
std::vector<std::string> font_names(const AssetSet& set);

// Hash of the game files the content comes from (stored in every file).
std::uint32_t source_hash(const AssetSet& set);

} // namespace nectar::converter
