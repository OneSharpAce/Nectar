#include "nectar/core/scene.h"

#include "nectar/core/depth_mesh.h"
#include "nectar/core/girl_depth.h"
#include "nectar/core/photo_depth.h"
#include "nectar/core/profile.h"
#include "nectar/formats/layout.h"
#include "nectar/platform/fs.h"
#include "nectar/platform/platform.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace nectar::core {

float Scene::eye_shift_ = 0; // the 3D slider's eye (set_eye_shift): every scene's

namespace {

constexpr float kScreenW[2] = {400, 320};
constexpr float kScreenH[2] = {240, 240};

void set_error(char* error, std::size_t size, const char* fmt, const char* a = "", const char* b = "") {
    if (error && size) std::snprintf(error, size, fmt, a, b);
}

// Reads a whole file into memory from `alloc` (malloc or texture memory).
void* read_whole(const char* path, std::size_t* size_out, bool texture_memory) {
    // One open for both the size and the bytes.
    const std::uint64_t t0 = platform::now_us();
    fs::File file;
    if (!fs::open_file(path, &file)) return nullptr;
    const std::uint64_t t1 = platform::now_us();
    void* p = file.size ? (texture_memory ? gfx::alloc_texture_memory(file.size) : std::malloc(file.size)) : nullptr;
    if (!p && file.size && texture_memory) {
        // (A big sheet can fail with megabytes still free: the log says what
        // it needed and what was free.)
        platform::log("out of texture memory: %s needs %u KB, %u KB linear free", path, static_cast<unsigned>(file.size / 1024),
                      static_cast<unsigned>(platform::memory_stats().linear_free / 1024));
    }
    const bool ok = p && fs::read_open_file(&file, p);
    fs::close_file(&file);
    if (!ok) {
        if (p && texture_memory) gfx::free_texture_memory(p);
        else std::free(p);
        return nullptr;
    }
    const std::uint64_t t2 = platform::now_us();
    if (t2 - t0 > 100000) {
        platform::log("read %s: open %.0f ms, read %.0f ms (%u KB)", path, (t1 - t0) / 1000.0, (t2 - t1) / 1000.0,
                      static_cast<unsigned>(file.size / 1024));
    }
    *size_out = file.size;
    return p;
}

float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

// A font's kerning pairs ordered by (c0, c1), for the binary search below
// (no letter pair scans the whole table). The converter writes them
// ordered; older content is ordered here, in the sheet's own memory (read
// into ours).
void sort_kerning(const formats::Kerning* kerning, std::uint32_t count) {
    if (!kerning || count < 2) return;
    auto* k = const_cast<formats::Kerning*>(kerning);
    std::stable_sort(k, k + count, [](const formats::Kerning& a, const formats::Kerning& b) {
        return a.c0 != b.c0 ? a.c0 < b.c0 : a.c1 < b.c1;
    });
}

float kerning_amount(const formats::Kerning* kerning, std::uint32_t count, std::uint16_t a, std::uint16_t b) {
    std::uint32_t lo = 0, hi = count;
    while (lo < hi) {
        const std::uint32_t mid = (lo + hi) / 2;
        const formats::Kerning& k = kerning[mid];
        if (k.c0 < a || (k.c0 == a && k.c1 < b)) lo = mid + 1;
        else hi = mid;
    }
    return lo < count && kerning[lo].c0 == a && kerning[lo].c1 == b ? kerning[lo].amount : 0.0f;
}

char g_content_dir[64] = "content";
char g_mod[32] = "";

template <typename T>
T* alloc_array(int n) {
    return static_cast<T*>(std::calloc(static_cast<std::size_t>(n > 0 ? n : 1), sizeof(T)));
}

} // namespace

// Applies layout lines to the loaded scene's nodes.
struct SceneLayoutSink : formats::LayoutSink {
    Scene* scene;
    formats::LayoutView views[2];
    int bad_line_path = 0;
    char bad_path[128] = "";

    void view(formats::LayoutScreen s, const formats::LayoutView& v) override { views[static_cast<int>(s)] = v; }
    void fill(const formats::LayoutFill& f) override {
        const int s = static_cast<int>(f.screen);
        auto premul = [](const std::uint8_t c[4]) {
            return gfx::Color{static_cast<std::uint8_t>(c[0] * c[3] / 255), static_cast<std::uint8_t>(c[1] * c[3] / 255),
                              static_cast<std::uint8_t>(c[2] * c[3] / 255), c[3]};
        };
        scene->has_fill_[s] = true;
        scene->fill_top_[s] = premul(f.top);
        scene->fill_bottom_[s] = premul(f.bottom);
    }
    void sprite(const formats::LayoutSprite& s) override {
        // The converter added it as a child of the root with this name.
        const char* root = scene->node_count_ > 0 ? scene->view_.string(scene->nodes_[0].name_str) : "";
        char path[256];
        // The converter added it under its parent= node, or the root.
        int len = s.parent ? std::snprintf(path, sizeof path, "%.*s/%.*s", static_cast<int>(s.parent_len), s.parent,
                                           static_cast<int>(s.node.path_len), s.node.path)
                           : std::snprintf(path, sizeof path, "%s/%.*s", root, static_cast<int>(s.node.path_len), s.node.path);
        formats::LayoutNode n = s.node;
        n.path = path;
        n.path_len = len > 0 ? static_cast<std::size_t>(len) : 0;
        node(n);
        const int i = scene->resolve_path(n.path, n.path_len);
        if (i >= 0) {
            scene->layout_[i].shared_top = s.shared;
            scene->layout_[i].lazy = s.lazy;
            scene->layout_[i].chosen = s.chosen;
            const char* folder = s.folder ? s.folder : s.lazy ? "lazy" : s.chosen ? "chosen" : "";
            const std::size_t len = s.folder ? s.folder_len : std::strlen(folder);
            std::snprintf(scene->layout_[i].folder, sizeof scene->layout_[i].folder, "%.*s", static_cast<int>(len), folder);
        }
    }
    void text(const formats::LayoutText& t) override {
        formats::LayoutSprite as_sprite;
        as_sprite.node = t.node;
        as_sprite.parent = t.parent;
        as_sprite.parent_len = t.parent_len;
        sprite(as_sprite);
    }
    void node(const formats::LayoutNode& n) override {
        if (n.drop) return; // (left out by the converter: not in the scene)
        int i = scene->resolve_path(n.path, n.path_len);
        if (i < 0) {
            if (!bad_path[0]) {
                std::size_t len = n.path_len < sizeof bad_path - 1 ? n.path_len : sizeof bad_path - 1;
                std::memcpy(bad_path, n.path, len);
                bad_path[len] = 0;
            }
            return;
        }
        Scene::NodeLayout& l = scene->layout_[i];
        if (n.has_screen) l.screen = static_cast<std::uint8_t>(n.screen);
        if (n.has_pos) {
            l.has_pos = true;
            l.pos[0] = n.pos[0];
            l.pos[1] = n.pos[1];
        }
        if (n.has_move) {
            l.move[0] = n.move[0];
            l.move[1] = n.move[1];
        }
        if (n.wrap > 0) l.wrap = n.wrap;
        if (n.has_clip) {
            l.has_clip = true;
            for (int k = 0; k < 4; ++k) l.clip[k] = n.clip[k];
        }
        if (n.has_scale) {
            l.scale = n.scale;
            l.scale_y = n.scale_y > 0 ? n.scale_y : n.scale;
        }
        if (n.hide) l.hidden = true;
        if (n.has_color) {
            l.has_color = true;
            l.color = {n.color[0], n.color[1], n.color[2], n.color[3]};
        }
        if (n.anchor >= 0) l.anchor_plus1 = n.anchor + 1;
        if (n.has_z) scene->anim_[i].z = n.z;
        if (n.has_depth) {
            l.has_depth = true;
            l.depth = n.depth;
        }
        if (n.has_text) {
            std::free(l.text);
            l.text = static_cast<char*>(std::malloc(n.text_len + 1));
            if (l.text) {
                std::memcpy(l.text, n.text, n.text_len);
                l.text[n.text_len] = 0;
            }
        }
    }
};

bool Scene::load(const char* name, const char* layout_text, std::size_t layout_size, char* error,
                 std::size_t error_size) {
    unload();
    // Where a load's time goes (logged at the end).
    const std::uint64_t t_start = platform::now_us();
    std::uint64_t t_layout = 0, t_sheets = 0, t_fonts = 0;
    int sheet_count = 0, font_count = 0;
    std::snprintf(name_, sizeof name_, "%s", name);
    char path[160];
    std::snprintf(path, sizeof path, "%s/scenes/%s.scn", g_content_dir, name);
    std::size_t size = 0;
    scene_memory_ = read_whole(path, &size, false);
    if (!scene_memory_) {
        set_error(error, error_size, "can't read %s", path);
        return false;
    }
    view_ = {static_cast<const std::uint8_t*>(scene_memory_), size};
    if (!view_.valid(formats::kKindScene, formats::kSceneVersion)) {
        set_error(error, error_size, "%s is from another converter version: convert again", path);
        unload();
        return false;
    }
    std::size_t n = 0;
    nodes_ = static_cast<const formats::Node*>(view_.section(formats::kSectionNodes, sizeof(formats::Node), &n));
    node_count_ = static_cast<int>(n);
    sprite_components_ = static_cast<const formats::SpriteComponent*>(
        view_.section(formats::kSectionSpriteComponents, sizeof(formats::SpriteComponent), &n));
    sprite_component_count_ = static_cast<int>(n);
    collections_ = static_cast<const std::uint32_t*>(view_.section(formats::kSectionCollections, 4, &n));
    collection_count_ = static_cast<int>(n);
    text_components_ = static_cast<const formats::TextComponent*>(
        view_.section(formats::kSectionTextComponents, sizeof(formats::TextComponent), &n));
    text_component_count_ = static_cast<int>(n);

    layout_ = alloc_array<NodeLayout>(node_count_);
    world_ = alloc_array<World>(node_count_);
    anim_ = alloc_array<NodeAnim>(node_count_);
    flags_ = alloc_array<std::uint8_t>(node_count_);
    visible_ = alloc_array<std::uint8_t>(node_count_);
    stale_ = alloc_array<std::uint8_t>(node_count_);
    parent_ = alloc_array<std::int16_t>(node_count_);
    {
        std::size_t count = 0;
        buttons_ = static_cast<const formats::ButtonComponent*>(
            view_.section(formats::kSectionButtonComponents, sizeof(formats::ButtonComponent), &count));
        button_count_ = buttons_ ? static_cast<int>(count) : 0;
        transitions_ = static_cast<const formats::ButtonTransitionDef*>(
            view_.section(formats::kSectionButtonTransitions, sizeof(formats::ButtonTransitionDef), &count));
        transition_count_ = transitions_ ? static_cast<int>(count) : 0;
        node_sounds_ = static_cast<const formats::NodeSound*>(
            view_.section(formats::kSectionNodeSounds, sizeof(formats::NodeSound), &count));
        node_sound_count_ = node_sounds_ ? static_cast<int>(count) : 0;
        node_effects_ = static_cast<const formats::NodeEffect*>(
            view_.section(formats::kSectionNodeEffects, sizeof(formats::NodeEffect), &count));
        node_effect_count_ = node_effects_ ? static_cast<int>(count) : 0;
        tiled_ = static_cast<const formats::TiledSprite*>(
            view_.section(formats::kSectionTiledSprites, sizeof(formats::TiledSprite), &count));
        tiled_count_ = tiled_ ? static_cast<int>(count) : 0;
        sliced_ = static_cast<const formats::SlicedSprite*>(
            view_.section(formats::kSectionSlicedSprites, sizeof(formats::SlicedSprite), &count));
        sliced_count_ = sliced_ ? static_cast<int>(count) : 0;
    }
    button_of_ = alloc_array<int>(node_count_);
    if (button_of_) {
        for (int i = 0; i < node_count_; ++i) button_of_[i] = -1;
        for (int b = 0; b < button_count_; ++b) {
            if (buttons_[b].node < node_count_) button_of_[buttons_[b].node] = b;
        }
    }
    order_[0] = alloc_array<int>(node_count_);
    order_[1] = alloc_array<int>(node_count_);
    opaque_ = alloc_array<bool>(node_count_);
    sheets_ = alloc_array<Sheet>(collection_count_ * 2);
    if (!layout_ || !world_ || !order_[0] || !order_[1] || !opaque_ || !button_of_ || !sheets_ || !anim_) {
        set_error(error, error_size, "out of memory loading %s", path);
        unload();
        return false;
    }
    for (int i = 0; i < node_count_; ++i) {
        layout_[i].scale = 1;
        layout_[i].scale_y = 1;
        const formats::Node& n = nodes_[i];
        // The alpha starts as saved in the sprite's or text's color.
        float alpha = 1.0f;
        if (n.component == static_cast<std::uint8_t>(formats::ComponentKind::Sprite) &&
            n.component_index < sprite_component_count_) {
            alpha = (sprite_components_[n.component_index].color_rgba >> 24) / 255.0f;
        } else if (n.component == static_cast<std::uint8_t>(formats::ComponentKind::Text) &&
                   n.component_index < text_component_count_) {
            alpha = (text_components_[n.component_index].color_rgba >> 24) / 255.0f;
        }
        anim_[i] = {n.pos[0], n.pos[1], n.pos[2], n.scale[0], n.scale[1], n.rotation, alpha, 0.0f, 0.0f, 1.0f, {1.0f, 1.0f, 1.0f}};
    }

    // Layout: screens, moves, scales, positions; then each node's screen
    // passes down to children that don't set their own.
    SceneLayoutSink sink;
    sink.scene = this;
    std::uint8_t* own_screen = static_cast<std::uint8_t*>(std::calloc(static_cast<std::size_t>(node_count_) + 1, 1));
    for (int i = 0; i < node_count_; ++i) layout_[i].screen = 0xFF;
    const std::uint64_t t_layout0 = platform::now_us();
    formats::LayoutError lerr;
    bool ok = formats::parse_layout(layout_text, layout_size, &sink, &lerr);
    if (!ok || sink.bad_path[0]) {
        if (!ok) {
            char line[16];
            std::snprintf(line, sizeof line, "%d", lerr.line);
            set_error(error, error_size, "layout line %s: %s", line, lerr.message);
        } else {
            set_error(error, error_size, "layout: no node %s", sink.bad_path);
        }
        std::free(own_screen);
        unload();
        return false;
    }
    for (int i = 0; i < node_count_; ++i) {
        const int parent = nodes_[i].parent;
        if (layout_[i].screen == 0xFF) layout_[i].screen = parent >= 0 ? layout_[parent].screen : 0;
        if (parent >= 0 && layout_[parent].hidden) layout_[i].hidden = true;
    }
    std::free(own_screen);
    for (int s = 0; s < 2; ++s) {
        formats::resolve_view(sink.views[s], kScreenW[s], kScreenH[s], &view_scale_[s], &view_x_[s], &view_y_[s]);
    }

    t_layout = platform::now_us() - t_layout0;
    const std::uint64_t t_sheets0 = platform::now_us();
    // The shared pages first: the sheets below draw from them (sprites.md §7).
    for (int s = 0; s < 2; ++s) {
        if (!load_shared(s, error, error_size)) {
            unload();
            return false;
        }
    }
    // Sheets for every (collection, screen) a sprite is drawn on.
    // (Nodes the layout hides made no textures; they draw nothing if shown.)
    for (int i = 0; i < node_count_; ++i) {
        if (layout_[i].hidden || layout_[i].lazy || layout_[i].chosen) continue;
        if (nodes_[i].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) continue;
        if (nodes_[i].component_index >= sprite_component_count_) continue;
        const int c = sprite_components_[nodes_[i].component_index].collection;
        if (c >= collection_count_ || sheet(c, sheet_screen(i))->memory) continue;
        const std::uint64_t t0 = platform::now_us();
        if (!load_sheet(c, sheet_screen(i), error, error_size)) {
            unload();
            return false;
        }
        ++sheet_count;
        const std::uint64_t took = platform::now_us() - t0;
        if (took > 100000) {
            platform::log("scene %s: sheet %s (%s) %.0f ms", name, view_.string(collections_[c]), sheet_screen(i) == 0 ? "top" : "bottom",
                          took / 1000.0);
        }
    }

    t_sheets = platform::now_us() - t_sheets0;
    const std::uint64_t t_fonts0 = platform::now_us();
    // Fonts for every text node, on the screen it is drawn on.
    fonts_ = alloc_array<Font>(text_component_count_);
    text_font_ = alloc_array<int>(text_component_count_);
    text_cache_.assign(static_cast<std::size_t>(text_component_count_), TextCache{});
    if (!fonts_ || !text_font_) {
        set_error(error, error_size, "out of memory loading %s", path);
        unload();
        return false;
    }
    for (int t = 0; t < text_component_count_; ++t) {
        const char* name = view_.string(text_components_[t].font_str);
        int f = 0;
        while (f < font_count_ && std::strcmp(view_.string(fonts_[f].name_str), name) != 0) ++f;
        if (f == font_count_) fonts_[font_count_++].name_str = text_components_[t].font_str;
        text_font_[t] = f;
    }
    for (int i = 0; i < node_count_; ++i) {
        if (layout_[i].hidden) continue;
        if (nodes_[i].component != static_cast<std::uint8_t>(formats::ComponentKind::Text)) continue;
        if (nodes_[i].component_index >= text_component_count_) continue;
        Font& f = fonts_[text_font_[nodes_[i].component_index]];
        const int scr = layout_[i].screen;
        const char* name = view_.string(f.name_str);
        if (!name[0] || f.sheets[scr].memory) continue;
        ++font_count;
        if (!load_named_sheet(name, scr, &f.sheets[scr], error, error_size)) {
            unload();
            return false;
        }
        const formats::FileView& v = f.sheets[scr].view;
        std::size_t count = 0;
        f.info[scr] = static_cast<const formats::FontInfo*>(v.section(formats::kSectionFontInfo, sizeof(formats::FontInfo), &count));
        f.glyphs[scr] = static_cast<const formats::Glyph*>(v.section(formats::kSectionGlyphs, sizeof(formats::Glyph), &count));
        f.kerning[scr] = static_cast<const formats::Kerning*>(v.section(formats::kSectionKerning, sizeof(formats::Kerning), &count));
        f.kerning_count[scr] = static_cast<std::uint32_t>(count);
        sort_kerning(f.kerning[scr], f.kerning_count[scr]);
        if (!f.info[scr] || !f.glyphs[scr]) {
            set_error(error, error_size, "%s isn't a font sheet", name);
            unload();
            return false;
        }
    }
    t_fonts = platform::now_us() - t_fonts0;
    for (int i = 0; i < node_count_; ++i) opaque_[i] = sprite_opaque(i);
    for (int i = 0; i < node_count_; ++i) {
        parent_[i] = nodes_[i].parent;
        visible_[i] = 0;
        stale_[i] = 1;
        refresh_flags(i);
    }
    platform::log("scene %s: %.0f ms (layout %.0f ms, %d sheets %.0f ms, %d fonts %.0f ms, %d nodes)", name,
                  (platform::now_us() - t_start) / 1000.0, t_layout / 1000.0, sheet_count, t_sheets / 1000.0, font_count,
                  t_fonts / 1000.0, node_count_);
    updated_ = false;
    world_ready_ = false;
    return true;
}

