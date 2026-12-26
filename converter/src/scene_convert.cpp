#include "nectar/converter/scene_convert.h"

#include "nectar/converter/container_writer.h"
#include "nectar/converter/derived_art.h"
#include "nectar/converter/image.h"
#include "nectar/converter/voice_edits.h"
#include "nectar/converter/packer.h"
#include "nectar/converter/png.h"
#include "nectar/converter/texture_encode.h"
#include "nectar/converter/unity_scene.h"
#include "nectar/formats/layout.h"
#include "nectar/formats/scene.h"
#include "nectar/formats/sheet.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include "stb_image.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <thread>
#include <set>
#include <tuple>

namespace nectar::converter {
namespace {

namespace fs = std::filesystem;
using formats::PageFormat;
using formats::Variant;

constexpr int kTop = 0, kBottom = 1;
constexpr float kScreenW[2] = {400, 320};
constexpr float kScreenH[2] = {240, 240};
constexpr int kBorder = 1;        // extruded pixels around each piece
constexpr int kMaxPage = 1024;
// Shared pages (sprites.md §7) are 1024 x 256 at most: 1 MB of RGBA8, so the
// hottest can go to VRAM (4 MB pages don't fit the ~3 MB free, and the
// UI's art sampled from FCRAM costs the GPU 3 ms).
constexpr int kSharedPageH = 256;

bool fail(std::string* error, const std::string& message) {
    if (error && error->empty()) *error = message;
    return false;
}

std::string format_name(PageFormat f) {
    switch (f) {
        case PageFormat::RGBA8: return "rgba8";
        case PageFormat::ETC1: return "etc1";
        case PageFormat::ETC1A4: return "etc1a4";
    }
    return "?";
}

// ---- Art classes ---------------------------------------------------------------

enum class ArtClass { Background, Character, Ui, Effect };

const char* class_name(ArtClass c) {
    switch (c) {
        case ArtClass::Background: return "background";
        case ArtClass::Character: return "character";
        case ArtClass::Ui: return "ui";
        case ArtClass::Effect: return "effect";
    }
    return "?";
}

struct ClassRule {
    std::string collection, sprite;
    ArtClass cls;
};

bool glob(const char* p, const char* s) {
    if (*p == 0) return *s == 0;
    if (*p == '*') return glob(p + 1, s) || (*s && glob(p, s + 1));
    return *s && *p == *s && glob(p + 1, s + 1);
}

bool parse_rules(const std::string& text, std::vector<ClassRule>* rules, std::string* error) {
    std::size_t pos = 0;
    int line = 0;
    while (pos <= text.size()) {
        std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        std::string l = text.substr(pos, eol - pos);
        pos = eol + 1;
        ++line;
        std::size_t hash = l.find('#');
        if (hash != std::string::npos) l.resize(hash);
        l.erase(std::remove(l.begin(), l.end(), '\r'), l.end());
        std::size_t a = l.find_first_not_of(" \t");
        if (a == std::string::npos) continue;
        std::size_t colon = l.find(':'), arrow = l.find("->");
        if (colon == std::string::npos || arrow == std::string::npos || colon > arrow) {
            return fail(error, "art classes line " + std::to_string(line) + ": expected 'Collection:sprite -> class'");
        }
        auto trim = [](std::string s) {
            std::size_t b = s.find_first_not_of(" \t"), e = s.find_last_not_of(" \t");
            return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
        };
        ClassRule r;
        r.collection = trim(l.substr(a, colon - a));
        r.sprite = trim(l.substr(colon + 1, arrow - colon - 1));
        std::string c = trim(l.substr(arrow + 2));
        if (c == "background") r.cls = ArtClass::Background;
        else if (c == "character") r.cls = ArtClass::Character;
        else if (c == "ui") r.cls = ArtClass::Ui;
        else if (c == "effect") r.cls = ArtClass::Effect;
        else return fail(error, "art classes line " + std::to_string(line) + ": unknown class '" + c + "'");
        rules->push_back(r);
    }
    return true;
}

// First matching rule wins; unmatched sprites are UI (and reported).
ArtClass classify(const std::vector<ClassRule>& rules, const std::string& coll, const std::string& sprite,
                  bool* matched) {
    for (const ClassRule& r : rules) {
        if (glob(r.collection.c_str(), coll.c_str()) && glob(r.sprite.c_str(), sprite.c_str())) {
            *matched = true;
            return r.cls;
        }
    }
    *matched = false;
    return ArtClass::Ui;
}

PageFormat preferred_format(ArtClass c, bool new3ds) {
    switch (c) {
        case ArtClass::Background: return PageFormat::ETC1;
        case ArtClass::Character: return new3ds ? PageFormat::RGBA8 : PageFormat::ETC1A4;
        case ArtClass::Ui: return PageFormat::RGBA8;
        case ArtClass::Effect: return PageFormat::RGBA8;
    }
    return PageFormat::RGBA8;
}

// ---- Layout ------------------------------------------------------------------

struct LayoutData : formats::LayoutSink {
    formats::LayoutView views[2];
    std::map<std::string, formats::LayoutNode> nodes; // path pointers invalid; use the key
    std::map<std::string, std::vector<std::string>> swaps; // node name -> sprites game code switches to
    void swap(const char* node, std::size_t node_len, const char* sprite, std::size_t sprite_len) override {
        swaps[std::string(node, node_len)].emplace_back(sprite, sprite_len);
    }
    std::map<std::string, std::array<std::uint8_t, 6>> font_tints; // font -> dark, light
    void font_tint(const char* font, std::size_t len, const std::uint8_t dark[3], const std::uint8_t light[3]) override {
        font_tints[std::string(font, len)] = {dark[0], dark[1], dark[2], light[0], light[1], light[2]};
    }
    void view(formats::LayoutScreen s, const formats::LayoutView& v) override {
        views[static_cast<int>(s)] = v;
    }
    // Several lines may name the same node; their keys add up, as at runtime.
    void node(const formats::LayoutNode& n) override {
        formats::LayoutNode& m = nodes[std::string(n.path, n.path_len)];
        m.path = nullptr;
        if (n.has_screen) { m.has_screen = true; m.screen = n.screen; }
        if (n.has_pos) { m.has_pos = true; m.pos[0] = n.pos[0]; m.pos[1] = n.pos[1]; }
        if (n.has_move) { m.has_move = true; m.move[0] = n.move[0]; m.move[1] = n.move[1]; }
        if (n.has_scale) { m.has_scale = true; m.scale = n.scale; m.scale_y = n.scale_y; }
        if (n.has_color) { m.has_color = true; for (int k = 0; k < 4; ++k) m.color[k] = n.color[k]; }
        if (n.hide) m.hide = true;
        if (n.drop) m.drop = true;
    }
    struct Added {
        std::string name, collection, sprite;
        float z;
        bool flip_x, flip_y, gray, inner, shared, lazy, chosen, has_crop, has_slice;
        bool has_darkkey = false, has_tint = false, has_outline = false, has_extend = false;
        float darkkey[2] = {}, outline_width = 0, extend[6] = {};
        std::uint8_t tint[6] = {}, outline_color[3] = {};
        bool has_checker = false, has_fillshade = false, has_phone = false;
        float checker[6] = {}, phone_scale = 0;
        std::uint8_t fillshade[6] = {}, phone_colors[6] = {};
        std::string parent, folder, file, group;
        float blur;
        float crop[4];
        float slice[6];
        bool has_tile = false;
        float tile[2] = {};
        formats::LayoutNode keys;
    };
    std::vector<Added> sprites;
    struct AddedText {
        std::string name, font, text, parent;
        int anchor;
        float z;
        bool missing = false; // only where the game has no such node
        formats::LayoutNode keys;
    };
    std::vector<AddedText> texts;
    void text(const formats::LayoutText& t) override {
        AddedText a;
        a.name.assign(t.node.path, t.node.path_len);
        a.font.assign(t.font, t.font_len);
        a.text.assign(t.text, t.text_len);
        a.anchor = t.anchor;
        a.z = t.z;
        a.keys = t.node;
        a.keys.path = nullptr;
        if (t.parent) a.parent.assign(t.parent, t.parent_len);
        a.missing = t.missing;
        texts.push_back(a);
    }
    void sprite(const formats::LayoutSprite& s) override {
        Added a;
        a.name.assign(s.node.path, s.node.path_len);
        a.collection.assign(s.collection, s.collection_len);
        a.sprite.assign(s.sprite, s.sprite_len);
        a.z = s.z;
        a.flip_x = s.flip_x;
        a.flip_y = s.flip_y;
        a.gray = s.gray;
        a.inner = s.inner;
        a.blur = s.blur;
        a.has_crop = s.has_crop;
        a.has_slice = s.has_slice;
        a.has_tile = s.has_tile;
        a.tile[0] = s.tile[0];
        a.tile[1] = s.tile[1];
        if (s.parent) a.parent.assign(s.parent, s.parent_len);
        if (s.file) a.file.assign(s.file, s.file_len);
        std::copy(s.crop, s.crop + 4, a.crop);
        std::copy(s.slice, s.slice + 6, a.slice);
        a.has_darkkey = s.has_darkkey;
        a.has_tint = s.has_tint;
        a.has_outline = s.has_outline;
        a.has_extend = s.has_extend;
        std::copy(s.darkkey, s.darkkey + 2, a.darkkey);
        std::copy(s.tint, s.tint + 6, a.tint);
        std::copy(s.outline_color, s.outline_color + 3, a.outline_color);
        a.outline_width = s.outline_width;
        std::copy(s.extend, s.extend + 6, a.extend);
        a.has_checker = s.has_checker;
        a.has_fillshade = s.has_fillshade;
        a.has_phone = s.has_phone;
        std::copy(s.checker, s.checker + 6, a.checker);
        std::copy(s.fillshade, s.fillshade + 6, a.fillshade);
        a.phone_scale = s.phone_scale;
        std::copy(s.phone_colors, s.phone_colors + 6, a.phone_colors);
        a.shared = s.shared;
        a.lazy = s.lazy;
        a.chosen = s.chosen;
        if (s.group) a.group.assign(s.group, s.group_len);
        if (s.folder) a.folder.assign(s.folder, s.folder_len);
        else if (s.lazy) a.folder = "lazy";
        else if (s.chosen) a.folder = "chosen";
        a.keys = s.node;
        a.keys.path = nullptr;
        sprites.push_back(a);
    }
};

// ---- Sprites -----------------------------------------------------------------

std::uint32_t rgba_from_floats(const ScriptValue* v) {
    if (!v || v->floats.size() < 4) return 0xFFFFFFFFu;
    std::uint32_t out = 0;
    for (int i = 0; i < 4; ++i) {
        float f = std::min(1.0f, std::max(0.0f, v->floats[static_cast<std::size_t>(i)]));
        out |= static_cast<std::uint32_t>(std::lround(f * 255)) << (8 * i);
    }
    return out;
}

struct Collection {
    UnityRef ref;
    int schema = -1; // its script's (tk2dSpriteCollectionData), to read a mod's copy of it
    std::string name;
    ScriptValue fields;
    std::vector<const ScriptValue*> defs;
    std::vector<Image> atlases; // decoded lazily, straight alpha
    std::vector<bool> atlas_loaded;
    std::vector<UnityRef> atlas_refs; // fonts: the texture, already resolved
    int font = -1;                    // fonts: index into the font list
    bool gray = false;                // the layout's gray copy (sprites in grays)
    bool inner = false;               // the layout's inner copy (only the enclosed light shape)
    float blur = 0;                   // the layout's blurred copy: screen px (sigma)
};

// A tk2d font, written as a sheet whose sprites are its glyphs.
struct FontData {
    std::string name; // the font texture's name, e.g. font_exo_bold_22px
    int collection = -1;
    formats::FontInfo info{};
    std::vector<formats::Glyph> glyphs; // per character code
    std::vector<formats::Kerning> kerning;
};

// A glyph's coverage pushed away from 1/2 by k (premultiplied: the colour
// follows), for --font-contrast: edges harden, the shape stays.
void coverage_contrast(Image* img, float k) {
    for (int y = 0; y < img->height; ++y) {
        for (int x = 0; x < img->width; ++x) {
            std::uint8_t* p = img->at(x, y);
            if (p[3] == 0) continue;
            const float a = p[3] / 255.0f;
            const float a2 = std::clamp(0.5f + (a - 0.5f) * k, 0.0f, 1.0f);
            const float f = a2 / a;
            for (int c = 0; c < 3; ++c) p[c] = static_cast<std::uint8_t>(std::clamp(p[c] * f + 0.5f, 0.0f, 255.0f));
            p[3] = static_cast<std::uint8_t>(a2 * 255.0f + 0.5f);
        }
    }
}

ScriptValue floats_value(std::initializer_list<float> v) {
    ScriptValue out;
    out.type = ScriptValue::Type::Floats;
    out.floats.assign(v);
    return out;
}

// ---- Cut effects (the HunieBee phone's pieces) ----------------------------
// On straight-alpha images (a cut of a template, before it's anchored).

float brightness(const std::uint8_t* p) { return 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]; }

// Only the dark parts: alpha whole at brightness lo, none at hi.
void dark_key(Image* im, float lo, float hi) {
    // Negative: a lightkey (layout.h), the brightness negated.
    const float sign = lo < 0 ? -1.0f : 1.0f;
    for (int y = 0; y < im->height; ++y) {
        for (int x = 0; x < im->width; ++x) {
            std::uint8_t* p = im->at(x, y);
            // A lightkey weighs brightness by opacity: the toss zone's can
            // (white at 56%) without its faint fill around it (white at 12%).
            const float b = sign < 0 ? -brightness(p) * p[3] / 255.0f : brightness(p);
            const float k = b <= lo ? 1.0f : b >= hi ? 0.0f : (hi - b) / (hi - lo);
            p[3] = static_cast<std::uint8_t>(std::lround(p[3] * k));
        }
    }
}

// Recoloured by brightness (of its visible pixels): darkest -> dark, lightest -> light.
void tint_by_brightness(Image* im, const std::uint8_t dark[3], const std::uint8_t light[3]) {
    float lo = 1e9f, hi = -1e9f;
    for (int y = 0; y < im->height; ++y) {
        for (int x = 0; x < im->width; ++x) {
            const std::uint8_t* p = im->at(x, y);
            if (p[3] < 128) continue;
            const float b = brightness(p);
            lo = b < lo ? b : lo;
            hi = b > hi ? b : hi;
        }
    }
    if (hi < lo) return;
    for (int y = 0; y < im->height; ++y) {
        for (int x = 0; x < im->width; ++x) {
            std::uint8_t* p = im->at(x, y);
            float t = hi > lo ? (brightness(p) - lo) / (hi - lo) : 1.0f;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            for (int c = 0; c < 3; ++c) p[c] = static_cast<std::uint8_t>(std::lround(dark[c] + (light[c] - dark[c]) * t));
        }
    }
}

// A border of `color` around its shape, `width` px (soft-edged), the image
// grown to hold it.
Image add_outline(const Image& im, const std::uint8_t color[3], float width) {
    const int pad = static_cast<int>(std::ceil(width)) + 1;
    Image out(im.width + 2 * pad, im.height + 2 * pad);
    const int r = static_cast<int>(std::ceil(width));
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            // The border's alpha: the most opaque pixel of the shape within `width`.
            float best = 0;
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    const int sx = x - pad + dx, sy = y - pad + dy;
                    if (sx < 0 || sy < 0 || sx >= im.width || sy >= im.height) continue;
                    const float d = std::sqrt(static_cast<float>(dx * dx + dy * dy));
                    const float cover = d <= width - 0.5f ? 1.0f : d >= width + 0.5f ? 0.0f : width + 0.5f - d;
                    const float a = im.at(sx, sy)[3] / 255.0f * cover;
                    best = a > best ? a : best;
                }
            }
            std::uint8_t* o = out.at(x, y);
            o[0] = color[0], o[1] = color[1], o[2] = color[2];
            o[3] = static_cast<std::uint8_t>(std::lround(best * 255));
            // The shape over it.
            const int sx = x - pad, sy = y - pad;
            if (sx >= 0 && sy >= 0 && sx < im.width && sy < im.height) {
                const std::uint8_t* s = im.at(sx, sy);
                const float sa = s[3] / 255.0f, ba = o[3] / 255.0f;
                const float oa = sa + ba * (1 - sa);
                for (int c = 0; c < 3; ++c) {
                    o[c] = static_cast<std::uint8_t>(std::lround(oa > 0 ? (s[c] * sa + o[c] * ba * (1 - sa)) / oa : 0));
                }
                o[3] = static_cast<std::uint8_t>(std::lround(oa * 255));
            }
        }
    }
    return out;
}

// Taller, its pattern carried on along the pattern's own lattice (found by
// how alike the art is to itself shifted), so a slanted checkerboard keeps
// its slant: e = height, top rows kept, border-wide sides straight down,
// x skip0..skip1 not sampled; e[5] >= 0: the sides then painted over with
// `whole` (the template, premultiplied) from that row down, columns from cx.
Image extend_pattern(const Image& im, const float e[6], const Image* whole, int cx) {
    const int H = static_cast<int>(std::lround(e[0])), top = static_cast<int>(std::lround(e[1]));
    const int border = static_cast<int>(std::lround(e[2]));
    const int s0 = static_cast<int>(std::lround(e[3])), s1 = static_cast<int>(std::lround(e[4]));
    const int W = im.width;
    auto sample_ok = [&](int x, int y) {
        return y >= top && y < im.height && x >= border && x < W - border && !(x >= s0 && x < s1);
    };
    // The lattice: a shift (dx, dy) under which the pattern matches itself.
    // Its shading is taken out first (each pixel less the mean of its 7 x 7
    // neighbourhood), or the smooth art matches itself best a pixel over;
    // shifts under 10 px are left out, and of those that match nearly as well
    // as the best (90%), the shortest is the lattice's side (the
    // case's (37, 26), the slant the top screen's checkerboard has).
    std::vector<float> hp(static_cast<std::size_t>(W) * im.height, 0.0f);
    for (int y = 0; y < im.height; ++y) {
        for (int x = 0; x < W; ++x) {
            float sum = 0;
            int n = 0;
            for (int yy = y - 3; yy <= y + 3; ++yy) {
                for (int xx = x - 3; xx <= x + 3; ++xx) {
                    if (yy < 0 || xx < 0 || yy >= im.height || xx >= W) continue;
                    sum += brightness(im.at(xx, yy)), ++n;
                }
            }
            hp[static_cast<std::size_t>(y) * W + x] = brightness(im.at(x, y)) - sum / n;
        }
    }
    // Away from the sample's edges (where the neighbourhood isn't all pattern).
    auto inner = [&](int x, int y) {
        return y >= top + 3 && y < im.height - 3 && x >= border + 3 && x < W - border - 3 && !(x >= s0 - 3 && x < s1 + 3);
    };
    struct Shift {
        double c;
        int dx, dy;
    };
    std::vector<Shift> shifts;
    double best = -2;
    for (int dy = 0; dy <= im.height - top - 8; ++dy) {
        for (int dx = -W / 3; dx <= W / 3; ++dx) {
            if (dx * dx + dy * dy < 100 || (dy == 0 && dx < 0)) continue;
            double num = 0, sa = 0, sb = 0;
            int n = 0;
            for (int y = top + 3; y + dy < im.height - 3; ++y) {
                for (int x = border + 3; x < W - border - 3; ++x) {
                    if (!inner(x, y) || !inner(x + dx, y + dy)) continue;
                    const double p = hp[static_cast<std::size_t>(y) * W + x];
                    const double q = hp[static_cast<std::size_t>(y + dy) * W + x + dx];
                    num += p * q, sa += p * p, sb += q * q, ++n;
                }
            }
            if (n < 200 || sa <= 0 || sb <= 0) continue;
            const double c = num / std::sqrt(sa * sb);
            shifts.push_back({c, dx, dy});
            best = c > best ? c : best;
        }
    }
    if (shifts.empty()) return im;
    int bdx = 0, bdy = 0, blen = 1 << 30;
    for (const Shift& t : shifts) {
        const int len = t.dx * t.dx + t.dy * t.dy;
        if (t.c >= 0.9 * best && len < blen) blen = len, bdx = t.dx, bdy = t.dy;
    }
    std::printf("  extend: lattice (%d, %d), (%d, %d)\n", bdx, bdy, -bdy, bdx);
    // The square lattice's other side, at right angles.
    const int v1x = bdx, v1y = bdy, v2x = -bdy, v2y = bdx;
    Image out(W, H > im.height ? H : im.height);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < W; ++x) {
            const std::uint8_t* src = nullptr;
            if (x < border || x >= W - border) {
                // The sides straight, from the first row below the kept ones
                // (the art's top row is half see-through: a dark line on them).
                src = im.at(x, y < top ? top : y < im.height ? y : im.height - 1);
            } else if (y < top) {
                src = im.at(x, y); // the kept rows as they are
            } else if (sample_ok(x, y)) {
                src = im.at(x, y);
            } else {
                for (int r = 1; r < 40 && !src; ++r) {
                    for (int a = -r; a <= r && !src; ++a) {
                        for (int b = -r; b <= r && !src; ++b) {
                            if ((a < 0 ? -a : a) != r && (b < 0 ? -b : b) != r) continue;
                            const int sx = x + v1x * a + v2x * b, sy = y + v1y * a + v2y * b;
                            if (sample_ok(sx, sy)) src = im.at(sx, sy);
                        }
                    }
                }
                if (!src) src = im.at(x, top);
            }
            std::copy(src, src + 4, out.at(x, y));
        }
    }
    // The sides from the template's own rows (premultiplied, over them).
    const int side_row = static_cast<int>(std::lround(e[5]));
    if (whole && e[5] >= 0) {
        for (int y = 0; y < out.height; ++y) {
            const int wy = side_row + y;
            if (wy >= whole->height) break;
            for (int x = 0; x < W; ++x) {
                if (x >= border && x < W - border) continue;
                const int wx = cx + x;
                if (wx < 0 || wx >= whole->width) continue;
                const std::uint8_t* f = whole->at(wx, wy);
                std::uint8_t* o = out.at(x, y);
                const float fa = f[3] / 255.0f, oa = o[3] / 255.0f;
                const float na = fa + oa * (1 - fa);
                for (int k = 0; k < 3; ++k) {
                    const float v = f[k] + o[k] * oa * (1 - fa); // premultiplied
                    o[k] = static_cast<std::uint8_t>(std::lround(na > 0 ? std::min(255.0f, v / na) : 0.0f));
                }
                o[3] = static_cast<std::uint8_t>(std::lround(na * 255));
            }
        }
    }
    return out;
}

// A sound definition's clip's name ("" without one).
std::string audio_clip_name(const AssetSet& set, int from_file, const ScriptValue* audio_definition) {
    const ScriptValue* clip = audio_definition ? audio_definition->field("clip") : nullptr;
    if (!clip || clip->type != ScriptValue::Type::PPtr || clip->pptr.null()) return std::string();
    std::vector<std::uint8_t> b;
    const UnityRef ref = set.resolve(from_file, clip->pptr);
    if (!ref.object || ref.object->class_id != 83 || !set.read(ref, &b) || b.size() < 4) return std::string();
    const std::uint32_t len = static_cast<std::uint32_t>(b[0] | b[1] << 8 | b[2] << 16 | static_cast<std::uint32_t>(b[3]) << 24);
    if (len > 256 || 4 + len > b.size()) return std::string();
    return std::string(reinterpret_cast<const char*>(&b[4]), len);
}

// A voice clip's length (Unity 4 AudioClip: name, format, type, 3D, hardware,
// stream mode, then the file inline; Ogg Vorbis in HuniePop): the last Ogg
// page's sample position over the stream's sample rate. Talk With Her
// types a line over its clip's length less 0.5 s, as the PC does.
bool audio_clip_seconds(const AssetSet& set, const UnityRef& ref, float* seconds, std::string* name) {
    std::vector<std::uint8_t> b;
    if (!ref.object || ref.object->class_id != 83 || !set.read(ref, &b) || b.size() < 8) return false;
    auto u32 = [&](std::size_t at) -> std::uint32_t {
        return at + 4 <= b.size() ? static_cast<std::uint32_t>(b[at] | b[at + 1] << 8 | b[at + 2] << 16 |
                                                              static_cast<std::uint32_t>(b[at + 3]) << 24)
                                  : 0;
    };
    const std::uint32_t len = u32(0);
    if (len > 256 || 4 + len > b.size()) return false;
    name->assign(reinterpret_cast<const char*>(&b[4]), len);
    // The Ogg stream: its identification header's rate, its last page's granule.
    const std::uint8_t kOgg[4] = {'O', 'g', 'g', 'S'};
    const auto first = std::search(b.begin(), b.end(), kOgg, kOgg + 4);
    if (first == b.end()) return false;
    const std::uint8_t kVorbis[7] = {1, 'v', 'o', 'r', 'b', 'i', 's'};
    const auto id = std::search(first, b.end(), kVorbis, kVorbis + 7);
    if (id == b.end()) return false;
    // After "\x01vorbis": version (4), channels (1), rate (4).
    const std::uint32_t rate = u32(static_cast<std::size_t>(id - b.begin()) + 7 + 4 + 1);
    if (rate == 0) return false;
    const std::size_t start = static_cast<std::size_t>(first - b.begin());
    std::size_t last = 0;
    for (std::size_t i = b.size() - 4; i > start; --i) {
        if (b[i] == 'O' && b[i + 1] == 'g' && b[i + 2] == 'g' && b[i + 3] == 'S') {
            last = i;
            break;
        }
    }
    if (last == 0 || last + 14 > b.size()) return false;
    const std::uint64_t granule = static_cast<std::uint64_t>(u32(last + 6)) | static_cast<std::uint64_t>(u32(last + 10)) << 32;
    *seconds = static_cast<float>(static_cast<double>(granule) / rate);
    return true;
}

// Every tk2d font in the game, by its texture's name (for layout texts).
std::map<std::string, UnityRef> find_fonts(const AssetSet& set) {
    std::map<std::string, UnityRef> out;
    for (int f = 0; f < set.file_count(); ++f) {
        for (const UnityObject& o : set.file(f).objects()) {
            if (o.class_id != unity_class::kMonoBehaviour || o.size < 1024) continue;
            ScriptRead r = read_mono_behaviour(set, {f, &o});
            if (r.script != "tk2dFontData") continue;
            const ScriptValue* mptr = r.fields.field("material");
            UnityRef mref = mptr ? set.resolve(f, mptr->pptr) : UnityRef{};
            std::vector<std::uint8_t> bytes;
            Material mat;
            if (!set.read(mref, &bytes)) continue;
            ByteReader mr(bytes.data(), bytes.size());
            if (!read_material(mr, &mat)) continue;
            UnityRef tref = set.resolve(mref.file, mat.main_texture());
            Texture2D tex;
            if (!set.read(tref, &bytes)) continue;
            ByteReader tr(bytes.data(), bytes.size());
            if (read_texture2d(tr, &tex)) out.emplace(tex.name, UnityRef{f, &o});
        }
    }
    return out;
}

// A tk2d font's name as find_fonts names it (its texture's), "" if unread.
std::string font_texture_name(const AssetSet& set, const UnityRef& font) {
    ScriptRead r = read_mono_behaviour(set, font);
    if (r.script != "tk2dFontData") return std::string();
    const ScriptValue* mptr = r.fields.field("material");
    if (!mptr) return std::string();
    UnityRef mref = set.resolve(font.file, mptr->pptr);
    std::vector<std::uint8_t> bytes;
    Material mat;
    if (!set.read(mref, &bytes)) return std::string();
    ByteReader mr(bytes.data(), bytes.size());
    if (!read_material(mr, &mat)) return std::string();
    UnityRef tref = set.resolve(mref.file, mat.main_texture());
    Texture2D tex;
    if (!set.read(tref, &bytes)) return std::string();
    ByteReader tr(bytes.data(), bytes.size());
    return read_texture2d(tr, &tex) ? tex.name : std::string();
}

// Every tk2d sprite collection in the game, by name (for layout sprites).
std::map<std::string, UnityRef> find_collections(const AssetSet& set) {
    std::map<std::string, UnityRef> out;
    for (int f = 0; f < set.file_count(); ++f) {
        for (const UnityObject& o : set.file(f).objects()) {
            if (o.class_id != unity_class::kMonoBehaviour || o.size < 1024) continue;
            ScriptRead r = read_mono_behaviour(set, {f, &o});
            if (r.script != "tk2dSpriteCollectionData") continue;
            const ScriptValue* name = r.fields.field("spriteCollectionName");
            if (name && !name->s.empty()) out.emplace(name->s, UnityRef{f, &o});
        }
    }
    return out;
}

