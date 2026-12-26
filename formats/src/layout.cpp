#include "nectar/formats/layout.h"
#include "nectar/formats/sheet.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nectar::formats {
namespace {

struct Token {
    const char* p = nullptr;
    std::size_t n = 0;
    bool is(const char* s) const { return std::strlen(s) == n && std::memcmp(p, s, n) == 0; }
};

bool space(char c) { return c == ' ' || c == '\t' || c == '\r'; }

// Splits a line into tokens. A comment starts at a '#' that begins a token
// and is followed by a space or the line's end ("# text"), so colors such
// as #fbb4ed stay tokens.
int tokens(const char* p, const char* end, Token* out, int max) {
    int n = 0;
    while (p < end) {
        while (p < end && space(*p)) ++p;
        if (p >= end || (*p == '#' && (p + 1 >= end || space(p[1])))) break;
        const char* start = p;
        if (*p == '"') {
            // A quoted string is one token, quotes included.
            ++p;
            while (p < end && *p != '"') ++p;
            if (p < end) ++p;
        } else {
            // A quoted part inside a token keeps its spaces: text="Full Voice".
            while (p < end && !space(*p)) {
                if (*p == '"') {
                    ++p;
                    while (p < end && *p != '"') ++p;
                }
                if (p < end) ++p;
            }
        }
        if (n < max) out[n] = {start, static_cast<std::size_t>(p - start)};
        ++n;
    }
    return n;
}

bool number(const char* p, std::size_t n, float* out) {
    char buf[32];
    if (n == 0 || n >= sizeof buf) return false;
    std::memcpy(buf, p, n);
    buf[n] = 0;
    char* end = nullptr;
    *out = std::strtof(buf, &end);
    return end == buf + n;
}

bool pair(const char* p, std::size_t n, float out[2]) {
    const char* comma = static_cast<const char*>(std::memchr(p, ',', n));
    if (!comma) return false;
    return number(p, static_cast<std::size_t>(comma - p), &out[0]) &&
           number(comma + 1, n - static_cast<std::size_t>(comma - p) - 1, &out[1]);
}

// n numbers, comma-separated.
bool numbers(const char* p, std::size_t len, float* out, int count) {
    std::size_t start = 0;
    for (int k = 0; k < count; ++k) {
        std::size_t end = start;
        while (end < len && p[end] != ',') ++end;
        if ((end == len) != (k == count - 1)) return false;
        if (!number(p + start, end - start, &out[k])) return false;
        start = end + 1;
    }
    return true;
}

// x,y,w,h
bool four(const char* p, std::size_t n, float out[4]) {
    std::size_t start = 0;
    for (int k = 0; k < 4; ++k) {
        std::size_t end = start;
        while (end < n && p[end] != ',') ++end;
        if ((end == n) != (k == 3)) return false;
        if (!number(p + start, end - start, &out[k])) return false;
        start = end + 1;
    }
    return true;
}

bool fail(LayoutError* e, int line, const char* message) {
    if (e) {
        e->line = line;
        std::snprintf(e->message, sizeof e->message, "%s", message);
    }
    return false;
}

// #RRGGBB or #RRGGBBAA.
bool hex_color(const Token& t, std::uint8_t out[4]) {
    if ((t.n != 7 && t.n != 9) || t.p[0] != '#') return false;
    auto nibble = [](char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    out[3] = 255;
    for (std::size_t i = 0; i < (t.n - 1) / 2; ++i) {
        int hi = nibble(t.p[1 + i * 2]), lo = nibble(t.p[2 + i * 2]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<std::uint8_t>(hi * 16 + lo);
    }
    return true;
}

bool screen_name(const Token& t, LayoutScreen* s) {
    if (t.is("top")) *s = LayoutScreen::Top;
    else if (t.is("bottom")) *s = LayoutScreen::Bottom;
    else return false;
    return true;
}

} // namespace

bool parse_layout(const char* text, std::size_t size, LayoutSink* sink, LayoutError* error) {
    const char* p = text;
    const char* end = text + size;
    int line = 0;
    while (p < end) {
        ++line;
        const char* eol = static_cast<const char*>(std::memchr(p, '\n', static_cast<std::size_t>(end - p)));
        if (!eol) eol = end;
        Token t[16];
        int n = tokens(p, eol, t, 16);
        p = eol + 1;
        if (n == 0) continue;
        if (n > 16) return fail(error, line, "too many fields");

        if (t[0].is("view")) {
            LayoutScreen screen;
            if (n < 3 || !screen_name(t[1], &screen)) return fail(error, line, "view: expected 'view top|bottom <mode>'");
            LayoutView v;
            if (t[2].is("fit") && n == 3) v.mode = LayoutView::Mode::Fit;
            else if (t[2].is("crop") && n == 3) v.mode = LayoutView::Mode::Crop;
            else if (n == 5 && number(t[2].p, t[2].n, &v.scale) && number(t[3].p, t[3].n, &v.x) &&
                     number(t[4].p, t[4].n, &v.y)) {
                v.mode = LayoutView::Mode::Explicit;
            } else {
                return fail(error, line, "view: mode is fit, crop or '<scale> <x> <y>'");
            }
            sink->view(screen, v);
        } else if (t[0].is("swap")) {
            if (n != 3) return fail(error, line, "swap: expected 'swap <node name> <sprite>'");
            sink->swap(t[1].p, t[1].n, t[2].p, t[2].n);
        } else if (t[0].is("fonttint")) {
            const char* comma = n == 3 ? static_cast<const char*>(std::memchr(t[2].p, ',', t[2].n)) : nullptr;
            std::uint8_t c1[4] = {}, c2[4] = {};
            if (!comma || !hex_color(Token{t[2].p, static_cast<std::size_t>(comma - t[2].p)}, c1) ||
                !hex_color(Token{comma + 1, t[2].n - static_cast<std::size_t>(comma - t[2].p) - 1}, c2)) {
                return fail(error, line, "fonttint: expected 'fonttint <font> #dark,#light'");
            }
            sink->font_tint(t[1].p, t[1].n, c1, c2);
        } else if (t[0].is("fill")) {
            LayoutFill f;
            if (n < 3 || n > 4 || !screen_name(t[1], &f.screen) || !hex_color(t[2], f.top)) {
                return fail(error, line, "fill: expected 'fill top|bottom #RRGGBB [#RRGGBB]'");
            }
            if (n == 4) {
                if (!hex_color(t[3], f.bottom)) return fail(error, line, "fill: bad second color");
            } else {
                for (int k = 0; k < 4; ++k) f.bottom[k] = f.top[k];
            }
            sink->fill(f);
        } else if (t[0].is("text")) {
            if (n < 4 || t[3].n < 2 || t[3].p[0] != '"' || t[3].p[t[3].n - 1] != '"') {
                return fail(error, line, "text: expected 'text <name> <font> \"<string>\" [keys]'");
            }
            LayoutText added;
            added.node.path = t[1].p;
            added.node.path_len = t[1].n;
            added.font = t[2].p;
            added.font_len = t[2].n;
            added.text = t[3].p + 1;
            added.text_len = t[3].n - 2;
            for (int i = 4; i < n; ++i) {
                const Token& k = t[i];
                const char* eq = static_cast<const char*>(std::memchr(k.p, '=', k.n));
                if (!eq) {
                    if (k.is("hide")) { added.node.hide = true; continue; }
                    if (k.is("missing")) { added.missing = true; continue; }
                    return fail(error, line, "text: unknown flag");
                }
                Token key{k.p, static_cast<std::size_t>(eq - k.p)};
                Token value{eq + 1, k.n - key.n - 1};
                float f = 0;
                if (key.is("parent")) {
                    added.parent = value.p;
                    added.parent_len = value.n;
                    continue;
                }
                if (key.is("anchor")) {
                    if (!number(value.p, value.n, &f) || f < 0 || f > 8) return fail(error, line, "anchor= is 0..8");
                    added.anchor = static_cast<int>(f);
                } else if (key.is("z")) {
                    if (!number(value.p, value.n, &added.z)) return fail(error, line, "z= expects a number");
                } else if (key.is("screen")) {
                    if (!screen_name(value, &added.node.screen)) return fail(error, line, "screen= is top or bottom");
                    added.node.has_screen = true;
                } else if (key.is("pos")) {
                    if (!pair(value.p, value.n, added.node.pos)) return fail(error, line, "pos= expects x,y");
                    added.node.has_pos = true;
                } else if (key.is("move")) {
                    if (!pair(value.p, value.n, added.node.move)) return fail(error, line, "move= expects x,y");
                    added.node.has_move = true;
                } else if (key.is("scale")) {
                    if (!number(value.p, value.n, &added.node.scale) || added.node.scale <= 0) {
                        return fail(error, line, "scale= expects a positive number");
                    }
                    added.node.has_scale = true;
                } else if (key.is("color")) {
                    if (!hex_color(value, added.node.color)) return fail(error, line, "color= expects #RRGGBB or #RRGGBBAA");
                    added.node.has_color = true;
                } else {
                    return fail(error, line, "text: unknown key");
                }
            }
            sink->text(added);
        } else if (t[0].is("node") || t[0].is("sprite")) {
            const bool is_sprite = t[0].is("sprite");
            if (n < (is_sprite ? 3 : 2)) {
                return fail(error, line, is_sprite ? "sprite: expected 'sprite <name> <Collection>:<sprite>'"
                                                   : "node: expected a path");
            }
            LayoutSprite added;
            LayoutNode& node = added.node;
            node.path = t[1].p;
            node.path_len = t[1].n;
            int first_key = 2;
            if (is_sprite) {
                const char* colon = static_cast<const char*>(std::memchr(t[2].p, ':', t[2].n));
                if (!colon) return fail(error, line, "sprite: expected <Collection>:<sprite>");
                added.collection = t[2].p;
                added.collection_len = static_cast<std::size_t>(colon - t[2].p);
                added.sprite = colon + 1;
                added.sprite_len = t[2].n - added.collection_len - 1;
                first_key = 3;
            }
            for (int i = first_key; i < n; ++i) {
                const Token& k = t[i];
                const char* eq = static_cast<const char*>(std::memchr(k.p, '=', k.n));
                if (!eq) {
                    if (k.is("hide")) { node.hide = true; continue; }
                    if (!is_sprite && k.is("drop")) { node.drop = true; continue; }
                    if (is_sprite && k.is("flipx")) { added.flip_x = true; continue; }
                    if (is_sprite && k.is("flipy")) { added.flip_y = true; continue; }
                    if (is_sprite && k.is("gray")) { added.gray = true; continue; }
                    if (is_sprite && k.is("inner")) { added.inner = true; continue; }
                    if (is_sprite && k.is("shared")) { added.shared = true; continue; }
                    if (is_sprite && k.is("lazy")) { added.lazy = true; continue; }
                    if (is_sprite && k.is("chosen")) { added.chosen = true; continue; }
                    return fail(error, line, "node: unknown flag");
                }
                Token key{k.p, static_cast<std::size_t>(eq - k.p)};
                Token value{eq + 1, k.n - key.n - 1};
                if (is_sprite && (key.is("lazy") || key.is("chosen"))) {
                    (key.is("lazy") ? added.lazy : added.chosen) = true;
                    added.folder = value.p;
                    added.folder_len = value.n;
                    continue;
                }
                if (is_sprite && key.is("group")) {
                    added.group = value.p;
                    added.group_len = value.n;
                    continue;
                }
                if (is_sprite && key.is("parent")) {
                    added.parent = value.p;
                    added.parent_len = value.n;
                    continue;
                }
                if (is_sprite && key.is("file")) {
                    added.file = value.p;
                    added.file_len = value.n;
                    continue;
                }
                if (is_sprite && key.is("crop")) {
                    // x,y,w,h
                    float v[4] = {};
                    int got = 0;
                    const char* q = value.p;
                    const char* end = value.p + value.n;
                    while (q < end && got < 4) {
                        const char* comma = static_cast<const char*>(std::memchr(q, ',', static_cast<std::size_t>(end - q)));
                        const char* stop = comma ? comma : end;
                        if (!number(q, static_cast<std::size_t>(stop - q), &v[got])) break;
                        ++got;
                        q = comma ? comma + 1 : end;
                    }
                    if (got != 4 || q != end || v[2] <= 0 || v[3] <= 0) return fail(error, line, "crop= expects x,y,w,h");
                    added.has_crop = true;
                    for (int i = 0; i < 4; ++i) added.crop[i] = v[i];
                    continue;
                }
                if (is_sprite && key.is("tile")) {
                    float v[2];
                    if (!numbers(value.p, value.n, v, 2) || v[0] <= 0 || v[1] <= 0) return fail(error, line, "tile= expects w,h");
                    added.has_tile = true;
                    added.tile[0] = v[0];
                    added.tile[1] = v[1];
                    continue;
                }
                if (is_sprite && key.is("lightkey")) {
                    // Only its light parts: a darkkey on negated brightness.
                    float v[2];
                    if (!numbers(value.p, value.n, v, 2) || v[1] <= v[0] || v[0] <= 0) {
                        return fail(error, line, "lightkey= expects lo,hi (1..255, lo below hi)");
                    }
                    added.darkkey[0] = -v[1];
                    added.darkkey[1] = -v[0];
                    added.has_darkkey = true;
                    continue;
                }
                if (is_sprite && key.is("darkkey")) {
                    if (!numbers(value.p, value.n, added.darkkey, 2) || added.darkkey[1] <= added.darkkey[0]) {
                        return fail(error, line, "darkkey= expects lo,hi (0..255, lo below hi)");
                    }
                    added.has_darkkey = true;
                    continue;
                }
                if (is_sprite && (key.is("tint") || key.is("outline"))) {
                    const char* comma = static_cast<const char*>(std::memchr(value.p, ',', value.n));
                    if (!comma) return fail(error, line, "tint= expects #dark,#light; outline= expects #color,width");
                    Token first{value.p, static_cast<std::size_t>(comma - value.p)};
                    Token second{comma + 1, value.n - first.n - 1};
                    std::uint8_t c1[4] = {}, c2[4] = {};
                    if (!hex_color(first, c1)) return fail(error, line, "tint= / outline=: a colour is #RRGGBB");
                    if (key.is("tint")) {
                        if (!hex_color(second, c2)) return fail(error, line, "tint= expects #dark,#light");
                        for (int k = 0; k < 3; ++k) added.tint[k] = c1[k], added.tint[3 + k] = c2[k];
                        added.has_tint = true;
                    } else {
                        if (!number(second.p, second.n, &added.outline_width) || added.outline_width <= 0) {
                            return fail(error, line, "outline= expects #color,width");
                        }
                        for (int k = 0; k < 3; ++k) added.outline_color[k] = c1[k];
                        added.has_outline = true;
                    }
                    continue;
                }
                if (is_sprite && key.is("checker")) {
                    if (!numbers(value.p, value.n, added.checker, 6) || added.checker[0] <= 0 || added.checker[1] <= 0) {
                        return fail(error, line, "checker= expects w,h,ax,ay,bx,by");
                    }
                    added.has_checker = true;
                    continue;
                }
                if (is_sprite && (key.is("fillshade") || key.is("phone"))) {
                    // fillshade=#edge,#middle; phone=scale,#edge,#middle
                    const char* p = value.p;
                    const char* end = value.p + value.n;
                    float scale = 0;
                    if (key.is("phone")) {
                        const char* c = static_cast<const char*>(std::memchr(p, ',', value.n));
                        if (!c || !number(p, static_cast<std::size_t>(c - p), &scale) || scale <= 0) {
                            return fail(error, line, "phone= expects scale,#edge,#middle");
                        }
                        p = c + 1;
                    }
                    const char* c2 = static_cast<const char*>(std::memchr(p, ',', static_cast<std::size_t>(end - p)));
                    if (!c2) return fail(error, line, "fillshade= / phone=: two colours, #edge,#middle");
                    Token first{p, static_cast<std::size_t>(c2 - p)};
                    Token second{c2 + 1, static_cast<std::size_t>(end - c2 - 1)};
                    std::uint8_t a[4] = {}, b[4] = {};
                    if (!hex_color(first, a) || !hex_color(second, b)) return fail(error, line, "fillshade= / phone=: a colour is #RRGGBB");
                    std::uint8_t* to = key.is("phone") ? added.phone_colors : added.fillshade;
                    for (int k = 0; k < 3; ++k) to[k] = a[k], to[3 + k] = b[k];
                    if (key.is("phone")) {
                        added.has_phone = true;
                        added.phone_scale = scale;
                    } else {
                        added.has_fillshade = true;
                    }
                    continue;
                }
                if (is_sprite && key.is("extend")) {
                    added.extend[5] = -1;
                    if ((!numbers(value.p, value.n, added.extend, 6) && !numbers(value.p, value.n, added.extend, 5)) ||
                        added.extend[0] <= 0) {
                        return fail(error, line, "extend= expects height,top,border,skip0,skip1[,siderow]");
                    }
                    added.has_extend = true;
                    continue;
                }
                if (is_sprite && key.is("slice")) {
                    // w,h,left,right,top,bottom
                    float v[6] = {};
                    int got = 0;
                    const char* q = value.p;
                    const char* end = value.p + value.n;
                    while (q < end && got < 6) {
                        const char* comma = static_cast<const char*>(std::memchr(q, ',', static_cast<std::size_t>(end - q)));
                        const char* stop = comma ? comma : end;
                        if (!number(q, static_cast<std::size_t>(stop - q), &v[got])) break;
                        ++got;
                        q = comma ? comma + 1 : end;
                    }
                    if (got != 6 || q != end || v[0] <= 0 || v[1] <= 0) {
                        return fail(error, line, "slice= expects w,h,left,right,top,bottom");
                    }
                    added.has_slice = true;
                    for (int i = 0; i < 6; ++i) added.slice[i] = v[i];
                    continue;
                }
                if (is_sprite && key.is("blur")) {
                    if (!number(value.p, value.n, &added.blur) || added.blur < 0 || added.blur > 16) {
                        return fail(error, line, "blur= is 0..16 px");
                    }
                    continue;
                }
                if (is_sprite && key.is("z")) {
                    if (!number(value.p, value.n, &added.z)) return fail(error, line, "z= expects a number");
                    continue;
                }
                if (key.is("screen")) {
                    if (!screen_name(value, &node.screen)) return fail(error, line, "screen= is top or bottom");
                    node.has_screen = true;
                } else if (key.is("pos")) {
                    if (!pair(value.p, value.n, node.pos)) return fail(error, line, "pos= expects x,y");
                    node.has_pos = true;
                } else if (key.is("move")) {
                    if (!pair(value.p, value.n, node.move)) return fail(error, line, "move= expects x,y");
                    node.has_move = true;
                } else if (key.is("color")) {
                    if (!hex_color(value, node.color)) return fail(error, line, "color= expects #RRGGBB or #RRGGBBAA");
                    node.has_color = true;
                } else if (key.is("scale")) {
                    float xy[2];
                    if (std::memchr(value.p, ',', value.n) && pair(value.p, value.n, xy) && xy[0] > 0 && xy[1] > 0) {
                        node.scale = xy[0];
                        node.scale_y = xy[1];
                    } else if (!number(value.p, value.n, &node.scale) || node.scale <= 0) {
                        return fail(error, line, "scale= expects a positive number, or x,y");
                    }
                    node.has_scale = true;
                } else if (key.is("depth")) {
                    if (!number(value.p, value.n, &node.depth)) return fail(error, line, "depth= expects a number");
                    node.has_depth = true;
                } else if (key.is("z") && !is_sprite) {
                    if (!number(value.p, value.n, &node.z)) return fail(error, line, "z= expects a number");
                    node.has_z = true;
                } else if (key.is("clip")) { // (on a sprite too: the profile's top, its tile)
                    if (!four(value.p, value.n, node.clip) || node.clip[2] <= 0 || node.clip[3] <= 0) {
                        return fail(error, line, "clip= expects x,y,w,h");
                    }
                    node.has_clip = true;
                } else if (key.is("wrap") && !is_sprite) {
                    if (!number(value.p, value.n, &node.wrap) || node.wrap <= 0) return fail(error, line, "wrap= expects a width");
                } else if (key.is("anchor") && !is_sprite) {
                    float f = -1;
                    if (!number(value.p, value.n, &f) || f < 0 || f > 8) return fail(error, line, "anchor= is 0..8");
                    node.anchor = static_cast<int>(f);
                } else if (key.is("text") && !is_sprite) {
                    if (value.n < 2 || value.p[0] != '"' || value.p[value.n - 1] != '"') {
                        return fail(error, line, "text= expects a quoted string");
                    }
                    node.text = value.p + 1;
                    node.text_len = value.n - 2;
                    node.has_text = true;
                } else {
                    return fail(error, line, "node: unknown key");
                }
            }
            if (is_sprite) sink->sprite(added);
            else sink->node(node);
        } else {
            return fail(error, line, "expected 'view', 'node', 'sprite', 'text', 'swap', 'fill' or 'fonttint'");
        }
    }
    return true;
}

void resolve_view(const LayoutView& v, float sw, float sh, float* scale, float* x, float* y) {
    if (v.mode == LayoutView::Mode::Explicit) {
        *scale = v.scale;
        *x = v.x;
        *y = v.y;
        return;
    }
    float fx = sw / kGameWidth, fy = sh / kGameHeight;
    float s = v.mode == LayoutView::Mode::Fit ? (fx < fy ? fx : fy) : (fx > fy ? fx : fy);
    *scale = s;
    *x = (sw - kGameWidth * s) * 0.5f;
    *y = (sh - kGameHeight * s) * 0.5f;
}

const char* variant_dir(Variant v) {
    switch (v) {
        case Variant::Top800Old: return "top800-old";
        case Variant::Top800New: return "top800-new";
        case Variant::Top400: return "top400";
        case Variant::BottomOld: return "bottom-old";
        case Variant::BottomNew: return "bottom-new";
        case Variant::Top800Any: return "top800";
        case Variant::BottomAny: return "bottom";
    }
    return "?";
}

} // namespace nectar::formats
