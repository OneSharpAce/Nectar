#pragma once
// A converted scene at runtime: its nodes, the
// sprite sheets they use for this console, the layout that places them on
// the two screens, and drawing in z order. Memory is allocated at load only.

#include "nectar/core/girl_depth.h"
#include "nectar/formats/container.h"
#include "nectar/formats/scene.h"
#include "nectar/formats/sheet.h"
#include "nectar/platform/gfx.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace nectar::core {

// A node's live values: start as converted, then game code and tweens
// change them (HOTween tweening the PC's position, scale, alpha...).
struct NodeAnim {
    float x, y, z;   // local position, game units, y down
    float sx, sy;    // local scale
    float rotation;  // radians
    float alpha;     // the sprite's/text's alpha, as the PC's sprite alpha: starts
                     // at the saved color's alpha and replaces it (the PC's
                     // flash is saved at 0 and tweened up)
    // Nectar's additions for screens laid out in screen pixels:
    float ox, oy;    // offset in logical px on its screen, for it and its children
                     // (slides of nodes the layout placed with pos=)
    float group_alpha; // multiplies it and every child (the PC's children alpha)
    // Multiplies its and every child's color (the PC's children colour, as tk2d's
    // vertex colors clamp it to 1; the girl's flash on a reward).
    float tint[3];
};

enum class ButtonState : std::uint8_t { Normal, Over, Down, Disabled };

class Scene {
public:
    Scene() = default;
    ~Scene() { unload(); }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    // Loads content/scenes/<name>.scn and the sheets its sprites need for this
    // console (variant from platform::info() and gfx::top_wide()), then
    // applies the layout (the text of layouts/<name>.txt).
    bool load(const char* name, const char* layout_text, std::size_t layout_size, char* error,
              std::size_t error_size);
    // The folder under the SD root that scenes and sheets load from (default
    // "content"; e.g. "content-crisp" to compare converter settings on the
    // console). Applies to the next load.
    static void set_content_dir(const char* dir);
    static const char* content_dir();
    // The mod whose art loads where a scene has it (a mods/ folder name, e.g.
    // "nude_during_sex_ea"; "" or nullptr: the game's own): its sheets
    // <scene>.<collection>+<mod>.sht are used in place of the game's.
    // Applies to the next load.
    static void set_mod(const char* mod);
    void unload();
    bool loaded() const { return scene_memory_ != nullptr; }

    // Positions and draw order for this frame: call once per frame after the
    // tweens and game code changed the nodes, before draw(). (draw() runs it
    // itself if nothing has since the load or a set_hidden.)
    void update();
    void draw(gfx::Screen screen);
    // The screen's fill and, when shown, one sprite node alone (START's menu:
    // the place's blurred background behind it).
    void draw_backdrop(gfx::Screen screen, int node);
    // Only these nodes (shown ones, in the draw order): START's menu over
    // the backdrop and its dim.
    void draw_nodes(gfx::Screen screen, const int* nodes, int count);
    // The 3D slider: the top screen drawn for one eye, each
    // node shifted by its depth times `shift` (the slider, 0..1: positive
    // for the left eye, negative for the right, so nearer is crossed); 0 flat.
    static void set_eye_shift(float shift) { eye_shift_ = shift; }
    float world_depth(int node) const { return node >= 0 ? world_[node].depth : 0.0f; } // (after a draw)
    // Layers update() left out on a screen because an opaque sprite drawn
    // later covers the whole screen (the fill included, if there is one).
    int layers_covered(gfx::Screen screen) const { return covered_layers_[static_cast<int>(screen)]; }

    // Moves the texture pages that cover the most screen per byte into the
    // GPU's fast memory while they fit (gfx::move_texture_to_fast_memory),
    // judged on what update() last drew. Call after update(), between
    // gfx::begin_frame() and drawing. Logs each page; returns the bytes moved.
    std::uint32_t move_hot_textures();

