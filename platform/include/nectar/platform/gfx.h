#pragma once
// Graphics: screens, rects, debug text, textures, quads, depth meshes and
// off-screen pictures.
//
// Coordinates are logical, square-pixel units: the top screen is always
// 400 x 240 and the bottom 320 x 240. In 800px wide mode the backend maps
// the 400 logical columns onto 800 physical ones, so layouts never change and
// art with more horizontal detail gets shown at full resolution.

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace nectar::gfx {

// Straight (not premultiplied) alpha.
struct Color {
    std::uint8_t r, g, b, a;
};

enum class Screen : std::uint8_t { Top, Bottom };

constexpr float kTopWidth = 400.0f;
constexpr float kBottomWidth = 320.0f;
constexpr float kScreenHeight = 240.0f;

inline float screen_width(Screen s) { return s == Screen::Top ? kTopWidth : kBottomWidth; }

// Wide (800px) top screen. set_top_wide returns the mode in effect: false
// when the console can't do it (original 2DS).
bool top_wide();
bool set_top_wide(bool wide);

// The 3D slider: 0 when the top screen is flat, else the
// slider's position (0..1). While it's up the top screen shows 400px to each
// eye (wide mode and stereo exclude each other; the art stays as loaded), and
// is drawn twice: begin_screen(Top) for the left eye, then begin_top_right.
float stereo();
void begin_top_right(Color clear);

// The vsync pacing alone: the GPU may still be drawing the last frame. The
// game updates after this, while the GPU works, then calls begin_frame()
// (with both waits in begin_frame, a frame would take the CPU's time plus
// the GPU's).
void wait_frame();
// Starts a frame once the GPU is done with the last one: textures it drew
// can be freed or moved after this. Waits for vsync too unless wait_frame()
// came first.
void begin_frame();
// Starts drawing to a screen, cleared to `clear`.
void begin_screen(Screen screen, Color clear);
void fill_rect(float x, float y, float w, float h, Color color);
// Outline drawn inside the rect, `thickness` logical px.
void outline_rect(float x, float y, float w, float h, float thickness, Color color);
// Debug text in the system font. `size` is the line height in logical px.
void draw_text(float x, float y, float size, Color color, const char* text);
float text_width(float size, const char* text);
void end_frame();

// GPU time of the last finished frame in ms (negative: not measurable).
float last_gpu_ms();
// Quads submitted so far this frame (the overlay's count), and
// the draw calls they went out in (a texture change ends a batch; 0 where
// there is no GPU).
int quads_this_frame();
int batches_this_frame();
// CPU time spent issuing this frame's draw calls, ms (0 where there is no GPU).
float batch_issue_ms_this_frame();

// ---- Textures and quads -----------------------------------------------------
// Pages from sprite sheets: data already in the
// GPU's layout, premultiplied alpha. The caller keeps `data` alive for as
// long as the texture exists (the 3DS uses it in place).

enum class TextureFormat : std::uint8_t { RGBA8 = 0, ETC1 = 1, ETC1A4 = 2 }; // = formats::PageFormat

struct Texture {
    std::uint32_t id = 0; // 0 = none
    bool valid() const { return id != 0; }
};

// Memory the GPU can read textures from in place (3DS: the linear heap),
// 128-byte aligned. Sheets are loaded straight into it. Null when full.
void* alloc_texture_memory(std::size_t size);
void free_texture_memory(void* p);

Texture create_texture(int width, int height, TextureFormat format, const void* data, std::size_t size);
void destroy_texture(Texture texture);

// Copies a texture into the GPU's own fast memory (3DS: VRAM) and draws it
// from there from now on. Call between begin_frame and the first draw. The
// data given to create_texture stays the caller's. False when it doesn't fit
// or the backend has no such memory.
bool move_texture_to_fast_memory(Texture texture);
std::size_t fast_memory_free();

// A textured quad. `corners`: logical px on the current screen, in the order
// top-left, top-right, bottom-left, bottom-right of the texture region (any
// rotation/scale). `uv`: u0, v0, u1, v1 over the texture, 0..1, v down from
// the top row. `tint`: straight alpha; multiplies the premultiplied texels.
void draw_quad(Texture texture, const float corners[8], const float uv[4], Color tint);
// A solid quad (same corner order); `color` premultiplied (sheet solid sprites).
void fill_quad(const float corners[8], Color premultiplied);
// A quad shaded from `top` (TL, TR) to `bottom` (BL, BR); premultiplied.
void fill_quad_gradient(const float corners[8], Color top, Color bottom);

// ---- Depth meshes (the gallery photos in 3D; the girls too) -------------------
// Points spread over a textured quad, each at (s, t) across it (0..1 from its
// top-left corner) and moved sideways by its own shift (px at the full 3D
// slider), joined by triangles: the picture bends with its depth instead of
// standing flat. core/depth_mesh.h builds them from a depth grid. The backend
// keeps what it built while nothing changes: a still picture costs one draw
// call an eye.
struct Mesh {
    std::uint32_t id = 0; // 0 = none
    bool valid() const { return id != 0; }
};
struct MeshPoint {
    float s, t;  // across the quad, 0..1 (t down)
    float shift; // px at the full slider (+ nearer)
};
// `indices`: three a triangle, into `points` (copied, as are the points).
Mesh create_mesh(const MeshPoint* points, int point_count, const std::uint16_t* indices, int index_count);
void destroy_mesh(Mesh mesh);
// A depth ceiling (a girl in 3D under the HUD, drawn over her): no point under
// a rect (logical px, where the point is before its shift) comes nearer than
// that rect's shift; beyond its edge the most a point may come grows 1 px per
// `reach` px, eased into her own depth (no crease where it lets go).
struct MeshCeiling {
    static constexpr int kMax = 16;
    float rect[kMax][5]; // x0, y0, x1, y1, shift
    int count;
    float reach;
};
inline float mesh_ceiling(const MeshCeiling* c, float x, float y, float shift) {
    if (!c || c->count <= 0) return shift;
    float cap = 1e9f;
    for (int k = 0; k < c->count && k < MeshCeiling::kMax; ++k) {
        const float* r = c->rect[k];
        const float dx = x < r[0] ? r[0] - x : x > r[2] ? x - r[2] : 0.0f;
        const float dy = y < r[1] ? r[1] - y : y > r[3] ? y - r[3] : 0.0f;
        const float d2 = dx * dx + dy * dy;
        const float most = r[4] + std::sqrt(d2) / c->reach;
        if (most < cap) cap = most;
    }
    // A soft minimum of her shift and the cap (0.3 px wide).
    const float soft = 0.3f;
    float h = 0.5f + 0.5f * (cap - shift) / soft;
    h = h < 0 ? 0 : h > 1 ? 1 : h;
    return cap + (shift - cap) * h - soft * h * (1 - h);
}
// As draw_quad, the points spread over `corners` / `uv`; each point's x moved
// by its shift times `scale` (the eye: + left, - right, times the slider),
// its shift first held under `ceiling` (nullptr: none).
void draw_mesh(Mesh mesh, Texture texture, const float corners[8], const float uv[4], float scale, Color tint,
               const MeshCeiling* ceiling = nullptr);
// A point's place (logical px) and uv (0..1, v down) on the quad, for the
// backends: at (s, t) across it, its x moved by `dx`.
inline void mesh_place(const float corners[8], const float uv[4], float s, float t, float dx, float* x, float* y, float* u,
                       float* v) {
    // Bilinear over TL, TR, BL, BR (the quad may be turned or scaled).
    const float w[4] = {(1 - s) * (1 - t), s * (1 - t), (1 - s) * t, s * t};
    *x = w[0] * corners[0] + w[1] * corners[2] + w[2] * corners[4] + w[3] * corners[6] + dx;
    *y = w[0] * corners[1] + w[1] * corners[3] + w[2] * corners[5] + w[3] * corners[7];
    *u = uv[0] + (uv[2] - uv[0]) * s;
    *v = uv[1] + (uv[3] - uv[1]) * t;
}

// ---- Off-screen pictures (the girls in 3D) ------------------------------------
// A picture the GPU draws into and then draws from as a texture: premultiplied
// RGBA, width x height px (powers of two, 8 .. 512). Drawn into once a frame
// (her pieces), drawn from twice (one depth mesh an eye).
struct Target {
    std::uint32_t id = 0; // 0 = none
    bool valid() const { return id != 0; }
};
Target create_target(int width, int height); // none when out of memory
void destroy_target(Target target);
Texture target_texture(Target target);
// Draws go into the target until end_target(): it is cleared to transparent,
// logical px (x0, y0) at its top-left corner, one px a pixel down and
// `xscale` across (2: 800px art kept whole, then drawn at half width, each
// screen pixel the average of two). Between begin_frame and end_frame; the
// screen being drawn (if any) goes on after.
void begin_target(Target target, float x0, float y0, float xscale = 1);
void end_target();

} // namespace nectar::gfx
