// 3DS graphics: citro3d, with citro2d for the debug overlay.
//
// Screens: two top-screen render targets exist from the start, 400 and 800
// wide, and switching mode just changes which one is linked to the screen
// (render targets are never deleted mid-run). Everything is drawn in logical
// coordinates (top 400x240, bottom 320x240); on the 800 target the projection
// spreads 400 logical columns across 800.
//
// Scene drawing (textures, quads, gradients) uses Nectar's own small renderer:
// one vertex shader (shaders/quad.v.pica), premultiplied blending (ONE,
// ONE_MINUS_SRC_ALPHA), quads batched until the texture changes, textures used
// in place from the sheet data in linear memory. citro2d keeps the debug text
// and rectangles; the two hand over cleanly in the middle of a frame.

#include "backend_3ds.h"

#include "nectar/platform/gfx.h"

#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>


#include "nectar_shaders_shbin.h"

namespace nectar::gfx {
namespace {

// ---- Targets and citro2d ------------------------------------------------------
C3D_RenderTarget* g_top_narrow = nullptr;
C3D_RenderTarget* g_top_wide = nullptr;
C3D_RenderTarget* g_top_right = nullptr; // the 3D slider's right eye (400; the narrow one is the left's)
C3D_RenderTarget* g_bottom = nullptr;
C2D_TextBuf g_text = nullptr;    // text drawn this frame
C2D_TextBuf g_measure = nullptr; // cleared on every measurement
bool g_wide_supported = false;
bool g_wide = false;
bool g_wide_pending = false;
bool g_has_3d = false;
bool g_stereo = false;           // the top screen linked for two eyes (the slider up)
float g_slider = 0;              // its position this frame (0..1)
bool g_waited = false;           // wait_frame() ran: begin_frame doesn't wait for vsync again
float g_line_feed = 30.0f;       // system font line height at scale 1

u32 transfer_flags(gfxScreen_t screen) {
    return GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
           GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
           GX_TRANSFER_OUT_FORMAT(gfxGetScreenFormat(screen)) |
           GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);
}

C3D_RenderTarget* make_target(int width) {
    // No depth buffer: nothing is depth tested, and the VRAM a depth buffer
    // would take goes to textures instead.
    return C3D_RenderTargetCreate(240, width, GPU_RB_RGBA8, static_cast<C3D_DEPTHTYPE>(-1));
}

void link_top(bool wide) {
    gfxSetWide(wide);
    C3D_RenderTargetSetOutput(wide ? g_top_wide : g_top_narrow, GFX_TOP, GFX_LEFT, transfer_flags(GFX_TOP));
    g_wide = wide;
}

// The 3D slider up: 400px to each eye (wide mode off; g_wide, the art's
// mode, stays); down: one picture again, wide if it was.
void link_stereo(bool on) {
    if (on) {
        gfxSetWide(false);
        gfxSet3D(true);
        C3D_RenderTargetSetOutput(g_top_narrow, GFX_TOP, GFX_LEFT, transfer_flags(GFX_TOP));
        C3D_RenderTargetSetOutput(g_top_right, GFX_TOP, GFX_RIGHT, transfer_flags(GFX_TOP));
    } else {
        C3D_RenderTargetSetOutput(nullptr, GFX_TOP, GFX_RIGHT, 0);
        gfxSet3D(false);
        link_top(g_wide);
    }
    g_stereo = on;
}

u32 to_c2d(Color c) { return C2D_Color32(c.r, c.g, c.b, c.a); }

// ---- Nectar's quad renderer ---------------------------------------------------
struct Vertex {
    float x, y;  // logical pixels
    float u, v;  // texture coordinate (v: GPU t, upwards)
    u8 r, g, b, a; // premultiplied
};
static_assert(sizeof(Vertex) == 20, "Vertex layout");

constexpr int kMaxQuads = 4096;      // per frame
constexpr int kMaxTextures = 256;

DVLB_s* g_dvlb = nullptr;
shaderProgram_s g_program;
int g_projection_loc = -1;
Vertex* g_vertices[2] = {};          // one per frame in flight
u16* g_indices = nullptr;            // 0,1,2, 1,3,2 per quad (TL, TR, BL, BR)
int g_frame = 0;
int g_quad_count = 0;                // this frame
int g_batches = 0;                   // this frame's draw calls (a texture change ends a batch)
u64 g_batch_ticks = 0;               // this frame's time issuing them (the overlay's "issue")
bool g_textured_env = false;         // the texture environment set for textured quads (else colour only)
bool g_env_set = false;              // ...set at all this frame
int g_batch_start = 0;               // first quad of the open batch
int g_batch_texture = -2;            // texture slot, -1: color only, -2: none yet
bool g_overflow_logged = false;

C3D_Tex g_textures[kMaxTextures];
bool g_texture_used[kMaxTextures] = {};
bool g_texture_vram[kMaxTextures] = {}; // data is our VRAM copy

// Debug text parsed once and reused while the same string is drawn (the
// overlay's lines change a few times a second; parsing them every frame would
// be a visible part of the frame on the original 3DS's CPU).
constexpr int kTextCacheEntries = 24;
constexpr int kTextCacheLength = 128;
struct CachedText {
    char str[kTextCacheLength];
    C2D_Text text;
    bool used;
};
C2D_TextBuf g_text_cache_buf = nullptr;
CachedText g_text_cache[kTextCacheEntries];
int g_text_cache_next = 0;

void clear_text_cache() {
    if (g_text_cache_buf) C2D_TextBufClear(g_text_cache_buf);
    for (CachedText& c : g_text_cache) c.used = false;
    g_text_cache_next = 0;
}

// The parsed text for `s`, from the cache or parsed into it; null when it
// can't be cached (too long, or it doesn't fit even in an empty buffer).
const C2D_Text* cached_text(const char* s) {
    const std::size_t len = std::strlen(s);
    if (len >= kTextCacheLength || !g_text_cache_buf) return nullptr;
    for (const CachedText& c : g_text_cache) {
        if (c.used && std::strcmp(c.str, s) == 0) return &c.text;
    }
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (g_text_cache_next == kTextCacheEntries) clear_text_cache();
        CachedText& c = g_text_cache[g_text_cache_next];
        const char* end = C2D_TextParse(&c.text, g_text_cache_buf, s);
        if (end && *end == 0) {
            C2D_TextOptimize(&c.text);
            std::memcpy(c.str, s, len + 1);
            c.used = true;
            ++g_text_cache_next;
            return &c.text;
        }
        clear_text_cache(); // the buffer filled up: start it over, once
    }
    return nullptr;
}