    int node_count() const { return node_count_; }
    // First node with this exact name, or -1 (resolved once, like the PC's lookup by name).
    int find(const char* name) const;
    // The node at this path from the root's children ("Parent/Child/Node"),
    // or -1. Names repeat across the tree; paths don't.
    int find_path(const char* path) const;
    // The first child (any depth) of `node` with this name, or -1.
    int find_child(int node, const char* name) const;
    int parent(int node) const { return node >= 0 && node < node_count_ ? nodes_[node].parent : -1; }
    // A string of the scene file (button transitions name children by these).
    const char* string(std::uint32_t str) const { return view_.string(str); }
    // A node's sound (a button's click or hover, a label's tick; the clip's
    // name in sounds/sfx.snd), or nullptr.
    const char* node_sound(int node, formats::NodeSoundKind kind) const;
    // A button's click burst (the PC's button click effect), or nullptr.
    const formats::NodeEffect* node_effect(int node) const;
    // The node's name in the scene file.
    const char* node_name(int node) const;
    // Logical px per game unit: a screen's view, and a node as drawn (its
    // world scale on that view).
    float view_scale(gfx::Screen screen) const { return view_scale_[static_cast<int>(screen)]; }
    float screen_scale(int node) const;
    // Where the node's origin is drawn, in logical px on its screen (after
    // update()).
    void screen_position(int node, float* x, float* y) const;
    // The node's live values (nullptr if out of range). Tweens point at these.
    NodeAnim* anim(int node) { return node >= 0 && node < node_count_ ? &anim_[node] : nullptr; }

    // Shows or hides a node and its children (game code's SetActive; also the
    // preview's --hide).
    void set_hidden(int node, bool hidden);
    // Places a node as a layout pos= and scale= would (logical px on its
    // screen; the scale multiplies its own).
    void set_place(int node, float x, float y, float scale);
    // Where a node is placed (layout pos= and scale=, or set_place); false
    // if it has no pos.
    bool place(int node, float* x, float* y, float* scale) const;
    // The layout's move= of a node (game units, y down; 0, 0 without one).
    void layout_move(int node, float* x, float* y) const {
        const bool ok = node >= 0 && node < node_count_;
        *x = ok ? layout_[node].move[0] : 0;
        *y = ok ? layout_[node].move[1] : 0;
    }
    // Moves a node as a layout pos= would, keeping its scale (the layout's).
    void set_pos(int node, float x, float y);
    // Clips a node and its children as a layout clip= would (x, y, w, h in
    // its own units, y down; the puzzle's meter).
    void set_clip(int node, float x, float y, float w, float h);
    bool hidden(int node) const { return node >= 0 && node < node_count_ && layout_[node].hidden; }
    // Draws another sprite of the node's collection (tk2d SetSprite): by name,
    // or by ID; -1 goes back to the converted one. The sprite must be in the
    // sheet (used by a node, a button state, or a layout `swap` line).
    bool set_sprite(int node, const char* name);
    void set_sprite_id(int node, int sprite);
    // A sprite's id in the node's sheet by name (-1: not there), for game
    // code that switches sprites every frame (the puzzle's tokens): looked
    // up once, then set_sprite_id.
    int sprite_id(int node, const char* name) const;

    // Replaces the node's tint while set (button TextColor transitions);
    // a layout color= stays underneath for when it's cleared.
    void set_color_override(int node, gfx::Color color);
    // A solid backdrop (straight alpha) in place of the screen's layout
    // `fill` while set; nullptr: the layout's again (the title's white
    // through the intro, under the bottom's art).
    void override_fill(gfx::Screen screen, const gfx::Color* color);
    void clear_color_override(int node);

