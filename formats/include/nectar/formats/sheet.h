#pragma once
// Sprite sheet files: kind "SHT ".

#include "nectar/formats/container.h"

namespace nectar::formats {

constexpr std::uint16_t kSheetVersion = 1;

constexpr std::uint32_t kSectionSheetInfo = fourcc("SHTI");
constexpr std::uint32_t kSectionPages = fourcc("PAGE");
constexpr std::uint32_t kSectionSprites = fourcc("SPRT");
constexpr std::uint32_t kSectionQuads = fourcc("QUAD");
constexpr std::uint32_t kSectionNames = fourcc("NAME");
constexpr std::uint32_t kSectionPixels = fourcc("PXL ");

enum class PageFormat : std::uint8_t { RGBA8 = 0, ETC1 = 1, ETC1A4 = 2 };

// The screen and console class a sheet's textures are made for. Old and New
// sheets that come out identical are written once as TopAny / BottomAny.
enum class Variant : std::uint8_t {
    Top800Old = 0,
    Top800New = 1,
    Top400 = 2,
    BottomOld = 3,
    BottomNew = 4,
    Top800Any = 5,
    BottomAny = 6,
};

struct SheetInfo {
    std::uint32_t name_str;
    std::uint16_t sprite_count;
    std::uint16_t page_count;
    std::uint16_t quad_count;
    std::uint8_t variant;
    std::uint8_t reserved;
};
static_assert(sizeof(SheetInfo) == 12, "SheetInfo layout");

struct PageInfo {
    std::uint16_t width, height;
    std::uint8_t format; // PageFormat
    std::uint8_t flags;  // kPagePremultiplied, kPageShared
    std::uint16_t reserved;
    std::uint32_t data_offset; // from the file start, 128-aligned (shared: the shared sheet's page)
    std::uint32_t data_size;   // (shared: 0)
};
static_assert(sizeof(PageInfo) == 16, "PageInfo layout");
constexpr std::uint8_t kPagePremultiplied = 1;
// The page's pixels are in the scene's shared sheet:
// <scene>/ui/shared.sht, its page data_offset. The UI's art
// and the fonts of the sheets a scene keeps loaded share pages, so a label's
// glyphs and the icons around it draw from one texture, in one batch.
constexpr std::uint8_t kPageShared = 2;
inline constexpr char kSharedSheetName[] = "shared";

struct SpriteInfo {
    std::uint32_t name_hash, name_str;
    std::uint16_t first_quad, quad_count;
    std::uint8_t flags; // kSpriteSolid, kSpritePresent
    std::uint8_t reserved[3];
    float bounds[4];    // x0, y0, x1, y1; game units, y down, relative to the anchor
    std::uint32_t solid_rgba; // premultiplied, bytes r, g, b, a
};
static_assert(sizeof(SpriteInfo) == 36, "SpriteInfo layout");
constexpr std::uint8_t kSpriteSolid = 1;
constexpr std::uint8_t kSpritePresent = 2;

struct Quad {
    std::uint8_t page;
    std::uint8_t flags;
    std::uint16_t reserved;
    float pos[4];        // x0, y0, x1, y1; game units, y down, relative to the anchor
    std::uint16_t uv[4]; // u0, v0, u1, v1 over the page, 0..65535, v down from the top row
};
static_assert(sizeof(Quad) == 28, "Quad layout");

struct NameEntry {
    std::uint32_t hash;
    std::uint16_t sprite;
    std::uint16_t reserved;
};
static_assert(sizeof(NameEntry) == 8, "NameEntry layout");

// Fonts are sheets whose sprites are glyphs, plus these sections:
constexpr std::uint32_t kSectionFontInfo = fourcc("FNTI");
constexpr std::uint32_t kSectionGlyphs = fourcc("GLYF");
constexpr std::uint32_t kSectionKerning = fourcc("KERN");
struct FontInfo {
    float line_height;
    float texel_size[2];  // tk2d's snapping unit for centered text (version >= 2)
    std::uint16_t version;
    std::uint16_t glyph_count; // GLYF entries = character codes 0..glyph_count-1
};
static_assert(sizeof(FontInfo) == 16, "FontInfo layout");
struct Glyph {
    std::uint16_t sprite; // kNoGlyphSprite for empty glyphs (space)
    std::uint16_t reserved;
    float advance;        // game units
};
static_assert(sizeof(Glyph) == 8, "Glyph layout");
constexpr std::uint16_t kNoGlyphSprite = 0xFFFF;
struct Kerning {
    std::uint16_t c0, c1;
    float amount;
};
static_assert(sizeof(Kerning) == 8, "Kerning layout");

const char* variant_dir(Variant v);

} // namespace nectar::formats