bool Scene::load_sheet(int collection, int screen, char* error, std::size_t error_size) {
    return load_named_sheet(view_.string(collections_[collection]), screen, sheet(collection, screen), error, error_size);
}

bool Scene::load_named_sheet(const char* name, int screen, Sheet* s, char* error, std::size_t error_size,
                             const char* folder, const char* scene) {
    char path[192];
    if (!read_sheet_file(name, screen, folder, scene, s, path, sizeof path)) {
        set_error(error, error_size, "no sheet for %s (%s screen)", name, screen == 0 ? "top" : "bottom");
        return false;
    }
    return parse_sheet(s, screen, path, scene, error, error_size);
}

bool Scene::load_shared(int screen, char* error, std::size_t error_size) {
    Sheet* s = &shared_[screen];
    if (s->memory) return true;
    char path[192];
    if (!read_sheet_file(formats::kSharedSheetName, screen, "ui", nullptr, s, path, sizeof path)) return true; // none
    return parse_sheet(s, screen, path, nullptr, error, error_size);
}

bool Scene::read_sheet_file(const char* name, int screen, const char* folder, const char* scene, Sheet* s, char* path,
                            std::size_t path_size) {
    const char* scene_dir = scene ? scene : name_;
    const platform::Info& info = platform::info();
    const char* dirs[2] = {nullptr, nullptr};
    if (screen == 0) {
        if (gfx::top_wide()) {
            dirs[0] = info.is_new_model ? "top800-new" : "top800-old";
            dirs[1] = "top800";
        } else {
            dirs[0] = "top400";
        }
    } else {
        dirs[0] = info.is_new_model ? "bottom-new" : "bottom-old";
        dirs[1] = "bottom";
    }
    std::size_t size = 0;
    // The chosen mod's version first (girl art), then the game's.
    for (int pass = g_mod[0] ? 0 : 1; pass < 2 && !s->memory; ++pass) {
        for (const char* dir : dirs) {
            if (!dir) continue;
            if (pass == 0) {
                std::snprintf(path, path_size, "%s/sheets/%s/%s/%s/%s+%s.sht", g_content_dir, dir, scene_dir, folder, name, g_mod);
            } else {
                std::snprintf(path, path_size, "%s/sheets/%s/%s/%s/%s.sht", g_content_dir, dir, scene_dir, folder, name);
            }
            s->memory = read_whole(path, &size, true);
            if (s->memory) break;
        }
    }
    if (!s->memory) return false;
    s->view = {static_cast<const std::uint8_t*>(s->memory), size};
    return true;
}

bool Scene::parse_sheet(Sheet* s, int screen, const char* path, const char* scene, char* error, std::size_t error_size) {
    if (!s->view.valid(formats::kKindSheet, formats::kSheetVersion)) {
        set_error(error, error_size, "%s is from another converter version: convert again", path);
        return false;
    }
    std::size_t n = 0;
    s->pages = static_cast<const formats::PageInfo*>(s->view.section(formats::kSectionPages, sizeof(formats::PageInfo), &n));
    s->page_count = static_cast<std::uint16_t>(n);
    s->sprites = static_cast<const formats::SpriteInfo*>(
        s->view.section(formats::kSectionSprites, sizeof(formats::SpriteInfo), &n));
    s->sprite_count = static_cast<std::uint16_t>(n);
    s->quads = static_cast<const formats::Quad*>(s->view.section(formats::kSectionQuads, sizeof(formats::Quad), &n));
    s->names = static_cast<const formats::NameEntry*>(s->view.section(formats::kSectionNames, sizeof(formats::NameEntry), &n));
    s->name_count = s->names ? static_cast<std::uint32_t>(n) : 0;
    if (s->page_count > kMaxPages) {
        set_error(error, error_size, "%s has too many pages", path);
        return false;
    }
    for (int p = 0; p < s->page_count; ++p) {
        const formats::PageInfo& pi = s->pages[p];
        if (pi.flags & formats::kPageShared) {
            // The shared sheet's texture (this scene's: a sheet from another
            // scene's folder would need that scene's).
            const Sheet& pool = shared_[screen];
            if (s == &pool || (scene && std::strcmp(scene, name_) != 0) || !pool.memory || pi.data_offset >= pool.page_count) {
                set_error(error, error_size, "%s needs its scene's shared pages: convert again", path);
                return false;
            }
            s->textures[p] = pool.textures[pi.data_offset];
            continue;
        }
        s->textures[p] = gfx::create_texture(pi.width, pi.height, static_cast<gfx::TextureFormat>(pi.format),
                                             static_cast<const std::uint8_t*>(s->memory) + pi.data_offset, pi.data_size);
        texture_bytes_ += pi.data_size;
    }
    return true;
}

void Scene::destroy_sheet_textures(Sheet* s) {
    for (int p = 0; p < s->page_count; ++p) {
        if (s->pages[p].flags & formats::kPageShared) continue;
        gfx::destroy_texture(s->textures[p]);
    }
}

bool Scene::load_lazy(int node, const char* sprite, char* error, std::size_t error_size, const char* collection,
                      const char* scene) {
    if (node < 0 || node >= node_count_) return false;
    if (nodes_[node].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) return false;
    const int c = sprite_components_[nodes_[node].component_index].collection;
    if (c >= collection_count_) return false;
    char name[128];
    std::snprintf(name, sizeof name, "%s.%s", collection ? collection : view_.string(collections_[c]), sprite);
    return load_into(node, name, error, error_size, scene);
}

bool Scene::load_chosen(int node, const char* collection, char* error, std::size_t error_size) {
    if (node < 0 || node >= node_count_) return false;
    if (nodes_[node].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) return false;
    const int c = sprite_components_[nodes_[node].component_index].collection;
    if (c >= collection_count_) return false;
    return load_into(node, collection ? collection : view_.string(collections_[c]), error, error_size);
}

bool Scene::load_into(int node, const char* sheet_name, char* error, std::size_t error_size, const char* scene) {
    const int c = sprite_components_[nodes_[node].component_index].collection;
    unload_lazy(node);
    Sheet* s = sheet(c, sheet_screen(node));
    const char* folder = layout_[node].folder[0] ? layout_[node].folder : "ui";
    if (load_named_sheet(sheet_name, sheet_screen(node), s, error, error_size, folder, scene)) {
        s->named = true;
        return true;
    }
    // A failed load leaves nothing behind (it fails before making textures).
    destroy_sheet_textures(s);
    gfx::free_texture_memory(s->memory);
    *s = Sheet{};
    return false;
}

void Scene::free_sheet(Sheet* s) {
    if (!s->memory) return;
    for (int p = 0; p < s->page_count; ++p) texture_bytes_ -= s->pages[p].data_size; // (a shared page: 0)
    destroy_sheet_textures(s);
    gfx::free_texture_memory(s->memory);
    *s = Sheet{};
}

bool Scene::reload_top(char* error, std::size_t error_size) {
    const std::uint64_t t0 = platform::now_us();
    // Everything of the top's goes first, then the shared pages come back,
    // then the sheets that draw from them.
    std::vector<bool> reload(static_cast<std::size_t>(collection_count_), false);
    std::vector<bool> reload_font(static_cast<std::size_t>(font_count_), false);
    for (int c = 0; c < collection_count_; ++c) {
        Sheet* s = sheet(c, 0);
        if (!s->memory) continue;
        reload[static_cast<std::size_t>(c)] = !s->named;
        free_sheet(s);
    }
    for (int f = 0; f < font_count_; ++f) {
        if (!fonts_[f].sheets[0].memory) continue;
        reload_font[static_cast<std::size_t>(f)] = true;
        free_sheet(&fonts_[f].sheets[0]);
    }
    free_sheet(&shared_[0]);
    if (!load_shared(0, error, error_size)) return false;
    for (int c = 0; c < collection_count_; ++c) {
        if (reload[static_cast<std::size_t>(c)] && !load_sheet(c, 0, error, error_size)) return false;
    }
    for (int f = 0; f < font_count_; ++f) {
        Font& font = fonts_[f];
        if (!reload_font[static_cast<std::size_t>(f)]) continue;
        if (!load_named_sheet(view_.string(font.name_str), 0, &font.sheets[0], error, error_size)) return false;
        const formats::FileView& v = font.sheets[0].view;
        std::size_t count = 0;
        font.info[0] = static_cast<const formats::FontInfo*>(v.section(formats::kSectionFontInfo, sizeof(formats::FontInfo), &count));
        font.glyphs[0] = static_cast<const formats::Glyph*>(v.section(formats::kSectionGlyphs, sizeof(formats::Glyph), &count));
        font.kerning[0] = static_cast<const formats::Kerning*>(v.section(formats::kSectionKerning, sizeof(formats::Kerning), &count));
        font.kerning_count[0] = static_cast<std::uint32_t>(count);
        sort_kerning(font.kerning[0], font.kerning_count[0]);
    }
    for (TextCache& c : text_cache_) c.valid = false;
    for (int i = 0; i < node_count_; ++i) opaque_[i] = sprite_opaque(i);
    updated_ = false;
    for (Composite& c : composites_) c.patch_sprite.clear(); // (the new sheets' sprite ids)
    platform::log("scene %s: the top's art again (%s) in %.0f ms", name_, gfx::top_wide() ? "800px" : "400px",
                  (platform::now_us() - t0) / 1000.0);
    return true;
}