    // Buttons: the topmost visible button under a point (logical px on that
    // screen), or -1: a button node, or the nearest button above a sprite
    // that is hit (a button can be a container, like the Settings options).
    int hit_test(gfx::Screen screen, float x, float y) const;
    // A visible sprite node's rectangle on its screen (px), and a button's:
    // the union of its visible sprites' (button navigation).
    bool node_rect(int node, float* x0, float* y0, float* x1, float* y1) const;
    bool button_rect(int button, float* x0, float* y0, float* x1, float* y1) const;
    bool is_button(int node) const { return node >= 0 && node < node_count_ && button_of_[node] >= 0; }
    bool on_bottom(int node) const { return node >= 0 && node < node_count_ && (flags_[node] & kFlagBottom) != 0; }
    // A button's transitions for a state (the PC's per-state looks: scale,
    // sprite, alpha...), applied by game code. Count; `out` set to the first.
    int button_transitions(int node, ButtonState state, const formats::ButtonTransitionDef** out) const;
    // The screen a node is drawn on (0 top, 1 bottom).
    int screen_of(int node) const { return node >= 0 && node < node_count_ ? layout_[node].screen : 0; }
    // Replaces a text node's string (as the PC's labels set text). Copies it;
    // allocates, so for state changes, not every frame.
    void set_text(int node, const char* text);
    // A text node's line count as drawn (its line breaks and word wrap).
    int text_lines(int node) const;
    // A text node's text as drawn (its wrap, its lines, its kerning): where
    // its ink starts and ends across (the glyphs' own quads, not their
    // advances: a letter's ink sits in from its pen and may run past it) and
    // the lines' height, in the node's own units from its origin (the item
    // bubble sizes itself to its text). False for a non-text node.
    bool text_extent(int node, float* left, float* right, float* height) const;
    // A sliced sprite's size (its own units; tk2dSlicedSprite.dimensions), and
    // its size as converted or last set (false if it isn't one).
    void set_dimensions(int node, float width, float height);
    bool dimensions(int node, float* width, float* height) const;
    // A text node's word-wrap width (its own units; 0: its converted one).
    void set_wrap(int node, float width) {
        if (node < 0 || node >= node_count_ || layout_[node].wrap == width) return;
        layout_[node].wrap = width;
        // Its laid-out lines go with the wrap (or the item bubble's
        // description keeps the last slot's wrap on screen while the measure
        // sees the new one).
        if (nodes_[node].component == static_cast<std::uint8_t>(formats::ComponentKind::Text) &&
            nodes_[node].component_index < text_cache_.size()) {
            text_cache_[nodes_[node].component_index].valid = false;
        }
    }
    // Draws only a text node's first `count` characters (of its string, as
    // the PC's index into it), the rest laid out but unseen: a line typing
    // out (the PC's "^C00000000" at the read position). -1: all of it.
    void set_text_reveal(int node, int count);
    // Unity's SetActive for game code: a node the PC's prefab has inactive
    // (the speech bubble's proceed prompt) shown, or an active one turned off.
    void set_active(int node, bool active);
    // A layout `lazy` sprite: its collection is converted as a sheet per
    // sprite (<scene>.<collection>.<sprite>.sht); this loads the one for
    // `sprite` in place of whatever that node had (false on an error, with
    // `error` set), then set_sprite(node, sprite) shows it. unload_lazy frees
    // it. Nodes drawing from an unloaded sheet draw nothing. Call between
    // frames (after gfx::begin_frame): the GPU may still use the textures.
    // `collection`: another collection's sheets converted in its place
    // (<scene>.<collection>.<sprite>.sht: each location's backgrounds).
    // `scene`: another scene's sheets (its folder under sheets/<variant>/:
    // the Messages photo viewer loads the gallery's photos).
    bool load_lazy(int node, const char* sprite, char* error, std::size_t error_size,
                   const char* collection = nullptr, const char* scene = nullptr);
    void unload_lazy(int node);
    // A gallery photo in 3D: the depth for the photo `sprite`
    // the node has loaded (layouts/depth/<photo>.txt, core/photo_depth.h),
    // drawn as a mesh that bends with it while the 3D slider is up (flat, the
    // photo draws as before). False when there's none or it can't be read:
    // the photo stays flat. unload_lazy frees it. Call between frames.
    bool load_depth_mesh(int node, const char* sprite);
    // Its mesh freed: the photo flat again (3D Style Layers).
    void free_depth_mesh(int node);
    // A girl in 3D as one picture: while the 3D slider is up,
    // the sprites under `root` (her pieces) are drawn into an off-screen
    // picture once a frame, and that is drawn for each eye as one depth mesh
    // where her farthest piece would draw. Her depth: `depth`'s patches for
    // the art she shows (core/girl_depth.h), made again when that changes.
    // `flip`: her art mirrored at 1200 - x (the alt girl). root < 0, or a
    // picture or mesh that can't be made: her pieces draw as before, each at
    // its own layout depth. Slots 0 and 1 (the two girls); `depth` is the
    // caller's, kept while set. Call between frames.
    static constexpr int kComposites = 2;
    bool set_composite(int slot, int root, const GirlDepth* depth, bool flip);
    // The girls in 3D under the HUD drawn over them: no point of a girl's
    // picture under one of `nodes` (its sprites' bounds as one rect, while
    // shown on the top screen) comes nearer than that node's depth less
    // `margin`; beyond the rect she comes 1 px nearer each `reach` px, back
    // to her own depth (gfx::MeshCeiling). count 0: none. Call between frames.
    void set_depth_ceiling(const int* nodes, int count, float margin, float reach);
    // A layout `chosen` sprite: loads the sheet <scene>.<collection>.sht (the
    // mod's version first, as at load) for the node's collection, in place of
    // whatever it had; nullptr: its own. Every node of that collection then
    // draws from it, by sprite name (set_sprite). unload_lazy frees it. Call
    // between frames, like load_lazy.
    bool load_chosen(int node, const char* collection, char* error, std::size_t error_size);
    // A node's draw depth after the last update (lower draws in front).
    float world_z(int node) const { return node >= 0 && node < node_count_ && world_ ? world_[node].z : 0; }
    // Texture bytes of every sheet loaded.
    std::uint32_t texture_bytes() const { return texture_bytes_; }
    // The top screen's sheets and fonts again, for the screen mode now set
    // (gfx::set_top_wide; after gfx::begin_frame): every node and its state
    // kept. Sheets from load_lazy / load_chosen are freed; their owner loads
    // them again.
    bool reload_top(char* error, std::size_t error_size);