// A sprite at 1 game unit = 1 pixel, premultiplied, from its quads.
// bounds: x0, y0, x1, y1 relative to the anchor, y down.
bool assemble(const ScriptValue& def, const Image& atlas, Image* out, float bounds[4], std::string* error) {
    const ScriptValue* pos = def.field("positions");
    const ScriptValue* uvs = def.field("uvs");
    if (!pos || !uvs || pos->items.size() != uvs->items.size() || pos->items.empty() || pos->items.size() % 4) {
        return fail(error, "sprite mesh isn't made of quads");
    }
    float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    for (const ScriptValue& p : pos->items) {
        x0 = std::min(x0, p.floats[0]);
        x1 = std::max(x1, p.floats[0]);
        y0 = std::min(y0, p.floats[1]);
        y1 = std::max(y1, p.floats[1]);
    }
    const int w = static_cast<int>(std::lround(x1 - x0)), h = static_cast<int>(std::lround(y1 - y0));
    if (w <= 0 || h <= 0) return fail(error, "empty sprite");
    *out = Image(w, h);
    bounds[0] = x0;
    bounds[1] = -y1;
    bounds[2] = x1;
    bounds[3] = -y0;
    const int aw = atlas.width, ah = atlas.height;
    for (std::size_t q = 0; q < pos->items.size(); q += 4) {
        float px[4], py[4], pu[4], pv[4];
        for (int k = 0; k < 4; ++k) {
            px[k] = pos->items[q + k].floats[0];
            py[k] = pos->items[q + k].floats[1];
            pu[k] = uvs->items[q + k].floats[0];
            pv[k] = uvs->items[q + k].floats[1];
        }
        const float qx0 = *std::min_element(px, px + 4), qx1 = *std::max_element(px, px + 4);
        const float qy0 = *std::min_element(py, py + 4), qy1 = *std::max_element(py, py + 4);
        auto corner = [&](float cx, float cy) {
            for (int k = 0; k < 4; ++k) {
                if (std::fabs(px[k] - cx) < 1e-3f && std::fabs(py[k] - cy) < 1e-3f) return k;
            }
            return -1;
        };
        const int i0 = corner(qx0, qy0), ix = corner(qx1, qy0), iy = corner(qx0, qy1);
        if (i0 < 0 || ix < 0 || iy < 0) return fail(error, "quad isn't axis-aligned");
        const double dux = (pu[ix] - pu[i0]) / (qx1 - qx0), dvx = (pv[ix] - pv[i0]) / (qx1 - qx0);
        const double duy = (pu[iy] - pu[i0]) / (qy1 - qy0), dvy = (pv[iy] - pv[i0]) / (qy1 - qy0);
        const int c0 = static_cast<int>(std::lround(qx0 - x0)), c1 = static_cast<int>(std::lround(qx1 - x0));
        const int r0 = static_cast<int>(std::lround(y1 - qy1)), r1 = static_cast<int>(std::lround(y1 - qy0));
        for (int row = r0; row < r1; ++row) {
            const double gy = y1 - row - 0.5;
            for (int col = c0; col < c1; ++col) {
                const double gx = x0 + col + 0.5;
                const double u = pu[i0] + (gx - qx0) * dux + (gy - qy0) * duy;
                const double v = pv[i0] + (gx - qx0) * dvx + (gy - qy0) * dvy;
                const int sx = std::clamp(static_cast<int>(u * aw), 0, aw - 1);
                const int sy = std::clamp(static_cast<int>((1 - v) * ah), 0, ah - 1);
                std::copy(atlas.at(sx, sy), atlas.at(sx, sy) + 4, out->at(col, row));
            }
        }
    }
    premultiply(out);
    return true;
}

// A sprite-space point (game units, y up) to its atlas pixel through the
// sprite's quads, as assemble reads them; false outside them.
bool atlas_pixel(const ScriptValue& def, double gx, double gy, int aw, int ah, int* sx, int* sy) {
    const ScriptValue* pos = def.field("positions");
    const ScriptValue* uvs = def.field("uvs");
    if (!pos || !uvs || pos->items.size() != uvs->items.size() || pos->items.size() % 4) return false;
    for (std::size_t q = 0; q < pos->items.size(); q += 4) {
        float px[4], py[4], pu[4], pv[4];
        for (int k = 0; k < 4; ++k) {
            px[k] = pos->items[q + k].floats[0];
            py[k] = pos->items[q + k].floats[1];
            pu[k] = uvs->items[q + k].floats[0];
            pv[k] = uvs->items[q + k].floats[1];
        }
        const float qx0 = *std::min_element(px, px + 4), qx1 = *std::max_element(px, px + 4);
        const float qy0 = *std::min_element(py, py + 4), qy1 = *std::max_element(py, py + 4);
        if (gx < qx0 || gx >= qx1 || gy < qy0 || gy >= qy1) continue;
        auto corner = [&](float cx, float cy) {
            for (int k = 0; k < 4; ++k) {
                if (std::fabs(px[k] - cx) < 1e-3f && std::fabs(py[k] - cy) < 1e-3f) return k;
            }
            return -1;
        };
        const int i0 = corner(qx0, qy0), ix = corner(qx1, qy0), iy = corner(qx0, qy1);
        if (i0 < 0 || ix < 0 || iy < 0) return false;
        const double u = pu[i0] + (gx - qx0) * (pu[ix] - pu[i0]) / (qx1 - qx0) + (gy - qy0) * (pu[iy] - pu[i0]) / (qy1 - qy0);
        const double v = pv[i0] + (gx - qx0) * (pv[ix] - pv[i0]) / (qx1 - qx0) + (gy - qy0) * (pv[iy] - pv[i0]) / (qy1 - qy0);
        *sx = std::clamp(static_cast<int>(u * aw), 0, aw - 1);
        *sy = std::clamp(static_cast<int>((1 - v) * ah), 0, ah - 1);
        return true;
    }
    return false;
}

// Whether two builds' layouts of a sprite are the same (its quads and where
// they sit in the atlas).
bool same_layout(const ScriptValue& a, const ScriptValue& b) {
    for (const char* f : {"positions", "uvs"}) {
        const ScriptValue* x = a.field(f);
        const ScriptValue* y = b.field(f);
        if (!x || !y || x->items.size() != y->items.size()) return false;
        for (std::size_t i = 0; i < x->items.size(); ++i) {
            if (x->items[i].floats != y->items[i].floats) return false;
        }
    }
    return true;
}

// A texture mod made for another build's packing of the same art (Zoiney's
// mod is a 1.2.0 file; the January 23 build packs Audrey differently: her
// panties taller, 6 sprites rotated). The output starts as the game's own
// atlas; each of the game's sprites on it takes the mod's pixels for the
// same sprite-space points, read through the mod's own layout (matched by
// name). Points the mod's sprite doesn't cover are left empty, as the mod's
// build has nothing there (January's taller Audrey panties: a stray red line
// 1.2.0 cropped away, which her chest would show once the bra is off).
// Returns the sprites moved.
// `shift`: per sprite name, where the mod's build has a point of this
// build's sprite (sprite units, y up): the pieces the builds place apart.
int repack_mod_atlas(const std::vector<const ScriptValue*>& game_defs, const ScriptValue& mod_defs, int atlas, const Image& mod_img,
                     Image* out, std::string* report, const std::map<std::string, std::array<float, 2>>& shift) {
    std::map<std::string, const ScriptValue*> by_name;
    for (const ScriptValue& d : mod_defs.items) {
        if (const ScriptValue* n = d.field("name")) by_name[n->s] = &d;
    }
    int moved = 0;
    for (const ScriptValue* def : game_defs) {
        const ScriptValue* mat = def->field("materialId");
        const ScriptValue* nm = def->field("name");
        if ((mat ? mat->i : 0) != atlas || !nm) continue;
        const auto it = by_name.find(nm->s);
        if (it == by_name.end()) {
            if (report) *report += "  " + nm->s + ": not in the mod (this build's own)\n";
            continue;
        }
        const ScriptValue* pos = def->field("positions");
        if (!pos || pos->items.empty() || pos->items.size() % 4) continue;
        float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
        for (const ScriptValue& p : pos->items) {
            x0 = std::min(x0, p.floats[0]);
            x1 = std::max(x1, p.floats[0]);
            y0 = std::min(y0, p.floats[1]);
            y1 = std::max(y1, p.floats[1]);
        }
        const int w = static_cast<int>(std::lround(x1 - x0)), h = static_cast<int>(std::lround(y1 - y0));
        const auto sh = shift.find(nm->s);
        const double dx = sh == shift.end() ? 0 : sh->second[0], dy = sh == shift.end() ? 0 : sh->second[1];
        int inside = 0, copied = 0;
        for (int row = 0; row < h; ++row) {
            for (int col = 0; col < w; ++col) {
                const double gx = x0 + col + 0.5, gy = y1 - row - 0.5;
                int sx = 0, sy = 0, mx = 0, my = 0;
                if (!atlas_pixel(*def, gx, gy, out->width, out->height, &sx, &sy)) continue;
                ++inside;
                if (!atlas_pixel(*it->second, gx + dx, gy + dy, mod_img.width, mod_img.height, &mx, &my)) {
                    std::fill(out->at(sx, sy), out->at(sx, sy) + 4, std::uint8_t{0});
                    continue;
                }
                std::copy(mod_img.at(mx, my), mod_img.at(mx, my) + 4, out->at(sx, sy));
                ++copied;
            }
        }
        if (report && copied < inside) {
            float mx0 = 1e30f, mx1 = -1e30f, my0 = 1e30f, my1 = -1e30f;
            if (const ScriptValue* mp = it->second->field("positions")) {
                for (const ScriptValue& q : mp->items) {
                    mx0 = std::min(mx0, q.floats[0]);
                    mx1 = std::max(mx1, q.floats[0]);
                    my0 = std::min(my0, q.floats[1]);
                    my1 = std::max(my1, q.floats[1]);
                }
            }
            char line[256];
            std::snprintf(line, sizeof line,
                          "  %s: %d of %d px from the mod, the rest left empty (this build's %g,%g .. %g,%g; the mod's %g,%g .. %g,%g, placed %+g,%+g from this one's)\n",
                          nm->s.c_str(), copied, inside, x0, y0, x1, y1, mx0, my0, mx1, my1, dx, dy);
            *report += line;
        }
        ++moved;
    }
    return moved;
}

// A tk2d sliced sprite at w x h (tk2dSlicedSprite): borders (left, right,
// top, bottom) as fractions of the sprite's size; corners copied, edges and
// middle stretched (bilinear on premultiplied pixels).
Image sliced(const Image& src, int w, int h, const float border[4]) {
    const int sw = src.width, sh = src.height;
    const int bl = static_cast<int>(std::lround(border[0] * sw)), br = static_cast<int>(std::lround(border[1] * sw));
    const int bt = static_cast<int>(std::lround(border[2] * sh)), bb = static_cast<int>(std::lround(border[3] * sh));
    // Destination column / row -> source coordinate (pixel centres).
    auto map = [](int d, int dn, int sn, int b0, int b1) -> float {
        if (d < b0) return d + 0.5f;
        if (d >= dn - b1) return sn - (dn - d) + 0.5f;
        const float dm = static_cast<float>(dn - b0 - b1), sm = static_cast<float>(sn - b0 - b1);
        return b0 + (d - b0 + 0.5f) * (sm / (dm > 0 ? dm : 1));
    };
    Image out(w, h);
    for (int y = 0; y < h; ++y) {
        const float fy = std::min(std::max(map(y, h, sh, bt, bb) - 0.5f, 0.0f), static_cast<float>(sh - 1));
        const int y0 = static_cast<int>(fy), y1 = std::min(y0 + 1, sh - 1);
        const float ty = fy - y0;
        for (int x = 0; x < w; ++x) {
            const float fx = std::min(std::max(map(x, w, sw, bl, br) - 0.5f, 0.0f), static_cast<float>(sw - 1));
            const int x0 = static_cast<int>(fx), x1 = std::min(x0 + 1, sw - 1);
            const float tx = fx - x0;
            std::uint8_t* d = out.at(x, y);
            for (int k = 0; k < 4; ++k) {
                const float top = src.at(x0, y0)[k] * (1 - tx) + src.at(x1, y0)[k] * tx;
                const float bot = src.at(x0, y1)[k] * (1 - tx) + src.at(x1, y1)[k] * tx;
                d[k] = static_cast<std::uint8_t>(std::lround(top * (1 - ty) + bot * ty));
            }
        }
    }
    return out;
}

// Only the light shape a sprite's dark middle encloses, white, its edge soft
// (layout `inner`: the arrow of the gallery's back / forward buttons, without
// their dark square or light rim). Light regions touching the sprite's edge
// (the rim) are dropped; what's left keeps an alpha from its lightness.
void to_inner(Image* img) {
    const int w = img->width, h = img->height;
    std::vector<float> y(static_cast<std::size_t>(w) * h);
    float lo = 255, hi = 0;
    for (int i = 0; i < w * h; ++i) {
        const std::uint8_t* p = &img->rgba[static_cast<std::size_t>(i) * 4];
        y[static_cast<std::size_t>(i)] = 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2];
        if (p[3] < 200) continue;
        lo = std::min(lo, y[static_cast<std::size_t>(i)]);
        hi = std::max(hi, y[static_cast<std::size_t>(i)]);
    }
    const float mid = (lo + hi) / 2;
    auto light = [&](int i) { return img->rgba[static_cast<std::size_t>(i) * 4 + 3] >= 64 && y[static_cast<std::size_t>(i)] > mid; };
    // The rim: light pixels joined to the sprite's edge (also across its
    // transparent surround).
    std::vector<std::uint8_t> rim(static_cast<std::size_t>(w) * h, 0);
    std::vector<int> stack;
    auto outside = [&](int i) { return light(i) || img->rgba[static_cast<std::size_t>(i) * 4 + 3] < 64; };
    for (int x = 0; x < w; ++x) {
        stack.push_back(x);
        stack.push_back((h - 1) * w + x);
    }
    for (int yy = 0; yy < h; ++yy) {
        stack.push_back(yy * w);
        stack.push_back(yy * w + w - 1);
    }
    while (!stack.empty()) {
        const int i = stack.back();
        stack.pop_back();
        if (rim[static_cast<std::size_t>(i)] || !outside(i)) continue;
        rim[static_cast<std::size_t>(i)] = 1;
        const int px = i % w, py = i / w;
        if (px > 0) stack.push_back(i - 1);
        if (px + 1 < w) stack.push_back(i + 1);
        if (py > 0) stack.push_back(i - w);
        if (py + 1 < h) stack.push_back(i + w);
    }
    // The enclosed shape: alpha from lightness between the dark middle and
    // the lightest pixel; nothing near the rim.
    for (int i = 0; i < w * h; ++i) {
        std::uint8_t* p = &img->rgba[static_cast<std::size_t>(i) * 4];
        float a = 0;
        if (!rim[static_cast<std::size_t>(i)] && hi > lo) {
            a = (y[static_cast<std::size_t>(i)] - lo) / (hi - lo);
            a = a < 0 ? 0 : a > 1 ? 1 : a;
            a = a * a * (3 - 2 * a) * (p[3] / 255.0f);
        }
        // White, premultiplied as assembled sprites are (white over alpha 0
        // would add the tint over the button's whole square on the console,
        // which blends premultiplied).
        p[0] = p[1] = p[2] = p[3] = static_cast<std::uint8_t>(a * 255 + 0.5f);
    }
    // The dark middle itself is lo (alpha 0); a ring of rim-adjacent pixels
    // can still carry the rim's glow: clear pixels next to the rim.
    std::vector<std::uint8_t> near(static_cast<std::size_t>(w) * h, 0);
    for (int i = 0; i < w * h; ++i) {
        if (!rim[static_cast<std::size_t>(i)]) continue;
        const int px = i % w, py = i / w;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int nx = px + dx, ny = py + dy;
                if (nx >= 0 && ny >= 0 && nx < w && ny < h) near[static_cast<std::size_t>(ny * w + nx)] = 1;
            }
        }
    }
    for (int i = 0; i < w * h; ++i) {
        if (!near[static_cast<std::size_t>(i)]) continue;
        std::uint8_t* q = &img->rgba[static_cast<std::size_t>(i) * 4];
        q[0] = q[1] = q[2] = q[3] = 0;
    }
}

// Grays with the sprite's shading: luminance, scaled so the brightest
// visible pixel is white (color= then sets the brightest color exactly).
void to_gray(Image* img) {
    float peak = 0;
    for (std::size_t i = 0; i + 3 < img->rgba.size(); i += 4) {
        if (img->rgba[i + 3] < 128) continue;
        const float y = 0.299f * img->rgba[i] + 0.587f * img->rgba[i + 1] + 0.114f * img->rgba[i + 2];
        peak = std::max(peak, y);
    }
    if (peak <= 0) peak = 255;
    for (std::size_t i = 0; i + 3 < img->rgba.size(); i += 4) {
        const float y = 0.299f * img->rgba[i] + 0.587f * img->rgba[i + 1] + 0.114f * img->rgba[i + 2];
        const auto g = static_cast<std::uint8_t>(std::min(255.0f, y * 255.0f / peak + 0.5f));
        img->rgba[i] = img->rgba[i + 1] = img->rgba[i + 2] = g;
    }
}


// A JPEG or PNG as straight RGBA (stb_image).
bool read_image_file(const std::string& path, Image* out, std::string* error) {
    int w = 0, h = 0, n = 0;
    unsigned char* data = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!data) return fail(error, "can't read the picture " + path + ": " + stbi_failure_reason());
    *out = Image(w, h);
    std::copy(data, data + static_cast<std::size_t>(w) * h * 4, out->rgba.begin());
    stbi_image_free(data);
    return true;
}

// A Gaussian blur (sigma in pixels) of an assembled sprite (premultiplied,
// so edges don't darken); the image grows by 3 sigma each side (and its bounds with
// it) so the blur isn't cut off at the sprite's edges.
void blur_image(Image* img, float sigma, float bounds[4], float units_per_px) {
    if (sigma <= 0.01f) return;
    const int r = static_cast<int>(std::ceil(sigma * 3));
    const int w0 = img->width, h0 = img->height, w = w0 + 2 * r, h = h0 + 2 * r;
    std::vector<float> a(static_cast<std::size_t>(w) * h * 4, 0.0f), b(a.size(), 0.0f);
    for (int y = 0; y < h0; ++y) {
        for (int x = 0; x < w0; ++x) {
            const std::uint8_t* s = &img->rgba[(static_cast<std::size_t>(y) * w0 + x) * 4];
            float* d = &a[(static_cast<std::size_t>(y + r) * w + x + r) * 4];
            for (int c = 0; c < 4; ++c) d[c] = s[c];
        }
    }
    std::vector<float> k(static_cast<std::size_t>(2 * r + 1));
    float sum = 0;
    for (int i = -r; i <= r; ++i) sum += (k[static_cast<std::size_t>(i + r)] = std::exp(-0.5f * i * i / (sigma * sigma)));
    for (float& v : k) v /= sum;
    auto pass = [&](const std::vector<float>& src, std::vector<float>& dst, int dx, int dy) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float acc[4] = {0, 0, 0, 0};
                for (int i = -r; i <= r; ++i) {
                    const int sx = x + i * dx, sy = y + i * dy;
                    if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
                    const float* q = &src[(static_cast<std::size_t>(sy) * w + sx) * 4];
                    const float kk = k[static_cast<std::size_t>(i + r)];
                    for (int c = 0; c < 4; ++c) acc[c] += q[c] * kk;
                }
                float* d = &dst[(static_cast<std::size_t>(y) * w + x) * 4];
                for (int c = 0; c < 4; ++c) d[c] = acc[c];
            }
        }
    };
    pass(a, b, 1, 0);
    pass(b, a, 0, 1);
    Image out(w, h);
    for (std::size_t i = 0; i < static_cast<std::size_t>(w) * h; ++i) {
        for (int c = 0; c < 4; ++c) {
            out.rgba[i * 4 + c] = static_cast<std::uint8_t>(std::min(255.0f, a[i * 4 + c] + 0.5f));
        }
    }
    *img = std::move(out);
    const float pad = r * units_per_px;
    bounds[0] -= pad;
    bounds[1] -= pad;
    bounds[2] += pad;
    bounds[3] += pad;
}

struct SpriteKey {
    int collection, sprite;
    bool operator<(const SpriteKey& o) const {
        return collection != o.collection ? collection < o.collection : sprite < o.sprite;
    }
};

struct Usage {
    float sx = 0, sy = 0; // logical px per game unit (largest use)
};

struct Assembled {
    Image image;
    float bounds[4] = {};
    bool solid = false;
    std::uint32_t solid_rgba = 0;
    ArtClass cls = ArtClass::Ui;
    bool class_matched = false;
};

// One drawn piece of a sprite (a sprite over 1024 after scaling is tiled).
struct Piece {
    Image image;          // with kBorder on every side
    float pos[4];         // game units, y down, relative to the anchor
    int page = 0, x = 0, y = 0; // after packing (inner rect at x + kBorder)
    int w = 0, h = 0;     // inner size
    bool shared = false;  // on the scene's shared pages (page is theirs; sprites.md §7)
};

struct SpritePlan {
    SpriteKey key;
    PageFormat format = PageFormat::RGBA8;
    int scaled_w = 0, scaled_h = 0;
    std::vector<Piece> pieces;
};

struct VariantSpec {
    Variant variant;
    int screen;
    float xmul; // 800px mode doubles columns
    bool new3ds;
};

std::uint32_t page_bytes(const std::vector<SpritePlan>& plans, int collection_count, int only = -1) {
    // Pack per collection and format, as the sheet writer does, and count
    // (one collection's, with `only`).
    std::uint32_t total = 0;
    for (int c = 0; c < collection_count; ++c) {
        if (only >= 0 && c != only) continue;
        for (PageFormat f : {PageFormat::RGBA8, PageFormat::ETC1, PageFormat::ETC1A4}) {
            std::vector<PackItem> items;
            for (const SpritePlan& p : plans) {
                if (p.key.collection != c || p.format != f) continue;
                for (const Piece& piece : p.pieces) items.push_back({piece.image.width, piece.image.height});
            }
            if (items.empty()) continue;
            PackResult r = pack_rects(items, kMaxPage);
            for (std::size_t i = 0; i < r.page_w.size(); ++i) {
                total += static_cast<std::uint32_t>(encoded_size(f, r.page_w[i], r.page_h[i]));
            }
        }
    }
    return total;
}

std::uint32_t fnv(const void* data, std::size_t n, std::uint32_t h = 2166136261u) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

// Size plus FNV-1a of the first and last 64 KiB: changes when the game is
// updated, without reading 900 MB at every conversion.
std::uint32_t file_hash(const std::string& path, std::uint64_t* size_out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return 0;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::vector<std::uint8_t> buf(65536);
    // (The size hashed as 4 bytes on every system, as on Windows, where a
    // long is 4 bytes: the same hash from Windows, Linux and Mac.)
    const std::int32_t size32 = static_cast<std::int32_t>(size);
    std::uint32_t h = fnv(&size32, sizeof size32);
    std::fseek(f, 0, SEEK_SET);
    std::size_t n = std::fread(buf.data(), 1, buf.size(), f);
    h = fnv(buf.data(), n, h);
    if (size > 65536) {
        std::fseek(f, size - 65536, SEEK_SET);
        n = std::fread(buf.data(), 1, buf.size(), f);
        h = fnv(buf.data(), n, h);
    }
    std::fclose(f);
    if (size_out) *size_out = static_cast<std::uint64_t>(size);
    return h;
}

// MinGW's libstdc++ uses its own printf (with %zu); check formats as GNU's.
#if defined(__MINGW32__)
#define NECTAR_PRINTF_FORMAT(a, b) __attribute__((format(gnu_printf, a, b)))
#else
#define NECTAR_PRINTF_FORMAT(a, b) __attribute__((format(printf, a, b)))
#endif
void appendf(std::string* out, const char* fmt, ...) NECTAR_PRINTF_FORMAT(2, 3);
void appendf(std::string* out, const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, args);
    va_end(args);
    out->append(buf);
}

// Script names that describe display, not behavior: the node's "script" is
// its other one.
bool display_script(const std::string& s) {
    return s.rfind("tk2d", 0) == 0 || s == "ButtonObject" || s == "(missing script)";
}

std::uint32_t parse_hex_color(const std::string& hex) {
    if (hex.size() != 6 && hex.size() != 8) return 0xFFFFFFFFu;
    std::uint32_t v = static_cast<std::uint32_t>(std::strtoul(hex.c_str(), nullptr, 16));
    std::uint8_t r, g, b, a = 255;
    if (hex.size() == 8) {
        r = static_cast<std::uint8_t>(v >> 24); g = static_cast<std::uint8_t>(v >> 16);
        b = static_cast<std::uint8_t>(v >> 8); a = static_cast<std::uint8_t>(v);
    } else {
        r = static_cast<std::uint8_t>(v >> 16); g = static_cast<std::uint8_t>(v >> 8); b = static_cast<std::uint8_t>(v);
    }
    return r | g << 8 | b << 16 | static_cast<std::uint32_t>(a) << 24;
}

void collect_strings(const ScriptValue& v, std::vector<const std::string*>* out) {
    if (v.type == ScriptValue::Type::String) out->push_back(&v.s);
    for (const ScriptValue& i : v.items) collect_strings(i, out);
    for (const auto& f : v.fields) collect_strings(f.second, out);
}

} // namespace

std::vector<std::string> font_names(const AssetSet& set) {
    std::vector<std::string> out;
    for (const auto& f : find_fonts(set)) out.push_back(f.first);
    return out;
}

// ---- Manifest ------------------------------------------------------------------

std::uint32_t source_hash(const AssetSet& set) {
    std::uint32_t h = 2166136261u;
    for (int i = 0; i < set.file_count(); ++i) {
        std::uint64_t size = 0;
        std::uint32_t fh = file_hash(set.file(i).path(), &size);
        h = fnv(&fh, sizeof fh, h);
        h = fnv(&size, sizeof size, h);
    }
    return h;
}