void Scene::unload_lazy(int node) {
    if (node < 0 || node >= node_count_) return;
    free_depth_mesh(node);
    if (nodes_[node].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) return;
    const int c = sprite_components_[nodes_[node].component_index].collection;
    if (c >= collection_count_) return;
    free_sheet(sheet(c, sheet_screen(node)));
}

void Scene::free_depth_mesh(int node) {
    for (DepthMesh& d : depth_meshes_) {
        if (d.node != node) continue;
        gfx::destroy_mesh(d.mesh);
        d = DepthMesh{};
    }
}

gfx::Mesh Scene::depth_mesh_of(int node) const {
    for (const DepthMesh& d : depth_meshes_) {
        if (d.node == node) return d.mesh;
    }
    return {};
}

bool Scene::load_depth_mesh(int node, const char* sprite) {
    if (node < 0 || node >= node_count_) return false;
    free_depth_mesh(node);
    DepthMesh* slot = nullptr;
    for (DepthMesh& d : depth_meshes_) {
        if (d.node < 0) {
            slot = &d;
            break;
        }
    }
    if (!slot) return false;
    char name[96], path[160];
    photo_depth_name(sprite, name, sizeof name);
    std::snprintf(path, sizeof path, "layouts/depth/%s.txt", name);
    std::uint32_t size = 0;
    if (!fs::file_size(path, &size) || size == 0 || size > 256 * 1024) return false; // (none: this photo stays flat)
    std::vector<char> text(size);
    std::uint32_t got = 0;
    PhotoDepth depth;
    if (!fs::read_file(path, text.data(), size, &got) || !parse_photo_depth(text.data(), got, &depth)) {
        platform::log("depth: can't read %s", path);
        return false;
    }
    DepthMeshBuild built;
    gfx::Mesh mesh;
    if (build_depth_mesh(depth.cols, depth.rows, depth.shift.data(), depth.cells.data(), static_cast<int>(depth.cells.size() / 4),
                         &built)) {
        mesh = gfx::create_mesh(built.points.data(), static_cast<int>(built.points.size()), built.indices.data(),
                                static_cast<int>(built.indices.size()));
    }
    if (!mesh.valid()) {
        platform::log("depth: no room for %s's mesh", name);
        return false;
    }
    slot->node = node;
    slot->mesh = mesh;
    platform::log("depth: %s (%d cells)", name, static_cast<int>(depth.cells.size() / 4));
    return true;
}

// ---- A girl as one picture (set_composite; the girls in 3D) ----------

bool Scene::set_composite(int slot, int root, const GirlDepth* depth, bool flip) {
    if (slot < 0 || slot >= kComposites) return false;
    free_composite(slot);
    Composite& c = composites_[slot];
    if (root < 0 || root >= node_count_ || !depth || depth->patches.empty()) {
        mark_composites();
        return root < 0;
    }
    c.root = root;
    c.depth = depth;
    c.flip = flip;
    mark_composites();
    return true;
}

void Scene::set_depth_ceiling(const int* nodes, int count, float margin, float reach) {
    ceiling_.clear();
    ceiling_margin_ = margin;
    ceiling_reach_ = reach > 0 ? reach : 1;
    for (int k = 0; k < count && static_cast<int>(ceiling_.size()) < gfx::MeshCeiling::kMax; ++k) {
        if (nodes[k] < 0 || nodes[k] >= node_count_) continue;
        Ceiling c;
        c.node = nodes[k];
        for (int i = 0; i < node_count_; ++i) {
            if (nodes_[i].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) continue;
            for (int p = i; p >= 0; p = parent(p)) {
                if (p == c.node) {
                    c.sprites.push_back(i);
                    break;
                }
            }
        }
        if (!c.sprites.empty()) ceiling_.push_back(std::move(c));
    }
}

