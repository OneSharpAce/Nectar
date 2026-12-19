#include "nectar/core/button_looks.h"

#include <cstdlib>
#include <initializer_list>

namespace nectar::core {
namespace {

gfx::Color rgba(std::uint32_t c) {
    return {static_cast<std::uint8_t>(c), static_cast<std::uint8_t>(c >> 8), static_cast<std::uint8_t>(c >> 16),
            static_cast<std::uint8_t>(c >> 24)};
}

} // namespace

bool ButtonLooks::init(Scene* scene, Tweens* tweens) {
    release();
    scene_ = scene;
    tweens_ = tweens;
    const int count = scene->node_count();
    base_scale_ = static_cast<float*>(std::calloc(static_cast<std::size_t>(count) * 2, sizeof(float)));
    base_alpha_ = static_cast<float*>(std::calloc(static_cast<std::size_t>(count), sizeof(float)));
    disabled_ = static_cast<bool*>(std::calloc(static_cast<std::size_t>(count), sizeof(bool)));
    scale_tween_ = static_cast<Tweens::Handle*>(std::calloc(static_cast<std::size_t>(count), sizeof(Tweens::Handle)));
    if (!base_scale_ || !base_alpha_ || !disabled_ || !scale_tween_) {
        release();
        return false;
    }
    for (int i = 0; i < count; ++i) {
        const NodeAnim* a = scene->anim(i);
        base_scale_[i * 2] = a->sx;
        base_scale_[i * 2 + 1] = a->sy;
        base_alpha_[i] = a->alpha;
    }
    return true;
}

void ButtonLooks::release() {
    std::free(base_scale_);
    std::free(base_alpha_);
    std::free(disabled_);
    std::free(scale_tween_);
    base_scale_ = base_alpha_ = nullptr;
    disabled_ = nullptr;
    scale_tween_ = nullptr;
}

void ButtonLooks::set_base_scale(int node, float sx, float sy) {
    if (node < 0 || !base_scale_ || node >= scene_->node_count()) return;
    base_scale_[node * 2] = sx;
    base_scale_[node * 2 + 1] = sy;
}

void ButtonLooks::set_enabled(int b, bool enabled) {
    if (b < 0 || !disabled_) return;
    disabled_[b] = !enabled;
    apply(b, enabled ? ButtonState::Normal : ButtonState::Disabled);
}

void ButtonLooks::apply(int b, ButtonState state) {
    if (b < 0 || !base_scale_) return;
    Scene& scene = *scene_;
    struct ScaleTarget {
        int node;
        float add, duration;
    };
    ScaleTarget scales[4];
    int scale_count = 0;
    auto target_of = [&](const formats::ButtonTransitionDef& d) {
        return (d.flags & 1) ? scene.find_child(b, scene.string(d.child_str)) : b;
    };
    auto scale_slot = [&](int node, float duration) -> ScaleTarget* {
        for (int i = 0; i < scale_count; ++i) {
            if (scales[i].node == node) return &scales[i];
        }
        if (scale_count == 4) return nullptr;
        scales[scale_count] = {node, 0, duration};
        return &scales[scale_count++];
    };
    const formats::ButtonTransitionDef* defs = nullptr;
    for (ButtonState st : {ButtonState::Over, ButtonState::Down, ButtonState::Disabled}) {
        const int count = scene.button_transitions(b, st, &defs);
        for (int i = 0; i < count; ++i) {
            const int t = target_of(defs[i]);
            if (t < 0) continue;
            switch (static_cast<formats::ButtonTransition>(defs[i].type)) {
                case formats::ButtonTransition::Sprite: scene.set_sprite_id(t, -1); break;
                case formats::ButtonTransition::TextColor: scene.clear_color_override(t); break;
                case formats::ButtonTransition::Alpha: scene.anim(t)->alpha = base_alpha_[t]; break;
                case formats::ButtonTransition::Scale: scale_slot(t, defs[i].duration); break;
                default: break;
            }
        }
    }
    auto apply_state = [&](ButtonState st) {
        const int count = scene.button_transitions(b, st, &defs);
        for (int i = 0; i < count; ++i) {
            const int t = target_of(defs[i]);
            if (t < 0) continue;
            switch (static_cast<formats::ButtonTransition>(defs[i].type)) {
                case formats::ButtonTransition::Sprite:
                    if (defs[i].sprite != formats::kNoSprite) scene.set_sprite_id(t, defs[i].sprite);
                    break;
                case formats::ButtonTransition::TextColor: scene.set_color_override(t, rgba(defs[i].color_rgba)); break;
                case formats::ButtonTransition::Alpha: scene.anim(t)->alpha = defs[i].value; break;
                case formats::ButtonTransition::Scale:
                    if (ScaleTarget* s = scale_slot(t, defs[i].duration)) {
                        s->add = defs[i].value;
                        s->duration = defs[i].duration;
                    }
                    break;
                default: break; // Lightness and Font: no button uses them
            }
        }
    };
    if (state == ButtonState::Over || state == ButtonState::Down) apply_state(ButtonState::Over);
    if (state == ButtonState::Down) apply_state(ButtonState::Down);
    if (state == ButtonState::Disabled) apply_state(ButtonState::Disabled);
    for (int i = 0; i < scale_count; ++i) {
        const int t = scales[i].node;
        NodeAnim* a = scene.anim(t);
        const float to[2] = {base_scale_[t * 2] * (1 + scales[i].add), base_scale_[t * 2 + 1] * (1 + scales[i].add)};
        if (scale_tween_[t]) tweens_->kill(scale_tween_[t]);
        scale_tween_[t] = 0;
        if (scales[i].duration <= 0) {
            a->sx = to[0];
            a->sy = to[1];
        } else {
            TweenParams p;
            p.duration = scales[i].duration;
            p.ease = Ease::OutQuad;
            scale_tween_[t] = tweens_->to(&a->sx, 2, to, p);
        }
    }
}

} // namespace nectar::core