// Our own buffer and attribute objects (the shared ones belong to citro2d),
// and citro2d's state saved while Nectar's renderer has the GPU.
C3D_BufInfo g_buf;
C3D_AttrInfo g_attr;
C3D_BufInfo g_c2d_buf;
C3D_AttrInfo g_c2d_attr;
C3D_TexEnv g_c2d_env[6];

enum class Mode { C2D, Nectar };
Mode g_mode = Mode::C2D;
C3D_RenderTarget* g_current_target = nullptr;
bool g_current_top = true;
int g_drawing_target = -1; // the off-screen picture begin_target opened, or -1

Vertex* frame_vertices() { return g_vertices[g_frame & 1]; }

void flush_batch() {
    const int count = g_quad_count - g_batch_start;
    if (count <= 0) return;
    Vertex* first = frame_vertices() + g_batch_start * 4;
    // The vertices reach the GPU once, at end_frame: the GPU runs the
    // frame's commands after C3D_FrameEnd, so one cache flush of the whole
    // buffer covers every batch (a flush here, per batch, would be a GSP
    // service call each; the phone's screens change texture a few hundred
    // times a frame and would spend 20 ms in them on the Old 3DS's CPU).
    ++g_batches;
    const u64 t0 = svcGetSystemTick();
    // The frame's buffer was bound at begin_frame; the batch's quads are
    // drawn by their indices from its start (not a buffer info per batch,
    // rebound each time).
    (void)first;
    C3D_DrawElements(GPU_TRIANGLES, count * 6, C3D_UNSIGNED_SHORT, g_indices + g_batch_start * 6);
    g_batch_ticks += svcGetSystemTick() - t0;
    g_batch_start = g_quad_count;
}

void set_projection() {
    C3D_Mtx proj;
    Mtx_OrthoTilt(&proj, 0.0f, g_current_top ? 400.0f : 320.0f, 240.0f, 0.0f, 1.0f, -1.0f, true);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_projection_loc, &proj);
}