void Scene::mark_composites() {
    composite_of_.assign(static_cast<std::size_t>(node_count_), 0);
    for (int i = 0; i < node_count_; ++i) {
        for (int p = i; p >= 0; p = parent(p)) {
            for (int s = 0; s < kComposites; ++s) {
                if (composites_[s].root == p) composite_of_[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(s + 1);
            }
            if (composite_of_[static_cast<std::size_t>(i)]) break;
        }
    }
}

void Scene::free_composite(int slot) {
    Composite& c = composites_[slot];
    if (c.mesh.valid()) gfx::destroy_mesh(c.mesh);
    if (c.target.valid()) gfx::destroy_target(c.target);
    c = Composite{};
}

bool Scene::composite_active(int slot) const {
    const Composite& c = composites_[slot];
    return c.root >= 0 && c.depth && eye_shift_ != 0 && visible_ && visible_[c.root];
}

void Scene::refresh_composite(int slot) {
    Composite& c = composites_[slot];
    const GirlDepth& d = *c.depth;
    // The art she shows that has a depth, back to front.
    std::vector<int> signature, patches;
    const int* order = order_[0];
    for (int k = 0; k < order_count_[0]; ++k) {
        const int i = order[k];
        if (composite_of_[static_cast<std::size_t>(i)] != slot + 1) continue;
        if (nodes_[i].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) continue;
        if (c.patch_sprite.empty()) {
            // Each patch's sprite in her sheet (every piece of hers draws from it).
            for (const GirlDepth::Patch& p : d.patches) c.patch_sprite.push_back(sprite_id(i, p.sprite.c_str()));
        }
        const int sprite = sprite_of(i);
        for (std::size_t p = 0; p < c.patch_sprite.size(); ++p) {
            if (c.patch_sprite[p] != sprite || sprite < 0) continue;
            signature.push_back(i);
            signature.push_back(sprite);
            patches.push_back(static_cast<int>(p));
            break;
        }
    }
    if (signature == c.signature && (c.ready || c.failed)) return;
    c.signature = signature;
    c.ready = false;
    c.failed = true;
    if (c.mesh.valid()) gfx::destroy_mesh(c.mesh);
    c.mesh = {};
    const std::uint64_t t0 = platform::now_us();
    std::vector<float> shift;
    std::vector<std::uint16_t> cells;
    DepthMeshBuild built;
    if (!compose_girl_depth(d, patches.data(), static_cast<int>(patches.size()), &shift)) return;
    merge_depth_cells(d.cols, d.rows, shift.data(), 1.0f / 8, &cells);
    if (!build_depth_mesh(d.cols, d.rows, shift.data(), cells.data(), static_cast<int>(cells.size() / 4), &built)) return;
    c.mesh = gfx::create_mesh(built.points.data(), static_cast<int>(built.points.size()), built.indices.data(),
                              static_cast<int>(built.indices.size()));
    if (!c.mesh.valid()) return;
    c.ready = true;
    c.failed = false;
    platform::log("girl 3D: %d pieces, %d cells, %d triangles (%.1f ms)", static_cast<int>(patches.size()),
                  static_cast<int>(cells.size() / 4), static_cast<int>(built.indices.size() / 3), (platform::now_us() - t0) / 1000.0);
}

void Scene::composite_corners(int slot, float corners[8], float* x0, float* y0) const {
    // Her grid's corners in her art's space (the layer containers': the art
    // nodes' parent), mirrored at 1200 - x for the alt girl, on the screen.
    const Composite& c = composites_[slot];
    const GirlDepth& d = *c.depth;
    int frame = c.root;
    for (int i = 0; i < node_count_; ++i) {
        if (composite_of_[static_cast<std::size_t>(i)] == slot + 1 &&
            nodes_[i].component == static_cast<std::uint8_t>(formats::ComponentKind::Sprite) && parent(i) >= 0) {
            frame = parent(i);
            break;
        }
    }
    ensure_world(frame);
    const float* m = world_[frame].m;
    const float vs = view_scale_[0], vx = view_x_[0], vy = view_y_[0];
    const float lx[2] = {d.x0, d.x0 + d.spacing * static_cast<float>(d.cols - 1)};
    const float ly[2] = {d.y0, d.y0 + d.spacing * static_cast<float>(d.rows - 1)};
    float minx = 1e9f, miny = 1e9f;
    for (int k = 0; k < 4; ++k) {
        float x = lx[k & 1];
        const float y = ly[k >> 1];
        if (c.flip) x = 1200.0f - x;
        corners[k * 2] = (m[0] * x + m[2] * y + m[4]) * vs + vx;
        corners[k * 2 + 1] = (m[1] * x + m[3] * y + m[5]) * vs + vy;
        minx = std::min(minx, corners[k * 2]);
        miny = std::min(miny, corners[k * 2 + 1]);
    }
    *x0 = std::floor(minx);
    *y0 = std::floor(miny);
}

void Scene::draw_composite_picture(int slot) {
    Composite& c = composites_[slot];
    float corners[8], x0 = 0, y0 = 0;
    composite_corners(slot, corners, &x0, &y0);
    float w = 0, h = 0;
    for (int k = 0; k < 4; ++k) {
        w = std::max(w, corners[k * 2] - x0);
        h = std::max(h, corners[k * 2 + 1] - y0);
    }
    auto pow2 = [](float v) {
        int p = 8;
        while (p < 512 && static_cast<float>(p) < v + 1) p *= 2;
        return p;
    };
    // 800px art (the top's art stays as loaded with the slider up) drawn 2x
    // wide, kept whole; the mesh then draws it at half width, each screen
    // pixel the average of two (at 400px her edges shimmer).
    const float xs = gfx::top_wide() && w * 2 + 1 <= 512 ? 2.0f : 1.0f; // (a girl over 255 px wide: single)
    int tw = pow2(w * xs), th = pow2(h);
    if (static_cast<float>(tw) < w * xs || static_cast<float>(th) < h) {
        c.failed = true; // (too big for a picture: her pieces as before)
        c.ready = false;
        return;
    }
    // A picture already big enough is kept (cleared each time; the mesh reads
    // only her corner of it): no new one each time she grows or shrinks past
    // 256 px, as she can while she moves.
    if (!c.target.valid() || c.target_w < tw || c.target_h < th) {
        if (c.target.valid()) {
            gfx::destroy_target(c.target); // (freed at the next frame's start)
            tw = std::max(tw, c.target_w);
            th = std::max(th, c.target_h);
        }
        c.target = gfx::create_target(tw, th);
        c.target_w = tw;
        c.target_h = th;
        if (!c.target.valid()) {
            platform::log("girl 3D: no memory for a %dx%d picture", tw, th);
            c.failed = true;
            c.ready = false;
            return;
        }
    }
    // Her pieces as the flat screen would show them (no eye's shift).
    const float eye = eye_shift_;
    eye_shift_ = 0;
    gfx::begin_target(c.target, x0, y0, xs);
    c.xscale = xs;
    const int* order = order_[0];
    for (int k = 0; k < order_count_[0]; ++k) {
        const int i = order[k];
        if (composite_of_[static_cast<std::size_t>(i)] != slot + 1) continue;
        if (nodes_[i].component == static_cast<std::uint8_t>(formats::ComponentKind::Text)) draw_text(i, gfx::Screen::Top);
        else draw_sprite(i, gfx::Screen::Top);
    }
    gfx::end_target();
    eye_shift_ = eye;
    c.drawn = true;
}

void Scene::draw_composite(int slot) {
    const Composite& c = composites_[slot];
    float corners[8], x0 = 0, y0 = 0;
    composite_corners(slot, corners, &x0, &y0);
    // The grid's corners in the picture (drawn from x0, y0).
    const float uw = c.xscale / static_cast<float>(c.target_w), vh = 1.0f / static_cast<float>(c.target_h);
    const float uv[4] = {(corners[0] - x0) * uw, (corners[1] - y0) * vh, (corners[6] - x0) * uw, (corners[7] - y0) * vh};
    // The HUD over her (set_depth_ceiling): her points under it held behind it.
    gfx::MeshCeiling cap{};
    cap.reach = ceiling_reach_;
    for (const Ceiling& h : ceiling_) {
        float r[4] = {1e9f, 1e9f, -1e9f, -1e9f};
        bool any = false;
        for (int i : h.sprites) {
            float a0, b0, a1, b1;
            if (screen_of(i) != 0 || !node_rect(i, &a0, &b0, &a1, &b1)) continue;
            r[0] = std::min(r[0], a0), r[1] = std::min(r[1], b0), r[2] = std::max(r[2], a1), r[3] = std::max(r[3], b1);
            any = true;
        }
        if (!any) continue;
        float* out = cap.rect[cap.count++];
        for (int k = 0; k < 4; ++k) out[k] = r[k];
        out[4] = world_[h.node].depth - ceiling_margin_;
    }
    gfx::draw_mesh(c.mesh, gfx::target_texture(c.target), corners, uv, eye_shift_, {255, 255, 255, 255}, cap.count ? &cap : nullptr);
}

void Scene::unload() {
    for (int k = 0; k < kComposites; ++k) free_composite(k);
    composite_of_.clear();
    ceiling_.clear();
    for (DepthMesh& d : depth_meshes_) {
        if (d.node >= 0) gfx::destroy_mesh(d.mesh);
        d = DepthMesh{};
    }
    if (sheets_) {
        for (int i = 0; i < collection_count_ * 2; ++i) {
            destroy_sheet_textures(&sheets_[i]);
            gfx::free_texture_memory(sheets_[i].memory);
        }
    }
    if (fonts_) {
        for (int f = 0; f < font_count_; ++f) {
            for (Sheet& s : fonts_[f].sheets) {
                destroy_sheet_textures(&s);
                gfx::free_texture_memory(s.memory);
            }
        }
    }
    for (Sheet& s : shared_) free_sheet(&s); // after the sheets that draw from them
    std::free(fonts_);
    std::free(text_font_);
    fonts_ = nullptr;
    text_font_ = nullptr;
    text_cache_.clear();
    font_count_ = text_component_count_ = 0;
    std::free(sheets_);
    if (layout_) {
        for (int i = 0; i < node_count_; ++i) std::free(layout_[i].text);
    }
    std::free(layout_);
    std::free(world_);
    std::free(anim_);
    anim_ = nullptr;
    std::free(flags_);
    std::free(visible_);
    std::free(stale_);
    std::free(parent_);
    flags_ = visible_ = stale_ = nullptr;
    parent_ = nullptr;
    for (int*& o : order_) {
        std::free(o);
        o = nullptr;
    }
    std::free(opaque_);
    opaque_ = nullptr;
    std::free(button_of_);
    button_of_ = nullptr;
    buttons_ = nullptr;
    transitions_ = nullptr;
    node_sounds_ = nullptr;
    node_sound_count_ = 0;
    node_effects_ = nullptr;
    node_effect_count_ = 0;
    tiled_ = nullptr;
    tiled_count_ = 0;
    sliced_ = nullptr;
    sliced_count_ = 0;
    button_count_ = transition_count_ = 0;
    updated_ = false;
    world_ready_ = false;
    std::free(scene_memory_);
    sheets_ = nullptr;
    layout_ = nullptr;
    world_ = nullptr;
    scene_memory_ = nullptr;
    nodes_ = nullptr;
    node_count_ = collection_count_ = sprite_component_count_ = 0;
    texture_bytes_ = 0;
}

void Scene::set_mod(const char* mod) { std::snprintf(g_mod, sizeof g_mod, "%s", mod ? mod : ""); }

void Scene::set_content_dir(const char* dir) { std::snprintf(g_content_dir, sizeof g_content_dir, "%s", dir); }
const char* Scene::content_dir() { return g_content_dir; }

int Scene::find_path(const char* path) const {
    if (!loaded() || node_count_ == 0) return -1;
    char full[256];
    const int n = std::snprintf(full, sizeof full, "%s/%s", view_.string(nodes_[0].name_str), path);
    if (n <= 0 || n >= static_cast<int>(sizeof full)) return -1;
    return resolve_path(full, static_cast<std::size_t>(n));
}

int Scene::find_child(int node, const char* name) const {
    if (node < 0 || node >= node_count_) return -1;
    const std::uint32_t h = formats::name_hash(name);
    for (int i = node + 1; i < node_count_; ++i) {
        if (nodes_[i].name_hash != h || std::strcmp(view_.string(nodes_[i].name_str), name) != 0) continue;
        for (int p = nodes_[i].parent; p >= 0; p = nodes_[p].parent) {
            if (p == node) return i;
        }
    }
    return -1;
}

void Scene::screen_position(int node, float* x, float* y) const {
    *x = *y = 0;
    if (node < 0 || node >= node_count_ || !world_) return;
    ensure_world(node);
    const int scr = layout_[node].screen;
    *x = world_[node].m[4] * view_scale_[scr] + view_x_[scr];
    *y = world_[node].m[5] * view_scale_[scr] + view_y_[scr];
}

void Scene::set_color_override(int node, gfx::Color color) {
    if (node < 0 || node >= node_count_) return;
    layout_[node].has_override_color = true;
    layout_[node].override_color = color;
}

void Scene::clear_color_override(int node) {
    if (node >= 0 && node < node_count_) layout_[node].has_override_color = false;
}

int Scene::sprite_of(int i) const {
    if (layout_[i].sprite_plus1) return layout_[i].sprite_plus1 - 1;
    if (nodes_[i].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) return -1;
    if (nodes_[i].component_index >= sprite_component_count_) return -1;
    return sprite_components_[nodes_[i].component_index].sprite;
}

void Scene::set_sprite_id(int node, int sprite) {
    if (node < 0 || node >= node_count_) return;
    layout_[node].sprite_plus1 = sprite >= 0 ? sprite + 1 : 0;
}

int Scene::sprite_id(int node, const char* name) const {
    if (node < 0 || node >= node_count_) return -1;
    if (nodes_[node].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) return -1;
    if (nodes_[node].component_index >= sprite_component_count_) return -1;
    const formats::SpriteComponent& sc = sprite_components_[nodes_[node].component_index];
    if (sc.collection >= collection_count_) return -1;
    const Sheet* s = &sheets_[sc.collection * 2 + sheet_screen(node)];
    const std::uint32_t h = formats::name_hash(name);
    // The names are written sorted by hash (sprites.md): the first with this
    // hash (a binary search), then on through any that share it.
    std::uint32_t lo = 0, hi = s->name_count;
    while (lo < hi) {
        const std::uint32_t mid = (lo + hi) / 2;
        if (s->names[mid].hash < h) lo = mid + 1;
        else hi = mid;
    }
    for (std::uint32_t k = lo; k < s->name_count && s->names[k].hash == h; ++k) {
        if (s->names[k].sprite < s->sprite_count && (s->sprites[s->names[k].sprite].flags & formats::kSpritePresent)) {
            return s->names[k].sprite;
        }
    }
    return -1;
}

bool Scene::set_sprite(int node, const char* name) {
    const int id = sprite_id(node, name);
    if (id < 0) return false; // not in the sheet: keeps what it draws
    layout_[node].sprite_plus1 = id + 1;
    return true;
}

int Scene::hit_test(gfx::Screen screen, float x, float y) const {
    if (!loaded() || !world_ready_) return -1;
    const int scr = static_cast<int>(screen);
    const float vs = view_scale_[scr], vx = view_x_[scr], vy = view_y_[scr];
    // Game units on this screen.
    const float gx = (x - vx) / vs, gy = (y - vy) / vs;
    for (int k = order_count_[scr] - 1; k >= draw_first_[scr]; --k) {
        const int i = order_[scr][k];
        if (world_[i].alpha * anim_[i].alpha < 0.01f) continue;
        if (nodes_[i].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) continue;
        int button = i;
        while (button >= 0 && button_of_[button] < 0) button = nodes_[button].parent;
        if (button < 0) continue;
        const formats::SpriteComponent& sc = sprite_components_[nodes_[i].component_index];
        if (sc.collection >= collection_count_) continue;
        const Sheet* s = &sheets_[sc.collection * 2 + sheet_screen(i)];
        const int sprite = sprite_of(i);
        if (!s->memory || sprite < 0 || sprite >= s->sprite_count) continue;
        const float* b = s->sprites[sprite].bounds;
        // The point in the sprite's own units (inverse of its world matrix).
        const float* m = world_[i].m;
        const float det = m[0] * m[3] - m[2] * m[1];
        if (std::fabs(det) < 1e-12f) continue;
        const float px = gx - m[4], py = gy - m[5];
        float lx = (m[3] * px - m[2] * py) / det, ly = (-m[1] * px + m[0] * py) / det;
        if (sc.scale[0] != 0) lx /= sc.scale[0];
        if (sc.scale[1] != 0) ly /= sc.scale[1];
        if (lx >= b[0] && lx <= b[2] && ly >= b[1] && ly <= b[3]) return button;
    }
    return -1;
}

bool Scene::node_rect(int i, float* x0, float* y0, float* x1, float* y1) const {
    if (!loaded() || !world_ready_ || i < 0 || i >= node_count_ || !visible_[i]) return false;
    if (world_[i].alpha * anim_[i].alpha < 0.01f) return false; // (an unseen hover zone isn't a place)
    if (nodes_[i].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) return false;
    const formats::SpriteComponent& sc = sprite_components_[nodes_[i].component_index];
    if (sc.collection >= collection_count_) return false;
    const int scr = sheet_screen(i);
    const Sheet* s = &sheets_[sc.collection * 2 + scr];
    const int sprite = sprite_of(i);
    if (!s->memory || sprite < 0 || sprite >= s->sprite_count) return false;
    const float* b = s->sprites[sprite].bounds;
    const float* m = world_[i].m;
    const float vs = view_scale_[scr], vx = view_x_[scr], vy = view_y_[scr];
    float lo_x = 1e9f, lo_y = 1e9f, hi_x = -1e9f, hi_y = -1e9f;
    for (int c = 0; c < 4; ++c) {
        const float lx = ((c & 1) ? b[2] : b[0]) * sc.scale[0], ly = ((c & 2) ? b[3] : b[1]) * sc.scale[1];
        const float gx = m[0] * lx + m[2] * ly + m[4], gy = m[1] * lx + m[3] * ly + m[5];
        const float sx = gx * vs + vx, sy = gy * vs + vy;
        lo_x = sx < lo_x ? sx : lo_x;
        lo_y = sy < lo_y ? sy : lo_y;
        hi_x = sx > hi_x ? sx : hi_x;
        hi_y = sy > hi_y ? sy : hi_y;
    }
    *x0 = lo_x;
    *y0 = lo_y;
    *x1 = hi_x;
    *y1 = hi_y;
    return true;
}

bool Scene::button_rect(int button, float* x0, float* y0, float* x1, float* y1) const {
    if (!loaded() || !world_ready_ || button < 0 || button >= node_count_) return false;
    bool any = false;
    for (int i = 0; i < node_count_; ++i) {
        if (!visible_[i]) continue;
        int b = i;
        while (b >= 0 && button_of_[b] < 0) b = nodes_[b].parent;
        if (b != button) continue;
        float a0 = 0, a1 = 0, b0 = 0, b1 = 0;
        if (!node_rect(i, &a0, &b0, &a1, &b1)) continue;
        if (!any) {
            *x0 = a0, *y0 = b0, *x1 = a1, *y1 = b1;
            any = true;
        } else {
            *x0 = a0 < *x0 ? a0 : *x0;
            *y0 = b0 < *y0 ? b0 : *y0;
            *x1 = a1 > *x1 ? a1 : *x1;
            *y1 = b1 > *y1 ? b1 : *y1;
        }
    }
    return any;
}

const formats::SlicedSprite* Scene::sliced_of(int node) const {
    for (int i = 0; i < sliced_count_; ++i) {
        if (sliced_[i].node == node) return &sliced_[i];
    }
    return nullptr;
}

void Scene::set_dimensions(int node, float width, float height) {
    if (node < 0 || node >= node_count_) return;
    layout_[node].has_dims = true;
    layout_[node].dims[0] = width;
    layout_[node].dims[1] = height;
}

bool Scene::dimensions(int node, float* width, float* height) const {
    const formats::SlicedSprite* ss = sliced_of(node);
    if (!ss) return false;
    *width = layout_[node].has_dims ? layout_[node].dims[0] : ss->width;
    *height = layout_[node].has_dims ? layout_[node].dims[1] : ss->height;
    return true;
}

const formats::TiledSprite* Scene::tiled_of(int node) const {
    for (int i = 0; i < tiled_count_; ++i) {
        if (tiled_[i].node == node) return &tiled_[i];
    }
    return nullptr;
}

const formats::NodeEffect* Scene::node_effect(int node) const {
    for (int i = 0; i < node_effect_count_; ++i) {
        if (node_effects_[i].node == node) return &node_effects_[i];
    }
    return nullptr;
}

const char* Scene::node_name(int node) const {
    return node >= 0 && node < node_count_ ? view_.string(nodes_[node].name_str) : nullptr;
}

float Scene::screen_scale(int node) const {
    if (node < 0 || node >= node_count_ || !world_) return 1;
    ensure_world(node);
    const float* m = world_[node].m;
    return std::sqrt(m[0] * m[0] + m[1] * m[1]) * view_scale_[layout_[node].screen];
}

const char* Scene::node_sound(int node, formats::NodeSoundKind kind) const {
    for (int i = 0; i < node_sound_count_; ++i) {
        if (node_sounds_[i].node == node && node_sounds_[i].kind == static_cast<std::uint8_t>(kind)) {
            return view_.string(node_sounds_[i].clip_str);
        }
    }
    return nullptr;
}

int Scene::button_transitions(int node, ButtonState state, const formats::ButtonTransitionDef** out) const {
    *out = nullptr;
    if (!is_button(node) || !transitions_) return 0;
    const formats::ButtonComponent& b = buttons_[button_of_[node]];
    int first = b.first_transition, count = 0;
    switch (state) {
        case ButtonState::Normal: return 0;
        case ButtonState::Over: count = b.over_count; break;
        case ButtonState::Down: first += b.over_count; count = b.down_count; break;
        case ButtonState::Disabled: first += b.over_count + b.down_count; count = b.disable_count; break;
    }
    if (count == 0 || first + count > transition_count_) return 0;
    *out = transitions_ + first;
    return count;
}

void Scene::set_text(int node, const char* text) {
    if (node < 0 || node >= node_count_ || !text) return;
    // The same text again (the counters set every frame): nothing to do, no
    // allocation.
    if (layout_[node].text && layout_[node].styled && std::strcmp(layout_[node].text, text) == 0) return;
    const std::size_t n = std::strlen(text);
    char* copy = static_cast<char*>(std::malloc(n + 1));
    if (!copy) return;
    std::memcpy(copy, text, n + 1);
    std::free(layout_[node].text);
    layout_[node].text = copy;
    layout_[node].styled = true; // as the PC's labels set text: inline styling on
    if (nodes_[node].component == static_cast<std::uint8_t>(formats::ComponentKind::Text) &&
        nodes_[node].component_index < text_cache_.size()) {
        text_cache_[nodes_[node].component_index].valid = false;
    }
}

void Scene::set_hidden(int node, bool hidden) {
    if (node >= 0 && node < node_count_) {
        layout_[node].hidden = hidden;
        refresh_flags(node);
    }
    updated_ = false;
}

void Scene::set_place(int node, float x, float y, float scale) {
    if (node < 0 || node >= node_count_) return;
    NodeLayout& l = layout_[node];
    l.has_pos = true;
    l.pos[0] = x;
    l.pos[1] = y;
    l.scale = l.scale_y = scale;
    updated_ = false;
}

bool Scene::place(int node, float* x, float* y, float* scale) const {
    if (node < 0 || node >= node_count_ || !layout_[node].has_pos) return false;
    *x = layout_[node].pos[0];
    *y = layout_[node].pos[1];
    *scale = layout_[node].scale;
    return true;
}

void Scene::set_pos(int node, float x, float y) {
    if (node < 0 || node >= node_count_) return;
    NodeLayout& l = layout_[node];
    l.has_pos = true;
    l.pos[0] = x;
    l.pos[1] = y;
    updated_ = false;
}

void Scene::set_clip(int node, float x, float y, float w, float h) {
    if (node < 0 || node >= node_count_) return;
    NodeLayout& l = layout_[node];
    l.has_clip = true;
    l.clip[0] = x;
    l.clip[1] = y;
    l.clip[2] = w;
    l.clip[3] = h;
    updated_ = false;
}

int Scene::find(const char* name) const {
    const std::uint32_t h = formats::name_hash(name);
    for (int i = 0; i < node_count_; ++i) {
        if (nodes_[i].name_hash == h && std::strcmp(view_.string(nodes_[i].name_str), name) == 0) return i;
    }
    return -1;
}

int Scene::resolve_path(const char* path, std::size_t len) const {
    int current = -1;
    std::size_t start = 0;
    while (start <= len) {
        std::size_t end = start;
        while (end < len && path[end] != '/') ++end;
        const std::size_t seg = end - start;
        int found = -1;
        for (int i = (current < 0 ? 0 : current + 1); i < node_count_ && found < 0; ++i) {
            if (nodes_[i].parent != current) continue;
            const char* nm = view_.string(nodes_[i].name_str);
            if (std::strlen(nm) == seg && std::memcmp(nm, path + start, seg) == 0) found = i;
        }
        if (found < 0) return -1;
        current = found;
        start = end + 1;
        if (end == len) break;
    }
    return current;
}

void Scene::refresh_flags(int i) {
    if (!flags_) return;
    const NodeLayout& l = layout_[i];
    const formats::Node& n = nodes_[i];
    std::uint8_t f = 0;
    if (l.hidden) f |= kFlagHidden;
    if (!n.active) f |= kFlagInactive;
    f |= static_cast<std::uint8_t>((l.active_override & 3) << kFlagOverrideShift);
    if (l.screen == 1) f |= kFlagBottom;
    if (n.component == static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) f |= kFlagSprite;
    else if (n.component == static_cast<std::uint8_t>(formats::ComponentKind::Text)) f |= kFlagText;
    flags_[i] = f;
}

void Scene::update_world() {
    // Visibility for every node from the compact arrays; the world math only
    // for the visible. Every node's transform, clip and tint each walk would
    // cost milliseconds on the Old 3DS's CPU (the location: 2,498 nodes, about
    // 71 shown), most of it cache misses on the big per-node structs.
    for (int i = 0; i < node_count_; ++i) {
        const std::uint8_t f = flags_[i];
        const int parent = parent_[i];
        const std::uint8_t over = static_cast<std::uint8_t>((f >> kFlagOverrideShift) & 3);
        const bool active = over ? over == 1 : !(f & kFlagInactive);
        const bool vis = (parent < 0 || visible_[parent]) && active && !(f & kFlagHidden);
        visible_[i] = vis ? 1 : 0;
        if (!vis) {
            stale_[i] = 1;
            continue;
        }
        stale_[i] = 0;
        compute_world(i);
    }
}

void Scene::ensure_world(int i) const {
    // A node the walk skipped (hidden, or not walked yet): its world from its
    // parents', as the walk would have it, with the values as they are now.
    if (!stale_ || !stale_[i]) return;
    const int parent = parent_[i];
    if (parent >= 0) ensure_world(parent);
    compute_world(i);
    stale_[i] = 0;
}

void Scene::compute_world(int i) const {
    const NodeLayout& l = layout_[i];
    const NodeAnim& a = anim_[i];
    // Almost no node rotates: the trig (software on the ARM11) only for
    // those that do.
    float c = 1, s = 0;
    if (a.rotation != 0) {
        c = std::cos(a.rotation);
        s = std::sin(a.rotation);
    }
    const float sx = a.sx * l.scale, sy = a.sy * l.scale_y;
    // y down: a visually counter-clockwise rotation, then scale.
    float local[6] = {c * sx, -s * sx, s * sy, c * sy, a.x + l.move[0], a.y + l.move[1]};
    World& w = world_[i];
    const int parent = parent_[i];
    if (parent >= 0) {
        const World& p = world_[parent];
        const float* P = p.m;
        w.m[0] = P[0] * local[0] + P[2] * local[1];
        w.m[1] = P[1] * local[0] + P[3] * local[1];
        w.m[2] = P[0] * local[2] + P[2] * local[3];
        w.m[3] = P[1] * local[2] + P[3] * local[3];
        w.m[4] = P[0] * local[4] + P[2] * local[5] + P[4];
        w.m[5] = P[1] * local[4] + P[3] * local[5] + P[5];
        w.z = p.z + a.z;
        w.alpha = p.alpha * a.group_alpha;
        for (int k = 0; k < 3; ++k) w.tint[k] = p.tint[k] * a.tint[k];
        w.off[0] = p.off[0] + a.ox;
        w.off[1] = p.off[1] + a.oy;
        w.depth = l.has_depth ? l.depth : p.depth;
        // A parent's clip is in its own screen's px: a node moved to the
        // other screen (the profile's header on the top) leaves it behind.
        w.has_clip = p.has_clip && layout_[parent].screen == l.screen;
        for (int k = 0; k < 4; ++k) w.clip[k] = p.clip[k];
    } else {
        w.has_clip = false;
        std::memcpy(w.m, local, sizeof local);
        w.z = a.z;
        w.alpha = a.group_alpha;
        for (int k = 0; k < 3; ++k) w.tint[k] = a.tint[k];
        w.off[0] = a.ox;
        w.off[1] = a.oy;
        w.depth = l.has_depth ? l.depth : 0.0f;
    }
    const int scr = l.screen;
    if (l.has_pos) {
        // The node's origin goes to this logical position on its screen,
        // moved by its own and its parents' offsets.
        w.m[4] = (l.pos[0] + w.off[0] - view_x_[scr]) / view_scale_[scr];
        w.m[5] = (l.pos[1] + w.off[1] - view_y_[scr]) / view_scale_[scr];
    } else {
        // The parents' offsets came with their transform.
        w.m[4] += a.ox / view_scale_[scr];
        w.m[5] += a.oy / view_scale_[scr];
    }
    if (l.has_clip) {
        // Its rectangle (own units) on the screen, within its parents'.
        const float xs[2] = {l.clip[0], l.clip[0] + l.clip[2]}, ys[2] = {l.clip[1], l.clip[1] + l.clip[3]};
        float r[4] = {1e9f, 1e9f, -1e9f, -1e9f};
        for (float lx : xs) {
            for (float ly : ys) {
                const float px = (w.m[0] * lx + w.m[2] * ly + w.m[4]) * view_scale_[scr] + view_x_[scr];
                const float py = (w.m[1] * lx + w.m[3] * ly + w.m[5]) * view_scale_[scr] + view_y_[scr];
                r[0] = px < r[0] ? px : r[0];
                r[1] = py < r[1] ? py : r[1];
                r[2] = px > r[2] ? px : r[2];
                r[3] = py > r[3] ? py : r[3];
            }
        }
        if (w.has_clip) {
            r[0] = r[0] > w.clip[0] ? r[0] : w.clip[0];
            r[1] = r[1] > w.clip[1] ? r[1] : w.clip[1];
            r[2] = r[2] < w.clip[2] ? r[2] : w.clip[2];
            r[3] = r[3] < w.clip[3] ? r[3] : w.clip[3];
        }
        w.has_clip = true;
        for (int k = 0; k < 4; ++k) w.clip[k] = r[k];
    }
}

bool Scene::clip_quad(int node, float c[8], float uv[4]) const {
    const World& w = world_[node];
    if (!w.has_clip) return true;
    const float x0 = w.clip[0], y0 = w.clip[1], x1 = w.clip[2], y1 = w.clip[3];
    // Corners: top-left, top-right, bottom-left, bottom-right.
    const bool square = c[1] == c[3] && c[5] == c[7] && c[0] == c[4] && c[2] == c[6];
    float bx0 = c[0], bx1 = c[0], by0 = c[1], by1 = c[1];
    for (int k = 1; k < 4; ++k) {
        bx0 = c[k * 2] < bx0 ? c[k * 2] : bx0;
        bx1 = c[k * 2] > bx1 ? c[k * 2] : bx1;
        by0 = c[k * 2 + 1] < by0 ? c[k * 2 + 1] : by0;
        by1 = c[k * 2 + 1] > by1 ? c[k * 2 + 1] : by1;
    }
    if (bx1 <= x0 || bx0 >= x1 || by1 <= y0 || by0 >= y1) return false;
    if (!square) return true;
    // Left and right edges (may be mirrored), top and bottom.
    const float L = c[0], Rr = c[2], T = c[1], B = c[5];
    const float u0 = uv[0], u1 = uv[2], v0 = uv[1], v1 = uv[3];
    auto cut = [](float a, float b, float lo, float hi, float ta, float tb, float* na, float* nb, float* nta, float* ntb) {
        // The span a..b (either way round) cut to lo..hi; texture ta..tb with it.
        float na_ = a, nb_ = b;
        if (a < b) {
            na_ = a < lo ? lo : a;
            nb_ = b > hi ? hi : b;
        } else {
            na_ = a > hi ? hi : a;
            nb_ = b < lo ? lo : b;
        }
        const float span = b - a;
        *nta = span != 0 ? ta + (tb - ta) * (na_ - a) / span : ta;
        *ntb = span != 0 ? ta + (tb - ta) * (nb_ - a) / span : tb;
        *na = na_;
        *nb = nb_;
    };
    float nL, nR, nT, nB, nu0, nu1, nv0, nv1;
    cut(L, Rr, x0, x1, u0, u1, &nL, &nR, &nu0, &nu1);
    cut(T, B, y0, y1, v0, v1, &nT, &nB, &nv0, &nv1);
    c[0] = nL, c[1] = nT, c[2] = nR, c[3] = nT, c[4] = nL, c[5] = nB, c[6] = nR, c[7] = nB;
    uv[0] = nu0, uv[1] = nv0, uv[2] = nu1, uv[3] = nv1;
    return true;
}

void Scene::draw_sprite(int i, gfx::Screen screen) {
    const formats::Node& n = nodes_[i];
    const formats::SpriteComponent& sc = sprite_components_[n.component_index];
    const int scr = static_cast<int>(screen);
    const Sheet* s = sheet(sc.collection, sheet_screen(i));
    const int sprite = sprite_of(i);
    if (!s->memory || sprite < 0 || sprite >= s->sprite_count) return;
    const formats::SpriteInfo& si = s->sprites[sprite];
    if (!(si.flags & formats::kSpritePresent)) return;

    const float* m = world_[i].m;
    // (The 3D slider: the top screen drawn for one eye, shifted by the depth.)
    const float vs = view_scale_[scr], vx = view_x_[scr] + (scr == 0 ? world_[i].depth * eye_shift_ : 0.0f), vy = view_y_[scr];
    auto corners = [&](const float r[4], float out[8]) {
        const float xs[4] = {r[0], r[2], r[0], r[2]}, ys[4] = {r[1], r[1], r[3], r[3]}; // TL, TR, BL, BR
        for (int k = 0; k < 4; ++k) {
            const float lx = xs[k] * sc.scale[0], ly = ys[k] * sc.scale[1];
            out[k * 2] = (m[0] * lx + m[2] * ly + m[4]) * vs + vx;
            out[k * 2 + 1] = (m[1] * lx + m[3] * ly + m[5]) * vs + vy;
        }
    };
    gfx::Color tint = layout_[i].has_override_color ? layout_[i].override_color
                      : layout_[i].has_color
                          ? layout_[i].color
                          : gfx::Color{static_cast<std::uint8_t>(sc.color_rgba), static_cast<std::uint8_t>(sc.color_rgba >> 8),
                                       static_cast<std::uint8_t>(sc.color_rgba >> 16), 255}; // its alpha is anim's
    tint.a = static_cast<std::uint8_t>(tint.a * clamp01(anim_[i].alpha * world_[i].alpha) + 0.5f);
    tint.r = static_cast<std::uint8_t>(tint.r * clamp01(world_[i].tint[0]) + 0.5f);
    tint.g = static_cast<std::uint8_t>(tint.g * clamp01(world_[i].tint[1]) + 0.5f);
    tint.b = static_cast<std::uint8_t>(tint.b * clamp01(world_[i].tint[2]) + 0.5f);
    if (tint.a == 0) return;
    float c[8];
    if (si.flags & formats::kSpriteSolid) {
        corners(si.bounds, c);
        float no_uv[4] = {0, 0, 1, 1};
        if (!clip_quad(i, c, no_uv)) return;
        const float ta = tint.a / 255.0f;
        auto ch = [&](int shift, std::uint8_t t) {
            return static_cast<std::uint8_t>(((si.solid_rgba >> shift) & 0xFF) * (t / 255.0f) * ta + 0.5f);
        };
        gfx::fill_quad(c, {ch(0, tint.r), ch(8, tint.g), ch(16, tint.b),
                           static_cast<std::uint8_t>(((si.solid_rgba >> 24) & 0xFF) * ta + 0.5f)});
        return;
    }
    if (const formats::SlicedSprite* ss = sliced_of(i); ss && si.quad_count == 1) {
        // tk2dSlicedSprite: the sprite at its size from its anchor (y down, as
        // a tiled sprite's), its borders kept: 3 x 3 patches, the edges
        // stretched one way, the middle both.
        const formats::Quad& quad = s->quads[si.first_quad];
        if (quad.page >= s->page_count) return;
        float w = ss->width, h = ss->height;
        if (layout_[i].has_dims) w = layout_[i].dims[0], h = layout_[i].dims[1];
        const float sw = si.bounds[2] - si.bounds[0], sh = si.bounds[3] - si.bounds[1];
        if (w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return;
        const int ax = ss->anchor % 3, ay = ss->anchor / 3;
        const float ox = -w * 0.5f * static_cast<float>(ax);
        const float oy = ay == 2 ? 0.0f : ay == 1 ? -h * 0.5f : -h;
        // The borders in its units (tk2d: fractions of the sprite's size), at
        // most half the size each way.
        float bl = ss->border[0] * sw, br = ss->border[1] * sw, bt = ss->border[2] * sh, bb = ss->border[3] * sh;
        if (bl + br > w) bl = br = w * 0.5f;
        if (bt + bb > h) bt = bb = h * 0.5f;
        // Source (the quad's own place and uv, y down) and target cuts.
        const float sx[4] = {quad.pos[0], quad.pos[0] + ss->border[0] * (quad.pos[2] - quad.pos[0]),
                             quad.pos[2] - ss->border[1] * (quad.pos[2] - quad.pos[0]), quad.pos[2]};
        const float sy[4] = {quad.pos[1], quad.pos[1] + ss->border[2] * (quad.pos[3] - quad.pos[1]),
                             quad.pos[3] - ss->border[3] * (quad.pos[3] - quad.pos[1]), quad.pos[3]};
        const float tx[4] = {ox, ox + bl, ox + w - br, ox + w};
        const float ty[4] = {oy, oy + bt, oy + h - bb, oy + h};
        auto u_at = [&](float px) { return (quad.uv[0] + (quad.uv[2] - quad.uv[0]) * (px - quad.pos[0]) / (quad.pos[2] - quad.pos[0])) / 65535.0f; };
        auto v_at = [&](float py) { return (quad.uv[1] + (quad.uv[3] - quad.uv[1]) * (py - quad.pos[1]) / (quad.pos[3] - quad.pos[1])) / 65535.0f; };
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                if (tx[col + 1] <= tx[col] || ty[row + 1] <= ty[row]) continue;
                float r[4] = {tx[col], ty[row], tx[col + 1], ty[row + 1]};
                float uv[4] = {u_at(sx[col]), v_at(sy[row]), u_at(sx[col + 1]), v_at(sy[row + 1])};
                corners(r, c);
                if (!clip_quad(i, c, uv)) continue;
                gfx::draw_quad(s->textures[quad.page], c, uv, tint);
            }
        }
        return;
    }
    if (const formats::TiledSprite* ts = tiled_of(i)) {
        // tk2dTiledSprite: the sprite's box repeated over the area from its
        // anchor (y down here: tk2d's lower anchors sit at the area's bottom),
        // each piece cut to the area.
        const float tw = si.bounds[2] - si.bounds[0], th = si.bounds[3] - si.bounds[1];
        if (tw <= 0 || th <= 0 || ts->width <= 0 || ts->height <= 0) return;
        const int ax = ts->anchor % 3, ay = ts->anchor / 3; // 0 left / lower .. 2 right / upper
        const float ox = -ts->width * 0.5f * static_cast<float>(ax);
        const float oy = ay == 2 ? 0.0f : ay == 1 ? -ts->height * 0.5f : -ts->height;
        const int nx = static_cast<int>(std::ceil(ts->width / tw)), ny = static_cast<int>(std::ceil(ts->height / th));
        for (int ty = 0; ty < ny; ++ty) {
            for (int tx = 0; tx < nx; ++tx) {
                const float bx = ox + static_cast<float>(tx) * tw - si.bounds[0];
                const float by = oy + static_cast<float>(ty) * th - si.bounds[1];
                for (int q = 0; q < si.quad_count; ++q) {
                    const formats::Quad& quad = s->quads[si.first_quad + q];
                    if (quad.page >= s->page_count) continue;
                    float r[4] = {quad.pos[0] + bx, quad.pos[1] + by, quad.pos[2] + bx, quad.pos[3] + by};
                    float uv[4] = {quad.uv[0] / 65535.0f, quad.uv[1] / 65535.0f, quad.uv[2] / 65535.0f,
                                   quad.uv[3] / 65535.0f};
                    // Cut to the area (local units; the quad square to its own axes).
                    const float ax0 = ox, ay0 = oy, ax1 = ox + ts->width, ay1 = oy + ts->height;
                    if (r[2] <= ax0 || r[0] >= ax1 || r[3] <= ay0 || r[1] >= ay1) continue;
                    if (r[0] < ax0) uv[0] += (uv[2] - uv[0]) * (ax0 - r[0]) / (r[2] - r[0]), r[0] = ax0;
                    if (r[2] > ax1) uv[2] -= (uv[2] - uv[0]) * (r[2] - ax1) / (r[2] - r[0]), r[2] = ax1;
                    if (r[1] < ay0) uv[1] += (uv[3] - uv[1]) * (ay0 - r[1]) / (r[3] - r[1]), r[1] = ay0;
                    if (r[3] > ay1) uv[3] -= (uv[3] - uv[1]) * (r[3] - ay1) / (r[3] - r[1]), r[3] = ay1;
                    corners(r, c);
                    if (!clip_quad(i, c, uv)) continue;
                    gfx::draw_quad(s->textures[quad.page], c, uv, tint);
                }
            }
        }
        return;
    }
    for (int q = 0; q < si.quad_count; ++q) {
        const formats::Quad& quad = s->quads[si.first_quad + q];
        if (quad.page >= s->page_count) continue;
        corners(quad.pos, c);
        float uv[4] = {quad.uv[0] / 65535.0f, quad.uv[1] / 65535.0f, quad.uv[2] / 65535.0f, quad.uv[3] / 65535.0f};
        if (!clip_quad(i, c, uv)) continue;
        if (scr == 0 && eye_shift_ != 0 && si.quad_count == 1) {
            // A photo in 3D (load_depth_mesh): bent by its depth for this eye.
            // The flat photo under it (opaque only) fills any hairline seam
            // where merged cells meet smaller ones.
            if (const gfx::Mesh mesh = depth_mesh_of(i); mesh.valid()) {
                if (tint.a == 255) gfx::draw_quad(s->textures[quad.page], c, uv, tint);
                gfx::draw_mesh(mesh, s->textures[quad.page], c, uv, eye_shift_, tint);
                continue;
            }
        }
        gfx::draw_quad(s->textures[quad.page], c, uv, tint);
    }
}

