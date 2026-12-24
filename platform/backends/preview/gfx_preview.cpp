// Preview graphics: gfx.h rasterized in software, for PNG previews on the PC.
// Textures are decoded back from the GPU layout (so ETC1/ETC1A4 show their
// real loss), sampled bilinearly and blended premultiplied, like the 3DS.

#include "../headless/headless.h"

#include "nectar/platform/gfx.h"
#include "nectar/platform/preview.h"

#include "rg_etc1.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

namespace nectar::gfx {
namespace {

struct Surface {
    int width = 0, height = 0;
    std::vector<float> rgb; // premultiplied; over opaque (a screen: alpha always 1) or with
    std::vector<float> a;   // its own alpha (an off-screen picture)
    bool alpha = false;
    std::vector<std::uint8_t> out;
};

Surface g_top, g_bottom;
Surface* g_current = nullptr;
bool g_wide = true;
float g_xscale = 1; // logical -> physical columns on the current screen
float g_saved_xscale = 1;
float g_origin_x = 0, g_origin_y = 0; // an off-screen picture's top-left (logical px)

struct TextureData {
    int w = 0, h = 0;
    std::vector<std::uint8_t> rgba; // premultiplied, top row first
};
std::map<std::uint32_t, TextureData> g_textures;
std::uint32_t g_next_texture = 1;

int morton8(int x, int y) {
    return (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3;
}

void decode(int w, int h, TextureFormat f, const std::uint8_t* src, std::vector<std::uint8_t>* out) {
    out->assign(static_cast<std::size_t>(w) * h * 4, 0);
    if (f == TextureFormat::RGBA8) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                std::size_t i = (static_cast<std::size_t>(y / 8) * (w / 8) + x / 8) * 64 + morton8(x % 8, y % 8);
                const std::uint8_t* s = src + i * 4;
                std::uint8_t* d = out->data() + (static_cast<std::size_t>(y) * w + x) * 4;
                d[0] = s[3];
                d[1] = s[2];
                d[2] = s[1];
                d[3] = s[0];
            }
        }
        return;
    }
    const bool alpha = f == TextureFormat::ETC1A4;
    const std::uint8_t* p = src;
    static const int kOrder[4][2] = {{0, 0}, {4, 0}, {0, 4}, {4, 4}};
    for (int ty = 0; ty < h; ty += 8) {
        for (int tx = 0; tx < w; tx += 8) {
            for (const auto& o : kOrder) {
                std::uint64_t abits = 0;
                if (alpha) {
                    for (int i = 0; i < 8; ++i) abits |= static_cast<std::uint64_t>(p[i]) << (8 * i);
                    p += 8;
                }
                std::uint8_t block[8];
                for (int i = 0; i < 8; ++i) block[i] = p[7 - i];
                p += 8;
                unsigned int px[16];
                rg_etc1::unpack_etc1_block(block, px);
                for (int y = 0; y < 4; ++y) {
                    for (int x = 0; x < 4; ++x) {
                        std::uint8_t* d = out->data() + (static_cast<std::size_t>(ty + o[1] + y) * w + tx + o[0] + x) * 4;
                        const unsigned int c = px[y * 4 + x];
                        d[0] = static_cast<std::uint8_t>(c);
                        d[1] = static_cast<std::uint8_t>(c >> 8);
                        d[2] = static_cast<std::uint8_t>(c >> 16);
                        d[3] = alpha ? static_cast<std::uint8_t>(((abits >> (4 * (x * 4 + y))) & 15) * 17) : 255;
                    }
                }
            }
        }
    }
}

// Premultiplied "over" at one physical pixel.
void blend(int x, int y, float r, float g, float b, float a) {
    float* d = g_current->rgb.data() + (static_cast<std::size_t>(y) * g_current->width + x) * 3;
    d[0] = r + d[0] * (1 - a);
    d[1] = g + d[1] * (1 - a);
    d[2] = b + d[2] * (1 - a);
    if (g_current->alpha) {
        float& da = g_current->a[static_cast<std::size_t>(y) * g_current->width + x];
        da = a + da * (1 - a);
    }
}

// Bilinear sample, clamped to the edge; premultiplied result in 0..1.
void sample(const TextureData& t, float u, float v, float out[4]) {
    float fx = u * t.w - 0.5f, fy = v * t.h - 0.5f;
    int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
    float ax = fx - x0, ay = fy - y0;
    auto px = [&](int x, int y) {
        x = std::clamp(x, 0, t.w - 1);
        y = std::clamp(y, 0, t.h - 1);
        return t.rgba.data() + (static_cast<std::size_t>(y) * t.w + x) * 4;
    };
    const std::uint8_t *a = px(x0, y0), *b = px(x0 + 1, y0), *c = px(x0, y0 + 1), *d = px(x0 + 1, y0 + 1);
    for (int k = 0; k < 4; ++k) {
        float top = a[k] + (b[k] - a[k]) * ax, bottom = c[k] + (d[k] - c[k]) * ax;
        out[k] = (top + (bottom - top) * ay) / 255.0f;
    }
}