// Switches the GPU state to Nectar's renderer (after citro2d drew).
void use_nectar() {
    if (g_mode == Mode::Nectar) return;
    C2D_Flush();
    // citro2d's state, put back exactly in use_c2d().
    g_c2d_buf = *C3D_GetBufInfo();
    g_c2d_attr = *C3D_GetAttrInfo();
    for (int i = 0; i < 6; ++i) g_c2d_env[i] = *C3D_GetTexEnv(i);
    C3D_BindProgram(&g_program);
    AttrInfo_Init(&g_attr);
    AttrInfo_AddLoader(&g_attr, 0, GPU_FLOAT, 2);
    AttrInfo_AddLoader(&g_attr, 1, GPU_FLOAT, 2);
    AttrInfo_AddLoader(&g_attr, 2, GPU_UNSIGNED_BYTE, 4);
    C3D_SetAttrInfo(&g_attr);
    BufInfo_Init(&g_buf);
    BufInfo_Add(&g_buf, frame_vertices(), sizeof(Vertex), 3, 0x210);
    C3D_SetBufInfo(&g_buf);
    set_projection();
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
    for (int i = 1; i < 6; ++i) C3D_TexEnvInit(C3D_GetTexEnv(i)); // pass-through
    g_batch_texture = -2; // texture environment set by the next quad
    g_env_set = false;
    g_mode = Mode::Nectar;
}

// citro2d draws straight alpha and doesn't set blending itself in
// C2D_Prepare; after Nectar's premultiplied blending its text would draw as
// white boxes. citro3d can't read the blend state back, so it is set here.
void set_c2d_blend() {
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
                   GPU_ONE_MINUS_SRC_ALPHA);
}

// Hands the GPU back to citro2d (debug overlay drawing).
void restore_c2d() {
    flush_batch();
    C3D_SetBufInfo(&g_c2d_buf);
    C3D_SetAttrInfo(&g_c2d_attr);
    for (int i = 0; i < 6; ++i) C3D_SetTexEnv(i, &g_c2d_env[i]);
    C2D_Prepare();
    set_c2d_blend();
}

void use_c2d() {
    if (g_mode == Mode::C2D) return;
    restore_c2d();
    C2D_SceneTarget(g_current_target);
    if (g_current_top && g_wide) C2D_SceneSize(240, 400, true);
    g_mode = Mode::C2D;
}

// The texture (slot, -1: color only) the next draws use: the open batch
// ended and the texture bound when it changes.
void set_batch_texture(int texture) {
    if (texture != g_batch_texture) {
        flush_batch();
        // The texture environment only when the kind of quad changes
        // (textured or colour only): a texture change alone rebinds (the
        // phone's screens change texture ~120 times a frame).
        const bool textured = texture >= 0;
        if (!g_env_set || textured != g_textured_env) {
            C3D_TexEnv* env = C3D_GetTexEnv(0);
            C3D_TexEnvInit(env);
            if (textured) {
                C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
            } else {
                C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
                C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
            }
            g_env_set = true;
            g_textured_env = textured;
        }
        if (textured) C3D_TexBind(0, &g_textures[texture]);
        g_batch_texture = texture;
    }
}

// Starts (or continues) a batch for this texture slot (-1: color only).
bool begin_quad(int texture) {
    use_nectar();
    if (g_quad_count >= kMaxQuads) {
        if (!g_overflow_logged) {
            svcOutputDebugString("nectar: quad buffer full this frame", 35);
            g_overflow_logged = true;
        }
        return false;
    }
    set_batch_texture(texture);
    return true;
}

// Adds a quad: corners TL, TR, BL, BR; uv per corner; colors per corner.
void push_quad(const float corners[8], const float u[4], const float v[4], const Color colors[4]) {
    Vertex* q = frame_vertices() + g_quad_count * 4;
    for (int k = 0; k < 4; ++k) {
        q[k] = {corners[k * 2], corners[k * 2 + 1], u[k], v[k], colors[k].r, colors[k].g, colors[k].b, colors[k].a};
    }
    ++g_quad_count;
}

Color premultiply(Color c) {
    return {static_cast<u8>(c.r * c.a / 255), static_cast<u8>(c.g * c.a / 255), static_cast<u8>(c.b * c.a / 255), c.a};
}

} // namespace

bool top_wide() { return g_wide; }

bool set_top_wide(bool wide) {
    if (!g_wide_supported) wide = false;
    g_wide_pending = wide;
    // Before the first frame (the saved setting at start) it applies now, so
    // the first load picks the right sheets; later, at the next begin_frame.
    if (g_frame == 0 && g_wide_pending != g_wide) link_top(g_wide_pending);
    return wide;
}

void wait_frame() {
    C3D_FrameSync();
    g_waited = true;
}

namespace {
void free_doomed_targets(); // (the off-screen pictures, below)
} // namespace

