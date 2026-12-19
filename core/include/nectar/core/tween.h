#pragma once
// Tweens and sequences with HOTween's timing (the game's tween library; its
// behavior is the spec, the code is Nectar's own):
//  - a tween animates up to 4 floats from their values when it first runs
//    ("start up") to target values, over a duration, with an ease
//  - loops: a count (or -1 for endless) and a type: Restart, Yoyo (odd loops
//    play backwards), Incremental (each loop continues from the last)
//  - a sequence places tweens at times (insert / append). Each update it first
//    rewinds the tweens that haven't started, last to first, then sets the
//    started ones in order; a tween captures its start values the first time
//    its sequence touches it. Chained tweens on one property therefore behave
//    exactly as they do on the PC
// Fixed pools, no allocation. Handles stay valid until killed.

#include "nectar/core/ease.h"

#include <cstdint>

namespace nectar::core {

enum class LoopType : std::uint8_t { Restart, Yoyo, YoyoInverse, Incremental };

struct TweenParams {
    float duration = 1;
    Ease ease = Ease::OutQuad; // HOTween's default ease
    int loops = 1;             // -1: endless
    LoopType loop_type = LoopType::Restart;
    float delay = 0;           // standalone tweens only
    float overshoot = kDefaultOvershoot;
    float period = kDefaultPeriod;
    void (*on_complete)(void* user) = nullptr;
    void* user = nullptr;
};

class Tweens {
public:
    // 0: none. The slot in the low byte, the slot's generation in the high
    // one: a handle kept after its tween ended (finished tweens are freed,
    // as HOTween's autoKill does) never reaches the slot's next tween.
    using Handle = std::uint16_t;
    static constexpr int kMaxItems = 256;
    static constexpr int kMaxChildren = 32;

    Tweens();

    // A tween of `count` (1..4) floats at `target` to `to`. Plays on its own
    // unless inserted into a sequence.
    Handle to(float* target, int count, const float* to, const TweenParams& params);
    // An empty sequence (plays once tweens are added; duration grows with them).
    Handle sequence(int loops = 1, LoopType loop_type = LoopType::Restart,
                    void (*on_complete)(void*) = nullptr, void* user = nullptr);
    // Puts `tween` in `seq` at `time` (insert) or at its current end (append).
    void insert(Handle seq, float time, Handle tween);
    void append(Handle seq, Handle tween);

    void go_to_and_play(Handle h, float time);
    void pause(Handle h);
    void play(Handle h);
    void kill(Handle h); // and its children
    void kill_all();
    bool alive(Handle h) const;
    bool complete(Handle h) const;
    float duration(Handle h) const; // one loop

    // Advances every playing top-level tween and sequence by `dt` seconds.
    void update(float dt);

    int active_count() const;

private:
    struct Item {
        bool used = false;
        std::uint8_t generation = 0; // 1..255 while used
        bool is_sequence = false;
        bool in_sequence = false; // driven by its sequence, not by update()
        bool started = false;     // start values captured
        bool playing = true;
        bool complete = false;
        float duration = 0, full_elapsed = 0, delay_left = 0;
        int loops = 1;
        LoopType loop_type = LoopType::Restart;
        int completed_loops = 0, prev_incremental = 0;
        void (*on_complete)(void*) = nullptr;
        void* user = nullptr;
        // Tween
        float* target = nullptr;
        int count = 0;
        float from[4] = {}, to[4] = {}, change[4] = {};
        Ease ease = Ease::Linear;
        float overshoot = kDefaultOvershoot, period = kDefaultPeriod;
        // Sequence
        int child_count = 0;
        Handle children[kMaxChildren] = {};
        float start_times[kMaxChildren] = {};
    };

    Item* get(Handle h);
    const Item* get(Handle h) const;
    Handle alloc();
    void release(Item& it); // and its children (complete() is true for a freed handle)
    float full_duration(const Item& it) const;
    // Sets the item's position to `time` from its start (clamped), applying it.
    void go_to(Item& it, float time);
    void apply(Item& it);

    Item items_[kMaxItems];
};

} // namespace nectar::core