// Fills a triangle of the quad; `shade` gets the barycentric weights of the
// quad's TL, TR, BL, BR corners.
template <typename Shade>
void triangle(const float* p0, const float* p1, const float* p2, int i0, int i1, int i2, Shade shade) {
    const float area = (p1[0] - p0[0]) * (p2[1] - p0[1]) - (p2[0] - p0[0]) * (p1[1] - p0[1]);
    if (std::fabs(area) < 1e-6f) return;
    const int minx = std::max(0, static_cast<int>(std::floor(std::min({p0[0], p1[0], p2[0]}))));
    const int maxx = std::min(g_current->width - 1, static_cast<int>(std::ceil(std::max({p0[0], p1[0], p2[0]}))));
    const int miny = std::max(0, static_cast<int>(std::floor(std::min({p0[1], p1[1], p2[1]}))));
    const int maxy = std::min(g_current->height - 1, static_cast<int>(std::ceil(std::max({p0[1], p1[1], p2[1]}))));
    for (int y = miny; y <= maxy; ++y) {
        for (int x = minx; x <= maxx; ++x) {
            const float cx = x + 0.5f, cy = y + 0.5f;
            float w0 = ((p1[0] - cx) * (p2[1] - cy) - (p2[0] - cx) * (p1[1] - cy)) / area;
            float w1 = ((p2[0] - cx) * (p0[1] - cy) - (p0[0] - cx) * (p2[1] - cy)) / area;
            float w2 = 1 - w0 - w1;
            // Half-open edges so shared quad edges aren't drawn twice.
            if (w0 < 0 || w1 < 0 || w2 < 0 || (w0 == 0 && w1 == 0)) continue;
            float w[4] = {0, 0, 0, 0};
            w[i0] = w0;
            w[i1] = w1;
            w[i2] = w2;
            shade(x, y, w);
        }
    }
}

template <typename Shade>
void quad(const float corners[8], Shade shade) {
    float p[4][2];
    for (int i = 0; i < 4; ++i) {
        p[i][0] = (corners[i * 2] - g_origin_x) * g_xscale;
        p[i][1] = corners[i * 2 + 1] - g_origin_y;
    }
    triangle(p[0], p[1], p[2], 0, 1, 2, shade); // TL, TR, BL
    triangle(p[1], p[3], p[2], 1, 3, 2, shade); // TR, BR, BL
}

void resize(Surface* s, int w, int h) {
    s->width = w;
    s->height = h;
    s->rgb.assign(static_cast<std::size_t>(w) * h * 3, 0);
    if (s->alpha) s->a.assign(static_cast<std::size_t>(w) * h, 0);
}

} // namespace

int g_quads = 0;  // this frame's (the overlay's count)

bool top_wide() { return g_wide; }
bool set_top_wide(bool wide) {
    g_wide = wide;
    return g_wide;
}

void wait_frame() {}
void begin_frame() { g_quads = 0; }
int quads_this_frame() { return g_quads; }
int batches_this_frame() { return 0; }
float batch_issue_ms_this_frame() { return 0; }

float stereo() { return 0; }
void begin_top_right(Color) {}

void begin_screen(Screen screen, Color clear) {
    g_current = screen == Screen::Top ? &g_top : &g_bottom;
    if (screen == Screen::Top) resize(g_current, g_wide ? 800 : 400, 240);
    else resize(g_current, 320, 240);
    g_xscale = screen == Screen::Top && g_wide ? 2.0f : 1.0f;
    for (std::size_t i = 0; i < g_current->rgb.size(); i += 3) {
        g_current->rgb[i] = clear.r / 255.0f;
        g_current->rgb[i + 1] = clear.g / 255.0f;
        g_current->rgb[i + 2] = clear.b / 255.0f;
    }
}

void fill_rect(float x, float y, float w, float h, Color c) {
    const float corners[8] = {x, y, x + w, y, x, y + h, x + w, y + h};
    const float a = c.a / 255.0f;
    fill_quad(corners, {static_cast<std::uint8_t>(c.r * a), static_cast<std::uint8_t>(c.g * a),
                        static_cast<std::uint8_t>(c.b * a), c.a});
}