bool write_manifest(const AssetSet& set, const std::string& out_dir, std::string* report, std::string* error) {
    std::error_code ec;
    fs::create_directories(out_dir, ec);
    ContainerWriter w;
    struct FileEntry {
        std::uint32_t name_str;
        std::uint32_t size;
        std::uint32_t hash;
        std::uint32_t reserved;
    };
    std::vector<FileEntry> files;
    for (int i = 0; i < set.file_count(); ++i) {
        std::uint64_t size = 0;
        std::uint32_t h = file_hash(set.file(i).path(), &size);
        files.push_back({w.add_string(set.file(i).name()), static_cast<std::uint32_t>(size), h, 0});
    }
    // The build's censored-version flag (its build-settings object, in the scene).
    int censored = -1;
    std::string build_version;
    std::string dialog_spacer = " "; // the hook's dialogSpacerChar (a *...* part of a line)
    int main = set.find_file("mainData");
    for (const UnityObject& o : set.file(main).objects()) {
        if (o.class_id != unity_class::kMonoBehaviour) continue;
        ScriptRead s = read_mono_behaviour(set, {main, &o});
        if (s.script != "GameManagerHook") continue;
        const ScriptValue* v = s.fields.field("censoredVersion");
        if (v) censored = v->b ? 1 : 0;
        // The build version the load screen shows.
        if (const ScriptValue* b = s.fields.field("buildVersion")) build_version = b->s;
        if (const ScriptValue* d = s.fields.field("dialogSpacerChar"); d && !d->s.empty()) dialog_spacer = d->s;
        break;
    }
    if (censored < 0) return fail(error, "GameManagerHook.censoredVersion not found in mainData");
    struct Info {
        std::uint32_t converter_version;
        std::uint32_t file_count;
        std::uint8_t censored_version;
        std::uint8_t game_build; // unity_script.h's GameBuild: 0 1.2.0 or later, 1 the January 23 build
        std::uint8_t reserved[6];
    };
    Info info{formats::kConverterVersion, static_cast<std::uint32_t>(files.size()),
              static_cast<std::uint8_t>(censored), static_cast<std::uint8_t>(game_build()), {}};
    w.add_array(formats::fourcc("MANI"), std::vector<Info>{info});
    w.add_array(formats::fourcc("MFIL"), files);
    // "MVER": uint32 string offset of the game's build version.
    w.add_array(formats::fourcc("MVER"), std::vector<std::uint32_t>{w.add_string(build_version)});
    const std::string path = out_dir + "/manifest.bin";
    if (!w.write(path, formats::kKindManifest, 1, source_hash(set))) return fail(error, "can't write " + path);
    appendf(report, "manifest: converter %u, %zu game files, censored version: %s, game version %s, build %s\n",
            formats::kConverterVersion, files.size(), censored ? "yes" : "no",
            build_version.empty() ? "(none)" : build_version.c_str(), game_build_name(game_build()));

    // names.txt: the girls' first names and the locations' full names by id
    // (from their definitions), for the save slots' cards.
    // "girl <id> <name>" / "location <id> <name>" lines, UTF-8.
    std::string names;
    int girl_count = 0, location_count = 0;
    // photos.txt: "girl <id> <photos collection> <full name>", then per
    // photo "photo <has alts> <alt count> <message id or -1> <full
    // sprites,...> <thumbnail sprites,...> <small sprites,...>" and "send ...".
    std::string photos = "# Each girl's photos, for the gallery.\n";
    std::string intro_scenes_txt; // scenes.txt's "scene intro <girl id>" blocks (each girl's intro scene)
    int photo_count = 0;
    // girls.txt and locations.txt: how each girl is
    // put together, and each location's backgrounds.
    std::string girls_txt = "# Each girl's pieces, for drawing her.\n";
    std::string locations_txt = "# Each location.\n";
    // sounds.txt: which clip plays when.
    std::string sounds_txt = "# Which clip plays when.\n";
    // effects.txt: the particle emitters and sprite groups.
    std::string effects_txt = "# The particle emitters and sprite groups.\n";
    // items.txt: each item's data, "item <id> <type>
    // <subtype> <value> <icon sprite> <name>" and "desc <description>", for
    // the gift slots' icons and the item bubble.
    std::string items_txt = "# Each item.\n";
    std::string puzzle_txt = "# Each puzzle token.\n";
    // abilities.txt: each date
    // gift's ability with its target condition set and
    // behaviors, the energy trails they name ("atrail <n>" with puzzle.txt's
    // trail lines) and the girl panel's item-give trail.
    std::string abilities_txt = "# Each date gift's ability.\n";
    std::vector<UnityRef> ability_trail_refs;
    int ability_count = 0;
    // The phone's texts: "message <id> <sender
    // girl id> <photo attached 0/1> <photo index> <sender's first name>", then
    // "text <its text>" and, with one, "alt <the female player's text>" (a line
    // break as the two characters \n).
    std::string messages_txt = "# Each text message.\n";
    auto num = [](const ScriptValue* v) -> long long {
        if (!v) return 0;
        if (v->type == ScriptValue::Type::Bool) return v->b ? 1 : 0;
        if (v->type == ScriptValue::Type::Float) return static_cast<long long>(v->f);
        return static_cast<long long>(v->i);
    };
    // An energy trail's lines for puzzle.txt (the
    // tokens' trails, the jackpot's): "trail <destX> <destY> <destW>
    // <destH> <trail group> <burst group> <pop font> <surge 0/1> <surge
    // emitter> <surge group> <tint RRGGBB> <expression> <knockback>
    // <duration>" ("-" none; names as effects.txt's), then its contact sounds
    // (contactSounds, a sound group: one at random as it lands): "contact
    // <clip>...".
    auto trail_text = [&](const UnityRef& eref) {
        ScriptRead tr = read_mono_behaviour(set, eref);
        auto named = [&](const ScriptValue* p, int from) {
            if (!p || p->type != ScriptValue::Type::PPtr || p->pptr.null()) return std::string("-");
            const std::string n = read_mono_behaviour(set, set.resolve(from, p->pptr)).header.name;
            return n.empty() ? std::string("-") : n;
        };
        auto real = [](const ScriptValue* v) {
            char b[32];
            std::snprintf(b, sizeof b, "%g", v ? (v->type == ScriptValue::Type::Float ? v->f : static_cast<double>(v->i)) : 0.0);
            return std::string(b);
        };
        const ScriptValue* surge = tr.fields.field("girlEnergySurge");
        std::string line = "trail " + real(tr.fields.field("energyTrailDestX")) + " " + real(tr.fields.field("energyTrailDestY")) +
                           " " + real(tr.fields.field("energyTrailDestWidth")) + " " +
                           real(tr.fields.field("energyTrailDestHeight")) + " " +
                           named(tr.fields.field("energyTrailSpriteGroup"), eref.file) + " " +
                           named(tr.fields.field("energyBurstSpriteGroup"), eref.file) + " " +
                           [&] {
                               const ScriptValue* pf = tr.fields.field("popLabelFont");
                               if (!pf || pf->type != ScriptValue::Type::PPtr || pf->pptr.null()) return std::string("-");
                               const std::string n = font_texture_name(set, set.resolve(eref.file, pf->pptr));
                               return n.empty() ? std::string("-") : n;
                           }() + " " +
                           std::to_string(num(tr.fields.field("showEnergySurge")));
        if (surge) {
            const ScriptValue* tint = surge->field("tint");
            // Its expression only if it shows one (showExpression), else -1.
            const int expression = num(surge->field("showExpression")) ? num(surge->field("expression")) : -1;
            line += " " + named(surge->field("particleEmitter"), eref.file) + " " + named(surge->field("spriteGroup"), eref.file) +
                    " " + (tint && !tint->s.empty() ? tint->s : std::string("FFFFFF")) + " " + std::to_string(expression) + " " +
                    real(surge->field("knockback")) + " " + real(surge->field("duration"));
        } else {
            line += " - - FFFFFF -1 0 0";
        }
        std::string text = line + "\n";
        if (const ScriptValue* cs = tr.fields.field("contactSounds")) {
            if (const ScriptValue* defs = cs->field("audioDefs")) {
                std::string c;
                for (const ScriptValue& a : defs->items) {
                    const std::string clip = audio_clip_name(set, eref.file, &a);
                    if (!clip.empty()) c += " " + clip;
                }
                if (!c.empty()) text += "contact" + c + "\n";
            }
        }
        return text;
    };
    // An ability's energy trail: its index in abilities.txt (-1 none), its
    // lines written the first time.
    auto ability_trail = [&](int from_file, const ScriptValue* p) -> int {
        if (!p || p->type != ScriptValue::Type::PPtr || p->pptr.null()) return -1;
        const UnityRef ref = set.resolve(from_file, p->pptr);
        if (!ref.valid()) return -1;
        for (std::size_t i = 0; i < ability_trail_refs.size(); ++i) {
            if (ability_trail_refs[i].file == ref.file && ability_trail_refs[i].object == ref.object) return static_cast<int>(i);
        }
        ability_trail_refs.push_back(ref);
        abilities_txt += "atrail " + std::to_string(ability_trail_refs.size() - 1) + " " + read_mono_behaviour(set, ref).header.name + "\n";
        abilities_txt += trail_text(ref);
        return static_cast<int>(ability_trail_refs.size()) - 1;
    };
    auto art_text = [&](const ScriptValue* a) {
        // sprite x y ("-" for no sprite)
        if (!a) return std::string("- 0 0");
        const ScriptValue* sn = a->field("spriteName");
        const std::string s = sn && !sn->s.empty() ? sn->s : "-";
        return s + " " + std::to_string(num(a->field("x"))) + " " + std::to_string(num(a->field("y")));
    };
    // talk.txt: the spacer, Talk With Her's scenes per girl, then the girl
    // panel's reaction keys (her hungry line, greetings and the others) and
    // every reaction the scenes and keys use, each girl's own lines. Text on
    // its own lines ("text ..."), a line break as the two characters \n.
    std::string talk_txt = "# Talk With Her: each girl's talks and her reaction lines.\n";
    int talk_scene_count = 0;
    {
        // spacer <code point>: the character a line's *...* parts show as.
        const unsigned char* u = reinterpret_cast<const unsigned char*>(dialog_spacer.c_str());
        unsigned cp = u[0];
        if (u[0] >= 0xF0 && dialog_spacer.size() >= 4) cp = (u[0] & 7u) << 18 | (u[1] & 63u) << 12 | (u[2] & 63u) << 6 | (u[3] & 63u);
        else if (u[0] >= 0xE0 && dialog_spacer.size() >= 3) cp = (u[0] & 15u) << 12 | (u[1] & 63u) << 6 | (u[2] & 63u);
        else if (u[0] >= 0xC0 && dialog_spacer.size() >= 2) cp = (u[0] & 31u) << 6 | (u[1] & 63u);
        talk_txt += "spacer " + std::to_string(cp) + "\n";
    }
    std::map<long long, UnityRef> talk_triggers; // a reaction's id -> its object
    auto one_line = [](std::string s) {
        std::string out;
        for (char c : s) {
            if (c == '\r') continue;
            if (c == '\n') out += "\\n";
            else out += c;
        }
        return out;
    };
    auto def_id = [&](const ScriptValue* p, int from_file) -> long long {
        // A definition's id (a girl's, a location's...), -1 for none.
        if (!p || p->type != ScriptValue::Type::PPtr || p->pptr.null()) return -1;
        ScriptRead d = read_mono_behaviour(set, set.resolve(from_file, p->pptr));
        const ScriptValue* v = d.fields.field("id");
        return v ? v->i : -1;
    };
    auto expression_text = [&](const ScriptValue* e) {
        // <expression> <change eyes> <change mouth> <close eyes>
        if (!e) return std::string("0 1 1 0");
        return std::to_string(num(e->field("expression"))) + " " + std::to_string(num(e->field("changeEyes"))) + " " +
               std::to_string(num(e->field("changeMouth"))) + " " + std::to_string(num(e->field("closeEyes")));
    };
    // A dialog line: its expressions, then its text (and the female player's).
    int voiced_lines = 0;
    auto voice_text = [&](const ScriptValue* ad, int from_file) {
        // "<seconds> <clip name>" for a line's sound definition, empty without a clip.
        const ScriptValue* clip = ad ? ad->field("clip") : nullptr;
        if (!clip || clip->type != ScriptValue::Type::PPtr || clip->pptr.null()) return std::string();
        float sec = 0;
        std::string cname;
        if (!audio_clip_seconds(set, set.resolve(from_file, clip->pptr), &sec, &cname)) return std::string();
        // (Kyu's lines said for the 3DS are longer than the PC's: voice_edits.h.)
        sec += static_cast<float>(voice_edit_length_change(cname));
        char t[32];
        std::snprintf(t, sizeof t, "%.3f", sec);
        return std::string(t) + " " + (cname.empty() ? std::string("-") : cname);
    };
    // The 3DS's own words (Nectar's own change from the PC): Kyu's two
    // HunieBee lines in the opening's part 4 speak of the mouse and the top
    // of the screen; here they say "press X" and "bottom of the screen", and
    // her voice says them too, cut together from her own clips (voice_edits.h,
    // the sound converter). Found by the line's voice clip.
    struct LineEdit { const char* clip; const char* from; const char* to; }; // from nullptr: the line dropped
    static const LineEdit kLineEdits[] = {
        {"kyu_openingscene_part4_8", "right-click", "press X"},
        {"kyu_openingscene_part4_9", "top of the screen", "bottom of the screen"},
    };
    // A line's records; false: the line is dropped (nothing written).
    auto talk_line = [&](const ScriptValue* dl, int from_file, std::string* out) {
        if (!dl) {
            *out += "start 0 1 1 0\ntext \nendline\n";
            return true;
        }
        const std::string voice = voice_text(dl->field("audioDefinition"), from_file);
        const std::string clip = voice.substr(voice.find(' ') + 1);
        const LineEdit* edit = nullptr;
        for (const LineEdit& e : kLineEdits) {
            if (!voice.empty() && clip == e.clip) edit = &e;
        }
        if (edit && !edit->from) return false;
        *out += "start " + expression_text(dl->field("startExpression")) + "\n";
        if (const ScriptValue* ex = dl->field("expressions")) {
            for (const ScriptValue& e : ex->items) {
                *out += "expr " + expression_text(&e) + " " + std::to_string(num(e.field("startAtCharIndex"))) + "\n";
            }
        }
        if (num(dl->field("hasEndExpression"))) *out += "finish " + expression_text(dl->field("endExpression")) + "\n";
        if (!voice.empty()) {
            *out += "voice " + voice + "\n";
            ++voiced_lines;
        }
        const ScriptValue* text = dl->field("text");
        std::string words = text ? text->s : std::string();
        if (edit) {
            const std::size_t at = words.find(edit->from);
            if (at != std::string::npos) words.replace(at, std::strlen(edit->from), edit->to);
            else std::fprintf(stderr, "warning: %s: no \"%s\" in the line to reword\n", edit->clip, edit->from);
        }
        *out += "text " + one_line(words) + "\n";
        if (num(dl->field("secondary"))) {
            const ScriptValue* t2 = dl->field("secondaryText");
            *out += "text2 " + one_line(t2 ? t2->s : std::string()) + "\n";
            const std::string voice2 = voice_text(dl->field("secondaryAudioDefinition"), from_file);
            if (!voice2.empty()) *out += "voice2 " + voice2 + "\n";
        }
        *out += "endline\n";
        return true;
    };
    // A condition: <type> <inverse> <girl id> <location id> <detail> <relationship level> <met status>
    auto talk_condition = [&](const ScriptValue& c, int from_file) {
        return std::to_string(num(c.field("type"))) + " " + std::to_string(num(c.field("inverse"))) + " " +
               std::to_string(def_id(c.field("girlDefinition"), from_file)) + " " +
               std::to_string(def_id(c.field("locationDefinition"), from_file)) + " " +
               std::to_string(num(c.field("girlDetailType"))) + " " + std::to_string(num(c.field("relationshipLevel"))) + " " +
               std::to_string(num(c.field("metStatus")));
    };
    // A scene's step lists, nested as the PC's dialog player runs them.
    std::function<void(const ScriptValue*, int)> talk_steps = [&](const ScriptValue* steps, int from_file) {
        if (!steps) return;
        for (const ScriptValue& st : steps->items) {
            const long long type = num(st.field("type"));
            switch (type) {
                case 0: { // a dialog line
                    const ScriptValue* sl = st.field("sceneLine");
                    std::string line;
                    if (talk_line(sl ? sl->field("dialogLine") : nullptr, from_file, &line)) {
                        talk_txt += "say " + std::to_string(sl ? num(sl->field("altGirl")) : 0) + "\n" + line;
                    }
                    break;
                }
                case 1: { // response options (the first is the best when hasBestOption)
                    talk_txt += "options " + std::to_string(num(st.field("preventOptionShuffle"))) + " " +
                                std::to_string(num(st.field("hasBestOption"))) + "\n";
                    if (const ScriptValue* ro = st.field("responseOptions")) {
                        for (const ScriptValue& o : ro->items) {
                            const ScriptValue* t = o.field("text");
                            talk_txt += "option " + one_line(t ? t->s : std::string()) + "\n";
                            if (num(o.field("secondary"))) {
                                const ScriptValue* t2 = o.field("secondaryText");
                                talk_txt += "option2 " + one_line(t2 ? t2->s : std::string()) + "\n";
                            }
                            talk_steps(o.field("steps"), from_file);
                            talk_txt += "end\n";
                        }
                    }
                    talk_txt += "endoptions\n";
                    break;
                }
                case 2: { // a branch: the first branch met (the first is the best when hasBestBranch)
                    talk_txt += "branch " + std::to_string(num(st.field("hasBestBranch"))) + "\n";
                    if (const ScriptValue* br = st.field("conditionalBranchs")) {
                        for (const ScriptValue& b : br->items) {
                            // case <type> <invert> <goal value> <met status> <detail>
                            talk_txt += "case " + std::to_string(num(b.field("type"))) + " " +
                                        std::to_string(num(b.field("invertCondition"))) + " " +
                                        std::to_string(num(b.field("goalValue"))) + " " +
                                        std::to_string(num(b.field("girlMetStatus"))) + " " +
                                        std::to_string(num(b.field("girlDetailType"))) + "\n";
                            talk_steps(b.field("steps"), from_file);
                            talk_txt += "end\n";
                        }
                    }
                    talk_txt += "endbranch\n";
                    break;
                }
                // The girls' showing and hiding (two-girl scenes: meeting
                // girls): the alt girl (Kyu in the intros) slides in at
                // the left, mirrored, the main girl out to the right.
                case 3: { // show the alt girl: <girl id> <hide the other's bubble 0/1> <style pieces, comma-separated, or ->
                    const ScriptValue* styles = st.field("showGirlStyles");
                    talk_txt += "showalt " + std::to_string(def_id(st.field("altGirl"), from_file)) + " " +
                                std::to_string(num(st.field("hideOppositeSpeechBubble"))) + " " +
                                (styles && !styles->s.empty() ? styles->s : std::string("-")) + "\n";
                    break;
                }
                case 4: talk_txt += "hidealt\n"; break; // hide the alt girl
                case 5: { // show the girl: <hide the other's bubble 0/1> <style pieces or ->
                    const ScriptValue* styles = st.field("showGirlStyles");
                    talk_txt += "showgirl " + std::to_string(num(st.field("hideOppositeSpeechBubble"))) + " " +
                                (styles && !styles->s.empty() ? styles->s : std::string("-")) + "\n";
                    break;
                }
                case 6: talk_txt += "hidegirl\n"; break; // hide the girl
                case 11: { // a reaction line: <trigger id> <line set index as stored>
                    const ScriptValue* tp = st.field("dialogTrigger");
                    long long tid = -1;
                    if (tp && tp->type == ScriptValue::Type::PPtr && !tp->pptr.null()) {
                        const UnityRef ref = set.resolve(from_file, tp->pptr);
                        ScriptRead td = read_mono_behaviour(set, ref);
                        if (const ScriptValue* v = td.fields.field("id")) {
                            tid = v->i;
                            talk_triggers.emplace(tid, ref);
                        }
                    }
                    talk_txt += "trigger " + std::to_string(tid) + " " + std::to_string(num(st.field("dialogTriggerIndex"))) + "\n";
                    break;
                }
                case 12: // a detail of hers learned
                    talk_txt += "detail " + std::to_string(num(st.field("girlDetailType"))) + "\n";
                    break;
                // The opening's and the other scenes' steps.
                case 7: { // another scene: its steps, run in place
                    talk_txt += "insert\n";
                    const ScriptValue* ip = st.field("insertScene");
                    if (ip && ip->type == ScriptValue::Type::PPtr && !ip->pptr.null()) {
                        const UnityRef ref = set.resolve(from_file, ip->pptr);
                        ScriptRead sc = read_mono_behaviour(set, ref);
                        talk_steps(sc.fields.field("steps"), ref.file);
                    }
                    talk_txt += "endinsert\n";
                    break;
                }
                case 8: // a wait: <seconds>
                    talk_txt += "wait " + std::to_string(num(st.field("waitTime"))) + "\n";
                    break;
                case 9: // the next location: <location id> <girl id>
                    talk_txt += "nextlocation " + std::to_string(def_id(st.field("locationDefinition"), from_file)) + " " +
                                std::to_string(def_id(st.field("girlDefinition"), from_file)) + "\n";
                    break;
                case 10: // her met status set: <girl id> <status>
                    talk_txt += "metstatus " + std::to_string(def_id(st.field("girlDefinition"), from_file)) + " " +
                                std::to_string(num(st.field("metStatus"))) + "\n";
                    break;
                case 13: // a step back: <steps>
                    talk_txt += "stepback " + std::to_string(num(st.field("stepBackSteps"))) + "\n";
                    break;
                case 14: // an item added: <item id> <to equipment> <wrapped>
                case 15: // an item removed: <item id>
                    talk_txt += std::string(type == 14 ? "additem " : "removeitem ") +
                                std::to_string(def_id(st.field("itemDefinition"), from_file)) +
                                (type == 14 ? " " + std::to_string(num(st.field("toEquipment"))) + " " +
                                                  std::to_string(num(st.field("wrapped")))
                                            : std::string()) +
                                "\n";
                    break;
                case 16: talk_txt += "waitphoneclose\n"; break; // wait for the phone to close
                case 17: { // wait for a token match: <token id> <row,col> <count>
                    const ScriptValue* gk = st.field("gridKey");
                    talk_txt += "waittokens " + std::to_string(def_id(st.field("tokenDefinition"), from_file)) + " " +
                                (gk && !gk->s.empty() ? gk->s : std::string("-")) + " " +
                                std::to_string(num(st.field("tokenCount"))) + "\n";
                    break;
                }
                case 18: talk_txt += "waitdategift\n"; break;   // wait for a date gift
                case 19: talk_txt += "unlockphone\n"; break;    // the phone unlocked
                case 20: talk_txt += "pauseable\n"; break;      // the game made pauseable
                case 21: { // particles: <emitter id> <sprite group> <x> <y> [<sound clip>]
                    std::string group = "-";
                    if (const ScriptValue* gp = st.field("spriteGroupDefinition"); gp && gp->type == ScriptValue::Type::PPtr && !gp->pptr.null()) {
                        ScriptRead g = read_mono_behaviour(set, set.resolve(from_file, gp->pptr));
                        if (!g.header.name.empty()) group = g.header.name;
                    }
                    char xy[48];
                    const ScriptValue* x = st.field("xPos");
                    const ScriptValue* y = st.field("yPos");
                    std::snprintf(xy, sizeof xy, " %g %g", x ? x->f : 0.0f, y ? y->f : 0.0f);
                    std::string clip;
                    if (const ScriptValue* se = st.field("soundEffect")) clip = audio_clip_name(set, from_file, se);
                    talk_txt += "particles " + std::to_string(def_id(st.field("particleEmitterDefinition"), from_file)) + " " +
                                group + xy + (clip.empty() ? std::string() : " " + clip) + "\n";
                    break;
                }
                case 22: // a text sent: <message id>
                    talk_txt += "message " + std::to_string(def_id(st.field("messageDef"), from_file)) + "\n";
                    break;
                default: // a type the GOG build doesn't use; kept visible
                    talk_txt += "unsupported " + std::to_string(type) + "\n";
                    break;
            }
        }
    };
    for (const UnityObject& o : set.file(main).objects()) {
        if (o.class_id != unity_class::kResourceManager) continue;
        std::vector<std::uint8_t> bytes;
        std::vector<ResourceEntry> entries;
        set.read({main, &o}, &bytes);
        ByteReader r(bytes.data(), bytes.size());
        read_resource_manager(r, &entries);
        for (const ResourceEntry& e : entries) {
            if (e.path.rfind("gamedata/particleemitter2ds/", 0) == 0) {
                ScriptRead d = read_mono_behaviour(set, set.resolve(main, e.object));
                std::string line = "emitter " + d.header.name;
                for (const char* k : {"id", "originSpreadType", "originSpreadX", "originSpreadY", "originSpreadRadius",
                                      "initialDirection", "directionalRange", "gravity", "particleMass", "force",
                                      "forceVariance", "torque", "torqueVariance", "startAlpha", "startAlphaVariance",
                                      "endAlpha", "endAlphaVariance", "alphaDelay", "alphaDelayVariance", "startScale",
                                      "startScaleVariance", "endScale", "endScaleVariance", "scaleDelay", "scaleDelayVariance",
                                      "particleDelay", "particleDelayVariance", "particleMultiplier", "particleLifetime",
                                      "particleLifetimeVariance", "duration", "particleLimit", "particlesAttached"}) {
                    const ScriptValue* v = d.fields.field(k);
                    char t[32];
                    if (!v) std::snprintf(t, sizeof t, " 0");
                    else if (v->type == ScriptValue::Type::Float) std::snprintf(t, sizeof t, " %g", v->f);
                    else if (v->type == ScriptValue::Type::Bool) std::snprintf(t, sizeof t, " %d", v->b ? 1 : 0);
                    else std::snprintf(t, sizeof t, " %lld", static_cast<long long>(v->i));
                    line += t;
                }
                effects_txt += line + "\n";
                continue;
            }
            if (e.path.rfind("gamedata/spritegroups/", 0) == 0) {
                ScriptRead d = read_mono_behaviour(set, set.resolve(main, e.object));
                std::string line = "group " + d.header.name;
                if (const ScriptValue* list = d.fields.field("sprites")) {
                    for (const ScriptValue& sp : list->items) line += " " + sp.s;
                }
                effects_txt += line + "\n";
                continue;
            }
            const bool girl = e.path.rfind("gamedata/girls/", 0) == 0;
            const bool location = e.path.rfind("gamedata/locations/", 0) == 0;
            if (e.path.rfind("gamedata/messages/", 0) == 0) {
                const UnityRef mref = set.resolve(main, e.object);
                ScriptRead m = read_mono_behaviour(set, mref);
                const ScriptValue* mid = m.fields.field("id");
                if (!mid) continue;
                int sender = -1;
                std::string first;
                if (const ScriptValue* sp = m.fields.field("sender"); sp && sp->type == ScriptValue::Type::PPtr && !sp->pptr.null()) {
                    ScriptRead g = read_mono_behaviour(set, set.resolve(mref.file, sp->pptr)); // its own file's link
                    if (const ScriptValue* gid = g.fields.field("id")) sender = static_cast<int>(gid->i);
                    if (const ScriptValue* fn = g.fields.field("firstName")) first = fn->s;
                }
                auto one_line = [](const ScriptValue* v) {
                    std::string out;
                    if (v) {
                        for (char ch : v->s) {
                            if (ch == '\n') out += "\\n";
                            else if (ch != '\r') out += ch;
                        }
                    }
                    return out;
                };
                const ScriptValue* photo = m.fields.field("photoAttached");
                const ScriptValue* index = m.fields.field("photoIndex");
                messages_txt += "message " + std::to_string(mid->i) + " " + std::to_string(sender) + " " +
                                std::to_string(photo && (photo->b || photo->i) ? 1 : 0) + " " + std::to_string(index ? index->i : 0) +
                                " " + first + "\n";
                messages_txt += "text " + one_line(m.fields.field("messageText")) + "\n";
                if (const ScriptValue* has = m.fields.field("hasAltText"); has && (has->b || has->i)) {
                    messages_txt += "alt " + one_line(m.fields.field("altText")) + "\n";
                }
                continue;
            }
            if (e.path.rfind("gamedata/puzzletokens/", 0) == 0) {
                // puzzle.txt: each puzzle token,
                // "token <id> <weight> <bonusRound> <type> <trait> <resource>
                // <negate> <name>" (its linkedTrait's trait type, -1 none)
                // and its levels, "level <sprite> <over> <bonus> <bonus over>"
                // ("-" none).
                const UnityRef tref = set.resolve(main, e.object);
                ScriptRead tok = read_mono_behaviour(set, tref);
                const ScriptValue* tid = tok.fields.field("id");
                if (!tid) continue;
                long long trait = -1;
                if (const ScriptValue* lt = tok.fields.field("linkedTrait"); lt && lt->type == ScriptValue::Type::PPtr && !lt->pptr.null()) {
                    ScriptRead tr = read_mono_behaviour(set, set.resolve(tref.file, lt->pptr));
                    if (const ScriptValue* tt = tr.fields.field("traitType")) trait = num(tt);
                }
                const ScriptValue* tname = tok.fields.field("name");
                puzzle_txt += "token " + std::to_string(tid->i) + " " + std::to_string(num(tok.fields.field("weight"))) + " " +
                              std::to_string(num(tok.fields.field("bonusRound"))) + " " + std::to_string(num(tok.fields.field("type"))) + " " +
                              std::to_string(trait) + " " + std::to_string(num(tok.fields.field("resourceType"))) + " " +
                              std::to_string(num(tok.fields.field("negateResource"))) + " " + (tname ? tname->s : std::string()) + "\n";
                // Its match sounds: "sound <clip> <bonus round's clip>" ("-" none).
                {
                    std::string m = audio_clip_name(set, tref.file, tok.fields.field("matchSound"));
                    std::string b = audio_clip_name(set, tref.file, tok.fields.field("bonusMatchSound"));
                    puzzle_txt += "sound " + (m.empty() ? std::string("-") : m) + " " + (b.empty() ? std::string("-") : b) + "\n";
                }
                // Its energy trail: its "trail" and "contact" lines
                // (trail_text above).
                if (const ScriptValue* et = tok.fields.field("energyTrail"); et && et->type == ScriptValue::Type::PPtr && !et->pptr.null()) {
                    puzzle_txt += trail_text(set.resolve(tref.file, et->pptr));
                }
                if (const ScriptValue* lv = tok.fields.field("levels")) {
                    for (const ScriptValue& l : lv->items) {
                        auto name_of = [&](const char* f) {
                            const ScriptValue* v = l.field(f);
                            return v && !v->s.empty() ? v->s : std::string("-");
                        };
                        const ScriptValue* hb = l.field("hasBonusSprite");
                        const bool bonus = hb && num(hb);
                        puzzle_txt += "level " + name_of("spriteName") + " " + name_of("overSpriteName") + " " +
                                      (bonus ? name_of("bonusSpriteName") : std::string("-")) + " " +
                                      (bonus ? name_of("bonusOverSpriteName") : std::string("-")) + "\n";
                    }
                }
                continue;
            }
            if (e.path.rfind("gamedata/abilities/", 0) == 0) {
                // abilities.txt: "ability <id> <selectable> <rehighlight> <trail>
                // <min count> <name>", its "target <condition set>", then each
                // "behavior ..." with its "set <condition set>".
                const UnityRef aref = set.resolve(main, e.object);
                ScriptRead a = read_mono_behaviour(set, aref);
                const ScriptValue* aid = a.fields.field("id");
                if (!aid) continue;
                auto dash = [](const ScriptValue* v) { return v && !v->s.empty() ? v->s : std::string("-"); };
                auto fnum = [](const ScriptValue* v) {
                    char b[32];
                    std::snprintf(b, sizeof b, "%g", v ? (v->type == ScriptValue::Type::Float ? v->f : static_cast<double>(v->i)) : 0.0);
                    return std::string(b);
                };
                auto conditions = [&](const ScriptValue* list) {
                    std::string s;
                    int n = 0;
                    if (list) {
                        for (const ScriptValue& c : list->items) {
                            s += " " + std::to_string(num(c.field("type"))) + " " + std::to_string(def_id(c.field("tokenDefinition"), aref.file)) +
                                 " " + std::to_string(num(c.field("comparison"))) + " " + dash(c.field("val")) + " " + std::to_string(num(c.field("inverse")));
                            ++n;
                        }
                    }
                    return " " + std::to_string(n) + s;
                };
                auto condition_set = [&](const ScriptValue* cs) {
                    if (!cs) return std::string("0 0 0 1 0 0 0");
                    return std::to_string(num(cs->field("expand"))) + " " + std::to_string(num(cs->field("tokenGroupExpansionType"))) + " " +
                           std::to_string(num(cs->field("expandBy"))) + " " + std::to_string(num(cs->field("inclusive"))) + " " +
                           std::to_string(num(cs->field("conditionedExpansion"))) + conditions(cs->field("conditions")) +
                           conditions(cs->field("expansionConditions"));
                };
                abilities_txt += "ability " + std::to_string(aid->i) + " " + std::to_string(num(a.fields.field("selectableTarget"))) + " " +
                                 std::to_string(num(a.fields.field("postRehighlightTarget"))) + " " +
                                 std::to_string(ability_trail(aref.file, a.fields.field("selectableEnergyTrail"))) + " " +
                                 std::to_string(num(a.fields.field("targetMinimumCount"))) + " " + a.header.name + "\n";
                abilities_txt += "target " + condition_set(a.fields.field("targetConditionSet")) + "\n";
                if (const ScriptValue* bs = a.fields.field("behaviors")) {
                    for (const ScriptValue& b : bs->items) {
                        std::string combine, tokens;
                        if (const ScriptValue* cv = b.field("combineValues")) {
                            for (const ScriptValue& v : cv->items) combine += (combine.empty() ? "" : ",") + v.s;
                        }
                        if (const ScriptValue* td = b.field("tokenDefinitions")) {
                            for (const ScriptValue& v : td->items) tokens += (tokens.empty() ? "" : ",") + std::to_string(def_id(&v, aref.file));
                        }
                        const std::string sound = audio_clip_name(set, aref.file, b.field("soundEffect"));
                        abilities_txt += "behavior " + std::to_string(num(b.field("type"))) + " " + dash(b.field("handle")) + " " + dash(b.field("groupRef")) +
                                         " " + dash(b.field("valueRef")) + " " + std::to_string(num(b.field("resourceType"))) + " " +
                                         std::to_string(def_id(b.field("tokenDefinition"), aref.file)) + " " + std::to_string(num(b.field("negative"))) +
                                         " " + dash(b.field("limit")) + " " + std::to_string(num(b.field("visualEffectType"))) + " " +
                                         std::to_string(ability_trail(aref.file, b.field("energyTrail"))) + " " + std::to_string(num(b.field("valueType"))) +
                                         " " + std::to_string(num(b.field("hardValue"))) + " " + dash(b.field("min")) + " " + dash(b.field("max")) + " " +
                                         (combine.empty() ? std::string("-") : combine) + " " + std::to_string(num(b.field("combineOperation"))) + " " +
                                         std::to_string(num(b.field("resourceMaxValue"))) + " " + fnum(b.field("percentOfValue")) + " " +
                                         std::to_string(num(b.field("animate"))) + " " + std::to_string(num(b.field("puzzleTokenType"))) + " " +
                                         std::to_string(num(b.field("levelSet"))) + " " + (tokens.empty() ? std::string("-") : tokens) + " " +
                                         std::to_string(num(b.field("weighted"))) + " " + std::to_string(num(b.field("puzzleEffectType"))) + " " +
                                         std::to_string(def_id(b.field("puzzleEffectItemRef"), aref.file)) + " " + (sound.empty() ? std::string("-") : sound) + "\n";
                        abilities_txt += "set " + condition_set(b.field("tokenGroupConditionSet")) + "\n";
                    }
                }
                ++ability_count;
                continue;
            }
            if (e.path.rfind("gamedata/items/", 0) == 0) {
                const UnityRef iref = set.resolve(main, e.object);
                ScriptRead item = read_mono_behaviour(set, iref);
                const ScriptValue* iid = item.fields.field("id");
                const ScriptValue* icon = item.fields.field("iconName");
                const ScriptValue* iname = item.fields.field("name");
                if (iid && icon && !icon->s.empty()) {
                    // The subtype the PC's item tooltip names after the type, and
                    // its value (sentiment for a date gift).
                    const long long type = num(item.fields.field("type"));
                    const char* subtype_field = type == 0   ? "foodType"
                                                : type == 2 ? "giftType"
                                                : type == 3 ? "specialGiftType"
                                                : type == 4 ? "dateGiftType"
                                                : type == 5 ? "accessoryType"
                                                            : nullptr;
                    const long long subtype = subtype_field ? num(item.fields.field(subtype_field)) : 0;
                    const long long value = num(item.fields.field(type == 4 ? "sentimentCost" : "itemFunctionValue"));
                    items_txt += "item " + std::to_string(iid->i) + " " + std::to_string(type) + " " + std::to_string(subtype) + " " +
                                 std::to_string(value) + " " + icon->s + " " + (iname ? iname->s : std::string()) + "\n";
                    // One line: a line break as the two characters \\n.
                    std::string desc;
                    if (const ScriptValue* d = item.fields.field("description")) {
                        for (char ch : d->s) {
                            if (ch == '\n') desc += "\\n";
                            else if (ch != '\r') desc += ch;
                        }
                    }
                    items_txt += "desc " + desc + "\n";
                    // The Store's: the item's store cost as
                    // the PC computes it, and the short name its cards show.
                    const long long fv = num(item.fields.field("itemFunctionValue"));
                    long long cost = 0;
                    if (type == 0 || type == 1 || type == 2) cost = fv * 100;
                    if (type == 3) {
                        double mult = 1;
                        if (const ScriptValue* m = item.fields.field("specialCostMultiplier")) {
                            mult = m->type == ScriptValue::Type::Float ? m->f : static_cast<double>(m->i);
                        }
                        cost = static_cast<long long>(std::lround((250.0 + fv * 250.0 + (fv - 1) * 50.0) * mult));
                    }
                    if (type == 5) cost = fv * 1500 - (fv - 1) * 200;
                    std::string shortname;
                    if (const ScriptValue* h = item.fields.field("hasShortName"); h && num(h)) {
                        if (const ScriptValue* sn = item.fields.field("shortName")) shortname = sn->s;
                    }
                    items_txt += "store " + std::to_string(cost) + " " + shortname + "\n";
                    // A date gift's ability (abilities.txt).
                    const long long ability = def_id(item.fields.field("ability"), iref.file); // (its own file's link)
                    if (ability >= 0) items_txt += "ability " + std::to_string(ability) + "\n";
                }
                continue;
            }
            if (!girl && !location) continue;
            const UnityRef def_ref = set.resolve(main, e.object);
            ScriptRead def = read_mono_behaviour(set, def_ref);
            const ScriptValue* id = def.fields.field("id");
            const ScriptValue* name = def.fields.field(girl ? "firstName" : "fullName");
            if (!id || !name || name->s.empty()) continue;
            if (girl) {
                const ScriptValue& f = def.fields;
                const ScriptValue* col = f.field("spriteCollectionName");
                girls_txt += "girl " + std::to_string(id->i) + " " + (col ? col->s : std::string("-")) + " " + name->s + "\n";
                {
                    // Her voice's volume (baseVoiceVolume, as the PC's line reader uses it).
                    const ScriptValue* bv = f.field("baseVoiceVolume");
                    char vol[32];
                    std::snprintf(vol, sizeof vol, "%g", bv ? bv->f : 1.0);
                    sounds_txt += "voice " + std::to_string(id->i) + " " + vol + "\n";
                    // Her voice in the bonus round (baseSexVolume: the sexual sounds'
                    // lines, which the PC reads at this volume).
                    const ScriptValue* sv = f.field("baseSexVolume");
                    std::snprintf(vol, sizeof vol, "%g", sv ? sv->f : 1.0);
                    sounds_txt += "sexvoice " + std::to_string(id->i) + " " + vol + "\n";
                }
                // Her panties (pantiesItem): the bonus round's reward.
                girls_txt += "panties " + std::to_string(def_id(f.field("pantiesItem"), def_ref.file)) + "\n";
                for (const char* role : {"headPiece", "bodyPiece", "braPiece", "pantiesPiece", "blinkHalfPiece", "blinkFullPiece"}) {
                    girls_txt += std::string("art ") + role + " " + art_text(f.field(role)) + "\n";
                }
                girls_txt += "defaults " + std::to_string(num(f.field("defaultExpression"))) + " " +
                             std::to_string(num(f.field("defaultHairstyle"))) + " " +
                             std::to_string(num(f.field("defaultOutfit"))) + " " +
                             std::to_string(num(f.field("defaultFootwear"))) + " " +
                             std::to_string(num(f.field("bonusRoundExpression"))) + " " +
                             std::to_string(num(f.field("bonusRoundHairstyle"))) + "\n";
                // What she takes (the PC's gift check; the Store's star and
                // heart): loved and liked gift types, her unique gift
                // type, loved and liked food types.
                girls_txt += "likes " + std::to_string(num(f.field("lovesGiftType"))) + " " +
                             std::to_string(num(f.field("likesGiftType1"))) + " " +
                             std::to_string(num(f.field("likesGiftType2"))) + " " +
                             std::to_string(num(f.field("uniqueGiftType"))) + " " +
                             std::to_string(num(f.field("lovesFoodType"))) + " " +
                             std::to_string(num(f.field("likesFoodType"))) + "\n";
                // Her profile (the phone's profile app): "profile
                // <alcohol tolerance> <most desired trait> <least desired trait>
                // <favorite drink>" (the trait and drink names as their
                // definitions have them; the profile titleizes them), "detail
                // <index> <text>" (the PC's detail order) and "collection <item
                // ids>" (her 24 collection items in order: the save's
                // collection holds these indexes).
                {
                    auto def_name = [&](const ScriptValue* v) -> std::string {
                        if (!v || v->type != ScriptValue::Type::PPtr || v->pptr.null()) return "-";
                        ScriptRead d = read_mono_behaviour(set, set.resolve(def_ref.file, v->pptr));
                        const ScriptValue* n = d.fields.field("name");
                        return n && !n->s.empty() ? n->s : std::string("-");
                    };
                    girls_txt += "profile " + std::to_string(num(f.field("alcoholTolerance"))) + " " +
                                 def_name(f.field("mostDesiredTrait")) + " " + def_name(f.field("leastDesiredTrait")) + " " +
                                 def_name(f.field("favDrink")) + "\n";
                    // Her favourite drink's item and whether she drinks anywhere
                    // (favDrink, drinksAnytime; giving items).
                    girls_txt += "drink " + std::to_string(def_id(f.field("favDrink"), def_ref.file)) + " " +
                                 std::to_string(num(f.field("drinksAnytime"))) + "\n";
                    if (const ScriptValue* dl = f.field("details")) {
                        for (std::size_t k = 0; k < dl->items.size(); ++k) {
                            girls_txt += "detail " + std::to_string(k) + " " + dl->items[k].s + "\n";
                        }
                    }
                    if (const ScriptValue* cl = f.field("collection")) {
                        std::string ids;
                        for (const ScriptValue& it : cl->items) {
                            long long iid = -1;
                            if (it.type == ScriptValue::Type::PPtr && !it.pptr.null()) {
                                ScriptRead idef = read_mono_behaviour(set, set.resolve(def_ref.file, it.pptr));
                                if (const ScriptValue* v = idef.fields.field("id")) iid = v->i;
                            }
                            ids += " " + std::to_string(iid);
                        }
                        girls_txt += "collection" + ids + "\n";
                    }
                }
                // Where and when she's met (Girl Finder and travel):
                // introLocation (a location id, -1 none), introDaytime,
                // and leavesTown / secretGirl. (Her week: the schedule lines.)
                {
                    auto location_id = [&](const ScriptValue* v) -> long long {
                        if (!v || v->type != ScriptValue::Type::PPtr || v->pptr.null()) return -1;
                        ScriptRead l = read_mono_behaviour(set, set.resolve(def_ref.file, v->pptr));
                        const ScriptValue* lid = l.fields.field("id");
                        return lid ? lid->i : -1;
                    };
                    // Her unique gifts in order (uniqueGiftList: the Store's unique
                    // tab offers each girl's first she hasn't had), item ids.
                    if (const ScriptValue* ul = f.field("uniqueGiftList")) {
                        std::string ids;
                        for (const ScriptValue& it : ul->items) {
                            if (it.type != ScriptValue::Type::PPtr || it.pptr.null()) continue;
                            ScriptRead idef = read_mono_behaviour(set, set.resolve(def_ref.file, it.pptr));
                            if (const ScriptValue* iid = idef.fields.field("id")) ids += " " + std::to_string(iid->i);
                        }
                        girls_txt += "uniquegifts" + ids + "\n";
                    }
                    girls_txt += "intro " + std::to_string(location_id(f.field("introLocation"))) + " " +
                                 std::to_string(num(f.field("introDaytime"))) + " " + std::to_string(num(f.field("leavesTown"))) +
                                 " " + std::to_string(num(f.field("secretGirl"))) + "\n";
                }
                for (const char* list : {"hairstyles", "outfits"}) {
                    if (const ScriptValue* l = f.field(list)) {
                        for (const ScriptValue& h : l->items) {
                            const ScriptValue* sn = h.field("styleName");
                            girls_txt += std::string(list[0] == 'h' ? "hairstyle " : "outfit ") +
                                         std::to_string(num(h.field("artIndex"))) + " " + (sn ? sn->s : std::string()) + "\n";
                        }
                    }
                }
                // Her outfit on each date (dateLocations, as the PC's
                // girl drawing reads it): date <location id> <daytime> <outfit index>
                if (const ScriptValue* dates = f.field("dateLocations")) {
                    for (const ScriptValue& d : dates->items) {
                        const ScriptValue* loc = d.field("location");
                        if (!loc || loc->type != ScriptValue::Type::PPtr || loc->pptr.null()) continue;
                        ScriptRead ld = read_mono_behaviour(set, set.resolve(def_ref.file, loc->pptr));
                        const ScriptValue* lid = ld.fields.field("id");
                        if (!lid) continue;
                        girls_txt += "date " + std::to_string(lid->i) + " " + std::to_string(num(d.field("daytime"))) + " " +
                                     std::to_string(num(d.field("outfit"))) + "\n";
                    }
                }
                // Where she is each weekday and time of day (her schedule,
                // as the PC's where-is-she check reads it; the Girl Finder's
                // count): schedule <weekday> <daytime> <location id, -1 none>
                if (const ScriptValue* days = f.field("schedule")) {
                    for (std::size_t w = 0; w < days->items.size(); ++w) {
                        const ScriptValue* times = days->items[w].field("daytimes");
                        if (!times) continue;
                        for (std::size_t t = 0; t < times->items.size(); ++t) {
                            long long id = -1;
                            const ScriptValue* loc = times->items[t].field("location");
                            if (loc && loc->type == ScriptValue::Type::PPtr && !loc->pptr.null()) {
                                ScriptRead ld = read_mono_behaviour(set, set.resolve(def_ref.file, loc->pptr));
                                if (const ScriptValue* lid = ld.fields.field("id")) id = lid->i;
                            }
                            girls_txt += "schedule " + std::to_string(w) + " " + std::to_string(t) + " " + std::to_string(id) + "\n";
                        }
                    }
                }
                // talk.txt (Talk With Her): her talk scenes
                // (talkQueries / talkQuizzes / talkQuestions)
                // as the PC plays them; the reaction lines they use
                // are written after every girl.
                talk_txt += "girl " + std::to_string(id->i) + "\n";
                for (const auto& [field, kind] : {std::pair<const char*, const char*>{"talkQueries", "query"},
                                                  std::pair<const char*, const char*>{"talkQuizzes", "quiz"},
                                                  std::pair<const char*, const char*>{"talkQuestions", "question"}}) {
                    const ScriptValue* list = f.field(field);
                    if (!list) continue;
                    int index = 0;
                    for (const ScriptValue& sc : list->items) {
                        if (sc.type != ScriptValue::Type::PPtr || sc.pptr.null()) continue;
                        ScriptRead sd = read_mono_behaviour(set, set.resolve(def_ref.file, sc.pptr));
                        talk_txt += std::string("scene ") + kind + " " + std::to_string(index++) + "\n";
                        if (const ScriptValue* conds = sd.fields.field("conditions")) {
                            for (const ScriptValue& c : conds->items) talk_txt += "cond " + talk_condition(c, def_ref.file) + "\n";
                        }
                        talk_steps(sd.fields.field("steps"), def_ref.file);
                        talk_txt += "endscene\n";
                        ++talk_scene_count;
                    }
                }
                if (const ScriptValue* pieces = f.field("pieces")) {
                    int index = 0;
                    for (const ScriptValue& pc : pieces->items) {
                        // piece <index> <type> <layer> <expression> <show chance> <hide on dates> <underwear>
                        //   <limit to outfits|-> <art count> (<sprite> <x> <y>)... <name>
                        const ScriptValue* limit = pc.field("limitToOutfits");
                        const ScriptValue* chance = pc.field("showChance");
                        char show[32];
                        std::snprintf(show, sizeof show, "%g", chance ? chance->f : 0.0);
                        std::string line = "piece " + std::to_string(index++) + " " + std::to_string(num(pc.field("type"))) + " " +
                                           std::to_string(num(pc.field("layer"))) + " " +
                                           std::to_string(num(pc.field("expressionType"))) + " " + show + " " +
                                           std::to_string(num(pc.field("hideOnDates"))) + " " +
                                           std::to_string(num(pc.field("underwear"))) + " " +
                                           (limit && !limit->s.empty() ? limit->s : std::string("-"));
                        const ScriptValue* arts = pc.field("art");
                        line += " " + std::to_string(arts ? arts->items.size() : 0);
                        if (arts) {
                            for (const ScriptValue& a : arts->items) line += " " + art_text(&a);
                        }
                        const ScriptValue* pn = pc.field("name");
                        line += " " + (pn ? pn->s : std::string()) + "\n";
                        girls_txt += line;
                    }
                }
            } else {
                const ScriptValue& f = def.fields;
                const ScriptValue* col = f.field("spriteCollectionName");
                const ScriptValue* yoff = f.field("backgroundYOffset");
                char y[32];
                std::snprintf(y, sizeof y, "%g", yoff ? yoff->f : 0.0);
                locations_txt += "location " + std::to_string(id->i) + " " + std::to_string(num(f.field("type"))) + " " +
                                 (col && !col->s.empty() ? col->s : std::string("-")) + " " +
                                 std::to_string(num(f.field("outfitOverride"))) + " " +
                                 std::to_string(num(f.field("bonusRoundLocation"))) + " " + y + " " + name->s + "\n";
                // Travel's facts: "flags <drinking 0/1> <post bonus
                // round 0/1> <outdoor 0/1>" (drinkingLocation: Kyu's night text;
                // postBonusRoundLocation; outdoorLocation: Momo's reveal).
                locations_txt += "flags " + std::to_string(num(f.field("drinkingLocation"))) + " " +
                                 std::to_string(num(f.field("postBonusRoundLocation"))) + " " +
                                 std::to_string(num(f.field("outdoorLocation"))) + "\n";
                if (const ScriptValue* bgs = f.field("backgrounds")) {
                    for (const ScriptValue& b : bgs->items) {
                        const ScriptValue* bn = b.field("backgroundName");
                        locations_txt += "background " + std::to_string(num(b.field("daytime"))) + " " +
                                         (bn && !bn->s.empty() ? bn->s : std::string("-")) + "\n";
                        // Its puzzle grid's art (a date's): "grid <daytime>
                        // <puzzleGridBackgroundName> <puzzleGridBorderName>" ("-" none).
                        {
                            const ScriptValue* gb = b.field("puzzleGridBackgroundName");
                            const ScriptValue* gr = b.field("puzzleGridBorderName");
                            if (gb && !gb->s.empty()) {
                                locations_txt += "grid " + std::to_string(num(b.field("daytime"))) + " " + gb->s + " " +
                                                 (gr && !gr->s.empty() ? gr->s : std::string("-")) + "\n";
                            }
                        }
                        // Its music (musicDefinition, musicVolume).
                        const std::string clip = audio_clip_name(set, def_ref.file, b.field("musicDefinition"));
                        const ScriptValue* mv = b.field("musicVolume");
                        char vol[32];
                        std::snprintf(vol, sizeof vol, "%g", mv ? mv->f : 1.0);
                        if (!clip.empty()) {
                            sounds_txt += "music " + std::to_string(id->i) + " " + std::to_string(num(b.field("daytime"))) +
                                          " " + clip + " " + vol + "\n";
                        }
                    }
                }
            }
            names += (girl ? "girl " : "location ") + std::to_string(id->i) + " " + name->s + "\n";
            ++(girl ? girl_count : location_count);
            if (girl) {
                // Her intro scene (introScene; meeting girls): "scene intro
                // <girl id>", its steps as talk.txt's,
                // played at your first arrival where she is.
                const ScriptValue* sp = def.fields.field("introScene");
                if (sp && sp->type == ScriptValue::Type::PPtr && !sp->pptr.null()) {
                    const UnityRef ref = set.resolve(def_ref.file, sp->pptr);
                    ScriptRead sc = read_mono_behaviour(set, ref);
                    std::string kept;
                    kept.swap(talk_txt);
                    talk_txt += "scene intro " + std::to_string(id->i) + "\n";
                    talk_steps(sc.fields.field("steps"), ref.file);
                    talk_txt += "endscene\n";
                    intro_scenes_txt += talk_txt;
                    talk_txt.swap(kept);
                }
            }
            if (girl) {
                // photos.txt: her photos for the gallery.
                // Her surname is the first of her profile details.
                const ScriptValue* details = def.fields.field("details");
                const ScriptValue* last = details && !details->items.empty() ? &details->items[0] : nullptr;
                const ScriptValue* col = def.fields.field("photosSpriteCollectionName");
                photos += "girl " + std::to_string(id->i) + " " + (col ? col->s : std::string("-")) + " " + name->s +
                          (last && !last->s.empty() ? " " + last->s : std::string()) + "\n";
                if (const ScriptValue* list = def.fields.field("photos")) {
                    for (const ScriptValue& p : list->items) {
                        auto joined = [&](const char* field) {
                            std::string out;
                            if (const ScriptValue* v = p.field(field)) {
                                for (const ScriptValue& s : v->items) out += (out.empty() ? "" : ",") + s.s;
                            }
                            return out.empty() ? std::string("-") : out;
                        };
                        const ScriptValue* alts = p.field("hasAlts");
                        const ScriptValue* count = p.field("altCount");
                        int message = -1;
                        if (const ScriptValue* m = p.field("messageDef"); m && m->type == ScriptValue::Type::PPtr && !m->pptr.null()) {
                            ScriptRead md = read_mono_behaviour(set, set.resolve(def_ref.file, m->pptr));
                            if (const ScriptValue* mid = md.fields.field("id")) message = static_cast<int>(mid->i);
                        }
                        photos += "photo " + std::to_string(alts && (alts->b || alts->i) ? 1 : 0) + " " +
                                  std::to_string(count ? count->i : 0) + " " + std::to_string(message) + " " +
                                  joined("fullSpriteName") + " " + joined("thumbnailSpriteName") + " " +
                                  joined("smallSpriteName") + "\n";
                        // When it's sent (travel): "send <at a daytime 0/1>
                        // <daytime>" (sendAtDaytime, sendDaytime).
                        photos += "send " + std::to_string(num(p.field("sendAtDaytime"))) + " " +
                                  std::to_string(num(p.field("sendDaytime"))) + "\n";
                        ++photo_count;
                    }
                }
            }
        }
        break;
    }
    // scenes.txt: the PC's scripted scenes outside Talk
    // With Her: "scene opening <0..3>" (the girl panel's openingScenes, one
    // an arrival while the tutorial runs) and "scene ending", each's steps
    // as talk.txt writes them, then "endscene".
    std::string scenes_txt = "# Scripted scenes: each girl's opening scenes and the ending.\n";
    int scene_count = 0;
    for (const UnityObject& o : set.file(main).objects()) {
        if (o.class_id != unity_class::kMonoBehaviour) continue;
        ScriptRead ui = read_mono_behaviour(set, {main, &o});
        if (ui.script != "UIGirl") continue;
        std::string kept;
        kept.swap(talk_txt); // (the step writer writes into talk_txt)
        auto scene = [&](const ScriptValue* sp, const std::string& title) {
            if (!sp || sp->type != ScriptValue::Type::PPtr || sp->pptr.null()) return;
            const UnityRef ref = set.resolve(main, sp->pptr);
            ScriptRead sc = read_mono_behaviour(set, ref);
            talk_txt += "scene " + title + "\n";
            talk_steps(sc.fields.field("steps"), ref.file);
            talk_txt += "endscene\n";
            ++scene_count;
        };
        if (const ScriptValue* list = ui.fields.field("openingScenes")) {
            for (std::size_t k = 0; k < list->items.size(); ++k) scene(&list->items[k], "opening " + std::to_string(k));
        }
        scene(ui.fields.field("endingScene"), "ending");
        scenes_txt += talk_txt;
        talk_txt.swap(kept);
        break;
    }
    scenes_txt += intro_scenes_txt; // the girls' intro scenes (read with their definitions)
    // talk.txt: the girl panel's reaction keys (kTriggerKeys below, in the
    // main scene), then every reaction the scenes use: "reactions <id>
    // <skippable>", per line set "set <index>", per line and girl "rline
    // <line> <girl id>" and the line (each per-girl entry's dialogLine, by
    // girl id - 1).
    for (const UnityObject& o : set.file(main).objects()) {
        if (o.class_id != unity_class::kMonoBehaviour) continue;
        ScriptRead ui = read_mono_behaviour(set, {main, &o});
        if (ui.script != "UIGirl") continue;
        // The girl panel's sounds (UIGirl): "ui UIGirl.<field> <clip>", the boops "boop <clip>".
        for (const char* field : {"pickUpItemSound", "itemGiveSuccessSound", "itemGiveFailureSound", "talkBadChoiceSound",
                                  "extraResourceFlourishSound"}) {
            const std::string clip = audio_clip_name(set, main, ui.fields.field(field));
            if (!clip.empty()) sounds_txt += std::string("ui UIGirl.") + field + " " + clip + "\n";
        }
        if (const ScriptValue* g = ui.fields.field("girlDialogBoopSounds")) {
            if (const ScriptValue* defs = g->field("audioDefs")) {
                for (const ScriptValue& d : defs->items) {
                    const std::string clip = audio_clip_name(set, main, &d);
                    if (!clip.empty()) sounds_txt += "boop " + clip + "\n";
                }
            }
        }
        // Her hungry line, and (travel) her greeting on arriving
        // and goodbye on leaving: a line set by daytime (the greeting's 5th:
        // the morning after a bonus round). "hungry|greeting|valediction <id>".
        // The date's: her inventory-full line, her
        // answer to Ask on Date, her greeting at the date (a set per date
        // location, the 13th the bonus round's) and her goodbye after it (sets:
        // won, lost, on to the bonus round): "inventoryfull|askondate|
        // dategreeting|datevalediction <id>".
        struct TriggerKey {
            const char* field;
            const char* key;
        };
        // The secret girls' facts (girls.txt "secrets <Kyu> <Venus>
        // <Celeste> <Momo> <Celeste's place> <weird thing> <bag of fish> <love
        // potion> <magazine> <tissue box> <plushie>": the girl panel's definitions).
        {
            std::string line = "secrets";
            for (const char* field : {"fairyGirlDef", "goddessGirlDef", "alienGirlDef", "catGirlDef", "alienGirlLocation", "weirdThingDef",
                                      "bagOfFishDef", "lovePotionDef", "dirtyMagazineDef", "tissueBoxDef", "kyuPlushieDef"}) {
                line += " " + std::to_string(def_id(ui.fields.field(field), main));
            }
            girls_txt += line + "\n";
        }
        static const TriggerKey kTriggerKeys[] = {
            {"isHungryDialogTrigger", "hungry "},           {"greetingDialogTrigger", "greeting "},
            {"valedictionDialogTrigger", "valediction "},   {"inventoryFullDialogTrigger", "inventoryfull "},
            {"askOnDateDialogTrigger", "askondate "},       {"dateGreetingDialogTrigger", "dategreeting "},
            {"dateValedictionDialogTrigger", "datevalediction "},
            {"givenDateGiftDialogTrigger", "givendategift "},
            {"matchTokenDialogTrigger", "matchtoken "},
            {"sexualSoundsDialogTrigger", "sexualsounds "}, // the bonus round's sounds
            // Giving items (as the PC gives them): food, drinks, gifts.
            {"givenFoodDialogTrigger", "givenfood "},
            {"givenDrinkDialogTrigger", "givendrink "},
            {"givenGiftDialogTrigger", "givengift "},
            {"kyuSpecialDialogTrigger", "kyuspecial "}, // the panties turned in (a set a girl, 12 Alpha Mode), 13 her plushie
        };
        for (const TriggerKey& tk : kTriggerKeys) {
            const ScriptValue* hp = ui.fields.field(tk.field);
            if (!hp || hp->type != ScriptValue::Type::PPtr || hp->pptr.null()) continue;
            const UnityRef ref = set.resolve(main, hp->pptr);
            ScriptRead td = read_mono_behaviour(set, ref);
            if (const ScriptValue* v = td.fields.field("id")) {
                talk_triggers.emplace(v->i, ref);
                talk_txt += tk.key + std::to_string(v->i) + "\n";
            }
        }
        // The item-give trail (itemGiveEnergyTrail): its surge on her
        // stands in for a date gift's trails' (the PC overrides theirs).
        if (const int give = ability_trail(main, ui.fields.field("itemGiveEnergyTrail")); give >= 0) {
            abilities_txt += "givetrail " + std::to_string(give) + "\n";
        }
        // Giving items in a scene (as the PC gives them): the
        // trails of food, drinks, gifts and unique gifts, their end on her.
        for (const auto& [field, key] : {std::pair<const char*, const char*>{"itemGiveFoodEnergyTrail", "foodtrail "},
                                         std::pair<const char*, const char*>{"itemGiveDrinkEnergyTrail", "drinktrail "},
                                         std::pair<const char*, const char*>{"itemGiveGiftEnergyTrail", "gifttrail "},
                                         std::pair<const char*, const char*>{"itemGiveUniqueEnergyTrail", "uniquetrail "}}) {
            if (const int t = ability_trail(main, ui.fields.field(field)); t >= 0) abilities_txt += key + std::to_string(t) + "\n";
        }
        break;
    }
    for (int f = 0; f < set.file_count(); ++f) {
        bool found = false;
        for (const UnityObject& o : set.file(f).objects()) {
            if (o.class_id != unity_class::kMonoBehaviour) continue;
            ScriptRead t = read_mono_behaviour(set, {f, &o});
            if (t.script != "TitleScreen") continue;
            const std::string clip = audio_clip_name(set, f, t.fields.field("titleScreenMusic"));
            if (!clip.empty()) sounds_txt += "title " + clip + " 0.5\n";
            found = true;
            break;
        }
        if (found) break;
    }
    // The puzzle grid's (UIPuzzleGrid): "ui UIPuzzleGrid.<field>
    // <clip>"; its two groups (a match's by the combo count, a 4+ match's by
    // its size) as "ui UIPuzzleGrid.<group>#<index> <clip>".
    for (const UnityObject& o : set.file(main).objects()) {
        if (o.class_id != unity_class::kMonoBehaviour) continue;
        ScriptRead g = read_mono_behaviour(set, {main, &o});
        if (g.script != "UIPuzzleGrid") continue;
        for (const char* field : {"tokenPickupSound", "badMoveSound", "successSound", "failureSound", "successJackpotSound",
                                  "failureJackpotSound"}) {
            const std::string clip = audio_clip_name(set, main, g.fields.field(field));
            if (!clip.empty()) sounds_txt += std::string("ui UIPuzzleGrid.") + field + " " + clip + "\n";
        }
        for (const char* group : {"tokenMatchSounds", "tokenPowerMatchSounds"}) {
            const ScriptValue* gp = g.fields.field(group);
            const ScriptValue* defs = gp ? gp->field("audioDefs") : nullptr;
            if (!defs) continue;
            for (std::size_t k = 0; k < defs->items.size(); ++k) {
                const std::string clip = audio_clip_name(set, main, &defs->items[k]);
                if (!clip.empty()) sounds_txt += std::string("ui UIPuzzleGrid.") + group + "#" + std::to_string(k) + " " + clip + "\n";
            }
        }
        // The date's end, after the tokens in
        // puzzle.txt: the money label's font and its trail to her, "jackpot
        // <font>" then the trail's lines; the notifier's sparkle, "notifier
        // <emitter> <group>" (names as effects.txt's, "-" none).
        auto def_name = [&](const char* field) {
            const ScriptValue* p = g.fields.field(field);
            if (!p || p->type != ScriptValue::Type::PPtr || p->pptr.null()) return std::string("-");
            const std::string n = read_mono_behaviour(set, set.resolve(main, p->pptr)).header.name;
            return n.empty() ? std::string("-") : n;
        };
        if (const ScriptValue* jf = g.fields.field("jackpotEffectFont"); jf && jf->type == ScriptValue::Type::PPtr && !jf->pptr.null()) {
            const std::string font = font_texture_name(set, set.resolve(main, jf->pptr));
            puzzle_txt += "jackpot " + (font.empty() ? std::string("-") : font) + "\n";
            if (const ScriptValue* jt = g.fields.field("jackpotEnergyTrail"); jt && jt->type == ScriptValue::Type::PPtr && !jt->pptr.null()) {
                puzzle_txt += trail_text(set.resolve(main, jt->pptr));
            }
        }
        puzzle_txt += "notifier " + def_name("notifierEffectEmitter") + " " + def_name("notifierEffectSpriteGroup") + "\n";
        break;
    }
    // The photo gallery's (UIPhotoGallery): "ui UIPhotoGallery.<field> <clip>".
    for (const UnityObject& o : set.file(main).objects()) {
        if (o.class_id != unity_class::kMonoBehaviour) continue;
        ScriptRead g = read_mono_behaviour(set, {main, &o});
        if (g.script != "UIPhotoGallery") continue;
        for (const char* field : {"openSound", "flipSound", "closeSound"}) {
            const std::string clip = audio_clip_name(set, main, g.fields.field(field));
            if (!clip.empty()) sounds_txt += std::string("ui UIPhotoGallery.") + field + " " + clip + "\n";
        }
        break;
    }
    // The phone's Inventory app's (InventoryCellApp, a prefab in
    // sharedassets0): "ui InventoryCellApp.<field> <clip>".
    if (const int shared = set.find_file("sharedassets0.assets"); shared >= 0) {
        for (const UnityObject& o : set.file(shared).objects()) {
            if (o.class_id != unity_class::kMonoBehaviour) continue;
            ScriptRead g = read_mono_behaviour(set, {shared, &o});
            if (g.script != "InventoryCellApp") continue;
            for (const char* field : {"itemPickUpSound", "itemPutDownSound", "itemTossSound", "openPresentSound"}) {
                const std::string clip = audio_clip_name(set, shared, g.fields.field(field));
                if (!clip.empty()) sounds_txt += std::string("ui InventoryCellApp.") + field + " " + clip + "\n";
            }
            break;
        }
        // The Store's (StoreCellApp): "ui StoreCellApp.purchaseItemSound <clip>".
        for (const UnityObject& o : set.file(shared).objects()) {
            if (o.class_id != unity_class::kMonoBehaviour) continue;
            ScriptRead g = read_mono_behaviour(set, {shared, &o});
            if (g.script != "StoreCellApp") continue;
            const std::string clip = audio_clip_name(set, shared, g.fields.field("purchaseItemSound"));
            if (!clip.empty()) sounds_txt += "ui StoreCellApp.purchaseItemSound " + clip + "\n";
            break;
        }
        // Her profile's (GirlProfileCellApp): ordering a
        // collection item after the ending, "ui GirlProfileCellApp.orderItemSound <clip>".
        for (const UnityObject& o : set.file(shared).objects()) {
            if (o.class_id != unity_class::kMonoBehaviour) continue;
            ScriptRead g = read_mono_behaviour(set, {shared, &o});
            if (g.script != "GirlProfileCellApp") continue;
            const std::string clip = audio_clip_name(set, shared, g.fields.field("orderItemSound"));
            if (!clip.empty()) sounds_txt += "ui GirlProfileCellApp.orderItemSound " + clip + "\n";
            break;
        }
        // The Traits app's (TraitsCellApp): an upgrade bought,
        // "ui TraitsCellApp.upgradeTraitSound <clip>".
        for (const UnityObject& o : set.file(shared).objects()) {
            if (o.class_id != unity_class::kMonoBehaviour) continue;
            ScriptRead g = read_mono_behaviour(set, {shared, &o});
            if (g.script != "TraitsCellApp") continue;
            const std::string clip = audio_clip_name(set, shared, g.fields.field("upgradeTraitSound"));
            if (!clip.empty()) sounds_txt += "ui TraitsCellApp.upgradeTraitSound " + clip + "\n";
            break;
        }
    }
    // The HunieBee phone's (UICellPhone): "ui UICellPhone.<field> <clip>".
    for (const UnityObject& o : set.file(main).objects()) {
        if (o.class_id != unity_class::kMonoBehaviour) continue;
        ScriptRead g = read_mono_behaviour(set, {main, &o});
        if (g.script != "UICellPhone") continue;
        for (const char* field : {"openSound", "closeSound", "notificationSound"}) {
            const std::string clip = audio_clip_name(set, main, g.fields.field(field));
            if (!clip.empty()) sounds_txt += std::string("ui UICellPhone.") + field + " " + clip + "\n";
        }
        break;
    }
    int talk_line_count = 0;
    for (const auto& [tid, ref] : talk_triggers) {
        ScriptRead td = read_mono_behaviour(set, ref);
        // reactions <id> <skippable>: a skippable one is read as a scene line
        // (the PC plays it as a passive one when it isn't).
        const ScriptValue* skip = td.fields.field("skippable");
        talk_txt += "reactions " + std::to_string(tid) + " " + std::to_string(skip && skip->b ? 1 : 0) + "\n";
        const ScriptValue* sets = td.fields.field("lineSets");
        if (!sets) continue;
        for (std::size_t si = 0; si < sets->items.size(); ++si) {
            talk_txt += "set " + std::to_string(si) + "\n";
            const ScriptValue* lines = sets->items[si].field("lines");
            if (!lines) continue;
            for (std::size_t li = 0; li < lines->items.size(); ++li) {
                const ScriptValue* per_girl = lines->items[li].field("dialogLine");
                if (!per_girl) continue;
                for (std::size_t g = 0; g < per_girl->items.size(); ++g) {
                    talk_txt += "rline " + std::to_string(li) + " " + std::to_string(g + 1) + "\n";
                    talk_line(&per_girl->items[g], ref.file, &talk_txt);
                    ++talk_line_count;
                }
            }
        }
    }
    appendf(report, "scenes: %d (the opening, the ending)\n", scene_count);
    appendf(report, "abilities: %d (date gifts), %zu trails\n", ability_count, ability_trail_refs.size());
    appendf(report, "talk: %d scenes, %zu reaction sets, %d reaction lines, %d voiced lines\n", talk_scene_count,
            talk_triggers.size(), talk_line_count, voiced_lines);
    for (const auto& [file, text] : {std::pair<std::string, std::string*>{"girls.txt", &girls_txt},
                                     std::pair<std::string, std::string*>{"talk.txt", &talk_txt},
                                     std::pair<std::string, std::string*>{"scenes.txt", &scenes_txt},
                                     std::pair<std::string, std::string*>{"locations.txt", &locations_txt},
                                     std::pair<std::string, std::string*>{"items.txt", &items_txt},
                                     std::pair<std::string, std::string*>{"puzzle.txt", &puzzle_txt},
                                     std::pair<std::string, std::string*>{"abilities.txt", &abilities_txt},
                                     std::pair<std::string, std::string*>{"messages.txt", &messages_txt},
                                     std::pair<std::string, std::string*>{"sounds.txt", &sounds_txt},
                                     std::pair<std::string, std::string*>{"effects.txt", &effects_txt}}) {
        const std::string path = out_dir + "/" + file;
        std::FILE* f = std::fopen(path.c_str(), "wb");
        if (!f || std::fwrite(text->data(), 1, text->size(), f) != text->size()) {
            if (f) std::fclose(f);
            return fail(error, "can't write " + path);
        }
        std::fclose(f);
    }
    const std::string photos_path = out_dir + "/photos.txt";
    std::FILE* pf = std::fopen(photos_path.c_str(), "wb");
    if (!pf || std::fwrite(photos.data(), 1, photos.size(), pf) != photos.size()) {
        if (pf) std::fclose(pf);
        return fail(error, "can't write " + photos_path);
    }
    std::fclose(pf);
    appendf(report, "photos: %d\n", photo_count);
    const std::string names_path = out_dir + "/names.txt";
    std::FILE* nf = std::fopen(names_path.c_str(), "wb");
    if (!nf || std::fwrite(names.data(), 1, names.size(), nf) != names.size()) {
        if (nf) std::fclose(nf);
        return fail(error, "can't write " + names_path);
    }
    std::fclose(nf);
    appendf(report, "names: %d girls, %d locations\n", girl_count, location_count);
    return true;
}