void begin_frame() {
    free_doomed_targets(); // before C3D_FrameBegin: deleting inside a frame panics
    // Applied between frames: the link only affects the next frame's output.
    if (g_wide_pending != g_wide) {
        if (g_stereo) g_wide = g_wide_pending; // (the art's mode; the output stays two-eyed)
        else link_top(g_wide_pending);
    }
    // The 3D slider (a small dead zone at the bottom, as the system's).
    g_slider = g_has_3d ? osGet3DSliderState() : 0.0f;
    const bool stereo = g_slider > 0.02f;
    if (stereo != g_stereo) link_stereo(stereo);
    C2D_TextBufClear(g_text);
    C3D_FrameBegin(g_waited ? 0 : C3D_FRAME_SYNCDRAW);
    g_waited = false;
    ++g_frame;
    g_quad_count = 0;
    g_batch_start = 0;
    g_batches = 0;
    g_batch_ticks = 0;
    g_mode = Mode::C2D;
    C2D_Prepare();
    set_c2d_blend();
}

void begin_screen(Screen screen, Color clear) {
    flush_batch();
    g_drawing_target = -1; // (an off-screen picture left open ends here)
    g_current_top = screen == Screen::Top;
    g_current_target = screen == Screen::Bottom ? g_bottom : (g_wide && !g_stereo ? g_top_wide : g_top_narrow);
    if (g_mode == Mode::Nectar) {
        restore_c2d();
        g_mode = Mode::C2D;
    }
    C2D_TargetClear(g_current_target, to_c2d(clear));
    C2D_SceneBegin(g_current_target);
    if (g_current_top && g_wide && !g_stereo) {
        // Logical 400 across the 800 physical columns. Tilted scenes take the
        // framebuffer's own (sideways) order, height first, like
        // C2D_SceneTarget passes frameBuf.width = 240, frameBuf.height = 800.
        C2D_SceneSize(240, 400, true);
    }
}

float stereo() { return g_stereo ? g_slider : 0.0f; }

void begin_top_right(Color clear) {
    // The right eye's picture (the slider up): as begin_screen(Top), 400px.
    if (!g_stereo || !g_top_right) return;
    flush_batch();
    g_drawing_target = -1;
    g_current_top = true;
    g_current_target = g_top_right;
    if (g_mode == Mode::Nectar) {
        restore_c2d();
        g_mode = Mode::C2D;
    }
    C2D_TargetClear(g_current_target, to_c2d(clear));
    C2D_SceneBegin(g_current_target);
}

void fill_rect(float x, float y, float w, float h, Color color) {
    use_c2d();
    C2D_DrawRectSolid(x, y, 0.5f, w, h, to_c2d(color));
}

void outline_rect(float x, float y, float w, float h, float t, Color color) {
    use_c2d();
    u32 c = to_c2d(color);
    C2D_DrawRectSolid(x, y, 0.5f, w, t, c);
    C2D_DrawRectSolid(x, y + h - t, 0.5f, w, t, c);
    C2D_DrawRectSolid(x, y + t, 0.5f, t, h - 2 * t, c);
    C2D_DrawRectSolid(x + w - t, y + t, 0.5f, t, h - 2 * t, c);
}

void draw_text(float x, float y, float size, Color color, const char* text) {
    use_c2d();
    const float s = size / g_line_feed;
    if (const C2D_Text* cached = cached_text(text)) {
        C2D_DrawText(cached, C2D_WithColor, x, y, 0.5f, s, s, to_c2d(color));
        return;
    }
    C2D_Text t;
    C2D_TextParse(&t, g_text, text);
    C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor, x, y, 0.5f, s, s, to_c2d(color));
}

float text_width(float size, const char* text) {
    C2D_TextBufClear(g_measure);
    C2D_Text t;
    C2D_TextParse(&t, g_measure, text);
    float s = size / g_line_feed;
    float w = 0, h = 0;
    C2D_TextGetDimensions(&t, s, s, &w, &h);
    return w;
}

void end_frame() {
    flush_batch();
    if (g_quad_count > 0) GSPGPU_FlushDataCache(frame_vertices(), static_cast<u32>(g_quad_count) * 4 * sizeof(Vertex));
    C3D_FrameEnd(0);
    static bool first = true;
    if (first) {
        first = false;
        platform::log_startup_done();
    }
}

float last_gpu_ms() { return C3D_GetDrawingTime(); }
int quads_this_frame() { return g_quad_count; }
int batches_this_frame() { return g_batches; }
float batch_issue_ms_this_frame() { return static_cast<float>(g_batch_ticks / CPU_TICKS_PER_USEC) / 1000.0f; }