void outline_rect(float x, float y, float w, float h, float t, Color c) {
    fill_rect(x, y, w, t, c);
    fill_rect(x, y + h - t, w, t, c);
    fill_rect(x, y + t, t, h - 2 * t, c);
    fill_rect(x + w - t, y + t, t, h - 2 * t, c);
}

void draw_text(float, float, float, Color, const char*) {} // no font in the preview
float text_width(float size, const char* text) { return 0.5f * size * static_cast<float>(std::strlen(text)); }

void end_frame() {
    for (Surface* s : {&g_top, &g_bottom}) {
        s->out.resize(static_cast<std::size_t>(s->width) * s->height * 4);
        for (std::size_t i = 0, n = static_cast<std::size_t>(s->width) * s->height; i < n; ++i) {
            for (int k = 0; k < 3; ++k) {
                s->out[i * 4 + k] = static_cast<std::uint8_t>(std::lround(std::clamp(s->rgb[i * 3 + k], 0.0f, 1.0f) * 255));
            }
            s->out[i * 4 + 3] = 255;
        }
    }
    platform::headless::frame_done();
}

float last_gpu_ms() { return -1.0f; }

Texture create_texture(int w, int h, TextureFormat f, const void* data, std::size_t) {
    TextureData t;
    t.w = w;
    t.h = h;
    decode(w, h, f, static_cast<const std::uint8_t*>(data), &t.rgba);
    std::uint32_t id = g_next_texture++;
    g_textures[id] = std::move(t);
    return {id};
}

void destroy_texture(Texture t) { g_textures.erase(t.id); }
bool move_texture_to_fast_memory(Texture) { return false; }
std::size_t fast_memory_free() { return 0; }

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


void draw_quad(Texture texture, const float corners[8], const float uv[4], Color tint) {
    ++g_quads;
    auto it = g_textures.find(texture.id);
    if (it == g_textures.end() || !g_current) return;
    const TextureData& t = it->second;
    const float ta = tint.a / 255.0f;
    const float tr = tint.r / 255.0f * ta, tg = tint.g / 255.0f * ta, tb = tint.b / 255.0f * ta;
    // Corner uvs: TL (u0,v0), TR (u1,v0), BL (u0,v1), BR (u1,v1).
    const float cu[4] = {uv[0], uv[2], uv[0], uv[2]}, cv[4] = {uv[1], uv[1], uv[3], uv[3]};
    quad(corners, [&](int x, int y, const float* w) {
        float u = 0, v = 0;
        for (int k = 0; k < 4; ++k) {
            u += w[k] * cu[k];
            v += w[k] * cv[k];
        }
        float s[4];
        sample(t, u, v, s);
        blend(x, y, s[0] * tr, s[1] * tg, s[2] * tb, s[3] * ta);
    });
}

void fill_quad(const float corners[8], Color c) {
    ++g_quads;
    if (!g_current) return;
    const float r = c.r / 255.0f, g = c.g / 255.0f, b = c.b / 255.0f, a = c.a / 255.0f;
    quad(corners, [&](int x, int y, const float*) { blend(x, y, r, g, b, a); });
}

void fill_quad_gradient(const float corners[8], Color top, Color bottom) {
    ++g_quads;
    if (!g_current) return;
    const Color cs[4] = {top, top, bottom, bottom}; // TL, TR, BL, BR
    quad(corners, [&](int x, int y, const float* w) {
        float c[4] = {0, 0, 0, 0};
        for (int k = 0; k < 4; ++k) {
            c[0] += w[k] * cs[k].r;
            c[1] += w[k] * cs[k].g;
            c[2] += w[k] * cs[k].b;
            c[3] += w[k] * cs[k].a;
        }
        blend(x, y, c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f, c[3] / 255.0f);
    });
}

// ---- Depth meshes: each triangle rasterized with its own uv ----
namespace {
struct MeshData {
    std::vector<MeshPoint> points;
    std::vector<std::uint16_t> indices;
};
std::map<std::uint32_t, MeshData> g_meshes;
std::uint32_t g_next_mesh = 1;
} // namespace

Mesh create_mesh(const MeshPoint* points, int point_count, const std::uint16_t* indices, int index_count) {
    if (!points || !indices || point_count <= 0 || point_count > 65535 || index_count <= 0 || index_count % 3) return {};
    for (int k = 0; k < index_count; ++k) {
        if (indices[k] >= point_count) return {};
    }
    MeshData m;
    m.points.assign(points, points + point_count);
    m.indices.assign(indices, indices + index_count);
    const std::uint32_t id = g_next_mesh++;
    g_meshes[id] = std::move(m);
    return {id};
}

void destroy_mesh(Mesh mesh) { g_meshes.erase(mesh.id); }