void Scene::update() {
    if (!loaded()) return;
    const profile::Scope scope(profile::kWalk);
    update_world();
    build_draw_list(0);
    build_draw_list(1);
    updated_ = true;
    world_ready_ = true;
    profile::add_count(profile::kWalks, 1);
    profile::set_count(profile::kVisibleTop, order_count_[0]);
    profile::set_count(profile::kVisibleBottom, order_count_[1]);
}

void Scene::build_draw_list(int scr) {
    // Sprites on this screen, farthest z first; ties keep tree order.
    int* order = order_[scr];
    int count = 0;
    for (int i = 0; i < node_count_; ++i) {
        if (!visible_[i]) continue;
        const std::uint8_t f = flags_[i];
        if (((f & kFlagBottom) ? 1 : 0) != scr || !(f & (kFlagSprite | kFlagText))) continue;
        int k = count++;
        while (k > 0 && world_[order[k - 1]].z < world_[i].z) {
            order[k] = order[k - 1];
            --k;
        }
        order[k] = i;
    }
    order_count_[scr] = count;
    // The last opaque full-screen sprite hides everything drawn before it
    // (the title's white backdrop under its background): the GPU's time on
    // the 800px screen goes by pixels drawn.
    draw_first_[scr] = 0;
    fill_covered_[scr] = false;
    for (int k = count - 1; k >= 0; --k) {
        if (covers_screen(order[k], scr)) {
            draw_first_[scr] = k;
            fill_covered_[scr] = true;
            break;
        }
    }
    covered_layers_[scr] = draw_first_[scr] + (fill_covered_[scr] && has_fill_[scr] ? 1 : 0);
}

