#pragma once
// Layout files: text placing a PC scene's nodes
// onto the two screens. Parsed line by line into a sink; no allocation, so
// the console reads the same file the converter does.

#include <cstddef>
#include <cstdint>

namespace nectar::formats {

enum class LayoutScreen : std::uint8_t { Top = 0, Bottom = 1 };

struct LayoutView {
    enum class Mode : std::uint8_t { Fit, Crop, Explicit };
    Mode mode = Mode::Fit;
    float scale = 1, x = 0, y = 0; // Explicit: logical px = game units * scale + (x, y)
};

struct LayoutNode {
    const char* path = nullptr; // not zero-terminated: path_len bytes
    std::size_t path_len = 0;
    bool has_screen = false;
    LayoutScreen screen = LayoutScreen::Top;
    bool has_pos = false;
    float pos[2] = {};   // logical px on the node's screen
    bool has_move = false;
    float move[2] = {};  // game units
    bool has_scale = false;
    float scale = 1;
    // scale=x,y: the vertical scale, when it differs (0: as scale), e.g. the
    // speech bubble widened without growing taller.
    float scale_y = 0;
    bool hide = false;
    // drop: the converter leaves the node and its children out
    // of the scene altogether (the PC's copyright lines and credits: none of
    // their text in the converted files); the game skips the line.
    bool drop = false;
    bool has_color = false;
    std::uint8_t color[4] = {255, 255, 255, 255}; // replaces the node's tint (r, g, b, a)
    // text="...": replaces a text node's string (labels the PC's code fills
    // in at runtime, like the Settings app's option names). Not zero-terminated.
    bool has_text = false;
    const char* text = nullptr;
    std::size_t text_len = 0;
    // z=: the node's local z (draw order: larger is farther; children
    // follow), e.g. to keep a PC node behind a panel that slides over it.
    // No reconvert.
    bool has_z = false;
    float z = 0;
    // wrap=<units>: a text node's word-wrap width in place of its own (the
    // widened speech bubble); no reconvert.
    float wrap = 0;
    // anchor=0..8: a text node's alignment (tk2d TextAnchor: 0 upper left,
    // 2 upper right, 4 middle center, 6 lower left...); no reconvert.
    int anchor = -1;
    // clip=x,y,w,h: the node and everything under it drawn only
    // inside this rectangle (its own units from its origin, y down; it moves
    // with the node): the PC's tk2dUIMask over the phone's app window. No reconvert.
    bool has_clip = false;
    float clip[4] = {};
    // depth=<px> (the 3D slider): how far the node and what's
    // under it stand out of the top screen, as each eye's sideways shift
    // at the slider's top (positive nearer, negative into the screen);
    // children without their own take it. No reconvert.
    bool has_depth = false;
    float depth = 0;
};

// A sprite the layout adds (Nectar-only UI built from the game's own art,
// e.g. page arrows): a new child of the scene's root named `node.path`,
// drawing `sprite` from `collection`. The converter writes it into the scene;
// at runtime it is placed like any other node.
struct LayoutSprite {
    LayoutNode node;          // node.path = the new node's name
    const char* collection = nullptr;
    std::size_t collection_len = 0;
    const char* sprite = nullptr;
    std::size_t sprite_len = 0;
    float z = -50;            // nearer than the PC title's layers by default
    bool flip_x = false;
    // flipy: upside down (its own y scale -1): the gift
    // bubble's tail pointing up.
    bool flip_y = false;
    // gray: the converter stores the sprite in grays (its shading kept,
    // brightest pixel white), so color= gives exactly that color: game art
    // recolored for Nectar UI (the Settings arrows in the frames' blue).
    bool gray = false;
    // inner: only the light shape the sprite's dark middle
    // encloses (the arrow in the gallery's back / forward buttons, without
    // its square or rim), stored white with its soft edge, so color= sets
    // its color exactly. A copy of the collection (<Collection>-inner).
    bool inner = false;
    // shared: drawn with the top screen's sheet (the sprite as the top
    // screen uses it, scaled by the GPU), so a copy of top art on the bottom
    // costs no texture memory. The converter adds no texture for it.
    bool shared = false;
    // lazy: converted as usual, but its sheet isn't loaded with the scene;
    // game code loads and unloads it (Scene::load_lazy), e.g. one girl's
    // photos at a time in the gallery.
    bool lazy = false;
    // chosen: converted as usual, but its collection's sheet isn't loaded
    // with the scene; game code picks which collection's sheet the node
    // draws from (Scene::load_chosen): the PC's or another converted in its
    // place (one girl's art at a time, any of the 12).
    bool chosen = false;
    // lazy=<folder> / chosen=<folder>: the sheets' folder,
    // sheets/<variant>/<scene>/<folder>/ (a scene's other sheets and its fonts
    // are in ui/; one folder of many files makes every open slow on the SD).
    // Bare lazy / chosen: "lazy" / "chosen". Not zero-terminated.
    const char* folder = nullptr;
    std::size_t folder_len = 0;
    // group=<prefix> (with lazy): sheets per group, not per
    // sprite: a sprite named <prefix><group>_... goes in the sheet
    // <collection>.<group> (others in one of their own): the profile's
    // small photos, one sheet per girl, so her four or five show at once.
    // Not zero-terminated.
    const char* group = nullptr;
    std::size_t group_len = 0;
    // blur=<px>: the converter stores the sprite blurred by that many screen
    // pixels (a Gaussian, sigma), in a copy of the collection
    // (<Collection>-blur<px>), padded so the blur isn't cut at its edges:
    // a soft copy of art to fade to (the save picker's background).
    float blur = 0;
    // crop=x,y,w,h: a rectangle of the sprite (its own game units, from its
    // top-left corner, y down) as a sprite of its own, anchored at its
    // top-left corner: one box of the PC's top bar, without the bar.
    bool has_crop = false;
    float crop[4] = {};
    // tile=w,h: the sprite repeated over w x h (its own game
    // units) from its top-left corner, a tk2d tiled sprite as the PC's
    // CellAppScroller is (TILE): the phone's drifting tile where the PC has
    // none, over the profile's grown top.
    bool has_tile = false;
    float tile[2] = {};
    // slice=w,h,left,right,top,bottom: the sprite stretched to
    // w x h (its own game units) as a tk2d sliced sprite is (the PC's
    // tk2dSlicedSprite: dimensions, and its borders as fractions of the
    // sprite), as a sprite of its own anchored at its top-left corner: the
    // PC's tooltip bubble at the size a tooltip sets.
    bool has_slice = false;
    float slice[6] = {};
    // With crop= (the HunieBee phone's pieces made from its art):
    // darkkey=lo,hi: only its dark parts kept (a pixel's alpha fades from
    // whole at brightness lo to none at hi, 0..255): an arrow cut from its
    // button's striped box.
    // lightkey=lo,hi: the opposite, only its light parts (alpha none at lo,
    // whole at hi; brightness times opacity): stored as darkkey=-hi,-lo
    // (negated); the page dots cut from the Settings options' lights, the
    // toss box's trash cans from the PC's toss zone.
    bool has_darkkey = false;
    float darkkey[2] = {};
    // tint=#dark,#light: recoloured by brightness, its darkest pixel to the
    // first colour, its lightest to the second (its shading kept).
    bool has_tint = false;
    std::uint8_t tint[6] = {};
    // outline=#color,width: a border of that colour around its shape, width
    // in its own units.
    bool has_outline = false;
    std::uint8_t outline_color[3] = {};
    float outline_width = 0;
    // extend=height,top,border,skip0,skip1[,siderow]: made height tall (its
    // own units) by repeating its pattern along the pattern's own lattice
    // (found in the art), so a slanted checkerboard keeps its slant: the top
    // rows kept as they are (the phone's screen edge), border-wide sides
    // carried straight down, x skip0..skip1 left out of the sample (the home
    // button). With siderow, the sides are painted over with the sprite's own
    // art from that row down, in the same columns (the phone's frame beside
    // its screen: the case's rim then matches the frame's above it exactly).
    bool has_extend = false;
    float extend[6] = {};
    // Nectar's own art made from the game's (the converter's
    // derived_art.h), applied after the cut: checker=w,h,ax,ay,bx,by (a
    // continuous checker in the cut tile's look, on the lattice of sides a
    // and b), fillshade=#edge,#middle (an item slot's dark inside recoloured
    // with a smooth inner shadow), phone=scale,#edge,#middle (the HunieBee
    // icon as a white negative at its drawn size: draw it 1:1).
    bool has_checker = false;
    float checker[6] = {};
    bool has_fillshade = false;
    std::uint8_t fillshade[6] = {};
    bool has_phone = false;
    float phone_scale = 0;
    std::uint8_t phone_colors[6] = {};
    // parent=<path>: a child of that node instead of the root (the girl's
    // sprites in the PC's layer containers). Not zero-terminated.
    const char* parent = nullptr;
    std::size_t parent_len = 0;
    // file=<path>: a picture of Nectar's own (art/, relative to
    // where the converter runs) as a sprite of its own, its pixels the
    // screen's pixels at scale 1, anchored at its top-left corner; the named
    // sprite only lends its definition (the tap hint's stylus). Not zero-terminated.
    const char* file = nullptr;
    std::size_t file_len = 0;
};

// Text the layout adds (e.g. the 3DS's "TOUCH TO START"): a new child of the
// scene's root named `node.path`, in one of the game's fonts (by its texture
// name, e.g. font_exo_extrabold_24px), placed like any other node.
struct LayoutText {
    LayoutNode node;
    const char* font = nullptr;
    std::size_t font_len = 0;
    const char* text = nullptr; // without the quotes
    std::size_t text_len = 0;
    int anchor = 4;             // tk2d TextAnchor: 4 = middle center
    float z = -50;
    // parent=: added under that node (its path from the root, as node lines
    // name it) rather than the root.
    const char* parent = nullptr;
    std::size_t parent_len = 0;
    // missing: added only where the game has no node at that path (a piece one
    // build of the game has and another lacks, e.g. the title's notes, which
    // the January 23 build doesn't have); else the game's own is used.
    bool missing = false;
};

// A screen's backdrop, drawn before everything else: a solid color or a
// vertical gradient (top to bottom). Bytes r, g, b, a; straight alpha.
struct LayoutFill {
    LayoutScreen screen = LayoutScreen::Top;
    std::uint8_t top[4] = {0, 0, 0, 255};
    std::uint8_t bottom[4] = {0, 0, 0, 255};
};

class LayoutSink {
public:
    virtual ~LayoutSink() = default;
    virtual void view(LayoutScreen screen, const LayoutView& view) = 0;
    virtual void node(const LayoutNode& node) = 0;
    virtual void sprite(const LayoutSprite&) {}
    virtual void text(const LayoutText&) {}
    virtual void fill(const LayoutFill&) {}
    // swap <node name> <sprite>: every node with this name may be switched to
    // that sprite of its collection by game code; the converter includes it.
    // <sprite> may end with '*': every sprite whose name starts so.
    virtual void swap(const char* /*node*/, std::size_t /*node_len*/, const char* /*sprite*/,
                      std::size_t /*sprite_len*/) {}
    // fonttint <font> #dark,#light: the font's art recoloured by brightness
    // at conversion, over its whole texture (one range for every glyph), as a
    // sprite's tint=; game code may then colour its text (the
    // phone's header title, grey and coloured per app).
    virtual void font_tint(const char* /*font*/, std::size_t /*font_len*/, const std::uint8_t /*dark*/[3],
                           const std::uint8_t /*light*/[3]) {}
};

struct LayoutError {
    int line = 0;
    char message[96] = "";
};

// Parses the whole text; stops at the first error.
bool parse_layout(const char* text, std::size_t size, LayoutSink* sink, LayoutError* error);

// The mapping a view gives on a screen of the given logical size, for the
// PC's 1200x900 game space.
constexpr float kGameWidth = 1200.0f;
constexpr float kGameHeight = 900.0f;
void resolve_view(const LayoutView& view, float screen_w, float screen_h, float* scale, float* x, float* y);

} // namespace nectar::formats
