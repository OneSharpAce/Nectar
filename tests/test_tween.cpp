#include "test.h"

#include "nectar/core/tween.h"

#include <cmath>

using namespace nectar::core;

namespace {
bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
int g_completions = 0;
void count_completion(void*) { ++g_completions; }
} // namespace

TEST(tween_linear_runs_and_completes_once) {
    static Tweens tw;
    tw.kill_all();
    g_completions = 0;
    float v = 10;
    const float to = 30;
    TweenParams p;
    p.duration = 2;
    p.ease = Ease::Linear;
    p.on_complete = count_completion;
    Tweens::Handle h = tw.to(&v, 1, &to, p);
    tw.update(0.5f);
    CHECK(near(v, 15));
    tw.update(1.5f);
    CHECK(near(v, 30));
    CHECK(tw.complete(h));
    tw.update(1.0f);
    CHECK_EQ(g_completions, 1);
}

TEST(tween_delay_waits_before_capturing) {
    static Tweens tw;
    tw.kill_all();
    float v = 0;
    const float to = 10;
    TweenParams p;
    p.duration = 1;
    p.ease = Ease::Linear;
    p.delay = 1;
    tw.to(&v, 1, &to, p);
    v = 5; // changes during the delay are the start value
    tw.update(1.5f);
    CHECK(near(v, 7.5f));
}

TEST(tween_yoyo_plays_odd_loops_backwards) {
    static Tweens tw;
    tw.kill_all();
    float v = 0;
    const float to = 1;
    TweenParams p;
    p.duration = 1;
    p.ease = Ease::InOutCubic;
    p.loops = -1;
    p.loop_type = LoopType::Yoyo;
    tw.to(&v, 1, &to, p);
    tw.update(0.25f);
    const float forward = v;
    tw.update(1.5f); // 1.75 s: second loop, 0.75 in, going back: same as 0.25
    CHECK(near(v, forward));
    tw.update(0.25f); // 2.0: back at the start
    CHECK(near(v, 0));
}

TEST(tween_multiple_components) {
    static Tweens tw;
    tw.kill_all();
    float s[2] = {1, 1};
    const float to[2] = {0.9f, 1.1f};
    TweenParams p;
    p.duration = 1;
    p.ease = Ease::Linear;
    tw.to(s, 2, to, p);
    tw.update(0.5f);
    CHECK(near(s[0], 0.95f) && near(s[1], 1.05f));
}

TEST(sequence_children_capture_on_first_touch) {
    // Two appended tweens on one value. The sequence's first update rewinds
    // the second (capturing the value then), so it later runs from 0, not
    // from where the first ended: HOTween's behavior.
    static Tweens tw;
    tw.kill_all();
    float v = 0;
    const float a = 10, b = 20;
    TweenParams p;
    p.duration = 1;
    p.ease = Ease::Linear;
    Tweens::Handle seq = tw.sequence();
    tw.append(seq, tw.to(&v, 1, &a, p));
    tw.append(seq, tw.to(&v, 1, &b, p));
    CHECK(near(tw.duration(seq), 2));
    tw.update(0.5f);
    CHECK(near(v, 5));
    tw.update(1.0f); // 1.5 s: second child halfway from its start value 0
    CHECK(near(v, 10));
    tw.update(0.5f);
    CHECK(near(v, 20));
    CHECK(tw.complete(seq));
}

TEST(sequence_go_to_and_play_starts_children_in_order) {
    // Starting at 1.0: the first child completes (v = 10) before the second
    // starts up in the same pass, so the second runs from 10.
    static Tweens tw;
    tw.kill_all();
    float v = 0;
    const float a = 10, b = 20;
    TweenParams p;
    p.duration = 1;
    p.ease = Ease::Linear;
    Tweens::Handle seq = tw.sequence();
    tw.append(seq, tw.to(&v, 1, &a, p));
    tw.append(seq, tw.to(&v, 1, &b, p));
    tw.go_to_and_play(seq, 1.0f);
    CHECK(near(v, 10));
    tw.update(0.5f);
    CHECK(near(v, 15));
}

TEST(sequence_endless_restart_loops) {
    static Tweens tw;
    tw.kill_all();
    float v = 0;
    const float to = 4;
    TweenParams p;
    p.duration = 2;
    p.ease = Ease::Linear;
    Tweens::Handle seq = tw.sequence(-1);
    tw.insert(seq, 0, tw.to(&v, 1, &to, p));
    tw.update(1.0f);
    CHECK(near(v, 2));
    tw.update(2.0f); // 3 s: second loop, 1 s in
    CHECK(near(v, 2));
    CHECK(!tw.complete(seq));
    tw.kill(seq);
    CHECK_EQ(tw.active_count(), 0);
}

// A menu opened and closed many times (the title's Settings) must not freeze
// the icons: endless tweens keep running however many one-shot sequences and
// re-made scale tweens come and go.
TEST(endless_tweens_survive_many_finished_sequences) {
    Tweens tw;
    float icons[8] = {};
    for (float& v : icons) {
        TweenParams p;
        p.duration = 2.5f;
        p.loops = -1;
        p.loop_type = LoopType::Yoyo;
        const float to = 25;
        tw.to(&v, 1, &to, p);
    }
    float panel[10] = {}, scales[17][2] = {};
    Tweens::Handle scale_tween[17] = {};
    for (int cycle = 0; cycle < 200; ++cycle) {
        Tweens::Handle seq = tw.sequence(1);
        for (float& v : panel) {
            TweenParams p;
            p.duration = 0.5f;
            const float to = (cycle & 1) ? 0.0f : 1.0f;
            tw.insert(seq, 0, tw.to(&v, 1, &to, p));
        }
        for (int b = 0; b < 17; ++b) { // every option button's scale, made again
            if (scale_tween[b]) tw.kill(scale_tween[b]);
            TweenParams p;
            p.duration = 0.05f;
            const float to[2] = {1, 1};
            scale_tween[b] = tw.to(scales[b], 2, to, p);
        }
        for (int f = 0; f < 40; ++f) tw.update(1.0f / 60);
    }
    // The icons still move.
    float before[8];
    for (int i = 0; i < 8; ++i) before[i] = icons[i];
    tw.update(0.3f);
    int moving = 0;
    for (int i = 0; i < 8; ++i) moving += icons[i] != before[i] ? 1 : 0;
    CHECK_EQ(moving, 8);
    // And new tweens can still be made (finished ones are freed).
    float x = 0;
    TweenParams p;
    p.duration = 0.1f;
    const float to = 1;
    CHECK(tw.to(&x, 1, &to, p) != 0);
}