void* alloc_texture_memory(std::size_t size) {
    void* p = linearMemAlign(size, 0x80);
    // The file is read straight into this memory. Write back and drop any
    // cache lines the CPU still holds for it first: written back later, old
    // data would land on top of the texture as broken patches (only on the
    // console: the emulator has no cache).
    if (p) GSPGPU_FlushDataCache(p, static_cast<u32>(size));
    return p;
}
void free_texture_memory(void* p) {
    if (p) linearFree(p);
}

Texture create_texture(int width, int height, TextureFormat format, const void* data, std::size_t size) {
    int slot = 0;
    while (slot < kMaxTextures && g_texture_used[slot]) ++slot;
    if (slot == kMaxTextures) return {};
    C3D_Tex& t = g_textures[slot];
    std::memset(&t, 0, sizeof t);
    // The sheet's page, used where it is (linear memory, 128-byte aligned).
    t.data = const_cast<void*>(data);
    switch (format) {
        case TextureFormat::RGBA8: t.fmt = GPU_RGBA8; break;
        case TextureFormat::ETC1: t.fmt = GPU_ETC1; break;
        case TextureFormat::ETC1A4: t.fmt = GPU_ETC1A4; break;
    }
    t.size = size;
    t.width = static_cast<u16>(width);
    t.height = static_cast<u16>(height);
    t.param = GPU_TEXTURE_MAG_FILTER(GPU_LINEAR) | GPU_TEXTURE_MIN_FILTER(GPU_LINEAR) |
              GPU_TEXTURE_WRAP_S(GPU_CLAMP_TO_EDGE) | GPU_TEXTURE_WRAP_T(GPU_CLAMP_TO_EDGE) |
              GPU_TEXTURE_MODE(GPU_TEX_2D);
    // The real GPU needs this flag for ETC1, and only for ETC1 (the emulator
    // ignores it). Without it ETC1 textures draw white; set on ETC1A4, it
    // breaks ETC1A4 textures in 400px mode.
    if (format == TextureFormat::ETC1) t.param |= GPU_TEXTURE_ETC1_PARAM;
    t.border = 0;
    t.lodParam = 0;
    GSPGPU_FlushDataCache(data, static_cast<u32>(size)); // loaded by the CPU
    g_texture_used[slot] = true;
    return {static_cast<std::uint32_t>(slot + 1)};
}

void destroy_texture(Texture texture) {
    if (texture.id == 0 || texture.id > kMaxTextures) return;
    const int slot = static_cast<int>(texture.id - 1);
    if (g_texture_vram[slot]) vramFree(g_textures[slot].data);
    g_texture_vram[slot] = false;
    g_texture_used[slot] = false;
}

bool move_texture_to_fast_memory(Texture texture) {
    if (texture.id == 0 || texture.id > kMaxTextures || !g_texture_used[texture.id - 1]) return false;
    const int slot = static_cast<int>(texture.id - 1);
    if (g_texture_vram[slot]) return true;
    C3D_Tex& t = g_textures[slot];
    void* vram = vramAlloc(t.size);
    if (!vram) return false;
    // A GPU copy, queued ahead of this frame's drawing. The source was
    // flushed from the CPU cache at creation.
    C3D_SyncTextureCopy(static_cast<u32*>(t.data), 0, static_cast<u32*>(vram), 0, t.size, 8);
    t.data = vram;
    g_texture_vram[slot] = true;
    return true;
}

std::size_t fast_memory_free() { return vramSpaceFree(); }

void draw_quad(Texture texture, const float corners[8], const float uv[4], Color tint) {
    if (texture.id == 0 || texture.id > kMaxTextures || !g_texture_used[texture.id - 1]) return;
    if (!begin_quad(static_cast<int>(texture.id - 1))) return;
    // uv: v down from the top row; the GPU's t runs upward.
    const float u[4] = {uv[0], uv[2], uv[0], uv[2]};
    const float v[4] = {1 - uv[1], 1 - uv[1], 1 - uv[3], 1 - uv[3]};
    const Color c = premultiply(tint);
    const Color colors[4] = {c, c, c, c};
    push_quad(corners, u, v, colors);
}

void fill_quad(const float corners[8], Color premultiplied) {
    fill_quad_gradient(corners, premultiplied, premultiplied);
}

void fill_quad_gradient(const float corners[8], Color top, Color bottom) {
    if (!begin_quad(-1)) return;
    const float zero[4] = {0, 0, 0, 0};
    const Color colors[4] = {top, top, bottom, bottom};
    push_quad(corners, zero, zero, colors);
}