bool Scene::sprite_opaque(int i) const {
    const formats::Node& n = nodes_[i];
    if (n.component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) return false;
    if (n.component_index >= sprite_component_count_) return false;
    const formats::SpriteComponent& sc = sprite_components_[n.component_index];
    if (sc.collection >= collection_count_) return false;
    const Sheet* s = &sheets_[sc.collection * 2 + sheet_screen(i)];
    if (!s->memory || sc.sprite >= s->sprite_count) return false;
    const formats::SpriteInfo& si = s->sprites[sc.sprite];
    if (!(si.flags & formats::kSpritePresent)) return false;
    if (si.flags & formats::kSpriteSolid) return (si.solid_rgba >> 24) == 0xFF;
    // Textured: every piece on an ETC1 page (no alpha at all), and the pieces
    // fill the bounds (diced pieces never overlap, so their areas add up to
    // the bounds' area only when nothing is missing).
    const float* b = si.bounds;
    const float bounds_area = (b[2] - b[0]) * (b[3] - b[1]);
    if (bounds_area <= 0) return false;
    constexpr float kEps = 0.01f;
    float area = 0;
    for (int q = 0; q < si.quad_count; ++q) {
        const formats::Quad& quad = s->quads[si.first_quad + q];
        if (quad.page >= s->page_count) return false;
        if (s->pages[quad.page].format != static_cast<std::uint8_t>(formats::PageFormat::ETC1)) return false;
        const float* p = quad.pos;
        if (p[0] < b[0] - kEps || p[1] < b[1] - kEps || p[2] > b[2] + kEps || p[3] > b[3] + kEps) return false;
        area += (p[2] - p[0]) * (p[3] - p[1]);
    }
    return area >= bounds_area * 0.999f;
}

bool Scene::covers_screen(int i, int scr) const {
    if (!opaque_[i]) return false;
    const formats::SpriteComponent& sc = sprite_components_[nodes_[i].component_index];
    const std::uint8_t tint_alpha = layout_[i].has_color ? layout_[i].color.a : 255;
    if (tint_alpha != 255 || anim_[i].alpha < 1.0f || world_[i].alpha < 1.0f) return false;
    if (layout_[i].sprite_plus1) return false; // swapped: opaque_ was for the converted sprite
    const float* m = world_[i].m;
    // Axis-aligned only (a rotated sprite would need a polygon test).
    if (std::fabs(m[1]) > 1e-6f || std::fabs(m[2]) > 1e-6f) return false;
    const Sheet* s = &sheets_[sc.collection * 2 + sheet_screen(i)];
    const float* b = s->sprites[sc.sprite].bounds;
    const float vs = view_scale_[scr];
    float x0 = (m[0] * b[0] * sc.scale[0] + m[4]) * vs + view_x_[scr];
    float x1 = (m[0] * b[2] * sc.scale[0] + m[4]) * vs + view_x_[scr];
    float y0 = (m[3] * b[1] * sc.scale[1] + m[5]) * vs + view_y_[scr];
    float y1 = (m[3] * b[3] * sc.scale[1] + m[5]) * vs + view_y_[scr];
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    return x0 <= 0 && y0 <= 0 && x1 >= kScreenW[scr] && y1 >= kScreenH[scr];
}

void Scene::override_fill(gfx::Screen screen, const gfx::Color* color) {
    const int scr = static_cast<int>(screen);
    fill_overridden_[scr] = color != nullptr;
    if (color) {
        fill_override_[scr] = {static_cast<std::uint8_t>(color->r * color->a / 255), static_cast<std::uint8_t>(color->g * color->a / 255),
                               static_cast<std::uint8_t>(color->b * color->a / 255), color->a};
    }
}