void draw_mesh(Mesh mesh, Texture texture, const float corners[8], const float uv[4], float scale, Color tint,
               const MeshCeiling* ceiling) {
    auto it = g_meshes.find(mesh.id);
    auto tex = g_textures.find(texture.id);
    if (it == g_meshes.end() || tex == g_textures.end() || !g_current) return;
    const MeshData& m = it->second;
    const TextureData& t = tex->second;
    const float ta = tint.a / 255.0f;
    const float tr = tint.r / 255.0f * ta, tg = tint.g / 255.0f * ta, tb = tint.b / 255.0f * ta;
    ++g_quads;
    for (std::size_t k = 0; k + 2 < m.indices.size(); k += 3) {
        float p[3][2], u[3], v[3];
        for (int j = 0; j < 3; ++j) {
            const MeshPoint& g = m.points[m.indices[k + j]];
            float x, y;
            mesh_place(corners, uv, g.s, g.t, 0, &x, &y, &u[j], &v[j]);
            x += mesh_ceiling(ceiling, x, y, g.shift) * scale;
            p[j][0] = (x - g_origin_x) * g_xscale;
            p[j][1] = y - g_origin_y;
        }
        triangle(p[0], p[1], p[2], 0, 1, 2, [&](int x, int y, const float* w) {
            float s[4];
            sample(t, w[0] * u[0] + w[1] * u[1] + w[2] * u[2], w[0] * v[0] + w[1] * v[1] + w[2] * v[2], s);
            blend(x, y, s[0] * tr, s[1] * tg, s[2] * tb, s[3] * ta);
        });
    }
}

// ---- Off-screen pictures: a surface with alpha, its texture made at end_target ----
namespace {
struct TargetData {
    Surface surface;
    std::uint32_t texture = 0;
};
std::map<std::uint32_t, TargetData> g_targets;
std::uint32_t g_next_target = 1;
Surface* g_screen = nullptr; // the screen being drawn while a target is open
std::uint32_t g_open_target = 0;
} // namespace

Target create_target(int width, int height) {
    auto pow2 = [](int v) { return v >= 8 && v <= 512 && (v & (v - 1)) == 0; };
    if (!pow2(width) || !pow2(height)) return {};
    TargetData d;
    d.surface.alpha = true;
    resize(&d.surface, width, height);
    TextureData td;
    td.w = width;
    td.h = height;
    td.rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
    d.texture = g_next_texture++;
    g_textures[d.texture] = std::move(td);
    const std::uint32_t id = g_next_target++;
    g_targets[id] = std::move(d);
    return {id};
}

void destroy_target(Target target) {
    auto it = g_targets.find(target.id);
    if (it == g_targets.end()) return;
    if (g_open_target == target.id) end_target();
    g_textures.erase(it->second.texture);
    g_targets.erase(it);
}

Texture target_texture(Target target) {
    auto it = g_targets.find(target.id);
    return it == g_targets.end() ? Texture{} : Texture{it->second.texture};
}

void begin_target(Target target, float x0, float y0, float xscale) {
    auto it = g_targets.find(target.id);
    if (it == g_targets.end()) return;
    if (g_open_target) end_target();
    g_screen = g_current;
    g_current = &it->second.surface;
    std::fill(g_current->rgb.begin(), g_current->rgb.end(), 0.0f);
    std::fill(g_current->a.begin(), g_current->a.end(), 0.0f);
    g_saved_xscale = g_xscale;
    g_xscale = xscale;
    g_origin_x = x0;
    g_origin_y = y0;
    g_open_target = target.id;
}

void end_target() {
    auto it = g_targets.find(g_open_target);
    g_open_target = 0;
    if (it == g_targets.end()) return;
    const Surface& s = it->second.surface;
    TextureData& t = g_textures[it->second.texture];
    for (std::size_t i = 0, n = static_cast<std::size_t>(s.width) * s.height; i < n; ++i) {
        for (int k = 0; k < 3; ++k) t.rgba[i * 4 + k] = static_cast<std::uint8_t>(std::lround(std::clamp(s.rgb[i * 3 + k], 0.0f, 1.0f) * 255));
        t.rgba[i * 4 + 3] = static_cast<std::uint8_t>(std::lround(std::clamp(s.a[i], 0.0f, 1.0f) * 255));
    }
    g_current = g_screen;
    g_xscale = g_saved_xscale;
    g_origin_x = g_origin_y = 0;
}

} // namespace nectar::gfx

namespace nectar::preview {

Framebuffer framebuffer(gfx::Screen screen) {
    const gfx::Surface& s = screen == gfx::Screen::Top ? gfx::g_top : gfx::g_bottom;
    return {s.width, s.height, s.out.data()};
}

} // namespace nectar::preview