    // Text on whole screen pixels (off by default; nectar-preview --snap
    // turns it on).
    static void set_snap_text(bool on) { snap_text_ = on; }

private:
    static inline bool snap_text_ = false;
    float text_pixels_x_[2] = {1, 1}; // screen pixels a logical px across, per screen (draw)
    static constexpr int kMaxPages = 32;
    struct Sheet {
        void* memory = nullptr;
        formats::FileView view;
        const formats::PageInfo* pages = nullptr;
        const formats::SpriteInfo* sprites = nullptr;
        const formats::Quad* quads = nullptr;
        const formats::NameEntry* names = nullptr;
        std::uint32_t name_count = 0;
        std::uint16_t sprite_count = 0, page_count = 0;
        gfx::Texture textures[kMaxPages];
        bool named = false; // loaded by load_lazy / load_chosen (its owner reloads it)
    };
    struct NodeLayout {
        std::uint8_t screen;
        bool hidden;
        bool has_pos;
        float pos[2];  // logical px on its screen
        float move[2]; // game units
        float scale, scale_y; // layout scale= (x, y)
        float wrap;           // layout wrap=: a text node's word-wrap width (0: its own)
        bool has_color;
        gfx::Color color; // replaces the sprite/text tint (straight alpha)
        char* text;       // replaces a text node's string (layout text=, set_text); owned
        bool styled;      // set_text: inline styling on (as the PC's labels set text; ^C colours)
        bool has_dims;    // set_dimensions: a sliced sprite's size (its units)
        float dims[2];
        int sprite_plus1; // set_sprite: the sprite ID + 1 (0: the converted one)
        bool has_override_color;
        gfx::Color override_color;
        int anchor_plus1; // layout anchor= + 1 (0: the converted one)
        bool has_clip;    // layout clip=: its rectangle (own units, y down)
        float clip[4];
        int reveal_plus1; // set_text_reveal: characters drawn + 1 (0: all)
        std::uint8_t active_override; // set_active: 0 the converted state, 1 active, 2 inactive
        bool shared_top;  // layout `shared`: drawn with the top screen's sheet
        bool lazy;        // layout `lazy`: its sheet loads on load_lazy()
        bool chosen;      // layout `chosen`: its collection's sheet loads on load_chosen()
        char folder[16];  // layout lazy= / chosen=: its sheets' folder (ui/ otherwise)
        bool has_depth;   // layout depth=: its 3D depth (else its parent's)
        float depth;
    };
    struct World {
        float m[6]; // a, b, c, d, tx, ty: game units
        float z;
        float alpha;  // product of group_alpha down the tree
        float tint[3]; // product of tint down the tree
        float off[2]; // ox, oy summed down the tree (logical px)
        float depth;  // layout depth=, its own or the nearest parent's (px an eye at full slider)
        // The rectangle it's drawn inside (logical px on its screen): its own
        // clip= and its parents', intersected.
        bool has_clip;
        float clip[4]; // x0, y0, x1, y1
    };
    // Trims a quad (corners, uv) to the node's clip; false when nothing of it
    // is left. Quads square to the screen are cut exactly; turned ones are
    // kept whole if they touch the rectangle.
    bool clip_quad(int node, float corners[8], float uv[4]) const;

    // A font used by text nodes: its glyph sheet per screen.
    struct Font {
        std::uint32_t name_str = 0;
        Sheet sheets[2];
        const formats::FontInfo* info[2] = {};
        const formats::Glyph* glyphs[2] = {};
        const formats::Kerning* kerning[2] = {};
        std::uint32_t kerning_count[2] = {};
    };

