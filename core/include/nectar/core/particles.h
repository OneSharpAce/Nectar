#pragma once
// The PC's 2D particles (its emitters and particles): an emitter's waves of
// particles, each with its own random direction, speed, spin, lifetime, fade
// and scale from the emitter's definition (effects.txt), moved as Unity's
// physics moves them (gravity, drag, spin capped at 7 rad/s). Drawn with a
// pool of the scene's sprite nodes: a layout declares "FX_<sprite>_<n>"
// sprites (not hidden, so their textures are converted), which are hidden
// until a particle uses one.

#include "nectar/core/scene.h"
#include "nectar/core/unity_random.h"

#include <map>
#include <string>
#include <vector>

namespace nectar::core {

struct EmitterDef {
    int id = 0;
    int spread_type = 0; // 0 none, 1 rectangular, 2 circular
    float spread_x = 0, spread_y = 0, spread_radius = 0;
    float direction = 90, range = 0; // degrees: 90 up
    float gravity = 0, mass = 0;     // mass: the rigidbody's drag
    float force = 0, force_var = 0, torque = 0, torque_var = 0;
    float alpha0 = 1, alpha0_var = 0, alpha1 = 0, alpha1_var = 0, alpha_delay = 0, alpha_delay_var = 0;
    float scale0 = 1, scale0_var = 0, scale1 = 1, scale1_var = 0, scale_delay = 0, scale_delay_var = 0;
    float delay = 0.01f, delay_var = 0;
    int multiplier = 1;
    float life = 1, life_var = 0, duration = 0, limit = 0;
    bool attached = false;
};

// effects.txt: the emitters and sprite groups, by name.
class EffectTable {
public:
    bool load();
    const EmitterDef* emitter(const char* name) const;
    const char* emitter_name(int id) const; // by its PC id (a scene's particles step), or nullptr
    const std::vector<std::string>* group(const char* name) const;

private:
    std::map<std::string, EmitterDef> emitters_;
    std::map<std::string, std::vector<std::string>> groups_;
};

class Particles {
public:
    // The pools: every "FX_<sprite>_<n>" node of the scene (hidden here),
    // drawn at `baked_scale` (their layout scale; a particle's size is set
    // relative to it).
    void attach(Scene* scene, const EffectTable* table, float baked_scale);
    void clear();
    void detach(); // before the scene unloads
    // An emitter at (x, y), logical px on `screen`: its particles from the
    // group's sprites, `spread` px (rectangular) as the PC's buttons set it,
    // `px` px per PC unit, their alpha times `alpha_scale`.
    void emit(gfx::Screen screen, const char* emitter, const char* group, float x, float y, float spread_x,
              float spread_y, float px, float alpha_scale);
    // An emitter game code moves (the puzzle's energy trails): started
    // at (x, y) on `screen`, its direction turned by `angle` degrees (the
    // PC's emitter rotation; counterclockwise, as Unity's z). Its id, or -1.
    int start(gfx::Screen screen, const char* emitter, const char* group, float x, float y, float px, float alpha_scale,
              float angle = 0);
    // Moves it (to the other screen too: its particles from then on spawn
    // there; those already out stay on theirs).
    void move(int id, gfx::Screen screen, float x, float y, float angle);
    // As the PC's emitter forced to complete: no more particles (those out live on).
    void stop(int id);
    // A button's click effects (the PC's button click): its burst
    // over its box, then the cursor's ripple where the finger lifted (when it
    // did: a key press has no tap), at the PC's alpha.
    void click(int button, bool tapped, float tap_x, float tap_y);
    void update(float dt);

private:
    struct Pool {
        std::string sprite;
        int screen = 0;  // a node draws on its layout's screen only
        std::vector<int> nodes;
        std::vector<std::uint8_t> used;  // per node: a particle has it
    };
    struct Particle {
        int node = -1;
        float x = 0, y = 0, vx = 0, vy = 0; // px, px/s (y down)
        float angle = 0, spin = 0;          // radians, radians/s
        float age = 0, life = 1;
        float a0 = 1, a1 = 0, adelay = 0, s0 = 1, s1 = 1, sdelay = 0;
        float px = 1, alpha_scale = 1, drag = 0, gravity = 0;
    };
    struct Emitter {
        const EmitterDef* def = nullptr;
        const std::vector<std::string>* group = nullptr;
        std::vector<int> pools;  // the group's sprites' pools on its screen (-1: none), resolved once
        int id = -1, screen = 0;
        float angle = 0; // degrees added to its direction
        float x = 0, y = 0, spread_x = 0, spread_y = 0, px = 1, alpha_scale = 1;
        float t = 0, last_spawn = 0, next_delay = -1;
        int waves = 0;
    };
    void spawn(const Emitter& e);
    // The group's sprites to their pools on the emitter's screen, once (so
    // no spawn compares sprite names across all the pools or scans every
    // live particle per node: a combo's hundreds of spawns in a frame would
    // cost tens of ms).
    void resolve_pools(Emitter* e) const;
    int take_node(int pool);  // its first free node, else the oldest particle's
    int next_id_ = 0;
    std::vector<std::int16_t> pool_of_, slot_of_;  // per scene node: its pool and place in it (-1)

    Scene* scene_ = nullptr;
    const EffectTable* table_ = nullptr;
    float baked_ = 1;
    std::vector<Pool> pools_;
    std::vector<Particle> parts_;
    std::vector<Emitter> emitters_;
    UnityRandom random_;
};

} // namespace nectar::core
