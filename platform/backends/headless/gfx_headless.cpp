// Headless graphics: draws nothing. Text is measured with a fixed advance so
// layout code gives the same results in tests every time.

#include "headless.h"

#include "nectar/platform/gfx.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace nectar::gfx {
namespace {
bool g_wide = true;
int g_quads = 0;
}

bool top_wide() { return g_wide; }
bool set_top_wide(bool wide) {
    g_wide = wide;
    return g_wide;
}

void wait_frame() {}
void begin_frame() { g_quads = 0; }
void begin_screen(Screen, Color) {}
float stereo() { return 0; }
void begin_top_right(Color) {}
void fill_rect(float, float, float, float, Color) {}
void outline_rect(float, float, float, float, float, Color) {}
void draw_text(float, float, float, Color, const char*) {}
float text_width(float size, const char* text) {
    return 0.5f * size * static_cast<float>(std::strlen(text));
}
void end_frame() { platform::headless::frame_done(); }
float last_gpu_ms() { return -1.0f; }
int quads_this_frame() { return g_quads; }
int batches_this_frame() { return 0; }
float batch_issue_ms_this_frame() { return 0; }

namespace {
std::uint32_t g_next_texture = 1;
}
Texture create_texture(int, int, TextureFormat, const void*, std::size_t) { return {g_next_texture++}; }
void destroy_texture(Texture) {}
bool move_texture_to_fast_memory(Texture) { return false; }
std::size_t fast_memory_free() { return 0; }
void draw_quad(Texture, const float*, const float*, Color) { ++g_quads; }
void fill_quad(const float*, Color) { ++g_quads; }
void fill_quad_gradient(const float*, Color, Color) { ++g_quads; }
// Depth meshes: counted as their triangles (the tests check what's drawn).
namespace {
std::uint32_t g_next_mesh = 1;
int g_mesh_triangles[64] = {};
std::uint32_t g_next_target = 1;
}
Mesh create_mesh(const MeshPoint* points, int point_count, const std::uint16_t* indices, int index_count) {
    if (!points || !indices || point_count <= 0 || index_count <= 0 || index_count % 3) return {};
    const std::uint32_t id = g_next_mesh++;
    g_mesh_triangles[id % 64] = index_count / 3;
    return {id};
}
void destroy_mesh(Mesh) {}
void draw_mesh(Mesh mesh, Texture, const float*, const float*, float, Color, const MeshCeiling*) {
    if (mesh.valid()) g_quads += g_mesh_triangles[mesh.id % 64];
}
// Off-screen pictures: a texture id each, nothing drawn.
Target create_target(int width, int height) {
    if (width < 8 || height < 8 || width > 512 || height > 512) return {};
    return {g_next_target++};
}
void destroy_target(Target) {}
Texture target_texture(Target target) { return target.valid() ? Texture{0x10000 + target.id} : Texture{}; }
void begin_target(Target, float, float, float) {}
void end_target() {}

// PC: aligned heap memory (the original pointer is kept just before the block).
void* alloc_texture_memory(std::size_t size) {
    void* raw = std::malloc(size + 128 + sizeof(void*));
    if (!raw) return nullptr;
    std::uintptr_t p = (reinterpret_cast<std::uintptr_t>(raw) + sizeof(void*) + 127) & ~static_cast<std::uintptr_t>(127);
    reinterpret_cast<void**>(p)[-1] = raw;
    return reinterpret_cast<void*>(p);
}
void free_texture_memory(void* p) {
    if (p) std::free(static_cast<void**>(p)[-1]);
}


} // namespace nectar::gfx
