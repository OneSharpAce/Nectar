#include "nectar/core/quit_menu.h"

#include "nectar/core/scene.h"

#include <string>

namespace nectar::core {
namespace {

constexpr gfx::Color kDim{0, 0, 0, 128};          // UITop's pause overlay at 0.5, as the HunieBee's
constexpr gfx::Color kFrame{0xc2, 0x42, 0x7f, 255}; // the D-pad's frame: a darker pink (the pale one is lost on the bubble)
constexpr float kPressed = 0.8f;                   // a held box darkened

} // namespace

void QuitMenu::hide_pieces(Scene* scene) {
    if (!scene) return;
    for (const char* prefix : {"Menu", "Offer"}) {
        for (const char* piece : {"BubbleL", "BubbleR", "Line0", "Line1", "ButtonBg0L", "ButtonBg0R", "Button0", "ButtonBg1L",
                                  "ButtonBg1R", "Button1", "ButtonBg2L", "ButtonBg2R", "Button2"}) {
            const int n = scene->find((std::string(prefix) + piece).c_str());
            if (n >= 0) scene->set_hidden(n, true);
        }
    }
}

bool QuitMenu::open(Scene* scene, const char* prefix) {
    close();
    if (!scene) return false;
    const std::string p = prefix;
    auto find = [&](const char* piece) { return scene->find((p + piece).c_str()); };
    const int bubble_l = find("BubbleL"), bubble_r = find("BubbleR");
    if (bubble_l < 0 || bubble_r < 0) return false;
    bubble_[0] = bubble_l;
    bubble_[1] = bubble_r;
    lines_[0] = find("Line0");
    lines_[1] = find("Line1");
    button_count_ = 0;
    // The buttons' actions: START's menu's (Return to Title, Exit Game,
    // Cancel), or the offer's (Load Save, Not Now).
    const bool offer = p == "Offer";
    const Action actions[kButtons] = {offer ? Action::LoadSave : Action::ReturnToTitle,
                                      offer ? Action::NotNow : Action::ExitGame, offer ? Action::None : Action::Cancel};
    static const struct {
        const char* left;
        const char* right;
        const char* label;
    } kKinds[kButtons] = {{"ButtonBg0L", "ButtonBg0R", "Button0"}, {"ButtonBg1L", "ButtonBg1R", "Button1"},
                          {"ButtonBg2L", "ButtonBg2R", "Button2"}};
    for (int i = 0; i < kButtons; ++i) {
        Button b;
        b.box[0] = find(kKinds[i].left);
        b.box[1] = find(kKinds[i].right);
        b.label = find(kKinds[i].label);
        b.action = actions[i];
        if (b.action == Action::None) continue;
        if (b.box[0] >= 0 && b.box[1] >= 0 && b.label >= 0) buttons_[button_count_++] = b;
    }
    if (button_count_ == 0) return false;
    node_count_ = 0;
    for (int n : {bubble_[0], bubble_[1], lines_[0], lines_[1]}) {
        if (n >= 0) nodes_[node_count_++] = n;
    }
    for (int i = 0; i < button_count_; ++i) {
        for (int n : {buttons_[i].box[0], buttons_[i].box[1], buttons_[i].label}) nodes_[node_count_++] = n;
    }
    scene_ = scene;
    for (int k = 0; k < node_count_; ++k) scene_->set_hidden(nodes_[k], false);
    focus_ = -1;
    pressed_ = -1;
    // A finger already down (a tap that opened nothing) waits for its let-go.
    was_down_ = true;
    return true;
}

void QuitMenu::close() {
    if (!scene_) return;
    set_pressed(-1);
    for (int k = 0; k < node_count_; ++k) scene_->set_hidden(nodes_[k], true);
    scene_ = nullptr;
}

void QuitMenu::set_pressed(int i) {
    pressed_ = i;
    for (int b = 0; b < button_count_; ++b) {
        for (int n : buttons_[b].box) {
            if (NodeAnim* a = scene_->anim(n)) a->tint[0] = a->tint[1] = a->tint[2] = b == i ? kPressed : 1.0f;
        }
    }
}

bool QuitMenu::button_rect(int i, float* x0, float* y0, float* x1, float* y1) const {
    float a0, b0, a1, b1, c0, d0, c1, d1;
    if (!scene_->node_rect(buttons_[i].box[0], &a0, &b0, &a1, &b1) || !scene_->node_rect(buttons_[i].box[1], &c0, &d0, &c1, &d1)) {
        return false;
    }
    *x0 = a0 < c0 ? a0 : c0;
    *y0 = b0 < d0 ? b0 : d0;
    *x1 = a1 > c1 ? a1 : c1;
    *y1 = b1 > d1 ? b1 : d1;
    return true;
}

int QuitMenu::button_at(float x, float y) const {
    for (int i = 0; i < button_count_; ++i) {
        float x0, y0, x1, y1;
        if (button_rect(i, &x0, &y0, &x1, &y1) && x >= x0 && x < x1 && y >= y0 && y < y1) return i;
    }
    return -1;
}

QuitMenu::Action QuitMenu::update(const input::State& in) {
    if (!scene_) return Action::None;
    if (in.pressed & (input::kStart | input::kB)) {
        close();
        return Action::None;
    }
    const unsigned dirs = in.pressed & (input::kUp | input::kDown | input::kLeft | input::kRight);
    if (dirs) {
        if (focus_ < 0) focus_ = 0;
        else focus_ = (focus_ + ((dirs & (input::kRight | input::kDown)) ? 1 : button_count_ - 1)) % button_count_;
    }
    if ((in.pressed & input::kA) && focus_ >= 0) {
        const Action a = buttons_[focus_].action;
        close();
        return a;
    }
    if (in.touch.down) {
        const float x = in.touch.x, y = in.touch.y;
        if (!was_down_) {
            // A new touch: outside the bubble closes it; on a box presses it.
            float x0 = 0, y0 = 0, x1 = 0, y1 = 0, c0 = 0, d0 = 0, c1 = 0, d1 = 0;
            const bool known = scene_->node_rect(bubble_[0], &x0, &y0, &x1, &y1) && scene_->node_rect(bubble_[1], &c0, &d0, &c1, &d1);
            const bool inside = known && x >= x0 && x < c1 && y >= y0 && y < y1;
            if (!inside) {
                close();
                return Action::None;
            }
            set_pressed(button_at(x, y));
        } else if (pressed_ >= 0 && button_at(x, y) != pressed_) {
            set_pressed(-1); // slid off: no press
        }
        last_x_ = x;
        last_y_ = y;
        was_down_ = true;
        return Action::None;
    }
    was_down_ = false;
    if (pressed_ >= 0) {
        const int i = pressed_;
        set_pressed(-1);
        if (button_at(last_x_, last_y_) == i) {
            const Action a = buttons_[i].action;
            close();
            return a;
        }
    }
    return Action::None;
}

void QuitMenu::draw(gfx::Screen screen) const {
    if (!scene_) return;
    gfx::fill_rect(0, 0, gfx::screen_width(screen), gfx::kScreenHeight, kDim);
    if (screen != gfx::Screen::Bottom) return;
    scene_->draw_nodes(screen, nodes_, node_count_);
    float x0, y0, x1, y1;
    if (focus_ >= 0 && button_rect(focus_, &x0, &y0, &x1, &y1)) {
        // The frame (the focus frame's 2 px, about 3 px out of the box's
        // art): the halves' rect, whose shadow margin is about that.
        gfx::fill_rect(x0, y0, x1 - x0, 2, kFrame);
        gfx::fill_rect(x0, y1 - 2, x1 - x0, 2, kFrame);
        gfx::fill_rect(x0, y0, 2, y1 - y0, kFrame);
        gfx::fill_rect(x1 - 2, y0, 2, y1 - y0, kFrame);
    }
}

} // namespace nectar::core
