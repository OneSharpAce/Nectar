#include "nectar/core/tween.h"

#include <cmath>

namespace nectar::core {
namespace {

constexpr float kInfinity = 1e30f;

// Loops completed at `full` seconds into a tween of `duration` (an exact
// boundary counts as completed, within float error).
int completed_loops(float full, float duration) {
    if (duration <= 0) return 1;
    const float n = full / duration;
    const int up = static_cast<int>(std::ceil(n));
    return (static_cast<float>(up) - n < 1e-6f) ? up : up - 1;
}

} // namespace

Tweens::Tweens() = default;

Tweens::Item* Tweens::get(Handle h) {
    const int slot = h & 0xFF, gen = h >> 8;
    Item& it = items_[slot];
    return gen != 0 && it.used && it.generation == gen ? &it : nullptr;
}
const Tweens::Item* Tweens::get(Handle h) const {
    const int slot = h & 0xFF, gen = h >> 8;
    const Item& it = items_[slot];
    return gen != 0 && it.used && it.generation == gen ? &it : nullptr;
}

Tweens::Handle Tweens::alloc() {
    static_assert(kMaxItems <= 256, "the slot is a handle's low byte");
    for (int i = 0; i < kMaxItems; ++i) {
        if (!items_[i].used) {
            std::uint8_t gen = static_cast<std::uint8_t>(items_[i].generation + 1);
            if (gen == 0) gen = 1;
            items_[i] = Item{};
            items_[i].used = true;
            items_[i].generation = gen;
            return static_cast<Handle>(gen << 8 | i);
        }
    }
    return 0;
}

void Tweens::release(Item& it) {
    if (!it.used) return;
    if (it.is_sequence) {
        for (int i = 0; i < it.child_count; ++i) {
            if (Item* c = get(it.children[i])) release(*c);
        }
    }
    it.used = false;
}

Tweens::Handle Tweens::to(float* target, int count, const float* to, const TweenParams& p) {
    Handle h = alloc();
    Item* it = get(h);
    if (!it) return 0;
    it->target = target;
    it->count = count < 1 ? 1 : (count > 4 ? 4 : count);
    for (int i = 0; i < it->count; ++i) it->to[i] = to[i];
    it->duration = p.duration;
    it->ease = p.ease;
    it->loops = p.loops == 0 ? 1 : p.loops;
    it->loop_type = p.loop_type;
    it->delay_left = p.delay;
    it->overshoot = p.overshoot;
    it->period = p.period;
    it->on_complete = p.on_complete;
    it->user = p.user;
    return h;
}

Tweens::Handle Tweens::sequence(int loops, LoopType loop_type, void (*on_complete)(void*), void* user) {
    Handle h = alloc();
    Item* it = get(h);
    if (!it) return 0;
    it->is_sequence = true;
    it->loops = loops == 0 ? 1 : loops;
    it->loop_type = loop_type;
    it->on_complete = on_complete;
    it->user = user;
    return h;
}

float Tweens::full_duration(const Item& it) const {
    return it.loops < 0 ? kInfinity : it.duration * static_cast<float>(it.loops);
}

void Tweens::insert(Handle seq, float time, Handle tween) {
    Item* s = get(seq);
    Item* t = get(tween);
    if (!s || !t || !s->is_sequence || s->child_count >= kMaxChildren) return;
    t->in_sequence = true;
    s->children[s->child_count] = tween;
    s->start_times[s->child_count] = time;
    ++s->child_count;
    const float end = time + full_duration(*t);
    if (end > s->duration) s->duration = end;
}

void Tweens::append(Handle seq, Handle tween) {
    Item* s = get(seq);
    if (s) insert(seq, s->duration, tween);
}

void Tweens::apply(Item& it) {
    // Position inside the current loop, and whether this loop runs backwards.
    const int loops_done = it.completed_loops;
    float elapsed;
    if (it.duration <= 0 || (it.loops >= 0 && loops_done >= it.loops)) {
        elapsed = it.duration;
    } else if (it.full_elapsed < it.duration) {
        elapsed = it.full_elapsed;
    } else {
        elapsed = std::fmod(it.full_elapsed, it.duration);
    }
    const bool yoyo = it.loop_type == LoopType::Yoyo || it.loop_type == LoopType::YoyoInverse;
    bool back = false;
    if (yoyo) {
        if (it.loops > 0) {
            back = (loops_done < it.loops && loops_done % 2 != 0) || (loops_done >= it.loops && loops_done % 2 == 0);
        } else {
            back = loops_done % 2 != 0;
        }
    }
    const float t = back ? it.duration - elapsed : elapsed;

    if (it.is_sequence) {
        if (it.duration <= 0) {
            for (int i = it.child_count - 1; i >= 0; --i) {
                if (Item* c = get(it.children[i])) go_to(*c, full_duration(*c));
            }
            return;
        }
        // Not yet started: rewound, last to first. Started: set, in order.
        for (int i = it.child_count - 1; i >= 0; --i) {
            if (it.start_times[i] > t) {
                if (Item* c = get(it.children[i])) go_to(*c, t - it.start_times[i]);
            }
        }
        for (int i = 0; i < it.child_count; ++i) {
            if (it.start_times[i] <= t) {
                if (Item* c = get(it.children[i])) go_to(*c, t - it.start_times[i]);
            }
        }
        return;
    }

    // A tween: values from its start values toward its targets.
    if (!it.started) {
        for (int i = 0; i < it.count; ++i) {
            it.from[i] = it.target[i];
            it.change[i] = it.to[i] - it.from[i];
        }
        it.started = true;
    }
    float k = it.duration > 0 ? ease(it.ease, t, it.duration, it.overshoot, it.period) : 1;
    if (it.loop_type == LoopType::YoyoInverse && back) {
        // Played backwards with the ease mirrored (1 - ease(d - t)).
        k = 1 - ease(it.ease, it.duration - t, it.duration, it.overshoot, it.period);
    }
    float extra = 0;
    if (it.loop_type == LoopType::Incremental) {
        int inc = loops_done;
        if (it.loops >= 0 && inc >= it.loops) inc = it.loops - 1;
        extra = static_cast<float>(inc < 0 ? 0 : inc);
    }
    for (int i = 0; i < it.count; ++i) it.target[i] = it.from[i] + it.change[i] * (k + extra);
}

void Tweens::go_to(Item& it, float time) {
    const float full = full_duration(it);
    it.full_elapsed = time < 0 ? 0 : (time > full ? full : time);
    it.completed_loops = completed_loops(it.full_elapsed, it.duration);
    const bool was_complete = it.complete;
    it.complete = it.loops >= 0 && it.completed_loops >= it.loops;
    apply(it);
    if (it.complete && !was_complete && !it.in_sequence && it.on_complete) it.on_complete(it.user);
}

void Tweens::go_to_and_play(Handle h, float time) {
    if (Item* it = get(h)) {
        it->delay_left = 0;
        it->playing = true;
        go_to(*it, time);
    }
}

void Tweens::pause(Handle h) {
    if (Item* it = get(h)) it->playing = false;
}

void Tweens::play(Handle h) {
    if (Item* it = get(h)) it->playing = true;
}

void Tweens::kill(Handle h) {
    if (Item* it = get(h)) release(*it);
}

void Tweens::kill_all() {
    for (Item& it : items_) it.used = false;
}

bool Tweens::alive(Handle h) const { return get(h) != nullptr; }

bool Tweens::complete(Handle h) const {
    const Item* it = get(h);
    return !it || it->complete;
}

float Tweens::duration(Handle h) const {
    const Item* it = get(h);
    return it ? it->duration : 0;
}

void Tweens::update(float dt) {
    for (int i = 0; i < kMaxItems; ++i) {
        Item& it = items_[i];
        if (!it.used || it.in_sequence) continue;
        const std::uint8_t gen = it.generation;
        if (!it.complete && it.playing) {
            float step = dt;
            if (it.delay_left > 0 && step <= it.delay_left) {
                it.delay_left -= step;
                continue;
            }
            if (it.delay_left > 0) {
                step -= it.delay_left;
                it.delay_left = 0;
            }
            go_to(it, it.full_elapsed + step); // may run on_complete, which may make or kill tweens
        }
        // Finished: freed with its children (HOTween's autoKill), unless its
        // on_complete already freed or reused the slot.
        if (it.used && it.generation == gen && it.complete) release(it);
    }
}

int Tweens::active_count() const {
    int n = 0;
    for (const Item& it : items_) n += it.used ? 1 : 0;
    return n;
}

} // namespace nectar::core
