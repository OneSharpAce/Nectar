#pragma once
// The PC's button looks (its state transitions) on a loaded scene:
// Normal, Over, Down and Disabled, each a list of scale / sprite / alpha /
// text color changes read from the converted scene. Shared by the screens
// (title, gallery) so their buttons behave the same.

#include "nectar/core/scene.h"
#include "nectar/core/tween.h"

namespace nectar::core {

class ButtonLooks {
public:
    ButtonLooks() = default;
    ~ButtonLooks() { release(); }
    ButtonLooks(const ButtonLooks&) = delete;
    ButtonLooks& operator=(const ButtonLooks&) = delete;

    // After the scene loads: remembers every node's scale and alpha (what
    // transitions go back to). False if out of memory.
    bool init(Scene* scene, Tweens* tweens);
    void release();

    // Back to the converted look, then this state's transitions (Down shows
    // Over's, then Down's on top, as the PC's press follows its hover).
    void apply(int button, ButtonState state);
    // The PC's Enable / Disable: the Disabled look, and presses don't count.
    void set_enabled(int button, bool enabled);
    bool disabled(int button) const { return button >= 0 && disabled_ && disabled_[button]; }
    // A look without the flag: e.g. a cheat toggle shows "on" with the
    // Disabled look but stays pressable.
    void set_disabled_flag(int button, bool disabled) {
        if (button >= 0 && disabled_) disabled_[button] = disabled;
    }
    // When game code sizes a node itself (the gallery's thumbnails per page),
    // scale transitions work from this size.
    void set_base_scale(int node, float sx, float sy);

private:
    Scene* scene_ = nullptr;
    Tweens* tweens_ = nullptr;
    float* base_scale_ = nullptr; // sx, sy pairs per node
    float* base_alpha_ = nullptr;
    bool* disabled_ = nullptr;
    Tweens::Handle* scale_tween_ = nullptr;
};

} // namespace nectar::core
