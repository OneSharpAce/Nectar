#pragma once
// Scene files: kind "SCN ".

#include "nectar/formats/container.h"

namespace nectar::formats {

constexpr std::uint16_t kSceneVersion = 1;

constexpr std::uint32_t kSectionSceneInfo = fourcc("SCNI");
constexpr std::uint32_t kSectionNodes = fourcc("NODE");
constexpr std::uint32_t kSectionCollections = fourcc("COLL");
constexpr std::uint32_t kSectionSpriteComponents = fourcc("CSPR");
constexpr std::uint32_t kSectionTextComponents = fourcc("CTXT");
constexpr std::uint32_t kSectionButtonComponents = fourcc("CBTN");

enum class ComponentKind : std::uint8_t { None = 0, Sprite = 1, Text = 2, Button = 3 };

struct SceneInfo {
    std::uint32_t name_str;
    std::uint16_t node_count;
    std::uint16_t collection_count;
    std::uint16_t sprite_count, text_count, button_count;
    std::uint16_t reserved;
};
static_assert(sizeof(SceneInfo) == 16, "SceneInfo layout");

struct Node {
    std::uint32_t name_hash, name_str;
    std::int16_t parent;
    std::uint16_t child_count;
    std::uint8_t active;
    std::uint8_t component; // ComponentKind
    std::uint16_t component_index;
    std::uint32_t script_hash; // name hash of the node's game script, 0 if none
    std::uint32_t script_str;
    float pos[3];  // local; game units; y down
    float scale[2];
    float rotation; // radians about z (positive = counter-clockwise on screen, as in Unity)
};
static_assert(sizeof(Node) == 48, "Node layout");

// "COLL": uint32_t name_str per collection.

struct SpriteComponent {
    std::uint16_t collection, sprite;
    std::uint32_t color_rgba; // straight alpha, bytes r, g, b, a
    float scale[2];           // tk2d _scale
};
static_assert(sizeof(SpriteComponent) == 16, "SpriteComponent layout");

// Text: the font is kept by its name.
struct TextComponent {
    std::uint32_t text_str;
    std::uint32_t font_str;
    std::uint32_t color_rgba, color2_rgba;
    float scale[2];
    std::uint8_t anchor; // tk2d TextAnchor
    std::uint8_t flags;  // 1 gradient, 2 kerning, 4 inline styling, 8 formatting
    std::uint16_t max_chars;
    float spacing, line_spacing, word_wrap_width;
};
static_assert(sizeof(TextComponent) == 40, "TextComponent layout");

// Button: the PC's button state transitions, kept whole so the hover/press
// animations match: "BTRN" holds them, grouped by state.
constexpr std::uint32_t kSectionButtonTransitions = fourcc("BTRN");

// Sounds (optional): a button's hover and
// click sounds, a label's tick as its number counts. Sorted by node.
constexpr std::uint32_t kSectionNodeSounds = fourcc("NSND");
enum class NodeSoundKind : std::uint8_t { ButtonOver = 0, ButtonClick = 1, LabelTick = 2 };
struct NodeSound {
    std::uint16_t node;
    std::uint8_t kind; // NodeSoundKind
    std::uint8_t reserved;
    std::uint32_t clip_str; // the AudioClip's name (sounds/sfx.snd)
};
static_assert(sizeof(NodeSound) == 8, "NodeSound layout");

// A button's click burst (optional): its particle emitter and
// sprite group (by name: effects.txt), spread over its BoxCollider (size and
// center, the button's local units).
constexpr std::uint32_t kSectionNodeEffects = fourcc("NFX ");
struct NodeEffect {
    std::uint16_t node;
    std::uint16_t reserved;
    std::uint32_t emitter_str, group_str;
    float box_w, box_h, box_cx, box_cy;
};
static_assert(sizeof(NodeEffect) == 28, "NodeEffect layout");

// A tiled sprite (tk2dTiledSprite; optional): its node's sprite
// repeated over an area (local units) from its anchor (tk2d's: 0 lower left
// .. 6 upper left .. 8 upper right), the edge tiles cut to it. The phone's
// drifting app background.
constexpr std::uint32_t kSectionTiledSprites = fourcc("TILE");
struct TiledSprite {
    std::uint16_t node;
    std::uint8_t anchor;
    std::uint8_t reserved;
    float width, height;
};
static_assert(sizeof(TiledSprite) == 12, "TiledSprite layout");

// A sliced sprite (tk2dSlicedSprite; optional): its node's sprite
// drawn at width x height (local units) from its anchor (as TILE), its
// borders (left, right, top, bottom: fractions of the sprite's own size)
// kept, the edges stretched one way and the middle both. Game code may
// resize it (Scene::set_dimensions): the Messages app's bubbles.
constexpr std::uint32_t kSectionSlicedSprites = fourcc("SLIC");
struct SlicedSprite {
    std::uint16_t node;
    std::uint8_t anchor;
    std::uint8_t reserved;
    float width, height;
    float border[4]; // left, right, top, bottom
};
static_assert(sizeof(SlicedSprite) == 28, "SlicedSprite layout");
struct ButtonComponent {
    std::uint16_t node;  // the button's node (a node can have a sprite and a button)
    std::uint16_t first_transition;
    std::uint8_t over_count, down_count, disable_count; // in this order from first_transition
    std::uint8_t reserved;
};
static_assert(sizeof(ButtonComponent) == 8, "ButtonComponent layout");

enum class ButtonTransition : std::uint8_t { Scale = 0, Sprite = 1, Alpha = 2, Lightness = 3, Font = 4, TextColor = 5 };
struct ButtonTransitionDef {
    std::uint8_t type;        // ButtonTransition
    std::uint8_t flags;       // 1: applies to the child named child_str
    std::uint16_t collection; // Sprite: the button's collection
    std::uint16_t sprite;     // Sprite: tk2d sprite ID, else kNoSprite
    std::uint16_t reserved;
    float value, duration;
    std::uint32_t child_str, font_str;
    std::uint32_t color_rgba; // TextColor (from the PC's hex colour)
};
static_assert(sizeof(ButtonTransitionDef) == 28, "ButtonTransitionDef layout");
constexpr std::uint16_t kNoSprite = 0xFFFF;

} // namespace nectar::formats
