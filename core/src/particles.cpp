#include "nectar/core/particles.h"

#include "nectar/platform/fs.h"
#include "nectar/platform/platform.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace nectar::core {
namespace {

constexpr float kDegrees = 0.01745329252f;
constexpr float kMaxSpin = 7.0f;       // Rigidbody.maxAngularVelocity's default (rad/s)
constexpr float kFixedStep = 0.02f;    // Unity's fixed timestep: drag acts per step
constexpr float kClickAlpha = 1.0f;    // the PC's
constexpr const char* kRipple = "CursorRippleOut";
constexpr const char* kRippleSprites = "MouseRipple";

float lerp01(float a, float b, float t) { return a + (b - a) * (t < 0 ? 0 : t > 1 ? 1 : t); }

} // namespace

// ---- effects.txt ---------------------------------------------------------------

bool EffectTable::load() {
    char path[96];
    std::snprintf(path, sizeof path, "%s/effects.txt", Scene::content_dir());
    fs::File f;
    if (!fs::open_file(path, &f)) {
        platform::log("effects: no %s (convert again)", path);
        return false;
    }
    std::string text(f.size, '\0');
    const bool ok = fs::read_open_file(&f, text.data());
    fs::close_file(&f);
    if (!ok) return false;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.rfind("emitter ", 0) == 0) {
            char name[64] = "";
            EmitterDef d;
            int attached = 0;
            const int n = std::sscanf(line.c_str() + 8,
                                      "%63s %d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %d %f %f %f %f %d",
                                      name, &d.id, &d.spread_type, &d.spread_x, &d.spread_y, &d.spread_radius, &d.direction,
                                      &d.range, &d.gravity, &d.mass, &d.force, &d.force_var, &d.torque, &d.torque_var, &d.alpha0,
                                      &d.alpha0_var, &d.alpha1, &d.alpha1_var, &d.alpha_delay, &d.alpha_delay_var, &d.scale0,
                                      &d.scale0_var, &d.scale1, &d.scale1_var, &d.scale_delay, &d.scale_delay_var, &d.delay,
                                      &d.delay_var, &d.multiplier, &d.life, &d.life_var, &d.duration, &d.limit, &attached);
            if (n == 34) {
                d.attached = attached != 0;
                emitters_[name] = d;
            }
        } else if (line.rfind("group ", 0) == 0) {
            std::vector<std::string> words;
            std::size_t p = 6;
            while (p < line.size()) {
                const std::size_t q = line.find(' ', p);
                words.push_back(line.substr(p, q == std::string::npos ? std::string::npos : q - p));
                if (q == std::string::npos) break;
                p = q + 1;
            }
            if (words.size() >= 2) groups_[words[0]] = std::vector<std::string>(words.begin() + 1, words.end());
        }
    }
    platform::log("effects: %d emitters, %d sprite groups", static_cast<int>(emitters_.size()), static_cast<int>(groups_.size()));
    return true;
}

const EmitterDef* EffectTable::emitter(const char* name) const {
    const auto it = emitters_.find(name);
    return it == emitters_.end() ? nullptr : &it->second;
}

const char* EffectTable::emitter_name(int id) const {
    for (const auto& [name, def] : emitters_) {
        if (def.id == id) return name.c_str();
    }
    return nullptr;
}

const std::vector<std::string>* EffectTable::group(const char* name) const {
    const auto it = groups_.find(name);
    return it == groups_.end() ? nullptr : &it->second;
}

// ---- Particles --------------------------------------------------------------------