// ---- Depth meshes ---------------------------------------------------------------
// Each mesh's points (one vertex each, shared by the triangles around it) in
// linear memory, one set an eye, rebuilt only when what it's drawn with
// changes (the slider, the place, the fade); the triangles' indices built
// once. The GPU has finished the last frame when the next begins
// (C3D_FrameBegin waits for it), so a set is rewritten while nothing reads it.
namespace {
constexpr int kMaxMeshes = 4;
struct MeshKey {
    float corners[8], uv[4], scale;
    Color tint;
    std::uint32_t texture;
    MeshCeiling ceiling; // (count 0: none)
    bool operator==(const MeshKey& o) const { return std::memcmp(this, &o, sizeof *this) == 0; }
};
struct MeshSlot {
    bool used = false;
    int count = 0, index_count = 0;
    MeshPoint* points = nullptr; // count (heap)
    u16* indices = nullptr;      // index_count (linear)
    Vertex* eyes[2] = {};        // count an eye (linear)
    MeshKey key[2];
    bool built[2] = {};
};
MeshSlot g_meshes[kMaxMeshes];

void free_mesh(MeshSlot& m) {
    std::free(m.points);
    if (m.indices) linearFree(m.indices);
    for (Vertex*& p : m.eyes) {
        if (p) linearFree(p);
        p = nullptr;
    }
    m = MeshSlot{};
}
} // namespace

Mesh create_mesh(const MeshPoint* points, int point_count, const std::uint16_t* indices, int index_count) {
    if (!points || !indices || point_count <= 0 || point_count > 65535 || index_count <= 0 || index_count % 3) return {};
    for (int k = 0; k < index_count; ++k) {
        if (indices[k] >= point_count) return {}; // (a bad mesh: nothing drawn rather than stray triangles)
    }
    int slot = 0;
    while (slot < kMaxMeshes && g_meshes[slot].used) ++slot;
    if (slot == kMaxMeshes) return {};
    MeshSlot& m = g_meshes[slot];
    m.used = true;
    m.count = point_count;
    m.index_count = index_count;
    m.points = static_cast<MeshPoint*>(std::malloc(sizeof(MeshPoint) * point_count));
    m.indices = static_cast<u16*>(linearAlloc(sizeof(u16) * index_count));
    for (Vertex*& p : m.eyes) p = static_cast<Vertex*>(linearAlloc(sizeof(Vertex) * point_count));
    if (!m.points || !m.indices || !m.eyes[0] || !m.eyes[1]) {
        free_mesh(m);
        return {};
    }
    std::memcpy(m.points, points, sizeof(MeshPoint) * point_count);
    std::memcpy(m.indices, indices, sizeof(u16) * index_count);
    GSPGPU_FlushDataCache(m.indices, sizeof(u16) * index_count);
    return {static_cast<std::uint32_t>(slot + 1)};
}

void destroy_mesh(Mesh mesh) {
    if (mesh.id == 0 || mesh.id > kMaxMeshes) return;
    free_mesh(g_meshes[mesh.id - 1]);
}

void draw_mesh(Mesh mesh, Texture texture, const float corners[8], const float uv[4], float scale, Color tint,
               const MeshCeiling* ceiling) {
    if (mesh.id == 0 || mesh.id > kMaxMeshes || !g_meshes[mesh.id - 1].used) return;
    if (texture.id == 0 || texture.id > kMaxTextures || !g_texture_used[texture.id - 1]) return;
    MeshSlot& m = g_meshes[mesh.id - 1];
    use_nectar();
    flush_batch();
    set_batch_texture(static_cast<int>(texture.id - 1));
    // One set an eye (the left draws with a positive scale).
    const int e = scale >= 0 ? 0 : 1;
    MeshKey key;
    std::memset(&key, 0, sizeof key); // (compared bytewise)
    std::memcpy(key.corners, corners, sizeof key.corners);
    std::memcpy(key.uv, uv, sizeof key.uv);
    key.scale = scale;
    key.tint = tint;
    key.texture = texture.id;
    if (ceiling && ceiling->count > 0) {
        key.ceiling.count = ceiling->count < MeshCeiling::kMax ? ceiling->count : MeshCeiling::kMax;
        key.ceiling.reach = ceiling->reach;
        std::memcpy(key.ceiling.rect, ceiling->rect, sizeof(float) * 5 * key.ceiling.count);
    }
    const MeshCeiling* cap = key.ceiling.count ? &key.ceiling : nullptr;
    Vertex* pts = m.eyes[e];
    if (!m.built[e] || !(m.key[e] == key)) {
        const Color c = premultiply(tint);
        for (int i = 0; i < m.count; ++i) {
            const MeshPoint& g = m.points[i];
            float x, y, u, v;
            mesh_place(corners, uv, g.s, g.t, 0, &x, &y, &u, &v);
            x += mesh_ceiling(cap, x, y, g.shift) * scale;
            pts[i] = {x, y, u, 1 - v, c.r, c.g, c.b, c.a}; // (v: the GPU's t runs upward)
        }
        GSPGPU_FlushDataCache(pts, sizeof(Vertex) * m.count);
        m.key[e] = key;
        m.built[e] = true;
    }
    // Its own buffer for this draw, then the frame's again.
    C3D_BufInfo b;
    BufInfo_Init(&b);
    BufInfo_Add(&b, pts, sizeof(Vertex), 3, 0x210);
    C3D_SetBufInfo(&b);
    ++g_batches;
    C3D_DrawElements(GPU_TRIANGLES, m.index_count, C3D_UNSIGNED_SHORT, m.indices);
    C3D_SetBufInfo(&g_buf);
}