void Scene::draw(gfx::Screen screen) {
    if (!loaded()) return;
    if (!updated_) update();
    const int scr = static_cast<int>(screen);
    text_pixels_x_[scr] = screen == gfx::Screen::Top && gfx::top_wide() ? 2.0f : 1.0f;
    if (fill_overridden_[scr]) {
        const float w = kScreenW[scr], h = kScreenH[scr];
        const float corners[8] = {0, 0, w, 0, 0, h, w, h};
        gfx::fill_quad_gradient(corners, fill_override_[scr], fill_override_[scr]);
    } else if (has_fill_[scr] && !fill_covered_[scr]) {
        const float w = kScreenW[scr], h = kScreenH[scr];
        const float corners[8] = {0, 0, w, 0, 0, h, w, h};
        gfx::fill_quad_gradient(corners, fill_top_[scr], fill_bottom_[scr]);
    }
    const int* order = order_[scr];
    const std::uint64_t t0 = platform::now_us();
    std::uint64_t text_us = 0;
    // The girls as one picture each (the slider up): her depth for the art
    // she shows, her picture drawn once a frame (the left eye's draw; the
    // right's when it's the only one), then the mesh where her pieces draw.
    bool composite_on[kComposites] = {}, composite_done[kComposites] = {};
    if (scr == 0 && eye_shift_ != 0 && !composite_of_.empty()) {
        for (int c = 0; c < kComposites; ++c) {
            if (!composite_active(c)) continue;
            refresh_composite(c);
            if (composites_[c].ready && (eye_shift_ > 0 || !composites_[c].drawn)) draw_composite_picture(c);
            composite_on[c] = composites_[c].ready;
        }
    }
    for (int k = draw_first_[scr]; k < order_count_[scr]; ++k) {
        if (const int c = composite_of_.empty() ? 0 : composite_of_[static_cast<std::size_t>(order[k])]; c && composite_on[c - 1]) {
            if (!composite_done[c - 1]) draw_composite(c - 1);
            composite_done[c - 1] = true;
            continue;
        }
        if (nodes_[order[k]].component == static_cast<std::uint8_t>(formats::ComponentKind::Text)) {
            const std::uint64_t a = platform::now_us();
            draw_text(order[k], screen);
            text_us += platform::now_us() - a;
        } else {
            draw_sprite(order[k], screen);
        }
    }
    profile::add(profile::kText, text_us);
    profile::add(profile::kSprites, platform::now_us() - t0 - text_us);
}

void Scene::draw_backdrop(gfx::Screen screen, int node) {
    if (!loaded()) return;
    if (!updated_) update();
    const int scr = static_cast<int>(screen);
    text_pixels_x_[scr] = screen == gfx::Screen::Top && gfx::top_wide() ? 2.0f : 1.0f;
    const float w = kScreenW[scr], h = kScreenH[scr];
    const float corners[8] = {0, 0, w, 0, 0, h, w, h};
    if (fill_overridden_[scr]) gfx::fill_quad_gradient(corners, fill_override_[scr], fill_override_[scr]);
    else if (has_fill_[scr]) gfx::fill_quad_gradient(corners, fill_top_[scr], fill_bottom_[scr]);
    if (node < 0) return;
    const int* order = order_[scr];
    for (int k = 0; k < order_count_[scr]; ++k) {
        if (order[k] == node) draw_sprite(node, screen);
    }
}

void Scene::draw_nodes(gfx::Screen screen, const int* nodes, int count) {
    if (!loaded()) return;
    if (!updated_) update();
    const int scr = static_cast<int>(screen);
    text_pixels_x_[scr] = screen == gfx::Screen::Top && gfx::top_wide() ? 2.0f : 1.0f;
    const int* order = order_[scr];
    for (int k = 0; k < order_count_[scr]; ++k) {
        const int n = order[k];
        bool wanted = false;
        for (int i = 0; i < count && !wanted; ++i) wanted = nodes[i] == n;
        if (!wanted) continue;
        if (nodes_[n].component == static_cast<std::uint8_t>(formats::ComponentKind::Text)) draw_text(n, screen);
        else draw_sprite(n, screen);
    }
}

std::uint32_t Scene::move_hot_textures() {
    if (!loaded()) return 0;
    if (!updated_) update();
    // Screen pixels each page covers in a frame (physical: the 800px top
    // screen counts twice), from the sprites update() would draw.
    struct Candidate {
        gfx::Texture texture;
        int collection, page;
        bool shared;
        std::uint32_t bytes;
        float pixels;
    };
    constexpr int kMaxCandidates = 64;
    Candidate c[kMaxCandidates];
    int n = 0;
    for (int scr = 0; scr < 2; ++scr) {
        const float density = (scr == 0 && gfx::top_wide() ? 2.0f : 1.0f) * view_scale_[scr] * view_scale_[scr];
        for (int k = draw_first_[scr]; k < order_count_[scr]; ++k) {
            const int i = order_[scr][k];
            if (nodes_[i].component != static_cast<std::uint8_t>(formats::ComponentKind::Sprite)) continue;
            const formats::SpriteComponent& sc = sprite_components_[nodes_[i].component_index];
            if (sc.collection >= collection_count_) continue;
            const int key = sc.collection * 2 + sheet_screen(i);
            const Sheet* s = &sheets_[key];
            if (!s->memory || sc.sprite >= s->sprite_count) continue;
            const formats::SpriteInfo& si = s->sprites[sc.sprite];
            if (!(si.flags & formats::kSpritePresent) || (si.flags & formats::kSpriteSolid)) continue;
            const float* m = world_[i].m;
            const float scale = std::fabs((m[0] * m[3] - m[1] * m[2]) * sc.scale[0] * sc.scale[1]) * density;
            for (int q = 0; q < si.quad_count; ++q) {
                const formats::Quad& quad = s->quads[si.first_quad + q];
                if (quad.page >= s->page_count) continue;
                int e = 0;
                while (e < n && c[e].texture.id != s->textures[quad.page].id) ++e;
                if (e == n) {
                    if (n == kMaxCandidates) continue;
                    const formats::PageInfo& pi = s->pages[quad.page];
                    const bool shared = (pi.flags & formats::kPageShared) != 0;
                    const std::uint32_t bytes = shared ? shared_[sheet_screen(i)].pages[pi.data_offset].data_size : pi.data_size;
                    if (bytes == 0) continue;
                    c[n++] = {s->textures[quad.page], key, shared ? static_cast<int>(pi.data_offset) : quad.page, shared, bytes, 0};
                }
                // Pixels on screen, clipped to the screen roughly (a piece
                // hanging off the edge still costs only what is visible).
                const float area = (quad.pos[2] - quad.pos[0]) * (quad.pos[3] - quad.pos[1]) * scale;
                const float screen_px = kScreenW[scr] * kScreenH[scr] * (scr == 0 && gfx::top_wide() ? 2.0f : 1.0f);
                c[e].pixels += area < screen_px ? area : screen_px;
            }
        }
    }
    // Most pixels per byte first, while they fit.
    for (int a = 1; a < n; ++a) {
        Candidate t = c[a];
        int b = a;
        while (b > 0 && c[b - 1].pixels / c[b - 1].bytes < t.pixels / t.bytes) {
            c[b] = c[b - 1];
            --b;
        }
        c[b] = t;
    }
    std::uint32_t moved = 0;
    for (int e = 0; e < n; ++e) {
        if (c[e].pixels <= 0 || c[e].bytes > gfx::fast_memory_free()) continue;
        if (!gfx::move_texture_to_fast_memory(c[e].texture)) continue;
        moved += c[e].bytes;
        platform::log("fast memory: %s (%s) page %d, %u KB, %.0f px a frame",
                      c[e].shared ? formats::kSharedSheetName : view_.string(collections_[c[e].collection / 2]),
                      c[e].collection % 2 ? "bottom" : "top", c[e].page, static_cast<unsigned>(c[e].bytes / 1024), c[e].pixels);
    }
    return moved;
}