    friend struct SceneLayoutSink;
    bool load_sheet(int collection, int screen, char* error, std::size_t error_size);
    void free_sheet(Sheet* s);
    // Its textures gone (its own pages'; shared pages are the shared sheet's).
    void destroy_sheet_textures(Sheet* s);
    // <scene>/<folder>/<name>.sht in this console's variant folder.
    bool load_named_sheet(const char* name, int screen, Sheet* s, char* error, std::size_t error_size,
                          const char* folder = "ui", const char* scene = nullptr);
    // Reads that file (the mod's copy first) into s->memory; false when there
    // is no such file. `path` gets the last one tried (for messages).
    bool read_sheet_file(const char* name, int screen, const char* folder, const char* scene, Sheet* s, char* path,
                         std::size_t path_size);
    // The tables and textures of a sheet read into s->memory. A page marked
    // shared is the screen's shared sheet's (sprites.md §7), loaded before.
    bool parse_sheet(Sheet* s, int screen, const char* path, const char* scene, char* error, std::size_t error_size);
    // The scene's shared pages for a screen (<scene>/ui/shared.sht), if it
    // has any: the UI art and fonts its sheets draw from together.
    bool load_shared(int screen, char* error, std::size_t error_size);
    // The node collection's sheet replaced by <scene>.<sheet_name>.sht.
    bool load_into(int node, const char* sheet_name, char* error, std::size_t error_size, const char* scene = nullptr);
    void draw_text(int node, gfx::Screen screen);
    int resolve_path(const char* path, std::size_t len) const;
    // The walk: a node's visibility from the
    // compact arrays (flags_, parent_, visible_: in the cache), the world
    // math only for the visible (71 of the location's 2,498 nodes at rest).
    // A hidden node's world is computed when asked for (ensure_world:
    // screen_position, screen_scale), from its parents' as the walk would.
    static float eye_shift_; // set_eye_shift (every scene: the top screen's eye)
    void update_world();
    void compute_world(int node) const;  // from its parent's world (fresh)
    void ensure_world(int node) const;
    void refresh_flags(int node);
    void build_draw_list(int screen);
    enum : std::uint8_t { kFlagHidden = 1, kFlagInactive = 2, kFlagOverrideShift = 2, kFlagBottom = 16, kFlagSprite = 32, kFlagText = 64 };
    bool covers_screen(int node, int screen) const;
    bool sprite_opaque(int node) const;
    void draw_sprite(int node, gfx::Screen screen);
    Sheet* sheet(int collection, int screen) { return &sheets_[collection * 2 + screen]; }
    // The screen whose sheet a node's sprite comes from: its own, or the top
    // for a layout `shared` sprite.
    int sheet_screen(int node) const { return layout_[node].shared_top ? 0 : layout_[node].screen; }

    char name_[32] = ""; // the scene's name: its sheets are <name>.<collection>.sht
    void* scene_memory_ = nullptr;
    formats::FileView view_;
    const formats::Node* nodes_ = nullptr;
    const formats::SpriteComponent* sprite_components_ = nullptr;
    const std::uint32_t* collections_ = nullptr;
    const formats::TextComponent* text_components_ = nullptr;
    int node_count_ = 0, collection_count_ = 0, sprite_component_count_ = 0, text_component_count_ = 0;
    Font* fonts_ = nullptr;   // per distinct font of the text components
    int font_count_ = 0;
    int* text_font_ = nullptr; // per text component: index into fonts_
    // A text node's layout kept between frames: its lines and each glyph's
    // pen along them, from its text, font, scale, wrap and anchor; built on
    // the first draw after its text changes (set_text) or the fonts reload.
    // A frame then only places, snaps and clips the glyphs (decoding,
    // wrapping and measuring every text each frame costs milliseconds on the
    // Old 3DS's CPU).
    struct TextGlyph {
        float pen;                 // along its line, text units, before the line's anchor
        std::uint16_t line;        // its line
        std::uint16_t sprite;      // in the font sheet (kNoGlyphSprite: nothing drawn)
        std::uint16_t index;       // its character's index in the text (the reveal)
        std::uint8_t run_rgba[4];  // its inline colour (^c / ^C)...
        bool has_run;              // ...or none: the node's tint
    };
    struct TextLine {
        float x_anchor, y;  // the line's start along, and its y (tk2d's y up: -(y_anchor + line_y))
    };
    struct TextCache {
        bool valid = false;
        std::vector<TextGlyph> glyphs;
        std::vector<TextLine> lines;
    };
    std::vector<TextCache> text_cache_;  // per text component
    void layout_text(int node, TextCache* cache) const;