// ---- Off-screen pictures -------------------------------------------------------
// A texture in VRAM (linear memory when VRAM is full) with a render target on
// it, in one of the texture slots, so quads and meshes draw from it as from
// any texture. Drawing into it switches the GPU's target and projection; the
// screen's come back at end_target (no clear: what was drawn there stays).
namespace {
constexpr int kMaxTargets = 4;
struct TargetSlot {
    bool used = false;
    bool doomed = false; // destroyed: freed at the next begin_frame
    int texture = -1;    // its texture slot
    C3D_RenderTarget* target = nullptr;
};
TargetSlot g_targets[kMaxTargets];

// citro3d panics (svcBreak) on C3D_RenderTargetDelete inside a frame, and this
// frame's commands may still read its texture: destroy_target only marks it,
// and the next begin_frame frees it before C3D_FrameBegin.
void free_doomed_targets() {
    for (TargetSlot& t : g_targets) {
        if (!t.used || !t.doomed) continue;
        C3D_RenderTargetDelete(t.target); // (outside a frame: it waits for the GPU)
        C3D_TexDelete(&g_textures[t.texture]);
        g_texture_used[t.texture] = false;
        t = TargetSlot{};
    }
}
} // namespace

Target create_target(int width, int height) {
    auto pow2 = [](int v) { return v >= 8 && v <= 512 && (v & (v - 1)) == 0; };
    if (!pow2(width) || !pow2(height)) return {};
    int slot = 0;
    while (slot < kMaxTargets && g_targets[slot].used) ++slot;
    int tex = 0;
    while (tex < kMaxTextures && g_texture_used[tex]) ++tex;
    if (slot == kMaxTargets || tex == kMaxTextures) return {};
    C3D_Tex& t = g_textures[tex];
    std::memset(&t, 0, sizeof t);
    if (!C3D_TexInitVRAM(&t, static_cast<u16>(width), static_cast<u16>(height), GPU_RGBA8) &&
        !C3D_TexInit(&t, static_cast<u16>(width), static_cast<u16>(height), GPU_RGBA8)) {
        return {};
    }
    C3D_TexSetFilter(&t, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&t, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_RenderTarget* rt = C3D_RenderTargetCreateFromTex(&t, GPU_TEXFACE_2D, 0, static_cast<C3D_DEPTHTYPE>(-1));
    if (!rt) {
        C3D_TexDelete(&t);
        return {};
    }
    g_texture_used[tex] = true;
    g_texture_vram[tex] = false; // (its memory is C3D_TexDelete's to free)
    g_targets[slot] = {true, false, tex, rt};
    return {static_cast<std::uint32_t>(slot + 1)};
}

void destroy_target(Target target) {
    if (target.id == 0 || target.id > kMaxTargets || !g_targets[target.id - 1].used) return;
    TargetSlot& t = g_targets[target.id - 1];
    if (g_drawing_target == static_cast<int>(target.id - 1)) end_target();
    t.doomed = true; // (freed at the next begin_frame: see free_doomed_targets)
}

Texture target_texture(Target target) {
    if (target.id == 0 || target.id > kMaxTargets || !g_targets[target.id - 1].used || g_targets[target.id - 1].doomed) return {};
    return {static_cast<std::uint32_t>(g_targets[target.id - 1].texture + 1)};
}

void begin_target(Target target, float x0, float y0, float xscale) {
    if (target.id == 0 || target.id > kMaxTargets || !g_targets[target.id - 1].used || g_targets[target.id - 1].doomed) return;
    if (g_drawing_target >= 0) end_target();
    TargetSlot& t = g_targets[target.id - 1];
    use_nectar();
    flush_batch();
    C3D_RenderTargetClear(t.target, C3D_CLEAR_ALL, 0, 0);
    C3D_FrameDrawOn(t.target);
    const C3D_Tex& tex = g_textures[t.texture];
    C3D_Mtx proj;
    Mtx_Ortho(&proj, x0, x0 + static_cast<float>(tex.width) / xscale, y0 + static_cast<float>(tex.height), y0, 1.0f, -1.0f, true);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_projection_loc, &proj);
    g_drawing_target = static_cast<int>(target.id - 1);
}