namespace {

// Decodes UTF-8 into UTF-16 code units (tk2d indexes glyphs by C# chars).
int decode_utf8(const char* s, std::uint16_t* out, int max) {
    int n = 0;
    const auto* p = reinterpret_cast<const unsigned char*>(s);
    while (*p && n < max) {
        std::uint32_t c = *p++;
        if (c >= 0xF0 && p[0] && p[1] && p[2]) { c = ((c & 7) << 18) | ((p[0] & 63) << 12) | ((p[1] & 63) << 6) | (p[2] & 63); p += 3; }
        else if (c >= 0xE0 && p[0] && p[1]) { c = ((c & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63); p += 2; }
        else if (c >= 0xC0 && p[0]) { c = ((c & 31) << 6) | (p[0] & 63); p += 1; }
        out[n++] = static_cast<std::uint16_t>(c > 0xFFFF ? '?' : c);
    }
    return n;
}

// Characters an inline style command takes after its '^' (tk2d: ^cRGBA,
// ^CRRGGBBAA, ^gRGBARGBA, ^GRRGGBBAARRGGBBAA).
int style_length(std::uint16_t c) {
    switch (c) {
        case 'c': return 5;
        case 'C': return 9;
        case 'g': return 9;
        case 'G': return 17;
        default: return 0;
    }
}

} // namespace

void Scene::set_active(int node, bool active) {
    if (node < 0 || node >= node_count_) return;
    layout_[node].active_override = active ? 1 : 2;
    refresh_flags(node);
    updated_ = false;
}

void Scene::set_text_reveal(int node, int count) {
    if (node < 0 || node >= node_count_) return;
    layout_[node].reveal_plus1 = count < 0 ? 0 : count + 1;
}

bool Scene::text_extent(int i, float* left, float* right, float* height) const {
    *left = *right = *height = 0;
    if (i < 0 || i >= node_count_) return false;
    const formats::Node& n = nodes_[i];
    if (n.component != static_cast<std::uint8_t>(formats::ComponentKind::Text) || n.component_index >= text_component_count_) return false;
    const formats::TextComponent& tc = text_components_[n.component_index];
    const int scr = layout_[i].screen;
    const Font& font = fonts_[text_font_[n.component_index]];
    const Sheet& sh = font.sheets[scr];
    if (!font.info[scr] || !sh.memory) return false;
    const formats::FontInfo& fi = *font.info[scr];
    const formats::Glyph* glyphs = font.glyphs[scr];
    std::uint16_t text[512];
    const int len = decode_utf8(layout_[i].text ? layout_[i].text : view_.string(tc.text_str), text, 512);
    const float sx = tc.scale[0], sy = tc.scale[1];
    const bool styling = (tc.flags & 4) || layout_[i].styled, kerning = tc.flags & 2;
    auto glyph_of = [&](std::uint16_t c) -> const formats::Glyph& { return glyphs[c < fi.glyph_count ? c : 0]; };
    // draw_text's word wrap: its breaks marked as line ends.
    const float wrap_width = layout_[i].wrap > 0 ? layout_[i].wrap : tc.word_wrap_width;
    if ((tc.flags & 8) && wrap_width > 0) {
        float x = 0, width_at_space = 0;
        int last_space = -1;
        for (int k = 0; k < len; ++k) {
            const std::uint16_t c = text[k];
            if (c == '\n') {
                x = 0;
                last_space = -1;
                continue;
            }
            if (styling && c == '^' && k + 1 < len && text[k + 1] != '^') {
                k += style_length(text[k + 1]);
                continue;
            }
            if (c == ' ') {
                last_space = k;
                width_at_space = x;
            }
            x += (glyph_of(c).advance + tc.spacing) * sx;
            if (x > wrap_width && c != ' ' && last_space >= 0) {
                text[last_space] = '\n';
                x -= width_at_space + (glyph_of(' ').advance + tc.spacing) * sx;
                last_space = -1;
            }
        }
    }
    auto kern = [&](std::uint16_t a, std::uint16_t b) {
        return kerning_amount(font.kerning[scr], font.kerning_count[scr], a, b) * sx;
    };
    // Each glyph's ink (its quads) where draw_text puts it.
    int lines = 1;
    float pen = 0, lo = 1e9f, hi = -1e9f;
    for (int k = 0; k < len; ++k) {
        const std::uint16_t c = text[k];
        if (c == '\n') {
            ++lines;
            pen = 0;
            continue;
        }
        if (styling && c == '^' && k + 1 < len) {
            if (text[k + 1] != '^') {
                k += style_length(text[k + 1]);
                continue;
            }
            ++k;
        }
        const formats::Glyph& g = glyph_of(c);
        if (g.sprite != formats::kNoGlyphSprite && g.sprite < sh.sprite_count) {
            const formats::SpriteInfo& si = sh.sprites[g.sprite];
            for (int q = 0; q < si.quad_count; ++q) {
                const formats::Quad& quad = sh.quads[si.first_quad + q];
                lo = pen + quad.pos[0] * sx < lo ? pen + quad.pos[0] * sx : lo;
                hi = pen + quad.pos[2] * sx > hi ? pen + quad.pos[2] * sx : hi;
            }
        }
        pen += (g.advance + tc.spacing) * sx;
        if (kerning && k + 1 < len) pen += kern(text[k], text[k + 1]);
    }
    if (hi < lo) lo = hi = 0;
    *left = lo;
    *right = hi;
    *height = lines * (fi.line_height + tc.line_spacing) * sy;
    return true;
}

int Scene::text_lines(int i) const {
    // draw_text's word wrap, counting the lines (the PC's formatted text
    // lines: its item tooltip sizes its bubble by them).
    if (i < 0 || i >= node_count_) return 0;
    const formats::Node& n = nodes_[i];
    if (n.component != static_cast<std::uint8_t>(formats::ComponentKind::Text) || n.component_index >= text_component_count_) return 0;
    const formats::TextComponent& tc = text_components_[n.component_index];
    const int scr = layout_[i].screen;
    const Font& font = fonts_[text_font_[n.component_index]];
    if (!font.info[scr]) return 0;
    const formats::FontInfo& fi = *font.info[scr];
    const formats::Glyph* glyphs = font.glyphs[scr];
    std::uint16_t text[512];
    const int len = decode_utf8(layout_[i].text ? layout_[i].text : view_.string(tc.text_str), text, 512);
    const float sx = tc.scale[0];
    const bool styling = (tc.flags & 4) || layout_[i].styled;
    auto glyph_of = [&](std::uint16_t c) -> const formats::Glyph& { return glyphs[c < fi.glyph_count ? c : 0]; };
    const float wrap_width = layout_[i].wrap > 0 ? layout_[i].wrap : tc.word_wrap_width;
    const bool wrap = (tc.flags & 8) && wrap_width > 0;
    int lines = 1;
    float x = 0, width_at_space = 0;
    int last_space = -1;
    for (int k = 0; k < len; ++k) {
        const std::uint16_t c = text[k];
        if (c == '\n') {
            ++lines;
            x = 0;
            last_space = -1;
            continue;
        }
        if (styling && c == '^' && k + 1 < len && text[k + 1] != '^') {
            k += style_length(text[k + 1]);
            continue;
        }
        if (!wrap) continue;
        if (c == ' ') {
            last_space = k;
            width_at_space = x;
        }
        x += (glyph_of(c).advance + tc.spacing) * sx;
        if (x > wrap_width && c != ' ' && last_space >= 0) {
            ++lines;
            x -= width_at_space + (glyph_of(' ').advance + tc.spacing) * sx;
            last_space = -1;
        }
    }
    return lines;
}

void Scene::layout_text(int i, TextCache* cache) const {
    // tk2d's text layout (tk2dTextGeomGen, as the behavior spec): lines
    // advance by (advance + spacing) * scale.x plus kerning; lines are
    // (lineHeight + lineSpacing) * scale.y apart; the anchor (0..8) places
    // each line horizontally and the block vertically, centered anchors
    // snapping to the font's texel on version-2 fonts. Coordinates are
    // tk2d's (y up); the draw turns them over.
    const formats::Node& n = nodes_[i];
    const formats::TextComponent& tc = text_components_[n.component_index];
    const int scr = layout_[i].screen;
    const Font& font = fonts_[text_font_[n.component_index]];
    cache->glyphs.clear();
    cache->lines.clear();
    cache->valid = true;
    if (!font.sheets[scr].memory || !font.info[scr]) return;
    const formats::FontInfo& fi = *font.info[scr];
    const formats::Glyph* glyphs = font.glyphs[scr];

    std::uint16_t text[512];
    const int len = decode_utf8(layout_[i].text ? layout_[i].text : view_.string(tc.text_str), text, 512);
    const float sx = tc.scale[0], sy = tc.scale[1];
    const float line_step = (fi.line_height + tc.line_spacing) * sy;
    const bool styling = (tc.flags & 4) || layout_[i].styled, kerning = tc.flags & 2;

    auto glyph_of = [&](std::uint16_t c) -> const formats::Glyph& {
        return glyphs[c < fi.glyph_count ? c : 0];
    };
    // Word wrap (tk2dTextMesh with formatting and a wordWrapWidth, like the
    // speech bubble's 440): a line that grows past the width breaks at its
    // last space; a word longer than the width breaks where it is.
    const float wrap_width = layout_[i].wrap > 0 ? layout_[i].wrap : tc.word_wrap_width;
    if ((tc.flags & 8) && wrap_width > 0) {
        float x = 0;
        int last_space = -1;
        float width_at_space = 0;
        for (int k = 0; k < len; ++k) {
            const std::uint16_t c = text[k];
            if (c == '\n') {
                x = 0;
                last_space = -1;
                continue;
            }
            if (styling && c == '^' && k + 1 < len && text[k + 1] != '^') {
                k += style_length(text[k + 1]);
                continue;
            }
            if (c == ' ') {
                last_space = k;
                width_at_space = x;
            }
            x += (glyph_of(c).advance + tc.spacing) * sx;
            if (x > wrap_width && c != ' ') {
                if (last_space >= 0) {
                    text[last_space] = '\n';
                    x -= width_at_space + (glyph_of(' ').advance + tc.spacing) * sx;
                    last_space = -1;
                }
            }
        }
    }
    auto kern = [&](std::uint16_t a, std::uint16_t b) {
        return kerning_amount(font.kerning[scr], font.kerning_count[scr], a, b) * sx;
    };
    // Walks the text from `start`; returns the width of that line and where the
    // next line starts (len if none). Counts glyphs into *glyph_count.
    auto measure_line = [&](int start, float* width, int* glyph_count) {
        float x = 0;
        for (int k = start; k < len; ++k) {
            if (*glyph_count >= tc.max_chars) { // tk2d stops here but keeps the width so far
                *width = x;
                return len;
            }
            std::uint16_t c = text[k];
            if (c == '\n') { *width = x; return k + 1; }
            if (styling && c == '^' && k + 1 < len) {
                if (text[k + 1] != '^') { k += style_length(text[k + 1]); continue; }
                ++k; // "^^" is a literal '^'
            }
            x += (glyph_of(c).advance + tc.spacing) * sx;
            if (kerning && k + 1 < len) x += kern(text[k], text[k + 1]);
            ++*glyph_count;
        }
        *width = x;
        return len;
    };

    // Block height: tk2d counts every line, the last included.
    int lines = 0;
    {
        int counted = 0;
        for (int start = 0; start < len || lines == 0;) {
            float w;
            int next = measure_line(start, &w, &counted);
            ++lines;
            if (next >= len) break;
            start = next;
        }
    }
    const float height = -line_step * static_cast<float>(lines); // tk2d's dims.y (negative)
    auto snap = [](float v, float unit) { return unit > 0 ? std::floor(v / unit) * unit : v; };
    float y_anchor = -line_step;
    const int anchor = layout_[i].anchor_plus1 ? layout_[i].anchor_plus1 - 1 : tc.anchor;
    switch (anchor / 3) {
        case 1: {
            y_anchor = -height / 2 - line_step;
            if (fi.version >= 2) y_anchor = snap(y_anchor, fi.texel_size[1] * sy);
            break;
        }
        case 2: y_anchor = -height - line_step; break;
        default: break;
    }

    // Inline colours (tk2d ^cRGBA / ^CRRGGBBAA; the PC's colour tags,
    // made from its colour marks): the text after one takes its colour,
    // faded and tinted as the label is when drawn. Gradients (^g, ^G) are
    // skipped.
    auto hex = [](std::uint16_t c) -> int {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0;
    };
    bool has_run = false;
    std::uint8_t run[4] = {0, 0, 0, 0};
    int drawn = 0;
    float line_y = 0;
    for (int start = 0; start < len;) {
        float width = 0;
        int counted = drawn;
        const int next = measure_line(start, &width, &counted);
        float x_anchor = 0;
        switch (anchor % 3) {
            case 1:
                x_anchor = -width / 2;
                if (fi.version >= 2) x_anchor = snap(x_anchor, fi.texel_size[0] * sx);
                break;
            case 2: x_anchor = -width; break;
            default: break;
        }
        const std::uint16_t line_index = static_cast<std::uint16_t>(cache->lines.size());
        cache->lines.push_back({x_anchor, -(y_anchor + line_y)});
        float pen = 0;
        for (int k = start; k < len && drawn < tc.max_chars; ++k) {
            std::uint16_t c = text[k];
            if (c == '\n') break;
            if (styling && c == '^' && k + 1 < len) {
                if (text[k + 1] != '^') {
                    const int sl = style_length(text[k + 1]);
                    if ((text[k + 1] == 'C' || text[k + 1] == 'c') && k + sl < len) {
                        const bool wide = text[k + 1] == 'C';
                        const std::uint16_t* t = &text[k + 2];
                        for (int v = 0; v < 4; ++v) run[v] = static_cast<std::uint8_t>(wide ? hex(t[v * 2]) * 16 + hex(t[v * 2 + 1]) : hex(t[v]) * 17);
                        has_run = true;
                    }
                    k += sl;
                    continue;
                }
                ++k;
            }
            const formats::Glyph& g = glyph_of(c);
            TextGlyph tg;
            tg.pen = pen;
            tg.line = line_index;
            tg.sprite = g.sprite;
            tg.index = static_cast<std::uint16_t>(k);
            tg.has_run = has_run;
            for (int v = 0; v < 4; ++v) tg.run_rgba[v] = run[v];
            cache->glyphs.push_back(tg);
            pen += (g.advance + tc.spacing) * sx;
            if (kerning && k + 1 < len) pen += kern(text[k], text[k + 1]);
            ++drawn;
        }
        line_y -= line_step;
        if (next >= len) break;
        start = next;
    }
}

void Scene::draw_text(int i, gfx::Screen screen) {
    const formats::Node& n = nodes_[i];
    const formats::TextComponent& tc = text_components_[n.component_index];
    const int scr = static_cast<int>(screen);
    Font& font = fonts_[text_font_[n.component_index]];
    const Sheet& sh = font.sheets[scr];
    if (!sh.memory || !font.info[scr]) return;
    if (n.component_index >= text_cache_.size()) return;
    TextCache& cache = text_cache_[n.component_index];
    if (!cache.valid) layout_text(i, &cache);
    if (cache.glyphs.empty()) return;
    const float sx = tc.scale[0], sy = tc.scale[1];

    const float* m = world_[i].m;
    // (The 3D slider: the top screen drawn for one eye, shifted by the depth.)
    const float vs = view_scale_[scr], vx = view_x_[scr] + (scr == 0 ? world_[i].depth * eye_shift_ : 0.0f), vy = view_y_[scr];
    gfx::Color tint = layout_[i].has_override_color ? layout_[i].override_color
                      : layout_[i].has_color
                          ? layout_[i].color
                          : gfx::Color{static_cast<std::uint8_t>(tc.color_rgba), static_cast<std::uint8_t>(tc.color_rgba >> 8),
                                       static_cast<std::uint8_t>(tc.color_rgba >> 16), 255}; // its alpha is anim's
    tint.a = static_cast<std::uint8_t>(tint.a * clamp01(anim_[i].alpha * world_[i].alpha) + 0.5f);
    tint.r = static_cast<std::uint8_t>(tint.r * clamp01(world_[i].tint[0]) + 0.5f);
    tint.g = static_cast<std::uint8_t>(tint.g * clamp01(world_[i].tint[1]) + 0.5f);
    tint.b = static_cast<std::uint8_t>(tint.b * clamp01(world_[i].tint[2]) + 0.5f);
    if (tint.a == 0) return;
    const float fade = clamp01(anim_[i].alpha * world_[i].alpha);
    const float tr = clamp01(world_[i].tint[0]), tg_ = clamp01(world_[i].tint[1]), tb = clamp01(world_[i].tint[2]);

    // With snap_text_ (set_snap_text; off by default), on whole screen
    // pixels: a glyph is converted at its drawn size, a texel a pixel; drawn
    // between pixels each letter is resampled its own way. Moved (not
    // resized) to the nearest pixel: the top's 800px mode has two pixels a
    // logical column. Unrotated text only. Each line's start and baseline
    // move once (snapping each letter's own top edge would bob them); the
    // letters keep their places along it.
    const bool snapping = snap_text_ && m[1] == 0 && m[2] == 0;
    constexpr int kMaxLines = 64;
    float line_dx[kMaxLines] = {}, line_dy[kMaxLines] = {};
    const int line_count = static_cast<int>(cache.lines.size() < kMaxLines ? cache.lines.size() : kMaxLines);
    if (snapping) {
        const float px = text_pixels_x_[scr];
        for (int l = 0; l < line_count; ++l) {
            const TextLine& ln = cache.lines[static_cast<std::size_t>(l)];
            const float ox = (m[0] * ln.x_anchor + m[4]) * vs + vx;
            const float oy = (m[3] * ln.y + m[5]) * vs + vy;
            line_dx[l] = std::round(ox * px) / px - ox;
            line_dy[l] = std::round(oy) - oy;
        }
    }
    const int reveal = layout_[i].reveal_plus1 > 0 ? layout_[i].reveal_plus1 - 1 : -1;
    for (const TextGlyph& g : cache.glyphs) {
        if (reveal >= 0 && g.index >= reveal) continue;  // unread: the typewriter's
        if (g.sprite == formats::kNoGlyphSprite || g.sprite >= sh.sprite_count || g.line >= line_count) continue;
        const TextLine& ln = cache.lines[g.line];
        gfx::Color run = tint;
        if (g.has_run) {
            run.r = static_cast<std::uint8_t>(g.run_rgba[0] * tr + 0.5f);
            run.g = static_cast<std::uint8_t>(g.run_rgba[1] * tg_ + 0.5f);
            run.b = static_cast<std::uint8_t>(g.run_rgba[2] * tb + 0.5f);
            run.a = static_cast<std::uint8_t>(g.run_rgba[3] * fade + 0.5f);
        }
        const formats::SpriteInfo& si = sh.sprites[g.sprite];
        for (int q = 0; q < si.quad_count; ++q) {
            const formats::Quad& quad = sh.quads[si.first_quad + q];
            if (quad.page >= sh.page_count) continue;
            // Quad positions are y down; tk2d's text space is y up.
            const float xs[4] = {quad.pos[0], quad.pos[2], quad.pos[0], quad.pos[2]};
            const float ys[4] = {quad.pos[1], quad.pos[1], quad.pos[3], quad.pos[3]};
            float corners[8];
            for (int v = 0; v < 4; ++v) {
                const float lx = ln.x_anchor + g.pen + xs[v] * sx;
                const float ly = ln.y + ys[v] * sy; // back to y down
                corners[v * 2] = (m[0] * lx + m[2] * ly + m[4]) * vs + vx + (snapping ? line_dx[g.line] : 0.0f);
                corners[v * 2 + 1] = (m[1] * lx + m[3] * ly + m[5]) * vs + vy + (snapping ? line_dy[g.line] : 0.0f);
            }
            float uv[4] = {quad.uv[0] / 65535.0f, quad.uv[1] / 65535.0f, quad.uv[2] / 65535.0f, quad.uv[3] / 65535.0f};
            if (!clip_quad(i, corners, uv)) continue;
            gfx::draw_quad(sh.textures[quad.page], corners, uv, run);
        }
    }
}

} // namespace nectar::core