    Sheet* sheets_ = nullptr;     // collection_count * 2 (top, bottom)
    Sheet shared_[2];             // the shared pages per screen (none: no memory)
    struct DepthMesh {
        int node = -1;
        gfx::Mesh mesh;
    };
    DepthMesh depth_meshes_[2];   // load_depth_mesh (the photo on screen; one spare)
    // set_composite: a girl as one picture.
    struct Composite {
        int root = -1;
        const GirlDepth* depth = nullptr;
        bool flip = false;
        std::vector<int> patch_sprite;  // per patch: its sprite id in her sheet (-1 none)
        std::vector<int> signature;     // the art the depth was made for (node, sprite) pairs
        gfx::Target target;
        int target_w = 0, target_h = 0;
        float xscale = 1;               // the picture's pixels a logical px across (2: 800px art)
        gfx::Mesh mesh;
        bool ready = false;             // mesh made for the signature
        bool failed = false;            // couldn't be made for it: drawn as pieces
        bool drawn = false;             // the picture drawn since the last left eye
    };
    Composite composites_[kComposites];
    std::vector<std::uint8_t> composite_of_; // per node: slot + 1 under a composite's root, else 0
    void mark_composites();
    bool composite_active(int slot) const;
    void refresh_composite(int slot);                  // its depth and mesh for the art she shows now
    void composite_corners(int slot, float corners[8], float* x0, float* y0) const; // her grid on the screen (eye 0)
    void draw_composite_picture(int slot);
    void draw_composite(int slot);                     // the mesh, this eye
    struct Ceiling {
        int node = -1;
        std::vector<int> sprites; // it and its sprites below it
    };
    std::vector<Ceiling> ceiling_; // set_depth_ceiling
    float ceiling_margin_ = 0, ceiling_reach_ = 1;
    void free_composite(int slot);
    gfx::Mesh depth_mesh_of(int node) const;
    NodeLayout* layout_ = nullptr; // per node
    World* world_ = nullptr;       // per node, every frame (the visible; others on demand)
    std::uint8_t* flags_ = nullptr;   // per node: hidden, inactive, active_override, screen, kind
    std::uint8_t* visible_ = nullptr; // per node: shown this walk
    std::uint8_t* stale_ = nullptr;   // per node: world_ not computed since the last change
    std::int16_t* parent_ = nullptr;  // per node: nodes_[i].parent
    NodeAnim* anim_ = nullptr;     // per node: live values
    int* order_[2] = {};           // per screen: nodes in draw order (node_count each)
    int order_count_[2] = {};
    int draw_first_[2] = {};       // first entry drawn: earlier ones are covered
    int covered_layers_[2] = {};
    bool fill_covered_[2] = {};
    bool* opaque_ = nullptr;       // per node: an opaque sprite filling its bounds (at load)
    int* button_of_ = nullptr;     // per node: index into buttons_, or -1
    const formats::ButtonComponent* buttons_ = nullptr;
    const formats::ButtonTransitionDef* transitions_ = nullptr;
    const formats::NodeSound* node_sounds_ = nullptr;
    int node_sound_count_ = 0;
    const formats::NodeEffect* node_effects_ = nullptr;
    int node_effect_count_ = 0;
    const formats::TiledSprite* tiled_ = nullptr;
    int tiled_count_ = 0;
    const formats::TiledSprite* tiled_of(int node) const;
    const formats::SlicedSprite* sliced_ = nullptr;
    int sliced_count_ = 0;
    const formats::SlicedSprite* sliced_of(int node) const;
    int button_count_ = 0, transition_count_ = 0;
    int sprite_of(int node) const; // the sprite drawn (set_sprite or converted)
    bool updated_ = false;
    // The world (positions, draw order) worked out at least once since the
    // load: hit tests use the last one (updated_ goes false on any
    // set_place / set_hidden, which game code does every frame, so hit tests
    // on it would always fail on the console).
    bool world_ready_ = false;
    float view_scale_[2] = {1, 1}, view_x_[2] = {}, view_y_[2] = {};
    bool has_fill_[2] = {};
    gfx::Color fill_top_[2] = {}, fill_bottom_[2] = {}; // premultiplied
    bool fill_overridden_[2] = {};
    gfx::Color fill_override_[2] = {};                 // premultiplied
    std::uint32_t texture_bytes_ = 0;
};

} // namespace nectar::core