// ---- Scene ---------------------------------------------------------------------

// The page cache (SceneConvertOptions::cache_dir): <dir>/<key>.bin, the key
// a 64-bit hash of the page's size, format, pixels and the encoder version.
constexpr std::uint32_t kEncoderVersion = 1; // bump when encode_page's output changes
std::string page_cache_path(const std::string& dir, const Image& page, PageFormat format) {
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&](std::uint64_t v) {
        for (int i = 0; i < 8; ++i) h = (h ^ ((v >> (8 * i)) & 0xFF)) * 1099511628211ull;
    };
    mix(kEncoderVersion);
    mix(static_cast<std::uint64_t>(format));
    mix(static_cast<std::uint64_t>(page.width) << 32 | static_cast<std::uint32_t>(page.height));
    for (std::uint8_t b : page.rgba) h = (h ^ b) * 1099511628211ull;
    char name[32];
    std::snprintf(name, sizeof name, "%016llx.bin", static_cast<unsigned long long>(h));
    return dir + "/" + name;
}

void encode_page_cached(const std::string& dir, const Image& page, PageFormat format, std::vector<std::uint8_t>* out,
                        int* hits) {
    if (dir.empty()) {
        encode_page(page, format, out);
        return;
    }
    const std::string path = page_cache_path(dir, page, format);
    const std::size_t want = encoded_size(format, page.width, page.height);
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
        out->resize(want);
        const bool ok = std::fread(out->data(), 1, want, f) == want && std::fgetc(f) == EOF;
        std::fclose(f);
        if (ok) {
            ++*hits;
            // Marked as used now: Nectar Setup deletes the pages a convert
            // didn't use (older than its start), so the cache doesn't grow.
            std::error_code ec;
            fs::last_write_time(path, fs::file_time_type::clock::now(), ec);
            return;
        }
    }
    encode_page(page, format, out);
    std::error_code ec;
    fs::create_directories(dir, ec);
    const std::string temp = path + ".tmp";
    if (std::FILE* f = std::fopen(temp.c_str(), "wb")) {
        const bool ok = std::fwrite(out->data(), 1, out->size(), f) == out->size();
        std::fclose(f);
        if (ok) fs::rename(temp, path, ec);
        else fs::remove(temp, ec);
    }
}