void Particles::attach(Scene* scene, const EffectTable* table, float baked_scale) {
    scene_ = scene;
    table_ = table;
    baked_ = baked_scale;
    pools_.clear();
    parts_.clear();
    emitters_.clear();
    random_.init_state(static_cast<std::uint32_t>(platform::now_us()));
    pool_of_.assign(static_cast<std::size_t>(scene->node_count()), -1);
    slot_of_.assign(static_cast<std::size_t>(scene->node_count()), -1);
    // Every "FX_<sprite>_<n>" node, hidden until used.
    for (int i = 0; i < scene->node_count(); ++i) {
        const char* name = scene->node_name(i);
        if (!name || std::strncmp(name, "FX_", 3) != 0) continue;
        const char* last = std::strrchr(name, '_');
        if (!last || last <= name + 3) continue;
        const std::string sprite(name + 3, last);
        const int screen = scene->screen_of(i);
        Pool* pool = nullptr;
        for (Pool& p : pools_) {
            if (p.sprite == sprite && p.screen == screen) pool = &p;
        }
        if (!pool) {
            pools_.push_back({sprite, screen, {}, {}});
            pool = &pools_.back();
        }
        pool_of_[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(pool - pools_.data());
        slot_of_[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(pool->nodes.size());
        pool->nodes.push_back(i);
        pool->used.push_back(0);
        scene->set_hidden(i, true);
    }
}

void Particles::clear() {
    if (scene_) {
        for (const Particle& p : parts_) scene_->set_hidden(p.node, true);
    }
    parts_.clear();
    emitters_.clear();
    for (Pool& pool : pools_) {
        for (std::uint8_t& u : pool.used) u = 0;
    }
}

void Particles::detach() {
    clear();
    scene_ = nullptr;
    pools_.clear();
}

void Particles::resolve_pools(Emitter* e) const {
    e->pools.clear();
    for (const std::string& sprite : *e->group) {
        int found = -1;
        for (std::size_t k = 0; k < pools_.size() && found < 0; ++k) {
            if (pools_[k].sprite == sprite && pools_[k].screen == e->screen) found = static_cast<int>(k);
        }
        e->pools.push_back(found);
    }
}

int Particles::take_node(int pi) {
    Pool& pool = pools_[static_cast<std::size_t>(pi)];
    for (std::size_t k = 0; k < pool.nodes.size(); ++k) {
        if (!pool.used[k]) {
            pool.used[k] = 1;
            return pool.nodes[k];
        }
    }
    // All in use: the oldest of this sprite gives its node up.
    for (std::size_t i = 0; i < parts_.size(); ++i) {
        const int n = parts_[i].node;
        if (pool_of_[static_cast<std::size_t>(n)] == pi) {
            parts_.erase(parts_.begin() + static_cast<std::ptrdiff_t>(i));
            return n;
        }
    }
    return -1;
}

void Particles::emit(gfx::Screen screen, const char* emitter, const char* group, float x, float y, float spread_x, float spread_y,
                     float px, float alpha_scale) {
    if (!scene_ || !table_) return;
    Emitter e;
    e.def = table_->emitter(emitter);
    e.group = table_->group(group);
    if (!e.def || !e.group || e.group->empty()) {
        platform::log("effects: no emitter %s or sprites %s", emitter, group);
        return;
    }
    e.screen = static_cast<int>(screen);
    e.x = x;
    e.y = y;
    e.spread_x = spread_x;
    e.spread_y = spread_y;
    e.px = px;
    e.alpha_scale = alpha_scale;
    resolve_pools(&e);
    emitters_.push_back(std::move(e));
}

int Particles::start(gfx::Screen screen, const char* emitter, const char* group, float x, float y, float px, float alpha_scale,
                     float angle) {
    if (!scene_ || !table_) return -1;
    Emitter e;
    e.def = table_->emitter(emitter);
    e.group = table_->group(group);
    if (!e.def || !e.group || e.group->empty()) {
        platform::log("effects: no emitter %s or sprites %s", emitter, group);
        return -1;
    }
    e.id = next_id_++;
    e.screen = static_cast<int>(screen);
    e.x = x;
    e.y = y;
    e.px = px;
    e.alpha_scale = alpha_scale;
    e.angle = angle;
    resolve_pools(&e);
    const int id = e.id;
    emitters_.push_back(std::move(e));
    return id;
}

void Particles::move(int id, gfx::Screen screen, float x, float y, float angle) {
    for (Emitter& e : emitters_) {
        if (e.id != id) continue;
        if (e.screen != static_cast<int>(screen)) {
            e.screen = static_cast<int>(screen);
            resolve_pools(&e);
        }
        e.x = x;
        e.y = y;
        e.angle = angle;
        return;
    }
}

void Particles::stop(int id) {
    for (std::size_t i = 0; i < emitters_.size(); ++i) {
        if (emitters_[i].id == id) {
            emitters_.erase(emitters_.begin() + static_cast<std::ptrdiff_t>(i));
            return;
        }
    }
}

void Particles::spawn(const Emitter& e) {
    // As the PC's emitter spawns a particle, then the particle starts.
    const EmitterDef& d = *e.def;
    auto var = [&](float v, float spread) { return random_.range(v - spread / 2, v + spread / 2); };
    // The same draw as the PC's (a sprite of the group); its pool on this screen.
    const int which = random_.range(0, static_cast<int>(e.group->size()));
    const int pi = which < static_cast<int>(e.pools.size()) ? e.pools[static_cast<std::size_t>(which)] : -1;
    const int node = pi >= 0 ? take_node(pi) : -1;
    if (node < 0) return;
    Particle p;
    p.node = node;
    p.x = e.x;
    p.y = e.y;
    if (d.spread_type == 1) {
        // Its details' spread: the definition's (its origin spread, PC units),
        // unless the caller set its own (a button's box, in px).
        const float sx = e.spread_x > 0 ? e.spread_x : d.spread_x * e.px;
        const float sy = e.spread_y > 0 ? e.spread_y : d.spread_y * e.px;
        if (sx > 0) p.x += random_.range(-sx, sx);
        if (sy > 0) p.y -= random_.range(-sy, sy);
    } else if (d.spread_type == 2) {
        const float a = random_.range(0.0f, 360.0f) * kDegrees;
        const float r = random_.range(1.0f, d.spread_radius > 1 ? d.spread_radius : 1.0f) * e.px;
        p.x += std::cos(a) * r;
        p.y -= std::sin(a) * r;
    }
    const float dir = (d.direction + e.angle + random_.range(-d.range / 2, d.range / 2)) * kDegrees;
    const float speed = var(d.force, d.force_var) * 10 * e.px;
    p.vx = std::cos(dir) * speed;
    p.vy = -std::sin(dir) * speed; // y down on screen
    float spin = var(d.torque, d.torque_var);
    if (random_.range(0.0f, 1.0f) > 0.5f) spin = -spin;
    spin *= 10;
    p.spin = spin > kMaxSpin ? kMaxSpin : spin < -kMaxSpin ? -kMaxSpin : spin;
    p.life = var(d.life, d.life_var);
    p.a0 = var(d.alpha0, d.alpha0_var);
    p.a1 = var(d.alpha1, d.alpha1_var);
    p.adelay = var(d.alpha_delay, d.alpha_delay_var);
    p.s0 = var(d.scale0, d.scale0_var);
    p.s1 = var(d.scale1, d.scale1_var);
    p.sdelay = var(d.scale_delay, d.scale_delay_var);
    p.px = e.px;
    p.alpha_scale = e.alpha_scale;
    p.drag = d.mass;
    p.gravity = d.gravity * 100 * e.px; // AddForce(down * gravity * 100), mass 1
    parts_.push_back(p);
}

void Particles::update(float dt) {
    if (!scene_) return;
    // The emitters: a wave (multiplier particles) whenever their delay has
    // passed, until their particle limit or duration.
    for (std::size_t i = 0; i < emitters_.size();) {
        Emitter& e = emitters_[i];
        e.t += dt;
        bool done = false;
        if (e.t - e.last_spawn > e.next_delay) {
            for (int k = 0; k < (e.def->multiplier > 1 ? e.def->multiplier : 1); ++k) spawn(e);
            e.last_spawn = e.t;
            e.next_delay = random_.range(e.def->delay - e.def->delay_var / 2, e.def->delay + e.def->delay_var / 2);
            ++e.waves;
        }
        if (e.def->duration > 0 && e.t > e.def->duration) done = true;
        if (e.def->limit > 0 && static_cast<float>(e.waves) >= e.def->limit) done = true;
        if (done) emitters_.erase(emitters_.begin() + static_cast<std::ptrdiff_t>(i));
        else ++i;
    }
    // The particles: moved, turned, faded and scaled by their age.
    for (std::size_t i = 0; i < parts_.size();) {
        Particle& p = parts_[i];
        p.age += dt;
        const float t = p.age / p.life;
        if (t >= 1) {
            scene_->set_hidden(p.node, true);
            const int pi = pool_of_[static_cast<std::size_t>(p.node)];
            if (pi >= 0) pools_[static_cast<std::size_t>(pi)].used[static_cast<std::size_t>(slot_of_[static_cast<std::size_t>(p.node)])] = 0;
            parts_.erase(parts_.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        if (p.drag > 0) {
            const float keep = std::pow(1 - (p.drag * kFixedStep < 1 ? p.drag * kFixedStep : 1), dt / kFixedStep);
            p.vx *= keep;
            p.vy *= keep;
        }
        p.vy += p.gravity * dt;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.angle += p.spin * dt;
        // As the PC's particle each frame: with a delay, the start value
        // until then, then toward the end (as the PC computes it:
        // t / delay - 1).
        const float alpha = p.adelay > 0 ? (t > p.adelay ? lerp01(p.a0, p.a1, t / p.adelay - 1) : p.a0) : lerp01(p.a0, p.a1, t);
        const float scale = p.sdelay > 0 ? (t > p.sdelay ? lerp01(p.s0, p.s1, t / p.sdelay - 1) : p.s0) : lerp01(p.s0, p.s1, t);
        scene_->set_hidden(p.node, false);
        // The node's layout scale is baked_ (at the screen's own px per PC
        // unit); this particle's px per unit is p.px.
        const float view = scene_->view_scale(static_cast<gfx::Screen>(scene_->screen_of(p.node)));
        scene_->set_place(p.node, p.x, p.y, scale * p.px / (view * baked_));
        if (NodeAnim* a = scene_->anim(p.node)) {
            const float al = alpha * p.alpha_scale;
            a->alpha = al < 0 ? 0 : al > 1 ? 1 : al;
            a->rotation = p.angle;
        }
        ++i;
    }
}

void Particles::click(int button, bool tapped, float tap_x, float tap_y) {
    if (!scene_) return;
    const formats::NodeEffect* fx = scene_->node_effect(button);
    const gfx::Screen screen = static_cast<gfx::Screen>(scene_->screen_of(button));
    if (fx) {
        // Over the button's box (its center; spread half its size), sized
        // with the button as drawn.
        float bx = 0, by = 0;
        scene_->screen_position(button, &bx, &by);
        const float px = scene_->screen_scale(button);
        emit(screen, scene_->string(fx->emitter_str), scene_->string(fx->group_str), bx + fx->box_cx * px, by - fx->box_cy * px,
             fx->box_w / 2 * px, fx->box_h / 2 * px, px, kClickAlpha);
    }
    // The PC's cursor ripple: at the tap, the screen's own size.
    if (tapped) emit(screen, kRipple, kRippleSprites, tap_x, tap_y, 0, 0, scene_->view_scale(screen), kClickAlpha);
}

} // namespace nectar::core