void end_target() {
    if (g_drawing_target < 0) return;
    flush_batch();
    g_drawing_target = -1;
    if (g_current_target) {
        C3D_FrameDrawOn(g_current_target);
        set_projection();
    }
}

} // namespace nectar::gfx

namespace nectar::gfx3ds {

bool init(bool wide_supported, bool has_3d) {
    using namespace nectar::gfx;
    gfxInitDefault();
    gfxSet3D(false); // wide mode and stereo 3D exclude each other
    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) return false;
    if (!C2D_Init(C2D_DEFAULT_MAX_OBJECTS)) return false;
    C2D_Prepare();

    g_wide_supported = wide_supported;
    g_top_narrow = make_target(400);
    g_top_wide = wide_supported ? make_target(800) : nullptr;
    g_bottom = make_target(320);
    // The right eye's (the 3D slider): only on a console with the 3D screen.
    g_has_3d = has_3d;
    g_top_right = has_3d ? make_target(400) : nullptr;
    if (!g_top_narrow || !g_bottom || (wide_supported && !g_top_wide) || (has_3d && !g_top_right)) return false;
    C3D_RenderTargetSetOutput(g_bottom, GFX_BOTTOM, GFX_LEFT, transfer_flags(GFX_BOTTOM));

    link_top(wide_supported);
    g_wide_pending = g_wide;

    g_text = C2D_TextBufNew(4096);
    g_measure = C2D_TextBufNew(256);
    g_text_cache_buf = C2D_TextBufNew(4096);
    clear_text_cache();
    g_line_feed = C2D_FontGetInfo(nullptr)->lineFeed;

    // Nectar's renderer.
    g_dvlb = DVLB_ParseFile(reinterpret_cast<u32*>(const_cast<u8*>(nectar_shaders_shbin)), nectar_shaders_shbin_size);
    if (!g_dvlb) return false;
    shaderProgramInit(&g_program);
    shaderProgramSetVsh(&g_program, &g_dvlb->DVLE[0]);
    g_projection_loc = shaderInstanceGetUniformLocation(g_program.vertexShader, "projection");
    for (Vertex*& v : g_vertices) {
        v = static_cast<Vertex*>(linearAlloc(sizeof(Vertex) * 4 * kMaxQuads));
        if (!v) return false;
    }
    g_indices = static_cast<u16*>(linearAlloc(sizeof(u16) * 6 * kMaxQuads));
    if (!g_indices) return false;
    for (int q = 0; q < kMaxQuads; ++q) {
        const u16 b = static_cast<u16>(q * 4);
        u16* i = g_indices + q * 6;
        i[0] = b;
        i[1] = static_cast<u16>(b + 1);
        i[2] = static_cast<u16>(b + 2);
        i[3] = static_cast<u16>(b + 1);
        i[4] = static_cast<u16>(b + 3);
        i[5] = static_cast<u16>(b + 2);
    }
    GSPGPU_FlushDataCache(g_indices, sizeof(u16) * 6 * kMaxQuads);
    return g_text && g_measure && g_text_cache_buf;
}

void shutdown() {
    using namespace nectar::gfx;
    if (g_text) C2D_TextBufDelete(g_text);
    if (g_measure) C2D_TextBufDelete(g_measure);
    if (g_text_cache_buf) C2D_TextBufDelete(g_text_cache_buf);
    for (Vertex* v : g_vertices) {
        if (v) linearFree(v);
    }
    if (g_indices) linearFree(g_indices);
    if (g_dvlb) {
        shaderProgramFree(&g_program);
        DVLB_Free(g_dvlb);
    }
    C2D_Fini();
    C3D_Fini();
    gfxExit();
}

} // namespace nectar::gfx3ds