bool convert_scene(const AssetSet& set, const SceneConvertOptions& opt, std::string* report, std::string* error) {
    // Where the time goes (in the report): assembling sprites from the game's
    // atlases, scaling and sharpening them per variant, encoding the pages.
    using Clock = std::chrono::steady_clock;
    const Clock::time_point t_start = Clock::now();
    double t_assemble = 0, t_scale = 0, t_encode = 0;
    int cache_hits = 0, page_count = 0;
    // A mod pass: which collections the mod's files change.
    std::set<int> patched_collections;
    if (!opt.mod_name.empty() && !opt.mod_set) return fail(error, "mod pass without the mod's files");
    // The options' extra sprites, and the layout's crops (added with the
    // layout's sprites).
    std::vector<SceneConvertOptions::ExtraSprite> extras = opt.extra_sprites;
    auto seconds_since = [](Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); };
    // Rules and layout.
    std::vector<ClassRule> rules;
    if (!parse_rules(opt.art_classes_text, &rules, error)) return false;
    LayoutData layout;
    formats::LayoutError lerr;
    if (!formats::parse_layout(opt.layout_text.data(), opt.layout_text.size(), &layout, &lerr)) {
        return fail(error, "layout line " + std::to_string(lerr.line) + ": " + lerr.message);
    }

    // The prefab, through the Resources index.
    UnityRef root;
    auto find_resource = [&](const std::string& path) {
        UnityRef found;
        int main = set.find_file("mainData");
        for (const UnityObject& o : set.file(main).objects()) {
            if (o.class_id != unity_class::kResourceManager) continue;
            std::vector<std::uint8_t> bytes;
            std::vector<ResourceEntry> entries;
            set.read({main, &o}, &bytes);
            ByteReader r(bytes.data(), bytes.size());
            read_resource_manager(r, &entries);
            for (const ResourceEntry& e : entries) {
                if (e.path == path) found = set.resolve(main, e.object);
            }
        }
        return found;
    };
    // A Resources path, or "<file>:<pathID>" / "<file>:<GameObject name>" for
    // one that isn't in Resources (the game's main scene: mainData:Stage, whose
    // path id differs between the game's builds: 275 in 1.2.0, 274 January 23's).
    if (const std::size_t colon = opt.resource_path.rfind(':'); colon != std::string::npos) {
        const int file = set.find_file(opt.resource_path.substr(0, colon));
        const char* id = opt.resource_path.c_str() + colon + 1;
        char* end = nullptr;
        const long n = std::strtol(id, &end, 10);
        if (file >= 0 && end != id && *end == 0) {
            root = set.ref(file, static_cast<std::int32_t>(n));
        } else if (file >= 0) {
            for (const UnityObject& o : set.file(file).objects()) {
                if (o.class_id != unity_class::kGameObject) continue;
                std::vector<std::uint8_t> b;
                if (!set.read({file, &o}, &b)) continue;
                ByteReader r(b.data(), b.size());
                GameObject go;
                if (read_game_object(r, &go) && go.name == id) {
                    root = UnityRef{file, &o};
                    break;
                }
            }
        }
    } else {
        root = find_resource(opt.resource_path);
    }
    if (!root.valid()) return fail(error, "no Resources entry or object '" + opt.resource_path + "'");
    std::vector<PrefabNode> nodes;
    if (!load_prefab(set, root, &nodes, error)) return false;

    // Prefabs the game adds at runtime, as children of their node.
    for (const auto& [at, resource] : opt.attach) {
        // ("" attaches it to the root itself: the credits.)
        const std::string parent_path = at.empty() ? nodes[0].path : nodes[0].path + "/" + at;
        int parent = -1;
        for (std::size_t i = 0; i < nodes.size() && parent < 0; ++i) {
            if (nodes[i].path == parent_path) parent = static_cast<int>(i);
        }
        if (parent < 0) return fail(error, "attach: no node " + parent_path);
        const UnityRef ref = find_resource(resource);
        if (!ref.valid()) return fail(error, "attach: no Resources entry '" + resource + "'");
        std::vector<PrefabNode> sub;
        if (!load_prefab(set, ref, &sub, error)) return false;
        const int offset = static_cast<int>(nodes.size());
        for (PrefabNode& n : sub) {
            n.parent = n.parent < 0 ? parent : n.parent + offset;
            n.path = parent_path + "/" + n.path;
            nodes.push_back(std::move(n));
        }
    }

    // The layout's `drop` nodes left out, with their children (nothing of
    // the PC's copyright lines or credits in the converted files).
    std::size_t dropped = 0;
    {
        std::vector<bool> out(nodes.size(), false);
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            auto it = layout.nodes.find(nodes[i].path);
            out[i] = (it != layout.nodes.end() && it->second.drop) ||
                     (nodes[i].parent >= 0 && out[static_cast<std::size_t>(nodes[i].parent)]);
        }
        std::vector<int> index(nodes.size(), -1);
        std::vector<PrefabNode> kept;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (out[i]) {
                ++dropped;
                continue;
            }
            index[i] = static_cast<int>(kept.size());
            kept.push_back(std::move(nodes[i]));
        }
        for (PrefabNode& n : kept) n.parent = n.parent >= 0 ? index[static_cast<std::size_t>(n.parent)] : -1;
        nodes = std::move(kept);
    }

    std::string rep;
    appendf(&rep, "scene %s (%s): %zu nodes\n", opt.scene_name.c_str(), opt.resource_path.c_str(), nodes.size());
    if (dropped) appendf(&rep, "layout drop: %zu nodes left out\n", dropped);

    // Sprites the layout adds: new children of the root.
    if (!layout.sprites.empty()) {
        const std::map<std::string, UnityRef> by_name = find_collections(set);
        for (const LayoutData::Added& a : layout.sprites) {
            auto it = by_name.find(a.collection);
            if (it == by_name.end()) return fail(error, "layout sprite " + a.name + ": no collection " + a.collection);
            ScriptRead col = read_mono_behaviour(set, it->second);
            int id = -1;
            if (const ScriptValue* defs = col.fields.field("spriteDefinitions")) {
                for (std::size_t d = 0; d < defs->items.size() && id < 0; ++d) {
                    const ScriptValue* nm = defs->items[d].field("name");
                    if (nm && nm->s == a.sprite) id = static_cast<int>(d);
                }
            }
            if (id < 0) return fail(error, "layout sprite " + a.name + ": no sprite " + a.sprite + " in " + a.collection);
            if (!a.file.empty()) {
                // A picture of Nectar's own at its pixel size (layout file=).
                const std::string name = a.sprite + "@file:" + a.file;
                int index = -1, before = 0;
                for (const SceneConvertOptions::ExtraSprite& x : extras) {
                    if (x.collection != a.collection) continue;
                    if (x.name == name) index = before;
                    ++before;
                }
                if (index < 0) {
                    SceneConvertOptions::ExtraSprite x{a.collection, name, a.sprite, a.file};
                    x.own_screen = a.keys.has_screen ? static_cast<int>(a.keys.screen) : 1;
                    extras.push_back(x);
                    index = before;
                }
                const ScriptValue* defs = col.fields.field("spriteDefinitions");
                id = static_cast<int>(defs ? defs->items.size() : 0) + index;
            } else if (a.has_crop || a.has_slice || a.has_darkkey || a.has_tint || a.has_outline || a.has_extend || a.has_checker ||
                       a.has_fillshade || a.has_phone) {
                // A sprite of its own, added to the collection when it is
                // read: its id comes after the collection's own and the
                // extras before it. Effects alone (no crop=):
                // the whole sprite with them.
                char name[160];
                std::snprintf(name, sizeof name, "%s@%g,%g,%g,%g", a.sprite.c_str(), a.crop[0], a.crop[1], a.crop[2], a.crop[3]);
                if (a.has_slice) {
                    const std::size_t len = std::strlen(name);
                    std::snprintf(name + len, sizeof name - len, "#%g,%g,%g,%g,%g,%g", a.slice[0], a.slice[1], a.slice[2],
                                  a.slice[3], a.slice[4], a.slice[5]);
                }
                // The effects make a sprite of their own too.
                if (a.has_extend) {
                    const std::size_t len = std::strlen(name);
                    std::snprintf(name + len, sizeof name - len, "~e%g,%g,%g,%g,%g,%g", a.extend[0], a.extend[1],
                                  a.extend[2], a.extend[3], a.extend[4], a.extend[5]);
                }
                if (a.has_darkkey) {
                    const std::size_t len = std::strlen(name);
                    std::snprintf(name + len, sizeof name - len, "~d%g,%g", a.darkkey[0], a.darkkey[1]);
                }
                if (a.has_tint) {
                    const std::size_t len = std::strlen(name);
                    std::snprintf(name + len, sizeof name - len, "~t%02x%02x%02x%02x%02x%02x", a.tint[0], a.tint[1], a.tint[2],
                                  a.tint[3], a.tint[4], a.tint[5]);
                }
                if (a.has_outline) {
                    const std::size_t len = std::strlen(name);
                    std::snprintf(name + len, sizeof name - len, "~o%02x%02x%02x,%g", a.outline_color[0], a.outline_color[1],
                                  a.outline_color[2], a.outline_width);
                }
                if (a.has_checker) {
                    const std::size_t len = std::strlen(name);
                    std::snprintf(name + len, sizeof name - len, "~c%g,%g,%g,%g,%g,%g", a.checker[0], a.checker[1], a.checker[2],
                                  a.checker[3], a.checker[4], a.checker[5]);
                }
                if (a.has_fillshade) {
                    const std::size_t len = std::strlen(name);
                    std::snprintf(name + len, sizeof name - len, "~f%02x%02x%02x%02x%02x%02x", a.fillshade[0], a.fillshade[1],
                                  a.fillshade[2], a.fillshade[3], a.fillshade[4], a.fillshade[5]);
                }
                if (a.has_phone) {
                    const std::size_t len = std::strlen(name);
                    std::snprintf(name + len, sizeof name - len, "~p%g,%02x%02x%02x%02x%02x%02x", a.phone_scale, a.phone_colors[0],
                                  a.phone_colors[1], a.phone_colors[2], a.phone_colors[3], a.phone_colors[4], a.phone_colors[5]);
                }
                int index = -1, before = 0;
                for (const SceneConvertOptions::ExtraSprite& x : extras) {
                    if (x.collection != a.collection) continue;
                    if (x.name == name) index = before;
                    ++before;
                }
                if (index < 0) {
                    SceneConvertOptions::ExtraSprite x{a.collection, name, a.sprite, ""};
                    x.cut = true;
                    if (a.has_crop) std::copy(a.crop, a.crop + 4, x.rect); // else w 0: the whole sprite
                    if (a.has_slice) {
                        x.slice = true;
                        std::copy(a.slice, a.slice + 2, x.slice_size);
                        std::copy(a.slice + 2, a.slice + 6, x.border);
                    }
                    x.has_darkkey = a.has_darkkey;
                    x.has_tint = a.has_tint;
                    x.has_outline = a.has_outline;
                    x.has_extend = a.has_extend;
                    std::copy(a.darkkey, a.darkkey + 2, x.darkkey);
                    std::copy(a.tint, a.tint + 6, x.tint);
                    std::copy(a.outline_color, a.outline_color + 3, x.outline_color);
                    x.outline_width = a.outline_width;
                    std::copy(a.extend, a.extend + 6, x.extend);
                    x.has_checker = a.has_checker;
                    x.has_fillshade = a.has_fillshade;
                    x.has_phone = a.has_phone;
                    std::copy(a.checker, a.checker + 6, x.checker);
                    std::copy(a.fillshade, a.fillshade + 6, x.fillshade);
                    x.phone_scale = a.phone_scale;
                    std::copy(a.phone_colors, a.phone_colors + 6, x.phone_colors);
                    extras.push_back(x);
                    index = before;
                }
                const ScriptValue* defs = col.fields.field("spriteDefinitions");
                id = static_cast<int>(defs ? defs->items.size() : 0) + index;
            }
            PrefabNode n;
            n.name = a.name;
            n.path = nodes[0].path + "/" + a.name;
            n.parent = 0;
            if (!a.parent.empty()) {
                // A child of that node (its path from the root, as layout lines name nodes).
                int parent = -1;
                for (std::size_t k = 0; k < nodes.size() && parent < 0; ++k) {
                    if (nodes[k].path == a.parent) parent = static_cast<int>(k);
                }
                if (parent < 0) return fail(error, "layout sprite " + a.name + ": no parent node " + a.parent);
                n.parent = parent;
                n.path = a.parent + "/" + a.name;
            }
            n.position[2] = a.z;
            n.scale[0] = a.flip_x ? -1.0f : 1.0f;
            n.scale[1] = a.flip_y ? -1.0f : 1.0f;
            PrefabComponent c;
            c.class_id = unity_class::kMonoBehaviour;
            // tile=: a tiled sprite (TILE) from its top-left corner (tk2d's anchor 6).
            c.script = a.has_tile ? "tk2dTiledSprite" : "tk2dSprite";
            c.collection = it->second;
            if (a.has_tile) {
                c.fields.fields.emplace_back("_dimensions", floats_value({a.tile[0], a.tile[1]}));
                ScriptValue an;
                an.type = ScriptValue::Type::Int;
                an.i = 6;
                c.fields.fields.emplace_back("_anchor", an);
            }
            c.fields.type = ScriptValue::Type::Object;
            ScriptValue sid;
            sid.type = ScriptValue::Type::Int;
            sid.i = id;
            c.fields.fields.emplace_back("_spriteId", sid);
            c.fields.fields.emplace_back("_scale", floats_value({1, 1, 1}));
            c.fields.fields.emplace_back("_color", floats_value({1, 1, 1, 1}));
            if (a.gray) {
                ScriptValue g;
                g.type = ScriptValue::Type::Int;
                g.i = 1;
                c.fields.fields.emplace_back("_nectarGray", g); // not a game field: the layout's gray flag
            }
            if (a.inner) {
                ScriptValue g;
                g.type = ScriptValue::Type::Int;
                g.i = 1;
                c.fields.fields.emplace_back("_nectarInner", g); // not a game field: the layout's inner flag
            }
            if (a.blur > 0) {
                ScriptValue bl;
                bl.type = ScriptValue::Type::Float;
                bl.f = a.blur;
                c.fields.fields.emplace_back("_nectarBlur", bl); // not a game field: the layout's blur
            }
            if (a.shared) {
                ScriptValue sh;
                sh.type = ScriptValue::Type::Int;
                sh.i = 1;
                c.fields.fields.emplace_back("_nectarShared", sh); // not a game field: drawn from the top's sheet
            }
            if (a.lazy) {
                ScriptValue lz;
                lz.type = ScriptValue::Type::Int;
                lz.i = 1;
                c.fields.fields.emplace_back("_nectarLazy", lz); // not a game field: loaded by game code
            }
            if (!a.folder.empty()) {
                ScriptValue fd;
                fd.type = ScriptValue::Type::String;
                fd.s = a.folder;
                c.fields.fields.emplace_back("_nectarFolder", fd); // not a game field: its sheets' folder
            }
            if (!a.group.empty()) {
                ScriptValue gp;
                gp.type = ScriptValue::Type::String;
                gp.s = a.group;
                c.fields.fields.emplace_back("_nectarGroup", gp); // not a game field: its lazy sheets' grouping
            }
            n.components.push_back(std::move(c));
            layout.nodes[n.path] = a.keys;
            appendf(&rep, "layout sprite %s: %s:%s\n", a.name.c_str(), a.collection.c_str(), a.sprite.c_str());
            nodes.push_back(std::move(n));
        }
    }

    // Text the layout adds: new children of the root, with a tk2dTextMesh.
    if (!layout.texts.empty()) {
        const std::map<std::string, UnityRef> fonts_by_name = find_fonts(set);
        for (const LayoutData::AddedText& a : layout.texts) {
            auto it = fonts_by_name.find(a.font);
            // A font this build of the game doesn't have (the January 23
            // build has no exo_demibold_16px): the same family's next size up,
            // its glyphs scaled down to the size asked for.
            float glyph_scale = 1;
            if (it == fonts_by_name.end()) {
                const std::size_t px = a.font.rfind("px");
                const std::size_t us = a.font.rfind('_', px);
                const int want = px != std::string::npos && us != std::string::npos ? std::atoi(a.font.c_str() + us + 1) : 0;
                int best = 0;
                for (auto f = fonts_by_name.begin(); want > 0 && f != fonts_by_name.end(); ++f) {
                    const std::string& n = f->first;
                    if (n.size() <= us || n.compare(0, us + 1, a.font, 0, us + 1) != 0 ||
                        n.compare(n.size() - (a.font.size() - px), std::string::npos, a.font, px) != 0) continue;
                    const int size = std::atoi(n.c_str() + us + 1);
                    if (size > want && (best == 0 || size < best)) {
                        best = size;
                        it = f;
                    }
                }
                if (it == fonts_by_name.end()) return fail(error, "layout text " + a.name + ": no font " + a.font);
                glyph_scale = static_cast<float>(want) / static_cast<float>(best);
                appendf(&rep, "layout text %s: no %s in this game: %s at %.3f\n", a.name.c_str(), a.font.c_str(),
                        it->first.c_str(), glyph_scale);
            }
            PrefabNode n;
            n.name = a.name;
            n.path = nodes[0].path + "/" + a.name;
            n.parent = 0;
            if (!a.parent.empty()) {
                // A child of that node (its path from the root, as layout lines name nodes).
                int parent = -1;
                for (std::size_t k = 0; k < nodes.size() && parent < 0; ++k) {
                    if (nodes[k].path == a.parent) parent = static_cast<int>(k);
                }
                if (parent < 0) return fail(error, "layout text " + a.name + ": no parent node " + a.parent);
                n.parent = parent;
                n.path = a.parent + "/" + a.name;
            }
            if (a.missing && std::any_of(nodes.begin(), nodes.end(), [&](const PrefabNode& p) { return p.path == n.path; })) {
                continue; // (the game's own: its node lines place it)
            }
            n.position[2] = a.z;
            PrefabComponent c;
            c.class_id = unity_class::kMonoBehaviour;
            c.script = "tk2dTextMesh";
            c.font = it->second;
            c.fields.type = ScriptValue::Type::Object;
            ScriptValue data;
            data.type = ScriptValue::Type::Object;
            auto add_int = [&](const char* k, std::int64_t v) {
                ScriptValue x;
                x.type = ScriptValue::Type::Int;
                x.i = v;
                data.fields.emplace_back(k, x);
            };
            auto add_float = [&](const char* k, double v) {
                ScriptValue x;
                x.type = ScriptValue::Type::Float;
                x.f = v;
                data.fields.emplace_back(k, x);
            };
            ScriptValue text;
            text.type = ScriptValue::Type::String;
            text.s = a.text;
            data.fields.emplace_back("text", text);
            data.fields.emplace_back("color", floats_value({1, 1, 1, 1}));
            data.fields.emplace_back("color2", floats_value({1, 1, 1, 1}));
            data.fields.emplace_back("scale", floats_value({glyph_scale, glyph_scale, 1}));
            add_int("anchor", a.anchor);
            add_int("maxChars", 255);
            // tk2d's ^C colours and wrap= honoured (the credits'
            // own lines: plain text is unchanged by either).
            add_int("inlineStyling", 1);
            add_int("formatting", 1);
            add_float("spacing", 0);
            add_float("lineSpacing", 0);
            add_int("wordWrapWidth", 0);
            c.fields.fields.emplace_back("data", data);
            n.components.push_back(std::move(c));
            layout.nodes[n.path] = a.keys;
            appendf(&rep, "layout text %s: \"%s\" in %s\n", a.name.c_str(), a.text.c_str(), a.font.c_str());
            nodes.push_back(std::move(n));
        }
    }

    // Every layout path must exist (but a dropped one, left out above).
    for (const auto& n : layout.nodes) {
        if (n.second.drop) continue;
        bool found = std::any_of(nodes.begin(), nodes.end(), [&](const PrefabNode& p) { return p.path == n.first; });
        if (!found) return fail(error, "layout: no node '" + n.first + "' in " + opt.resource_path);
    }

    // Views.
    float view_scale[2], view_x[2], view_y[2];
    for (int s = 0; s < 2; ++s) {
        formats::resolve_view(layout.views[s], kScreenW[s], kScreenH[s], &view_scale[s], &view_x[s], &view_y[s]);
        appendf(&rep, "view %s: %.4f px per unit, offset %.1f, %.1f\n", s == kTop ? "top" : "bottom",
                view_scale[s], view_x[s], view_y[s]);
    }

    // Screen and world scale per node (layout applied).
    std::vector<int> screen(nodes.size(), kTop);
    std::vector<float> wsx(nodes.size(), 1), wsy(nodes.size(), 1);
    std::vector<bool> hidden(nodes.size(), false);
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const PrefabNode& n = nodes[i];
        float sx = std::fabs(n.scale[0]), sy = std::fabs(n.scale[1]);
        if (sx == 0 || sy == 0) {
            appendf(&rep, "note: %s has zero scale in the prefab (animated in); textures assume 1\n", n.path.c_str());
            if (sx == 0) sx = 1;
            if (sy == 0) sy = 1;
        }
        if (n.parent >= 0) {
            screen[i] = screen[static_cast<std::size_t>(n.parent)];
            hidden[i] = hidden[static_cast<std::size_t>(n.parent)];
            sx *= wsx[static_cast<std::size_t>(n.parent)];
            sy *= wsy[static_cast<std::size_t>(n.parent)];
        }
        auto it = layout.nodes.find(n.path);
        if (it != layout.nodes.end()) {
            if (it->second.has_screen) screen[i] = static_cast<int>(it->second.screen);
            if (it->second.has_scale) {
                sx *= it->second.scale;
                sy *= it->second.scale_y > 0 ? it->second.scale_y : it->second.scale;
            }
            if (it->second.hide) hidden[i] = true;
        }
        wsx[i] = sx;
        wsy[i] = sy;
    }

    // Collections and sprite usage per screen.
    std::vector<Collection> collections;
    std::map<std::tuple<int, std::int32_t, int, int>, int> collection_index; // (file, path ID, copy: 0 / gray 1 / inner 2 / lazy 3, blur x100)
    std::map<SpriteKey, Usage> usage[2];
    std::vector<int> node_collection(nodes.size(), -1);
    std::set<int> lazy_collections; // used by layout `lazy` sprites: loaded one at a time
    // Each sheet's folder under sheets/<variant>/<scene>/: a layout `lazy=` or
    // `chosen=` sprite's, else ui/ (one folder of 120 files makes every
    // open ~90 ms on the SD; a folder of 13, ~9 ms).
    std::map<int, std::string> collection_folder;
    // A lazy collection's layout group= prefix: its sheets per group, not per sprite.
    std::map<int, std::string> collection_group;
    struct SharedSprite {
        std::size_t node;
        int collection, sprite;
    };
    std::vector<SharedSprite> shared_sprites;

    // gray: the layout's gray sprites come from a copy of the collection
    // whose sprites are stored in grays, written as its own sheet
    // (<name>-gray), so one sprite can be drawn both ways in a scene.
    // SceneConvertOptions::extra_sprites for this collection: each a new
    // sprite definition (the template's, renamed, one quad over a new atlas
    // made from the picture).
    std::string extra_error;
    auto add_extra_sprites = [&](Collection* col) {
        ScriptValue* defs = const_cast<ScriptValue*>(col->fields.field("spriteDefinitions"));
        if (!defs) return;
        for (const SceneConvertOptions::ExtraSprite& x : extras) {
            if (x.collection != col->name) continue;
            const ScriptValue* like = nullptr;
            for (const ScriptValue& d : defs->items) {
                const ScriptValue* nm = d.field("name");
                if (nm && nm->s == x.like) like = &d;
            }
            if (!like) {
                extra_error = x.collection + ": no sprite " + x.like + " to model " + x.name + " on";
                continue;
            }
            Image picture;
            // The template's extent (game units, y up) from its positions.
            float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
            for (const ScriptValue& q : like->field("positions")->items) {
                x0 = std::min(x0, q.floats[0]);
                x1 = std::max(x1, q.floats[0]);
                y0 = std::min(y0, q.floats[1]);
                y1 = std::max(y1, q.floats[1]);
            }
            if (x.original) {
                // The template from the game's own atlas (`set`; a mod pass
                // takes the mod's later, so nothing is kept in the collection),
                // back to straight alpha; its place is the template's.
                const ScriptValue* mat = like->field("materialId");
                const std::size_t ai = mat ? static_cast<std::size_t>(mat->i) : 0;
                const ScriptValue* textures = col->fields.field("textures");
                if (!textures || ai >= textures->items.size()) {
                    extra_error = x.collection + ":" + x.like + ": no atlas";
                    continue;
                }
                const UnityRef tref = set.resolve(col->ref.file, textures->items[ai].pptr);
                std::vector<std::uint8_t> bytes;
                Texture2D t;
                if (!set.read(tref, &bytes)) {
                    extra_error = x.collection + ": atlas texture missing";
                    continue;
                }
                ByteReader r(bytes.data(), bytes.size());
                if (!read_texture2d(r, &t)) {
                    extra_error = x.collection + ": atlas doesn't parse";
                    continue;
                }
                Image game_atlas(t.width, t.height);
                if (!decode_texture_rgba8(t, bytes.data(), &game_atlas.rgba, &extra_error)) continue;
                Image whole;
                float b[4];
                if (!assemble(*like, game_atlas, &whole, b, &extra_error)) continue;
                picture = Image(whole.width, whole.height);
                for (int yy = 0; yy < whole.height; ++yy) {
                    for (int xx = 0; xx < whole.width; ++xx) {
                        const std::uint8_t* s = whole.at(xx, yy);
                        std::uint8_t* d = picture.at(xx, yy);
                        const unsigned al = s[3];
                        for (int k = 0; k < 3; ++k) d[k] = al ? static_cast<std::uint8_t>(std::min(255u, (s[k] * 255u + al / 2) / al)) : 0;
                        d[3] = s[3];
                    }
                }
            } else if (x.cut) {
                // A rectangle of the template itself: assemble it from its
                // atlas, cut, back to straight alpha (it is assembled again).
                const ScriptValue* mat = like->field("materialId");
                const std::size_t ai = mat ? static_cast<std::size_t>(mat->i) : 0;
                if (ai >= col->atlases.size()) {
                    extra_error = x.collection + ":" + x.like + ": no atlas";
                    continue;
                }
                if (!col->atlas_loaded[ai]) {
                    const UnityRef tref = set.resolve(col->ref.file, col->fields.field("textures")->items[ai].pptr);
                    std::vector<std::uint8_t> bytes;
                    Texture2D t;
                    if (!set.read(tref, &bytes)) {
                        extra_error = x.collection + ": atlas texture missing";
                        continue;
                    }
                    ByteReader r(bytes.data(), bytes.size());
                    Image img;
                    if (!read_texture2d(r, &t)) {
                        extra_error = x.collection + ": atlas doesn't parse";
                        continue;
                    }
                    img = Image(t.width, t.height);
                    if (!decode_texture_rgba8(t, bytes.data(), &img.rgba, &extra_error)) continue;
                    col->atlases[ai] = std::move(img);
                    col->atlas_loaded[ai] = true;
                }
                Image whole;
                float b[4];
                if (!assemble(*like, col->atlases[ai], &whole, b, &extra_error)) continue;
                const bool full = x.rect[2] <= 0;
                const int cx = full ? 0 : static_cast<int>(std::lround(x.rect[0]));
                const int cy = full ? 0 : static_cast<int>(std::lround(x.rect[1]));
                const int cw = full ? whole.width : static_cast<int>(std::lround(x.rect[2]));
                const int ch = full ? whole.height : static_cast<int>(std::lround(x.rect[3]));
                if (cx < 0 || cy < 0 || cx + cw > whole.width || cy + ch > whole.height) {
                    extra_error = x.collection + ":" + x.like + ": crop outside the sprite (" + std::to_string(whole.width) + " x " +
                                  std::to_string(whole.height) + ")";
                    continue;
                }
                Image cut(cw, ch); // premultiplied, as assembled
                for (int yy = 0; yy < ch; ++yy) {
                    std::copy(whole.at(cx, cy + yy), whole.at(cx, cy + yy) + static_cast<std::size_t>(cw) * 4, cut.at(0, yy));
                }
                if (x.slice) {
                    // tk2d's sliced sprite: the corners as they are, the
                    // edges stretched one way, the middle both.
                    cut = sliced(cut, static_cast<int>(std::lround(x.slice_size[0])), static_cast<int>(std::lround(x.slice_size[1])),
                                 x.border);
                }
                const int pw = cut.width, ph = cut.height;
                picture = Image(pw, ph);
                for (int yy = 0; yy < ph; ++yy) {
                    for (int xx = 0; xx < pw; ++xx) {
                        const std::uint8_t* s = cut.at(xx, yy);
                        std::uint8_t* d = picture.at(xx, yy);
                        const unsigned al = s[3];
                        for (int c = 0; c < 3; ++c) d[c] = al ? static_cast<std::uint8_t>(std::min(255u, (s[c] * 255u + al / 2) / al)) : 0;
                        d[3] = s[3];
                    }
                }
                // NECTAR_CUT_DUMP=dir: each cut before its effects, as PNG (to tune them).
                if (const char* dump = std::getenv("NECTAR_CUT_DUMP"); dump && *dump) {
                    write_png_rgba8(std::string(dump) + "/" + x.like + "-" + std::to_string(cx) + "-" + std::to_string(cy) + ".png",
                                    picture.width, picture.height, picture.rgba);
                }
                if (x.has_extend) picture = extend_pattern(picture, x.extend, &whole, cx);
                if (x.has_darkkey) dark_key(&picture, x.darkkey[0], x.darkkey[1]);
                if (x.has_tint) tint_by_brightness(&picture, x.tint, x.tint + 3);
                if (x.has_outline) picture = add_outline(picture, x.outline_color, x.outline_width);
                // Nectar's own art made from the game's (derived_art.h).
                if (x.has_checker) {
                    picture = checker_from_tile(picture, static_cast<int>(std::lround(x.checker[0])), static_cast<int>(std::lround(x.checker[1])),
                                                x.checker[2], x.checker[3], x.checker[4], x.checker[5]);
                }
                if (x.has_fillshade) fill_shade(&picture, x.fillshade, x.fillshade + 3);
                if (x.has_phone) {
                    picture = phone_negative(picture, x.phone_scale, x.phone_colors, x.phone_colors + 3);
                    if (picture.width <= 0) {
                        extra_error = x.collection + ":" + x.like + ": phone= found no screen and six keys in the cut";
                        continue;
                    }
                }
                // Anchored at its top-left corner.
                x0 = 0;
                x1 = static_cast<float>(picture.width);
                y0 = -static_cast<float>(picture.height);
                y1 = 0;
            } else if (!read_image_file(x.file, &picture, &extra_error)) {
                continue;
            } else if (x.own_screen >= 0) {
                // At its own size: a pixel is 1 / view scale game units.
                const float u = 1.0f / view_scale[x.own_screen == 0 ? 0 : 1];
                x0 = 0;
                x1 = static_cast<float>(picture.width) * u;
                y0 = -static_cast<float>(picture.height) * u;
                y1 = 0;
                ScriptValue def = *like;
                for (auto& f : def.fields) {
                    if (f.first == "name") f.second.s = x.name;
                    if (f.first == "materialId") f.second.i = static_cast<std::int64_t>(col->atlases.size());
                    if (f.first == "positions") {
                        f.second.items.resize(4);
                        const float corners[4][2] = {{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}};
                        for (int k = 0; k < 4; ++k) f.second.items[static_cast<std::size_t>(k)].floats = {corners[k][0], corners[k][1], 0};
                    }
                    if (f.first == "uvs") {
                        f.second.items.resize(4);
                        const float uv[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
                        for (int k = 0; k < 4; ++k) f.second.items[static_cast<std::size_t>(k)].floats = {uv[k][0], uv[k][1]};
                    }
                }
                col->atlases.push_back(std::move(picture));
                col->atlas_loaded.push_back(true);
                defs->items.push_back(std::move(def));
                continue;
            }
            int w = static_cast<int>(std::lround(x1 - x0)), h = static_cast<int>(std::lround(y1 - y0));
            if (x.fit) {
                // The whole picture in the box, centered: the box shrinks to it.
                const double bw = x.fit_width > 0 ? x.fit_width : w;
                const double s = std::min(bw / picture.width, static_cast<double>(h) / picture.height);
                const int fw = static_cast<int>(std::lround(picture.width * s)), fh = static_cast<int>(std::lround(picture.height * s));
                const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
                x0 = cx - fw / 2.0f;
                x1 = x0 + fw;
                y0 = cy - fh / 2.0f;
                y1 = y0 + fh;
                w = fw;
                h = fh;
            }
            // Crop to the template's shape from the middle, then scale.
            int cw = picture.width, ch = picture.height;
            if (static_cast<double>(cw) * h > static_cast<double>(ch) * w) cw = static_cast<int>(std::lround(static_cast<double>(ch) * w / h));
            else ch = static_cast<int>(std::lround(static_cast<double>(cw) * h / w));
            Image cropped(cw, ch);
            const int ox = (picture.width - cw) / 2, oy = (picture.height - ch) / 2;
            for (int y = 0; y < ch; ++y) {
                std::copy(picture.at(ox, oy + y), picture.at(ox, oy + y) + static_cast<std::size_t>(cw) * 4, cropped.at(0, y));
            }
            Image atlas = (cw == w && ch == h) ? std::move(cropped) : resize_lanczos3(cropped, w, h); // opaque
            if (x.frame) {
                // The template's frame: from each edge inwards, the run of
                // light opaque pixels in its middle row / column; the
                // narrowest side's width is the frame, copied over.
                const ScriptValue* mat = like->field("materialId");
                const std::size_t ai = mat ? static_cast<std::size_t>(mat->i) : 0;
                const ScriptValue* textures = col->fields.field("textures");
                Image whole;
                float b[4];
                bool have = false;
                if (textures && ai < textures->items.size()) {
                    if (!col->atlas_loaded[ai]) {
                        std::vector<std::uint8_t> bytes;
                        Texture2D t;
                        const UnityRef tref = set.resolve(col->ref.file, textures->items[ai].pptr);
                        if (set.read(tref, &bytes)) {
                            ByteReader r(bytes.data(), bytes.size());
                            Image img;
                            if (read_texture2d(r, &t)) {
                                img = Image(t.width, t.height);
                                if (decode_texture_rgba8(t, bytes.data(), &img.rgba, &extra_error)) {
                                    col->atlases[ai] = std::move(img);
                                    col->atlas_loaded[ai] = true;
                                }
                            }
                        }
                    }
                    have = col->atlas_loaded[ai] && assemble(*like, col->atlases[ai], &whole, b, &extra_error);
                }
                if (have && (whole.width != w || whole.height != h)) whole = resize_lanczos3(whole, w, h);
                auto light = [&](int px, int py) {
                    const std::uint8_t* p = whole.at(px, py);
                    return p[3] == 255 && std::min({p[0], p[1], p[2]}) >= 225;
                };
                // A see-through margin first (the profile's small
                // photos sit inset, a faint shadow around their frame): its
                // width on each side, where the template turns opaque.
                int margin[4] = {0, 0, 0, 0}; // left, right, top, bottom
                if (have) {
                    auto clear = [&](int px, int py) { return whole.at(px, py)[3] < 128; };
                    while (margin[0] < w / 4 && clear(margin[0], h / 2)) ++margin[0];
                    while (margin[1] < w / 4 && clear(w - 1 - margin[1], h / 2)) ++margin[1];
                    while (margin[2] < h / 4 && clear(w / 2, margin[2])) ++margin[2];
                    while (margin[3] < h / 4 && clear(w / 2, h - 1 - margin[3])) ++margin[3];
                }
                const bool inset = margin[0] + margin[1] + margin[2] + margin[3] > 0;
                // Inset, the frame is the run of opaque neutral greys to white
                // (the small photos': a grey edge, white, a softer grey edge).
                auto framed = [&](int px, int py) {
                    if (!inset) return light(px, py);
                    const std::uint8_t* p = whole.at(px, py);
                    const int lo = std::min({p[0], p[1], p[2]}), hi = std::max({p[0], p[1], p[2]});
                    return p[3] == 255 && lo >= 140 && hi - lo <= 6;
                };
                int border = 0;
                if (have) {
                    int run[4] = {margin[0], margin[1], margin[2], margin[3]}; // left, right, top, bottom
                    while (run[0] < w / 4 && framed(run[0], h / 2)) ++run[0];
                    while (run[1] < w / 4 && framed(w - 1 - run[1], h / 2)) ++run[1];
                    while (run[2] < h / 4 && framed(w / 2, run[2])) ++run[2];
                    while (run[3] < h / 4 && framed(w / 2, h - 1 - run[3])) ++run[3];
                    border = std::min({run[0] - margin[0], run[1] - margin[1], run[2] - margin[2], run[3] - margin[3]});
                }
                if (border == 0) {
                    appendf(&rep, "warning: %s: no frame on %s to copy\n", x.name.c_str(), x.like.c_str());
                } else if (inset) {
                    // The template whole (margin, shadow, frame), the picture
                    // cropped to the frame's inside and scaled into it.
                    const int ix = margin[0] + border, iy = margin[2] + border;
                    const int iw = w - margin[0] - margin[1] - 2 * border, ih = h - margin[2] - margin[3] - 2 * border;
                    int pw = picture.width, ph = picture.height;
                    if (static_cast<double>(pw) * ih > static_cast<double>(ph) * iw) pw = static_cast<int>(std::lround(static_cast<double>(ph) * iw / ih));
                    else ph = static_cast<int>(std::lround(static_cast<double>(pw) * ih / iw));
                    Image part(pw, ph);
                    const int px0 = (picture.width - pw) / 2, py0 = (picture.height - ph) / 2;
                    for (int y = 0; y < ph; ++y) {
                        std::copy(picture.at(px0, py0 + y), picture.at(px0, py0 + y) + static_cast<std::size_t>(pw) * 4, part.at(0, y));
                    }
                    const Image inner = resize_lanczos3(part, iw, ih);
                    atlas = whole;
                    for (int y = 0; y < ih; ++y) {
                        std::copy(inner.at(0, y), inner.at(0, y) + static_cast<std::size_t>(iw) * 4, atlas.at(ix, iy + y));
                    }
                    appendf(&rep, "%s: %s's frame, %d px, inside a %d,%d,%d,%d px margin\n", x.name.c_str(), x.like.c_str(),
                            border, margin[0], margin[1], margin[2], margin[3]);
                } else {
                    for (int yy = 0; yy < h; ++yy) {
                        for (int xx = 0; xx < w; ++xx) {
                            if (xx >= border && xx < w - border && yy >= border && yy < h - border) continue;
                            std::copy(whole.at(xx, yy), whole.at(xx, yy) + 4, atlas.at(xx, yy));
                        }
                    }
                    appendf(&rep, "%s: %s's frame, %d px\n", x.name.c_str(), x.like.c_str(), border);
                }
            }
            ScriptValue def = *like;
            for (auto& f : def.fields) {
                if (f.first == "name") f.second.s = x.name;
                if (f.first == "materialId") f.second.i = static_cast<std::int64_t>(col->atlases.size());
                if (f.first == "positions") {
                    f.second.items.resize(4);
                    const float corners[4][2] = {{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}};
                    for (int k = 0; k < 4; ++k) f.second.items[static_cast<std::size_t>(k)].floats = {corners[k][0], corners[k][1], 0};
                }
                if (f.first == "uvs") {
                    f.second.items.resize(4);
                    const float uv[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
                    for (int k = 0; k < 4; ++k) f.second.items[static_cast<std::size_t>(k)].floats = {uv[k][0], uv[k][1]};
                }
            }
            col->atlases.push_back(std::move(atlas));
            col->atlas_loaded.push_back(true);
            defs->items.push_back(std::move(def));
        }
    };
    // lazy: a layout `lazy` sprite's own copy of the collection (same name,
    // its sheets one per sprite in its folder), so the collection's other
    // nodes keep their ui/ sheet (the item icons: the bottom screen's gift
    // slots lazy, the top's stats panel not).
    auto collection_from_ref = [&](UnityRef ref, bool gray, float blur, bool inner = false, bool lazy = false) -> int {
        if (!ref.valid()) return -1;
        auto key = std::make_tuple(ref.file, static_cast<std::int32_t>(ref.object->path_id), lazy ? 3 : inner ? 2 : gray ? 1 : 0,
                                   static_cast<int>(blur * 100 + 0.5f));
        auto it = collection_index.find(key);
        if (it != collection_index.end()) return it->second;
        ScriptRead s = read_mono_behaviour(set, ref);
        if (!s.error.empty() || s.script != "tk2dSpriteCollectionData") return -1;
        Collection col;
        col.ref = ref;
        col.schema = s.schema;
        const ScriptValue* name = s.fields.field("spriteCollectionName");
        col.name = name && !name->s.empty() ? name->s : s.header.name;
        if (gray) col.name += "-gray";
        if (inner) col.name += "-inner";
        if (blur > 0) {
            char suffix[24];
            std::snprintf(suffix, sizeof suffix, "-blur%g", blur);
            col.name += suffix;
        }
        col.gray = gray;
        col.inner = inner;
        col.blur = blur;
        col.fields = std::move(s.fields);
        const ScriptValue* defs = col.fields.field("spriteDefinitions");
        if (defs) {
            for (const ScriptValue& d : defs->items) col.defs.push_back(&d);
        }
        const ScriptValue* textures = col.fields.field("textures");
        std::size_t n = textures ? textures->items.size() : 0;
        col.atlases.resize(n);
        col.atlas_loaded.assign(n, false);
        collections.push_back(std::move(col));
        int index = static_cast<int>(collections.size() - 1);
        collection_index[key] = index;
        // `defs` pointers point into the moved ScriptValue: refresh them.
        Collection& stored = collections.back();
        if (!gray && !inner && blur <= 0) add_extra_sprites(&stored);
        stored.defs.clear();
        if (const ScriptValue* d2 = stored.fields.field("spriteDefinitions")) {
            for (const ScriptValue& d : d2->items) stored.defs.push_back(&d);
        }
        return index;
    };
    auto collection_for = [&](const PrefabComponent& c) -> int {
        const bool gray = c.fields.field("_nectarGray") != nullptr;
        const bool inner = c.fields.field("_nectarInner") != nullptr;
        const bool lazy = c.fields.field("_nectarLazy") != nullptr;
        const ScriptValue* bl = c.fields.field("_nectarBlur");
        const float blur = bl ? static_cast<float>(bl->f) : 0.0f;
        if (c.collection.valid()) return collection_from_ref(c.collection, gray, blur, inner, lazy);
        const ScriptValue* pptr = c.fields.field("collection");
        if (!pptr || pptr->type != ScriptValue::Type::PPtr || pptr->pptr.null()) return -1;
        return collection_from_ref(set.resolve(c.file, pptr->pptr), gray, blur, inner, lazy);
    };

    // Every node keeps its components (game code may show a hidden node);
    // only visible nodes make textures.
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        for (const PrefabComponent& c : nodes[i].components) {
            if (c.script != "tk2dSprite" && c.script != "tk2dTiledSprite" && c.script != "tk2dSlicedSprite") continue;
            int col = collection_for(c);
            if (col < 0) {
                appendf(&rep, "warning: %s: sprite collection not found\n", nodes[i].path.c_str());
                continue;
            }
            node_collection[i] = col;
            if (c.fields.field("_nectarLazy")) lazy_collections.insert(col);
            if (const ScriptValue* fd = c.fields.field("_nectarFolder")) collection_folder[col] = fd->s;
            if (const ScriptValue* gp = c.fields.field("_nectarGroup")) collection_group[col] = gp->s;
            const ScriptValue* id = c.fields.field("_spriteId");
            const ScriptValue* tscale = c.fields.field("_scale");
            float tx = tscale && tscale->floats.size() >= 2 ? std::fabs(tscale->floats[0]) : 1;
            float ty = tscale && tscale->floats.size() >= 2 ? std::fabs(tscale->floats[1]) : 1;
            const int s = screen[i];
            const float ux = view_scale[s] * wsx[i] * tx, uy = view_scale[s] * wsy[i] * ty;
            // shared: drawn from the top screen's sheet, so no texture here
            // (checked below that the top has it).
            const bool shared = c.fields.field("_nectarShared") != nullptr;
            if (shared && id) shared_sprites.push_back({i, col, static_cast<int>(id->i)});
            auto use = [&](int sprite) {
                if (hidden[i] || shared) return;
                if (sprite < 0 || sprite >= static_cast<int>(collections[static_cast<std::size_t>(col)].defs.size())) return;
                Usage& u = usage[s][{col, sprite}];
                u.sx = std::max(u.sx, ux);
                u.sy = std::max(u.sy, uy);
            };
            if (id) use(static_cast<int>(id->i));
            // Sprites the node's components name (button states and the like).
            const Collection& cc = collections[static_cast<std::size_t>(col)];
            for (const PrefabComponent& other : nodes[i].components) {
                std::vector<const std::string*> strings;
                collect_strings(other.fields, &strings);
                for (const std::string* str : strings) {
                    for (std::size_t d = 0; d < cc.defs.size(); ++d) {
                        const ScriptValue* nm = cc.defs[d]->field("name");
                        if (nm && !str->empty() && nm->s == *str) use(static_cast<int>(d));
                    }
                }
            }
            // Sprites the layout says game code switches this node to.
            auto sw = layout.swaps.find(nodes[i].name);
            if (sw != layout.swaps.end()) {
                for (const std::string& want : sw->second) {
                    bool found = false;
                    // "prefix*": every sprite whose name starts with prefix.
                    const bool glob = !want.empty() && want.back() == '*';
                    const std::string prefix = glob ? want.substr(0, want.size() - 1) : want;
                    for (std::size_t d = 0; d < cc.defs.size(); ++d) {
                        const ScriptValue* nm = cc.defs[d]->field("name");
                        if (nm && (glob ? nm->s.rfind(prefix, 0) == 0 : nm->s == want)) {
                            use(static_cast<int>(d));
                            found = true;
                        }
                    }
                    if (!found) appendf(&rep, "warning: swap %s: no sprite %s in %s\n", nodes[i].name.c_str(), want.c_str(), cc.name.c_str());
                }
            }
        }
    }
    if (!extra_error.empty()) return fail(error, extra_error);
    // A shared sprite draws nothing unless the top screen's sheet has it.
    for (const SharedSprite& sh : shared_sprites) {
        if (usage[0].count({sh.collection, sh.sprite})) continue;
        return fail(error, "layout sprite " + nodes[sh.node].name + " is shared, but the top screen doesn't use " +
                               "that sprite (nothing to share)");
    }

    // Fonts of the text nodes: each a synthesized collection of glyphs.
    std::vector<FontData> fonts;
    std::map<std::pair<int, std::int32_t>, int> font_index;
    std::vector<int> node_font(nodes.size(), -1);
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        for (const PrefabComponent& c : nodes[i].components) {
            if (c.script != "tk2dTextMesh") continue;
            const ScriptValue* data = c.fields.field("data");
            UnityRef fref = c.font;
            if (!fref.valid()) {
                const ScriptValue* fptr = data ? data->field("font") : nullptr;
                if (!fptr || fptr->pptr.null()) continue;
                fref = set.resolve(c.file, fptr->pptr);
            }
            if (!fref.valid() || !data) continue;
            auto key = std::make_pair(fref.file, fref.object->path_id);
            int fi;
            auto found = font_index.find(key);
            if (found != font_index.end()) {
                fi = found->second;
            } else {
                ScriptRead font = read_mono_behaviour(set, fref);
                if (font.script != "tk2dFontData") continue;
                // The font's material holds its texture.
                const ScriptValue* mptr = font.fields.field("material");
                UnityRef mref = mptr ? set.resolve(fref.file, mptr->pptr) : UnityRef{};
                std::vector<std::uint8_t> bytes;
                Material mat;
                if (!set.read(mref, &bytes)) return fail(error, nodes[i].path + ": font material missing");
                ByteReader mr(bytes.data(), bytes.size());
                if (!read_material(mr, &mat)) return fail(error, nodes[i].path + ": font material doesn't parse");
                UnityRef tref = set.resolve(mref.file, mat.main_texture());
                Texture2D tex;
                if (!set.read(tref, &bytes)) return fail(error, nodes[i].path + ": font texture missing");
                ByteReader tr(bytes.data(), bytes.size());
                if (!read_texture2d(tr, &tex)) return fail(error, nodes[i].path + ": font texture doesn't parse");

                FontData fd;
                fd.name = tex.name;
                const ScriptValue* lh = font.fields.field("lineHeight");
                const ScriptValue* texel = font.fields.field("texelSize");
                const ScriptValue* ver = font.fields.field("version");
                fd.info.line_height = lh ? static_cast<float>(lh->f) : 0;
                fd.info.texel_size[0] = texel && texel->floats.size() >= 2 ? texel->floats[0] : 1;
                fd.info.texel_size[1] = texel && texel->floats.size() >= 2 ? texel->floats[1] : 1;
                fd.info.version = static_cast<std::uint16_t>(ver ? ver->i : 0);
                if (const ScriptValue* dict = font.fields.field("useDictionary"); dict && dict->b) {
                    appendf(&rep, "warning: font %s uses a character dictionary (not supported)\n", fd.name.c_str());
                }
                Collection col;
                col.ref = fref;
                col.name = fd.name;
                col.atlas_refs.push_back(tref);
                col.atlases.resize(1);
                col.atlas_loaded.assign(1, false);
                col.fields.type = ScriptValue::Type::Object;
                ScriptValue defs;
                defs.type = ScriptValue::Type::Array;
                const ScriptValue* chars = font.fields.field("chars");
                const std::size_t count = chars ? chars->items.size() : 0;
                fd.info.glyph_count = static_cast<std::uint16_t>(count);
                for (std::size_t ch = 0; ch < count; ++ch) {
                    const ScriptValue& g = chars->items[ch];
                    const ScriptValue* adv = g.field("advance");
                    formats::Glyph glyph{formats::kNoGlyphSprite, 0, adv ? static_cast<float>(adv->f) : 0};
                    const ScriptValue *p0 = g.field("p0"), *p1 = g.field("p1"), *uv0 = g.field("uv0"), *uv1 = g.field("uv1");
                    const bool flipped = g.field("flipped") && g.field("flipped")->b;
                    if (p0 && p1 && uv0 && uv1 && p0->floats[0] != p1->floats[0] && p0->floats[1] != p1->floats[1]) {
                        // tk2d's text quad: (p0.x,p0.y) (p1.x,p0.y) (p0.x,p1.y) (p1.x,p1.y).
                        const float x0 = p0->floats[0], y0 = p0->floats[1], x1 = p1->floats[0], y1 = p1->floats[1];
                        const float u0 = uv0->floats[0], v0 = uv0->floats[1], u1 = uv1->floats[0], v1 = uv1->floats[1];
                        ScriptValue def;
                        def.type = ScriptValue::Type::Object;
                        ScriptValue name;
                        name.type = ScriptValue::Type::String;
                        name.s = "glyph_" + std::to_string(ch);
                        def.fields.emplace_back("name", name);
                        ScriptValue pos, uv;
                        pos.type = uv.type = ScriptValue::Type::Array;
                        pos.items = {floats_value({x0, y0, 0}), floats_value({x1, y0, 0}), floats_value({x0, y1, 0}),
                                     floats_value({x1, y1, 0})};
                        if (flipped) {
                            uv.items = {floats_value({u1, v1}), floats_value({u1, v0}), floats_value({u0, v1}), floats_value({u0, v0})};
                        } else {
                            uv.items = {floats_value({u0, v0}), floats_value({u1, v0}), floats_value({u0, v1}), floats_value({u1, v1})};
                        }
                        def.fields.emplace_back("positions", pos);
                        def.fields.emplace_back("uvs", uv);
                        ScriptValue mid;
                        mid.type = ScriptValue::Type::Int;
                        def.fields.emplace_back("materialId", mid);
                        glyph.sprite = static_cast<std::uint16_t>(defs.items.size());
                        defs.items.push_back(std::move(def));
                    }
                    fd.glyphs.push_back(glyph);
                }
                if (const ScriptValue* kern = font.fields.field("kerning")) {
                    for (const ScriptValue& k : kern->items) {
                        const ScriptValue *c0 = k.field("c0"), *c1 = k.field("c1"), *amount = k.field("amount");
                        if (!c0 || !c1 || !amount) continue;
                        fd.kerning.push_back({static_cast<std::uint16_t>(c0->i), static_cast<std::uint16_t>(c1->i),
                                              static_cast<float>(amount->f)});
                    }
                    // Ordered by (c0, c1): the console finds a pair by binary
                    // search (it orders older content itself).
                    std::stable_sort(fd.kerning.begin(), fd.kerning.end(), [](const formats::Kerning& a, const formats::Kerning& b) {
                        return a.c0 != b.c0 ? a.c0 < b.c0 : a.c1 < b.c1;
                    });
                }
                col.fields.fields.emplace_back("spriteDefinitions", std::move(defs));
                fi = static_cast<int>(fonts.size());
                col.font = fi;
                fd.collection = static_cast<int>(collections.size());
                collections.push_back(std::move(col));
                Collection& stored = collections.back();
                for (const ScriptValue& d : stored.fields.field("spriteDefinitions")->items) stored.defs.push_back(&d);
                fonts.push_back(std::move(fd));
                font_index[key] = fi;
            }
            node_font[i] = fi;
            if (hidden[i]) continue;
            // Every glyph, at the size this text is drawn (the text changes at runtime).
            const ScriptValue* tscale = data->field("scale");
            const float tx = tscale && tscale->floats.size() >= 2 ? std::fabs(tscale->floats[0]) : 1;
            const float ty = tscale && tscale->floats.size() >= 2 ? std::fabs(tscale->floats[1]) : 1;
            const int scr = screen[i];
            const float ux = view_scale[scr] * wsx[i] * tx, uy = view_scale[scr] * wsy[i] * ty;
            const int col = fonts[static_cast<std::size_t>(fi)].collection;
            for (std::size_t d = 0; d < collections[static_cast<std::size_t>(col)].defs.size(); ++d) {
                Usage& u = usage[scr][{col, static_cast<int>(d)}];
                u.sx = std::max(u.sx, ux);
                u.sy = std::max(u.sy, uy);
            }
        }
    }
    appendf(&rep, "fonts: %zu\n", fonts.size());

    // A collection pass: only that collection's sprites go further.
    if (!opt.only_collection.empty()) {
        bool found = false;
        for (int s = 0; s < 2; ++s) {
            for (auto it = usage[s].begin(); it != usage[s].end();) {
                // That collection, and the layout's copies of it (its
                // blurred one, "<name>-blur<px>": the date's bottom).
                const std::string& cname = collections[static_cast<std::size_t>(it->first.collection)].name;
                if (cname == opt.only_collection || cname.rfind(opt.only_collection + "-", 0) == 0) {
                    found = true;
                    ++it;
                } else {
                    it = usage[s].erase(it);
                }
            }
        }
        if (!found) return fail(error, "collection pass: the scene draws nothing from " + opt.only_collection);
    }

    // Assembled sprites (shared by every variant).
    std::map<SpriteKey, Assembled> assembled;
    const Clock::time_point t_assemble_start = Clock::now();
    for (int s = 0; s < 2; ++s) {
        for (const auto& u : usage[s]) {
            if (assembled.count(u.first)) continue;
            Collection& col = collections[static_cast<std::size_t>(u.first.collection)];
            const ScriptValue& def = *col.defs[static_cast<std::size_t>(u.first.sprite)];
            const ScriptValue* mat = def.field("materialId");
            std::size_t atlas = mat ? static_cast<std::size_t>(mat->i) : 0;
            if (atlas >= col.atlases.size()) return fail(error, col.name + ": sprite refers to a missing atlas");
            if (!col.atlas_loaded[atlas]) {
                UnityRef tref = !col.atlas_refs.empty()
                                    ? col.atlas_refs[atlas]
                                    : set.resolve(col.ref.file, col.fields.field("textures")->items[atlas].pptr);
                std::vector<std::uint8_t> bytes, own_bytes;
                Texture2D t, own;
                const ScriptValue* mod_defs = nullptr; // the mod's own layout, when it's another build's packing
                ScriptValue mod_fields;
                if (!set.read(tref, &bytes)) return fail(error, col.name + ": atlas texture missing");
                ByteReader r(bytes.data(), bytes.size());
                if (!read_texture2d(r, &t)) return fail(error, col.name + ": atlas doesn't parse");
                if (opt.mod_set) {
                    // A mod pass: the same texture in the installed mod's
                    // files (a texture mod keeps every object in place);
                    // where it differs, the mod's is used.
                    const UnityRef mref = opt.mod_set->ref(opt.mod_set->find_file(set.file(tref.file).name()), tref.object->path_id);
                    std::vector<std::uint8_t> mod_bytes;
                    if (mref.valid() && opt.mod_set->read(mref, &mod_bytes) && mod_bytes != bytes) {
                        Texture2D mt;
                        ByteReader mr(mod_bytes.data(), mod_bytes.size());
                        if (read_texture2d(mr, &mt) && mt.width == t.width && mt.height == t.height) {
                            own_bytes = std::move(bytes);
                            own = t;
                            bytes = std::move(mod_bytes);
                            t = mt;
                            patched_collections.insert(u.first.collection);
                            appendf(&rep, "mod %s: %s from the installed mod\n", opt.mod_name.c_str(), col.name.c_str());
                            // The mod's copy of the collection (a mod made on
                            // another build of the game carries that build's
                            // layout): found by its name in the mod's file
                            // (object numbering differs between builds) and
                            // read as the game's own script (its script
                            // reference is in that build's numbering).
                            const ScriptValue* own_name = col.fields.field("spriteCollectionName");
                            const int mfile = opt.mod_set->find_file(set.file(col.ref.file).name());
                            bool found = false;
                            if (col.schema >= 0 && own_name && mfile >= 0) {
                                for (const UnityObject& o : opt.mod_set->file(mfile).objects()) {
                                    if (o.class_id != 114) continue;
                                    std::vector<std::uint8_t> cbytes;
                                    if (!opt.mod_set->file(mfile).read(o, &cbytes)) continue;
                                    ByteReader cr(cbytes.data(), cbytes.size());
                                    MonoBehaviourHeader ch;
                                    ScriptValue fields;
                                    std::string cerr;
                                    if (!read_mono_behaviour_header(cr, &ch) || !read_script_fields(cr, col.schema, &fields, &cerr) ||
                                        !cr.at_end()) {
                                        continue;
                                    }
                                    const ScriptValue* n = fields.field("spriteCollectionName");
                                    if (!n || n->s != own_name->s || !fields.field("spriteDefinitions")) continue;
                                    mod_fields = std::move(fields);
                                    found = true;
                                    break;
                                }
                            }
                            if (found) {
                                if (const ScriptValue* md = mod_fields.field("spriteDefinitions")) {
                                    std::map<std::string, const ScriptValue*> mine;
                                    for (const ScriptValue* d : col.defs) {
                                        if (const ScriptValue* n = d->field("name")) mine[n->s] = d;
                                    }
                                    for (const ScriptValue& d : md->items) {
                                        const ScriptValue* n = d.field("name");
                                        const auto g = n ? mine.find(n->s) : mine.end();
                                        if (g != mine.end() && !same_layout(*g->second, d)) {
                                            mod_defs = md;
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Image img(t.width, t.height);
                if (!decode_texture_rgba8(t, bytes.data(), &img.rgba, error)) return false;
                if (mod_defs) {
                    // The mod's art moved to this build's packing.
                    Image packed(own.width, own.height);
                    if (!decode_texture_rgba8(own, own_bytes.data(), &packed.rgba, error)) return false;
                    // The pieces the builds place apart: a point of this
                    // build's sprite is (dx, dy) further in the mod's
                    // (the mod made on the other build).
                    std::map<std::string, std::array<float, 2>> shift;
                    const int me = game_build() == GameBuild::January23 ? 1 : 0, other = 1 - me;
                    for (const auto& [key, at] : opt.mod_sprite_places) {
                        const std::size_t slash = key.find('/');
                        if (slash == std::string::npos || key.compare(0, slash, col.name) != 0) continue;
                        // x: world = place.x + x_s; y (down): world = place.y - y_s.
                        shift[key.substr(slash + 1)] = {at[me * 2] - at[other * 2], at[other * 2 + 1] - at[me * 2 + 1]};
                    }
                    std::string partial;
                    const int moved = repack_mod_atlas(col.defs, *mod_defs, static_cast<int>(atlas), img, &packed, &partial, shift);
                    img = std::move(packed);
                    appendf(&rep, "mod %s: %s made for another build's packing: %d sprites moved to this one's\n%s", opt.mod_name.c_str(),
                            col.name.c_str(), moved, partial.c_str());
                    std::fprintf(stderr, "texture mod: %s packed for another build of the game: its art moved to this one's layout (%d sprites)\n%s",
                                 col.name.c_str(), moved, partial.c_str());
                }
                if (col.font >= 0) {
                    // fonttint: the whole texture by its brightness, so every
                    // glyph keeps its place in one range.
                    auto ft = layout.font_tints.find(col.name);
                    if (ft != layout.font_tints.end()) {
                        tint_by_brightness(&img, ft->second.data(), ft->second.data() + 3);
                        appendf(&rep, "layout fonttint %s\n", col.name.c_str());
                    }
                }
                col.atlases[atlas] = std::move(img);
                col.atlas_loaded[atlas] = true;
            }
            Assembled a;
            std::string name = def.field("name") ? def.field("name")->s : "";
            if (!assemble(def, col.atlases[atlas], &a.image, a.bounds, error)) {
                *error = col.name + ":" + name + ": " + *error;
                return false;
            }
            if (col.blur > 0) {
                // The blur in the sprite's own pixels: screen px over the
                // largest scale it's drawn at (px per game unit), times the
                // image's pixels per game unit.
                const float scale = std::max(u.second.sx, u.second.sy);
                const float units_per_px = (a.bounds[2] - a.bounds[0]) > 0
                                               ? (a.bounds[2] - a.bounds[0]) / static_cast<float>(a.image.width)
                                               : 1.0f;
                const float sigma = scale > 0 ? col.blur / (scale * units_per_px) : col.blur;
                blur_image(&a.image, sigma, a.bounds, units_per_px);
                appendf(&rep, "blur: %s:%s (sigma %.1f source px)\n", col.name.c_str(), name.c_str(), sigma);
            }
            if (col.gray) {
                to_gray(&a.image);
                appendf(&rep, "gray: %s:%s\n", col.name.c_str(), name.c_str());
            }
            if (col.inner) {
                to_inner(&a.image);
                appendf(&rep, "inner: %s:%s\n", col.name.c_str(), name.c_str());
            }
            a.solid = single_color(a.image, &a.solid_rgba);
            // A gray, inner or blurred copy is the same art: its original collection's rule.
            const std::string base = col.name.substr(0, std::min({col.name.find("-gray"), col.name.find("-blur"), col.name.find("-inner")}));
            a.cls = classify(rules, base, name, &a.class_matched);
            assembled[u.first] = std::move(a);
        }
    }

    t_assemble = seconds_since(t_assemble_start);

    // Variants.
    const VariantSpec specs[] = {
        {Variant::Top800Old, kTop, 2, false}, {Variant::Top800New, kTop, 2, true}, {Variant::Top400, kTop, 1, false},
        {Variant::BottomOld, kBottom, 1, false}, {Variant::BottomNew, kBottom, 1, true},
    };
    const std::uint32_t hash = source_hash(set);
    std::error_code ec;
    fs::create_directories(opt.out_dir + "/scenes", ec);

    // Sharpening after scaling, at one level: an unsharp mask of amount 1,
    // sigma 0.7 (the font glyphs take the options' values).
    struct Level {
        const char* suffix;
        float amount, sigma;
    };
    const std::vector<Level> levels = {{"", 1.0f, 0.7f}};
    for (const Level& level : levels) { // (body not re-indented)
    // Every distinct (sprite, size) this level needs, scaled and sharpened
    // once (Old and New share sizes), on all cores.
    std::map<std::tuple<int, int, int, int>, Image> scaled_images;
    {
        for (const VariantSpec& spec : specs) {
            for (const auto& u : usage[spec.screen]) {
                const Assembled& a = assembled[u.first];
                if (a.solid) continue;
                const int w = std::max(1, static_cast<int>(std::lround(a.image.width * u.second.sx * spec.xmul)));
                const int h = std::max(1, static_cast<int>(std::lround(a.image.height * u.second.sy)));
                scaled_images[{u.first.collection, u.first.sprite, w, h}];
            }
        }
        std::vector<std::pair<const std::tuple<int, int, int, int>*, Image*>> jobs;
        for (auto& e : scaled_images) jobs.push_back({&e.first, &e.second});
        const Clock::time_point t0 = Clock::now();
        std::atomic<std::size_t> next{0};
        auto worker = [&] {
            for (std::size_t j = next++; j < jobs.size(); j = next++) {
                const auto& k = *jobs[j].first;
                const Assembled& a = assembled.at(SpriteKey{std::get<0>(k), std::get<1>(k)});
                Image scaled = resize_lanczos3(a.image, std::get<2>(k), std::get<3>(k));
                const Collection& kc = collections[static_cast<std::size_t>(std::get<0>(k))];
                const bool glyph = kc.font >= 0;
                // Nectar's own pictures (layout file=) are made at their size,
                // smoothed: not sharpened (sharpened, the tap hint's stylus
                // comes out with a dashed outline).
                const std::size_t si = static_cast<std::size_t>(std::get<1>(k));
                const ScriptValue* kn = si < kc.defs.size() ? kc.defs[si]->field("name") : nullptr;
                const bool own_art = kn && kn->s.find("@file:") != std::string::npos;
                const float amount = own_art ? 0.0f : glyph && opt.font_sharpen > 0 ? opt.font_sharpen : level.amount;
                if (amount > 0) unsharp_mask(&scaled, glyph ? opt.font_sigma : level.sigma, amount);
                if (glyph && opt.font_contrast != 1.0f) coverage_contrast(&scaled, opt.font_contrast);
                *jobs[j].second = std::move(scaled);
            }
        };
        const unsigned hw = std::thread::hardware_concurrency();
        const std::size_t count = std::max<std::size_t>(1, std::min<std::size_t>(hw ? hw : 1, jobs.size()));
        std::vector<std::thread> threads;
        for (std::size_t t = 1; t < count; ++t) threads.emplace_back(worker);
        worker();
        for (std::thread& t : threads) t.join();
        t_scale += seconds_since(t0);
    }
    std::map<Variant, std::vector<SpritePlan>> plans_by_variant;
    for (const VariantSpec& spec : specs) {
        std::vector<SpritePlan> plans;
        for (const auto& u : usage[spec.screen]) {
            const Assembled& a = assembled[u.first];
            SpritePlan p;
            p.key = u.first;
            p.format = preferred_format(a.cls, spec.new3ds);
            if (!a.solid) {
                p.scaled_w = std::max(1, static_cast<int>(std::lround(a.image.width * u.second.sx * spec.xmul)));
                p.scaled_h = std::max(1, static_cast<int>(std::lround(a.image.height * u.second.sy)));
                const Image& scaled = scaled_images.at({u.first.collection, u.first.sprite, p.scaled_w, p.scaled_h});
                const int tile = kMaxPage - 2 * kBorder;
                for (int ty = 0; ty < p.scaled_h; ty += tile) {
                    for (int tx = 0; tx < p.scaled_w; tx += tile) {
                        Piece piece;
                        piece.w = std::min(tile, p.scaled_w - tx);
                        piece.h = std::min(tile, p.scaled_h - ty);
                        piece.image = crop_with_border(scaled, tx, ty, piece.w, piece.h, kBorder);
                        const float bw = a.bounds[2] - a.bounds[0], bh = a.bounds[3] - a.bounds[1];
                        piece.pos[0] = a.bounds[0] + bw * tx / p.scaled_w;
                        piece.pos[1] = a.bounds[1] + bh * ty / p.scaled_h;
                        piece.pos[2] = a.bounds[0] + bw * (tx + piece.w) / p.scaled_w;
                        piece.pos[3] = a.bounds[1] + bh * (ty + piece.h) / p.scaled_h;
                        p.pieces.push_back(std::move(piece));
                    }
                }
            }
            plans.push_back(std::move(p));
        }
        // Memory fallback (textures.md §6): effects to ETC1A4, largest first.
        const std::uint32_t budget = spec.new3ds ? opt.budget_new : opt.budget_old;
        // Lazy sheets (game code loads one at a time, like the gallery's
        // photos): the largest counts, not all of them.
        auto scene_bytes = [&]() {
            std::uint32_t fixed = 0, lazy_max = 0;
            for (int c = 0; c < static_cast<int>(collections.size()); ++c) {
                const std::uint32_t b = page_bytes(plans, static_cast<int>(collections.size()), c);
                if (lazy_collections.count(c)) lazy_max = std::max(lazy_max, b);
                else fixed += b;
            }
            return fixed + lazy_max;
        };
        std::uint32_t bytes = scene_bytes();
        while (bytes > budget) {
            SpritePlan* largest = nullptr;
            for (SpritePlan& p : plans) {
                if (assembled[p.key].cls != ArtClass::Effect || p.format != PageFormat::RGBA8) continue;
                if (!largest || p.scaled_w * p.scaled_h > largest->scaled_w * largest->scaled_h) largest = &p;
            }
            if (!largest) break;
            largest->format = PageFormat::ETC1A4;
            const ScriptValue* nm = collections[static_cast<std::size_t>(largest->key.collection)]
                                        .defs[static_cast<std::size_t>(largest->key.sprite)]->field("name");
            appendf(&rep, "fallback %s: %s -> etc1a4 (scene over its %u MB budget)\n", formats::variant_dir(spec.variant),
                    nm ? nm->s.c_str() : "?", budget >> 20);
            bytes = scene_bytes();
        }
        if (bytes > budget) {
            appendf(&rep, "WARNING %s: %.2f MB is over the %u MB budget with every fallback applied\n",
                    formats::variant_dir(spec.variant), bytes / 1048576.0, budget >> 20);
        }
        plans_by_variant[spec.variant] = std::move(plans);
    }

    // Old and New identical (no character art): write once as "any".
    auto same_formats = [&](Variant a, Variant b) {
        const auto& pa = plans_by_variant[a];
        const auto& pb = plans_by_variant[b];
        if (pa.size() != pb.size()) return false;
        for (std::size_t i = 0; i < pa.size(); ++i) {
            if (pa[i].format != pb[i].format) return false;
        }
        return true;
    };
    std::vector<Variant> to_write;
    if (same_formats(Variant::Top800Old, Variant::Top800New)) {
        plans_by_variant[Variant::Top800Any] = std::move(plans_by_variant[Variant::Top800Old]);
        to_write.push_back(Variant::Top800Any);
    } else {
        to_write.push_back(Variant::Top800Old);
        to_write.push_back(Variant::Top800New);
    }
    to_write.push_back(Variant::Top400);
    if (same_formats(Variant::BottomOld, Variant::BottomNew)) {
        plans_by_variant[Variant::BottomAny] = std::move(plans_by_variant[Variant::BottomOld]);
        to_write.push_back(Variant::BottomAny);
    } else {
        to_write.push_back(Variant::BottomOld);
        to_write.push_back(Variant::BottomNew);
    }

    // Sheets: one file per collection per variant.
    for (Variant v : to_write) {
        std::vector<SpritePlan>& plans = plans_by_variant[v];
        const std::string vdir = std::string(formats::variant_dir(v)) + level.suffix;
        const std::string dir = opt.out_dir + "/sheets/" + vdir;
        std::uint32_t variant_total = 0;

        // Encodes a sheet's pages (from the cache when they're known), and
        // dumps them when asked.
        auto encode_pages = [&](const std::vector<Image>& page_images, std::vector<formats::PageInfo>* pages,
                                std::vector<std::vector<std::uint8_t>>* page_data, const std::string& dump_name) {
            for (std::size_t pg = 0; pg < pages->size(); ++pg) {
                std::vector<std::uint8_t> enc;
                const Clock::time_point t0 = Clock::now();
                const PageFormat f = static_cast<PageFormat>((*pages)[pg].format);
                encode_page_cached(opt.cache_dir, page_images[pg], f, &enc, &cache_hits);
                ++page_count;
                t_encode += seconds_since(t0);
                (*pages)[pg].data_size = static_cast<std::uint32_t>(enc.size());
                if (!opt.dump_dir.empty()) {
                    const std::string base = opt.dump_dir + "/" + vdir + "/" + dump_name + "_" + std::to_string(pg) + "_" + format_name(f);
                    fs::create_directories(opt.dump_dir + "/" + vdir, ec);
                    write_png_rgba8(base + ".png", page_images[pg].width, page_images[pg].height, page_images[pg].rgba);
                    if (std::FILE* fp = std::fopen((base + ".bin").c_str(), "wb")) {
                        std::fwrite(enc.data(), 1, enc.size(), fp);
                        std::fclose(fp);
                    }
                }
                page_data->push_back(std::move(enc));
            }
        };
        // Writes a sheet (sprites.md §3): the tables, then the pixels, every
        // page on a 128-byte boundary. Pages past page_data's are shared
        // references, whose data_offset (the shared sheet's page) stays.
        auto write_sheet = [&](ContainerWriter& w, const std::string& path, const std::string& name,
                               std::vector<formats::PageInfo> pages, const std::vector<std::vector<std::uint8_t>>& page_data,
                               const std::vector<formats::SpriteInfo>& sprites, const std::vector<formats::Quad>& quads,
                               const std::vector<formats::NameEntry>& names, const FontData* fd) {
            formats::SheetInfo info{};
            info.name_str = w.add_string(name);
            info.sprite_count = static_cast<std::uint16_t>(sprites.size());
            info.page_count = static_cast<std::uint16_t>(pages.size());
            info.quad_count = static_cast<std::uint16_t>(quads.size());
            info.variant = static_cast<std::uint8_t>(v);
            w.add_array(formats::kSectionSheetInfo, std::vector<formats::SheetInfo>{info});
            const int page_section = w.add_array(formats::kSectionPages, pages);
            w.add_array(formats::kSectionSprites, sprites);
            w.add_array(formats::kSectionQuads, quads);
            w.add_array(formats::kSectionNames, names);
            if (fd) {
                w.add_array(formats::kSectionFontInfo, std::vector<formats::FontInfo>{fd->info});
                w.add_array(formats::kSectionGlyphs, fd->glyphs);
                w.add_array(formats::kSectionKerning, fd->kerning);
            }
            std::vector<std::uint8_t> pixels;
            std::vector<std::uint32_t> rel;
            for (const auto& pd : page_data) {
                pixels.resize((pixels.size() + formats::kSectionAlign - 1) / formats::kSectionAlign * formats::kSectionAlign);
                rel.push_back(static_cast<std::uint32_t>(pixels.size()));
                pixels.insert(pixels.end(), pd.begin(), pd.end());
            }
            const int pixel_section = w.add_section(formats::kSectionPixels, std::move(pixels));
            w.layout();
            for (std::size_t pg = 0; pg < page_data.size(); ++pg) {
                pages[pg].data_offset = w.section_offset(pixel_section) + rel[pg];
            }
            std::memcpy(w.section(page_section).data(), pages.data(), pages.size() * sizeof(formats::PageInfo));
            return w.write(path, formats::kKindSheet, formats::kSheetVersion, hash);
        };

        // Shared pages (sprites.md §7): the UI art and
        // the fonts of the sheets a scene keeps loaded, packed together into
        // pages every one of those sheets refers to, so a label's glyphs and
        // the icons and frames around them draw from one texture and batch
        // together (the Girls app on the Old 3DS: 140 draw calls a frame from
        // glyph pages interleaving with the phone's art by depth). Lazy and
        // chosen collections (loaded on their own, from other scenes too) and
        // the other classes of art keep their own pages. A collection pass
        // writes one sheet alone, so it doesn't share.
        std::set<int> pooled; // the collections with pieces on the shared pages
        std::vector<formats::PageInfo> pool_pages;
        std::vector<std::vector<std::uint8_t>> pool_data;
        if (opt.only_collection.empty()) {
            std::vector<Piece*> pool_pieces;
            std::vector<PackItem> items;
            std::vector<int> groups;
            for (SpritePlan& p : plans) {
                const int ci = p.key.collection;
                if (lazy_collections.count(ci) || collection_folder.count(ci)) continue;
                if (p.format != PageFormat::RGBA8 || assembled[p.key].cls != ArtClass::Ui) continue;
                for (Piece& piece : p.pieces) {
                    if (piece.image.height > kSharedPageH) continue; // taller than a shared page (the phone's frame): its own sheet
                    pool_pieces.push_back(&piece);
                    items.push_back({piece.image.width, piece.image.height});
                    groups.push_back(ci);
                    pooled.insert(ci);
                }
            }
            // A mod pass with a pooled collection patched writes the shared
            // pages and every sheet on them again (they must agree). One
            // collection alone has nothing to share (the title's top).
            bool pool_patched = false;
            for (int ci : pooled) pool_patched = pool_patched || patched_collections.count(ci) > 0;
            if (pooled.size() < 2 || (!opt.mod_name.empty() && !pool_patched)) {
                pooled.clear();
            } else {
                const PackResult r = pack_grouped(items, groups, kMaxPage, kSharedPageH);
                std::vector<Image> images;
                for (std::size_t pg = 0; pg < r.page_w.size(); ++pg) {
                    images.emplace_back(r.page_w[pg], r.page_h[pg]);
                    formats::PageInfo info{};
                    info.width = static_cast<std::uint16_t>(r.page_w[pg]);
                    info.height = static_cast<std::uint16_t>(r.page_h[pg]);
                    info.format = static_cast<std::uint8_t>(PageFormat::RGBA8);
                    info.flags = formats::kPagePremultiplied;
                    pool_pages.push_back(info);
                }
                std::vector<long long> used(pool_pages.size(), 0);
                for (std::size_t k = 0; k < pool_pieces.size(); ++k) {
                    Piece& piece = *pool_pieces[k];
                    piece.shared = true;
                    piece.page = r.placements[k].page;
                    piece.x = r.placements[k].x;
                    piece.y = r.placements[k].y;
                    blit(piece.image, &images[static_cast<std::size_t>(piece.page)], piece.x, piece.y);
                    used[static_cast<std::size_t>(piece.page)] += static_cast<long long>(piece.w) * piece.h;
                }
                encode_pages(images, &pool_pages, &pool_data, formats::kSharedSheetName);
                std::uint32_t pool_bytes = 0;
                for (const formats::PageInfo& pi : pool_pages) pool_bytes += pi.data_size;
                variant_total += pool_bytes;
                // What the same pieces take in sheets of their own, for the report.
                std::uint32_t alone = 0;
                for (int ci : pooled) {
                    std::vector<PackItem> own;
                    for (std::size_t k = 0; k < items.size(); ++k) {
                        if (groups[k] == ci) own.push_back(items[k]);
                    }
                    const PackResult o = pack_rects(own, kMaxPage);
                    for (std::size_t i = 0; i < o.page_w.size(); ++i) {
                        alone += static_cast<std::uint32_t>(encoded_size(PageFormat::RGBA8, o.page_w[i], o.page_h[i]));
                    }
                }
                appendf(&rep, "shared pages %s: the ui art and fonts of %zu collections (%zu pieces) on %zu page(s), %.2f MB "
                        "(%.2f MB in sheets of their own)\n", vdir.c_str(), pooled.size(), pool_pieces.size(), pool_pages.size(),
                        pool_bytes / 1048576.0, alone / 1048576.0);
                for (std::size_t pg = 0; pg < pool_pages.size(); ++pg) {
                    appendf(&rep, "  page %zu: %dx%d, %.0f%% used\n", pg, pool_pages[pg].width, pool_pages[pg].height,
                            100.0 * used[pg] / (static_cast<double>(pool_pages[pg].width) * pool_pages[pg].height));
                }
                const std::string sheet_dir = dir + "/" + opt.scene_name + "/ui";
                fs::create_directories(sheet_dir, ec);
                std::string path = sheet_dir + "/" + formats::kSharedSheetName;
                if (!opt.mod_name.empty()) path += "+" + opt.mod_name;
                path += ".sht";
                ContainerWriter w;
                if (!write_sheet(w, path, formats::kSharedSheetName, pool_pages, pool_data, {}, {}, {}, nullptr)) {
                    return fail(error, "can't write " + path);
                }
            }
        }

        // A lazy group's aliases: a date place's grid border keyed by its
        // background (a location's backgrounds: puzzleGridBackgroundName
        // and puzzleGridBorderName), whatever the PC named it. Without it,
        // Tennis Courts' "date_grid_bg_tennis_courts" and "date_grid_border_
        // tennis_court" go to two sheets by their own names, and the date
        // there never begins (the border not in the background's sheet).
        std::map<std::string, std::string> group_alias; // a sprite's name -> the name whose group key it takes
        {
            const int main_file = set.find_file("mainData");
            if (main_file >= 0) {
                for (const UnityObject& o : set.file(main_file).objects()) {
                    if (o.class_id != unity_class::kResourceManager) continue;
                    std::vector<std::uint8_t> bytes;
                    std::vector<ResourceEntry> entries;
                    set.read({main_file, &o}, &bytes);
                    ByteReader r(bytes.data(), bytes.size());
                    read_resource_manager(r, &entries);
                    for (const ResourceEntry& e : entries) {
                        if (e.path.rfind("gamedata/locations/", 0) != 0) continue;
                        ScriptRead d = read_mono_behaviour(set, set.resolve(main_file, e.object));
                        const ScriptValue* bgs = d.fields.field("backgrounds");
                        if (!bgs) continue;
                        for (const ScriptValue& b : bgs->items) {
                            const ScriptValue* gb = b.field("puzzleGridBackgroundName");
                            const ScriptValue* gr = b.field("puzzleGridBorderName");
                            if (gb && gr && !gb->s.empty() && !gr->s.empty() && gb->s != gr->s) group_alias[gr->s] = gb->s;
                        }
                    }
                }
            }
        }

        for (std::size_t ci = 0; ci < collections.size(); ++ci) {
            const Collection& col = collections[ci];
            bool any = std::any_of(plans.begin(), plans.end(), [&](const SpritePlan& p) {
                return p.key.collection == static_cast<int>(ci);
            });
            if (!any) continue;
            if (!opt.mod_name.empty() && !patched_collections.count(static_cast<int>(ci)) && !pooled.count(static_cast<int>(ci))) continue;
            fs::create_directories(dir, ec);

            // A lazy collection (game code loads it, like the gallery's photos)
            // gets a sheet per sprite, <scene>/<folder>/<collection>.<sprite>.sht, so
            // only what's shown is in memory (a girl's photos all at once
            // don't fit beside the title on New 3DS).
            // With a layout group= prefix, a sheet per group instead,
            // <scene>/<folder>/<collection>.<group>.sht (a girl's small
            // photos together, for her profile).
            struct Subset {
                std::string name;      // "" the whole collection
                std::set<int> sprites;
            };
            std::vector<Subset> subsets{Subset{}};
            if (lazy_collections.count(static_cast<int>(ci))) {
                subsets.clear();
                const auto grp = collection_group.find(static_cast<int>(ci));
                std::map<std::string, std::size_t> by_name;
                for (const SpritePlan& p : plans) {
                    if (p.key.collection != static_cast<int>(ci)) continue;
                    const ScriptValue* sn = col.defs[static_cast<std::size_t>(p.key.sprite)]->field("name");
                    std::string name = sn ? sn->s : std::to_string(p.key.sprite);
                    if (const auto alias = group_alias.find(name); alias != group_alias.end()) {
                        appendf(report, "lazy group: %s keyed with %s\n", name.c_str(), alias->second.c_str());
                        name = alias->second;
                    }
                    // group=<prefix>[:<skip>]: the key is the first '_' token
                    // after the prefix, or (skip > 0; the date's
                    // grid art: date_grid_bg_<place> and date_grid_border_<place>
                    // in one sheet) what's left after skipping that many.
                    std::string prefix = grp != collection_group.end() ? grp->second : std::string();
                    int skip = 0;
                    if (const std::size_t colon = prefix.find(':'); colon != std::string::npos) {
                        skip = std::atoi(prefix.c_str() + colon + 1);
                        prefix = prefix.substr(0, colon);
                    }
                    if (grp != collection_group.end() && name.compare(0, prefix.size(), prefix) == 0) {
                        name = name.substr(prefix.size());
                        if (skip > 0) {
                            for (int k = 0; k < skip; ++k) {
                                const std::size_t us = name.find('_');
                                name = us == std::string::npos ? std::string() : name.substr(us + 1);
                            }
                        } else {
                            name = name.substr(0, name.find('_'));
                        }
                    }
                    auto [it, added] = by_name.emplace(name, subsets.size());
                    if (added) subsets.push_back(Subset{name, {}});
                    subsets[it->second].sprites.insert(p.key.sprite);
                }
            }
            for (const Subset& only : subsets) {
            auto in_sheet = [&](const SpritePlan& p) {
                return p.key.collection == static_cast<int>(ci) && (only.name.empty() || only.sprites.count(p.key.sprite));
            };

            ContainerWriter w;
            std::vector<formats::PageInfo> pages;
            std::vector<std::vector<std::uint8_t>> page_data;
            std::vector<Image> page_images;
            // Pack per format; pages of all formats share the sheet.
            for (PageFormat f : {PageFormat::RGBA8, PageFormat::ETC1, PageFormat::ETC1A4}) {
                std::vector<PackItem> items;
                std::vector<Piece*> pieces;
                for (SpritePlan& p : plans) {
                    if (!in_sheet(p) || p.format != f) continue;
                    for (Piece& piece : p.pieces) {
                        if (piece.shared) continue; // placed on the shared pages already
                        items.push_back({piece.image.width, piece.image.height});
                        pieces.push_back(&piece);
                    }
                }
                if (items.empty()) continue;
                PackResult r = pack_rects(items, kMaxPage);
                const int first_page = static_cast<int>(pages.size());
                for (std::size_t pg = 0; pg < r.page_w.size(); ++pg) {
                    page_images.emplace_back(r.page_w[pg], r.page_h[pg]);
                    formats::PageInfo info{};
                    info.width = static_cast<std::uint16_t>(r.page_w[pg]);
                    info.height = static_cast<std::uint16_t>(r.page_h[pg]);
                    info.format = static_cast<std::uint8_t>(f);
                    info.flags = formats::kPagePremultiplied;
                    pages.push_back(info);
                }
                for (std::size_t k = 0; k < pieces.size(); ++k) {
                    Piece& piece = *pieces[k];
                    piece.page = first_page + r.placements[k].page;
                    piece.x = r.placements[k].x;
                    piece.y = r.placements[k].y;
                    blit(piece.image, &page_images[static_cast<std::size_t>(piece.page)], piece.x, piece.y);
                }
            }
            encode_pages(page_images, &pages, &page_data, col.name);
            for (const formats::PageInfo& pi : pages) variant_total += pi.data_size;
            // The shared pages this sheet draws from, after its own: each a
            // reference to the shared sheet's page (sprites.md §7).
            std::map<int, int> shared_index; // shared page -> this sheet's page
            for (SpritePlan& p : plans) {
                if (!in_sheet(p)) continue;
                for (const Piece& piece : p.pieces) {
                    if (!piece.shared) continue;
                    const auto [it, added] = shared_index.emplace(piece.page, static_cast<int>(pages.size()));
                    if (!added) continue;
                    formats::PageInfo info = pool_pages[static_cast<std::size_t>(piece.page)];
                    info.flags |= formats::kPageShared;
                    info.data_offset = static_cast<std::uint32_t>(piece.page);
                    info.data_size = 0;
                    pages.push_back(info);
                }
            }

            // Sprites (index = tk2d ID), quads, names.
            std::vector<formats::SpriteInfo> sprites(col.defs.size());
            std::vector<formats::Quad> quads;
            std::vector<formats::NameEntry> names;
            for (std::size_t d = 0; d < col.defs.size(); ++d) {
                const ScriptValue* nm = col.defs[d]->field("name");
                const std::string name = nm ? nm->s : "";
                formats::SpriteInfo& si = sprites[d];
                si.name_str = w.add_string(name);
                si.name_hash = formats::name_hash(name.c_str());
                names.push_back({si.name_hash, static_cast<std::uint16_t>(d), 0});
                auto plan = std::find_if(plans.begin(), plans.end(), [&](const SpritePlan& p) {
                    return in_sheet(p) && p.key.sprite == static_cast<int>(d);
                });
                if (plan == plans.end()) continue;
                const Assembled& a = assembled[plan->key];
                si.flags = formats::kSpritePresent;
                std::copy(a.bounds, a.bounds + 4, si.bounds);
                if (a.solid) {
                    si.flags |= formats::kSpriteSolid;
                    si.solid_rgba = a.solid_rgba;
                    continue;
                }
                si.first_quad = static_cast<std::uint16_t>(quads.size());
                for (const Piece& piece : plan->pieces) {
                    formats::Quad q{};
                    q.page = static_cast<std::uint8_t>(piece.shared ? shared_index.at(piece.page) : piece.page);
                    std::copy(piece.pos, piece.pos + 4, q.pos);
                    const formats::PageInfo& pi = pages[q.page];
                    auto uv = [](int px, int size) {
                        return static_cast<std::uint16_t>(std::lround(65535.0 * px / size));
                    };
                    q.uv[0] = uv(piece.x + kBorder, pi.width);
                    q.uv[1] = uv(piece.y + kBorder, pi.height);
                    q.uv[2] = uv(piece.x + kBorder + piece.w, pi.width);
                    q.uv[3] = uv(piece.y + kBorder + piece.h, pi.height);
                    quads.push_back(q);
                }
                si.quad_count = static_cast<std::uint16_t>(quads.size() - si.first_quad);
            }
            std::sort(names.begin(), names.end(), [](const formats::NameEntry& a, const formats::NameEntry& b) {
                return a.hash < b.hash;
            });

            // Per scene: scenes that share a collection or a
            // font each get the sprites they use at their own scale. In a
            // folder per scene and kind: <scene>/<folder>/.
            const auto folder = collection_folder.find(static_cast<int>(ci));
            const std::string sheet_dir =
                dir + "/" + opt.scene_name + "/" + (folder != collection_folder.end() ? folder->second : std::string("ui"));
            fs::create_directories(sheet_dir, ec);
            std::string path = sheet_dir + "/" + col.name;
            if (!only.name.empty()) path += "." + only.name;
            if (!opt.mod_name.empty()) path += "+" + opt.mod_name;
            path += ".sht";
            const FontData* fd = col.font >= 0 ? &fonts[static_cast<std::size_t>(col.font)] : nullptr;
            if (!write_sheet(w, path, col.name, pages, page_data, sprites, quads, names, fd)) return fail(error, "can't write " + path);
            } // subsets
        }

        appendf(&rep, "\nsheets/%s: %.2f MB of pages\n", vdir.c_str(), variant_total / 1048576.0);
        for (const SpritePlan& p : plans) {
            const Assembled& a = assembled[p.key];
            const Collection& col = collections[static_cast<std::size_t>(p.key.collection)];
            const ScriptValue* nm = col.defs[static_cast<std::size_t>(p.key.sprite)]->field("name");
            if (a.solid) {
                appendf(&rep, "  %-40s %-10s solid #%08x (no texture)\n", nm ? nm->s.c_str() : "?", class_name(a.cls),
                        a.solid_rgba);
            } else {
                appendf(&rep, "  %-40s %-10s %-6s %4dx%-4d %zu piece(s)%s\n", nm ? nm->s.c_str() : "?",
                        class_name(a.cls), format_name(p.format).c_str(), p.scaled_w, p.scaled_h, p.pieces.size(),
                        a.class_matched ? "" : "  (no art class rule: ui)");
            }
        }
    }

    } // sharpness levels

    appendf(&rep, "\ntime: %.1f s total; assembling %.1f s, scaling and sharpening %.1f s, encoding %.1f s "
            "(%d of %d pages from the cache)\n",
            seconds_since(t_start), t_assemble, t_scale, t_encode, cache_hits, page_count);

    if (!opt.mod_name.empty()) {
        // A mod pass writes only the patched sheets.
        if (patched_collections.empty()) appendf(&rep, "mod %s: nothing in this scene to patch\n", opt.mod_name.c_str());
        report->append(rep);
        return true;
    }
    if (!opt.only_collection.empty()) {
        // A collection pass writes only that collection's sheets.
        report->append(rep);
        return true;
    }

    // The scene file.
    ContainerWriter w;
    std::vector<formats::Node> out_nodes(nodes.size());
    std::vector<formats::SpriteComponent> sprite_comps;
    std::vector<formats::TextComponent> text_comps;
    std::vector<formats::ButtonComponent> button_comps;
    std::vector<formats::NodeSound> node_sounds;
    std::vector<formats::NodeEffect> node_effects;
    std::vector<formats::TiledSprite> tiled_sprites;
    std::vector<formats::SlicedSprite> sliced_sprites;
    std::vector<formats::ButtonTransitionDef> transitions;
    std::vector<std::uint32_t> coll_names;
    std::map<int, std::uint16_t> scene_collection;
    auto scene_coll = [&](int c) {
        auto it = scene_collection.find(c);
        if (it != scene_collection.end()) return it->second;
        std::uint16_t idx = static_cast<std::uint16_t>(coll_names.size());
        coll_names.push_back(w.add_string(collections[static_cast<std::size_t>(c)].name));
        scene_collection[c] = idx;
        return idx;
    };
    std::set<std::string> ignored;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const PrefabNode& n = nodes[i];
        formats::Node& o = out_nodes[i];
        o.name_str = w.add_string(n.name);
        o.name_hash = formats::name_hash(n.name.c_str());
        o.parent = static_cast<std::int16_t>(n.parent);
        if (n.parent >= 0) out_nodes[static_cast<std::size_t>(n.parent)].child_count++;
        o.active = n.active ? 1 : 0;
        o.pos[0] = n.position[0];
        o.pos[1] = n.parent < 0 ? formats::kGameHeight - n.position[1] : -n.position[1];
        o.pos[2] = n.position[2];
        o.scale[0] = n.scale[0];
        o.scale[1] = n.scale[1];
        if (std::fabs(n.rotation[0]) > 1e-5f || std::fabs(n.rotation[1]) > 1e-5f) {
            appendf(&rep, "warning: %s rotates about x/y; only z is kept\n", n.path.c_str());
        }
        o.rotation = 2.0f * std::atan2(n.rotation[2], n.rotation[3]);
        for (const PrefabComponent& c : n.components) {
            if (c.class_id != unity_class::kMonoBehaviour) {
                if (c.class_id != 23 && c.class_id != 33 && c.class_id != 65) ignored.insert("class " + std::to_string(c.class_id));
                continue;
            }
            if (!display_script(c.script) && o.script_hash == 0) {
                o.script_str = w.add_string(c.script);
                o.script_hash = formats::name_hash(c.script.c_str());
            }
            if (c.script == "tk2dTiledSprite" && node_collection[i] >= 0) {
                // Its area and anchor (TILE); its sprite as any other's.
                const ScriptValue* dim = c.fields.field("_dimensions");
                const ScriptValue* anchor = c.fields.field("_anchor");
                formats::TiledSprite ts{};
                ts.node = static_cast<std::uint16_t>(i);
                ts.anchor = static_cast<std::uint8_t>(anchor ? anchor->i : 0);
                ts.width = dim && dim->floats.size() >= 2 ? dim->floats[0] : 0;
                ts.height = dim && dim->floats.size() >= 2 ? dim->floats[1] : 0;
                tiled_sprites.push_back(ts);
            }
            if (c.script == "tk2dSlicedSprite" && node_collection[i] >= 0) {
                // Its size, anchor and borders (SLIC); its sprite as any other's.
                const ScriptValue* dim = c.fields.field("_dimensions");
                const ScriptValue* anchor = c.fields.field("_anchor");
                formats::SlicedSprite ss{};
                ss.node = static_cast<std::uint16_t>(i);
                ss.anchor = static_cast<std::uint8_t>(anchor ? anchor->i : 0);
                ss.width = dim && dim->floats.size() >= 2 ? dim->floats[0] : 0;
                ss.height = dim && dim->floats.size() >= 2 ? dim->floats[1] : 0;
                static const char* const kBorders[4] = {"borderLeft", "borderRight", "borderTop", "borderBottom"};
                for (int k = 0; k < 4; ++k) {
                    const ScriptValue* b = c.fields.field(kBorders[k]);
                    ss.border[k] = b ? (b->type == ScriptValue::Type::Float ? static_cast<float>(b->f) : static_cast<float>(b->i)) : 0;
                }
                sliced_sprites.push_back(ss);
            }
            if ((c.script == "tk2dSprite" || c.script == "tk2dTiledSprite" || c.script == "tk2dSlicedSprite") &&
                node_collection[i] >= 0) {
                formats::SpriteComponent sc{};
                sc.collection = scene_coll(node_collection[i]);
                const ScriptValue* id = c.fields.field("_spriteId");
                sc.sprite = static_cast<std::uint16_t>(id ? id->i : 0);
                sc.color_rgba = rgba_from_floats(c.fields.field("_color"));
                const ScriptValue* s = c.fields.field("_scale");
                sc.scale[0] = s && s->floats.size() >= 2 ? s->floats[0] : 1;
                sc.scale[1] = s && s->floats.size() >= 2 ? s->floats[1] : 1;
                o.component = static_cast<std::uint8_t>(formats::ComponentKind::Sprite);
                o.component_index = static_cast<std::uint16_t>(sprite_comps.size());
                sprite_comps.push_back(sc);
            } else if (c.script == "tk2dTextMesh") {
                const ScriptValue* d = c.fields.field("data");
                if (!d) continue;
                formats::TextComponent tc{};
                tc.text_str = w.add_string(d->field("text") ? d->field("text")->s : "");
                tc.font_str = w.add_string(node_font[i] >= 0 ? fonts[static_cast<std::size_t>(node_font[i])].name : "");
                tc.color_rgba = rgba_from_floats(d->field("color"));
                tc.color2_rgba = rgba_from_floats(d->field("color2"));
                const ScriptValue* s = d->field("scale");
                tc.scale[0] = s && s->floats.size() >= 2 ? s->floats[0] : 1;
                tc.scale[1] = s && s->floats.size() >= 2 ? s->floats[1] : 1;
                tc.anchor = static_cast<std::uint8_t>(d->field("anchor") ? d->field("anchor")->i : 0);
                auto flag = [&](const char* name, std::uint8_t bit) {
                    const ScriptValue* v = d->field(name);
                    return v && v->b ? bit : 0;
                };
                tc.flags = static_cast<std::uint8_t>(flag("useGradient", 1) | flag("kerning", 2) |
                                                     flag("inlineStyling", 4) | flag("formatting", 8));
                tc.max_chars = static_cast<std::uint16_t>(d->field("maxChars") ? d->field("maxChars")->i : 0);
                tc.spacing = d->field("spacing") ? static_cast<float>(d->field("spacing")->f) : 0;
                tc.line_spacing = d->field("lineSpacing") ? static_cast<float>(d->field("lineSpacing")->f) : 0;
                tc.word_wrap_width = d->field("wordWrapWidth") ? static_cast<float>(d->field("wordWrapWidth")->i) : 0;
                if (o.component == 0) {
                    o.component = static_cast<std::uint8_t>(formats::ComponentKind::Text);
                    o.component_index = static_cast<std::uint16_t>(text_comps.size());
                }
                text_comps.push_back(tc);
            }
        }
        // Its sounds (NSND): a button's hover and click, a label's tick.
        auto add_sound = [&](const PrefabComponent* c, const char* field, formats::NodeSoundKind kind) {
            const std::string clip = audio_clip_name(set, c->file, c->fields.field(field));
            if (clip.empty()) return;
            node_sounds.push_back({static_cast<std::uint16_t>(i), static_cast<std::uint8_t>(kind), 0, w.add_string(clip)});
        };
        if (const PrefabComponent* b = n.script("ButtonObject")) {
            add_sound(b, "overSound", formats::NodeSoundKind::ButtonOver);
            add_sound(b, "clickSound", formats::NodeSoundKind::ButtonClick);
            // Its click burst (its clickEffectEmitter / clickEffectSpriteGroup) over
            // its box collider's area (NFX); without a collider, a warning.
            const ScriptValue* em = b->fields.field("clickEffectEmitter");
            const ScriptValue* sg = b->fields.field("clickEffectSpriteGroup");
            if (em && em->type == ScriptValue::Type::PPtr && !em->pptr.null()) {
                const std::string en = read_mono_behaviour(set, set.resolve(b->file, em->pptr)).header.name;
                const std::string gn = sg && sg->type == ScriptValue::Type::PPtr && !sg->pptr.null()
                                           ? read_mono_behaviour(set, set.resolve(b->file, sg->pptr)).header.name
                                           : std::string("-");
                const PrefabComponent* box = nullptr;
                for (const PrefabComponent& c : n.components) {
                    if (c.has_box) box = &c;
                }
                if (box) {
                    formats::NodeEffect fx{};
                    fx.node = static_cast<std::uint16_t>(i);
                    fx.emitter_str = w.add_string(en);
                    fx.group_str = w.add_string(gn);
                    fx.box_w = box->box_size[0];
                    fx.box_h = box->box_size[1];
                    fx.box_cx = box->box_center[0];
                    fx.box_cy = box->box_center[1];
                    node_effects.push_back(fx);
                } else {
                    appendf(&rep, "warning: %s: a click effect but no BoxCollider\n", n.path.c_str());
                }
            }
        }
        if (const PrefabComponent* l = n.script("LabelObject")) add_sound(l, "intValueSound", formats::NodeSoundKind::LabelTick);
        // Buttons after the sprite (their sprite transitions use its collection).
        if (const PrefabComponent* b = n.script("ButtonObject")) {
            formats::ButtonComponent bc{};
            bc.node = static_cast<std::uint16_t>(i);
            bc.first_transition = static_cast<std::uint16_t>(transitions.size());
            std::uint8_t* counts[3] = {&bc.over_count, &bc.down_count, &bc.disable_count};
            const char* lists[3] = {"overTransitionDefs", "downTransitionDefs", "disableTransitionDefs"};
            for (int k = 0; k < 3; ++k) {
                const ScriptValue* list = b->fields.field(lists[k]);
                if (!list) continue;
                for (const ScriptValue& t : list->items) {
                    formats::ButtonTransitionDef td{};
                    td.type = static_cast<std::uint8_t>(t.field("type") ? t.field("type")->i : 0);
                    td.flags = t.field("targetChild") && t.field("targetChild")->b ? 1 : 0;
                    td.value = t.field("val") ? static_cast<float>(t.field("val")->f) : 0;
                    td.duration = t.field("duration") ? static_cast<float>(t.field("duration")->f) : 0;
                    td.child_str = w.add_string(t.field("childName") ? t.field("childName")->s : "");
                    td.sprite = formats::kNoSprite;
                    const std::string sprite_name = t.field("spriteName") ? t.field("spriteName")->s : "";
                    // The sprite is in the collection of the node it changes: a
                    // child's when the transition targets one (the
                    // action menu's hover art is on ActionMenuButtonBackground,
                    // the button itself has no sprite).
                    int target = static_cast<int>(i);
                    if (td.flags & 1) {
                        const std::string child = t.field("childName") ? t.field("childName")->s : "";
                        target = -1;
                        for (std::size_t c = i + 1; c < nodes.size() && target < 0; ++c) {
                            // A descendant of i with that name (depth-first, so the nearest).
                            int p = nodes[c].parent;
                            while (p >= 0 && p != static_cast<int>(i)) p = nodes[static_cast<std::size_t>(p)].parent;
                            if (p == static_cast<int>(i) && nodes[c].name == child) target = static_cast<int>(c);
                        }
                    }
                    if (!sprite_name.empty() && target >= 0 && node_collection[static_cast<std::size_t>(target)] < 0) {
                        appendf(&rep, "warning: %s: button sprite '%s' on a node without a sprite\n", n.path.c_str(), sprite_name.c_str());
                    }
                    if (!sprite_name.empty() && target >= 0 && node_collection[static_cast<std::size_t>(target)] >= 0) {
                        const int tc = node_collection[static_cast<std::size_t>(target)];
                        const Collection& col = collections[static_cast<std::size_t>(tc)];
                        td.collection = scene_coll(tc);
                        for (std::size_t d = 0; d < col.defs.size(); ++d) {
                            if (col.defs[d]->field("name") && col.defs[d]->field("name")->s == sprite_name) {
                                td.sprite = static_cast<std::uint16_t>(d);
                            }
                        }
                        if (td.sprite == formats::kNoSprite) {
                            appendf(&rep, "warning: %s: button sprite '%s' not in %s\n", n.path.c_str(),
                                    sprite_name.c_str(), col.name.c_str());
                        }
                    }
                    const ScriptValue* font = t.field("font");
                    if (font && !font->pptr.null()) {
                        td.font_str = w.add_string(read_mono_behaviour(set, set.resolve(b->file, font->pptr)).header.name);
                    }
                    td.color_rgba = parse_hex_color(t.field("hexColor") ? t.field("hexColor")->s : "");
                    transitions.push_back(td);
                    ++*counts[k];
                }
            }
            button_comps.push_back(bc);
        }
    }
    formats::SceneInfo si{};
    si.name_str = w.add_string(opt.scene_name);
    si.node_count = static_cast<std::uint16_t>(out_nodes.size());
    si.collection_count = static_cast<std::uint16_t>(coll_names.size());
    si.sprite_count = static_cast<std::uint16_t>(sprite_comps.size());
    si.text_count = static_cast<std::uint16_t>(text_comps.size());
    si.button_count = static_cast<std::uint16_t>(button_comps.size());
    w.add_array(formats::kSectionSceneInfo, std::vector<formats::SceneInfo>{si});
    w.add_array(formats::kSectionNodes, out_nodes);
    w.add_array(formats::kSectionCollections, coll_names);
    w.add_array(formats::kSectionSpriteComponents, sprite_comps);
    w.add_array(formats::kSectionTextComponents, text_comps);
    w.add_array(formats::kSectionButtonComponents, button_comps);
    w.add_array(formats::kSectionButtonTransitions, transitions);
    w.add_array(formats::kSectionNodeSounds, node_sounds);
    w.add_array(formats::kSectionNodeEffects, node_effects);
    w.add_array(formats::kSectionTiledSprites, tiled_sprites);
    w.add_array(formats::kSectionSlicedSprites, sliced_sprites);
    // actionmenu.txt: the action menu's buttons as the PC sets them
    // up from their definitions: "button <node>
    // <action> <subtitle type> <icon sprite> <icon offset x> <icon offset y> <label>".
    {
        std::string menu;
        for (const PrefabNode& n : nodes) {
            for (const PrefabComponent& pc : n.components) {
                if (pc.script != "ActionMenuButton") continue;
                const ScriptValue* def = pc.fields.field("definition");
                if (!def || def->type != ScriptValue::Type::PPtr || def->pptr.null()) continue;
                ScriptRead d = read_mono_behaviour(set, set.resolve(pc.file, def->pptr));
                auto num = [&](const char* k) -> long long {
                    const ScriptValue* v = d.fields.field(k);
                    if (!v) return 0;
                    if (v->type == ScriptValue::Type::Float) return static_cast<long long>(std::lround(v->f));
                    return static_cast<long long>(v->i);
                };
                auto str = [&](const char* k) {
                    const ScriptValue* v = d.fields.field(k);
                    return v && !v->s.empty() ? v->s : std::string("-");
                };
                menu += "button " + n.name + " " + std::to_string(num("action")) + " " + std::to_string(num("subtitleType")) + " " +
                        str("iconName") + " " + std::to_string(num("iconOffsetX")) + " " + std::to_string(num("iconOffsetY")) + " " +
                        str("labelText") + "\n";
            }
        }
        if (!menu.empty()) {
            const std::string path = opt.out_dir + "/actionmenu.txt";
            std::FILE* f = std::fopen(path.c_str(), "wb");
            if (!f || std::fwrite(menu.data(), 1, menu.size(), f) != menu.size()) {
                if (f) std::fclose(f);
                return fail(error, "can't write " + path);
            }
            std::fclose(f);
        }
    }
    const std::string scene_path = opt.out_dir + "/scenes/" + opt.scene_name + ".scn";
    if (!w.write(scene_path, formats::kKindScene, formats::kSceneVersion, hash)) {
        return fail(error, "can't write " + scene_path);
    }
    appendf(&rep, "\nscenes/%s.scn: %zu nodes, %zu sprites, %zu texts, %zu buttons (%zu transitions), %zu collections\n",
            opt.scene_name.c_str(), out_nodes.size(), sprite_comps.size(), text_comps.size(), button_comps.size(),
            transitions.size(), coll_names.size());
    for (const std::string& s : ignored) appendf(&rep, "ignored component: %s\n", s.c_str());

    const std::string report_path = opt.out_dir + "/report-" + opt.scene_name + ".txt";
    if (std::FILE* f = std::fopen(report_path.c_str(), "wb")) {
        std::fwrite(rep.data(), 1, rep.size(), f);
        std::fclose(f);
    }
    report->append(rep);
    return true;
}

} // namespace nectar::converter
