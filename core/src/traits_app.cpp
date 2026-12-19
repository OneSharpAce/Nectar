#include "nectar/core/traits_app.h"

#include "nectar/platform/platform.h"

#include <cstdio>
#include <cstring>

namespace nectar::core {

bool TraitsApp::bind(Scene* scene, ButtonLooks* looks) {
    scene_ = scene;
    looks_ = looks;
    root_ = scene->find_path("CellPhone/CellAppWindow/UICellApps/TraitsCellApp");
    if (root_ < 0) {
        platform::log("traits: not in this scene (convert again)");
        return false;
    }
    char path[128];
    for (int t = 0; t < kTraits; ++t) {
        std::snprintf(path, sizeof path, "CellPhone/CellAppWindow/UICellApps/TraitsCellApp/TraitsItemsContainer/TraitsItem%d", t);
        item_[t] = scene->find_path(path);
        slot_[t] = scene->find_child(item_[t], "TraitsItemSlot");
        icon_[t] = scene->find_child(slot_[t], "TraitsItemSlotItemIcon");
        cost_[t] = scene->find_child(item_[t], "TraitsItemCostLabel");
        hunie_[t] = scene->find_child(item_[t], "TraitsItemHunieIcon");
        // As the PC's traits item: the label and icon's places as laid out, less 8.
        cost_x_[t] = cost_[t] >= 0 ? scene->anim(cost_[t])->x - 8 : 0;
        hunie_x_[t] = hunie_[t] >= 0 ? scene->anim(hunie_[t])->x - 8 : 0;
        for (int k = 0; k < kMaxLevel; ++k) {
            std::snprintf(path, sizeof path, "TraitsItemMeter%d", k);
            meter_[t][k] = scene->find_child(item_[t], path);
        }
    }
    page_dy_ = 0; // (measured once the scene has been placed: place())
    for (int k = 0; k < kPages; ++k) {
        std::snprintf(path, sizeof path, "TraitsDotOn%d", k);
        dot_on_[k] = scene->find(path);
        std::snprintf(path, sizeof path, "TraitsDotOff%d", k);
        dot_off_[k] = scene->find(path);
    }
    page_ = 0;
    offset_ = 0;
    scene->set_hidden(root_, true);
    place();
    return true;
}

void TraitsApp::set_hidden(bool hidden) {
    if (root_ >= 0) scene_->set_hidden(root_, hidden);
}

void TraitsApp::refresh(const int levels[kTraits], const char* const icons[kTraits], int hunie) {
    Scene& s = *scene_;
    for (int t = 0; t < kTraits; ++t) {
        const int level = levels[t];
        if (icons[t] && icons[t][0]) s.set_sprite(icon_[t], icons[t]);
        s.set_hidden(icon_[t], !icons[t] || !icons[t][0]);
        const int cost = price(level);
        if (cost >= 0) {
            // The PC's currency format, and the PC's nudge by the
            // text's length.
            char text[16];
            if (cost >= 1000) std::snprintf(text, sizeof text, "%d,%03d", cost / 1000, cost % 1000);
            else std::snprintf(text, sizeof text, "%d", cost);
            s.set_text(cost_[t], text);
            const int len = static_cast<int>(std::strlen(text));
            const int n5 = len < 5 ? len : 5, n4 = len < 4 ? len : 4;
            if (NodeAnim* a = s.anim(cost_[t])) a->x = cost_x_[t] + static_cast<float>(n5 * (9 - n5));
            if (NodeAnim* a = s.anim(hunie_[t])) {
                a->x = hunie_x_[t] - static_cast<float>(n5 * (9 - n4));
                a->alpha = 1;
            }
            if (looks_) looks_->set_enabled(slot_[t], cost <= hunie);
        } else {
            s.set_text(cost_[t], "MAXED");
            if (NodeAnim* a = s.anim(cost_[t])) a->x = cost_x_[t] + 8;
            if (NodeAnim* a = s.anim(hunie_[t])) a->alpha = 0;
            if (looks_) looks_->set_enabled(slot_[t], false);
        }
        for (int k = 0; k < kMaxLevel; ++k) {
            if (NodeAnim* a = s.anim(meter_[t][k])) a->alpha = k < level ? 1.0f : 0.0f;
        }
    }
}

void TraitsApp::set_page(int page) {
    page_ = page < 0 ? 0 : page >= kPages ? kPages - 1 : page;
    for (int k = 0; k < kPages; ++k) {
        scene_->set_hidden(dot_on_[k], k != page_);
        scene_->set_hidden(dot_off_[k], k == page_);
    }
    place();
}

void TraitsApp::set_offset(float px) {
    offset_ = px;
    place();
}

void TraitsApp::place() {
    // The page shown `offset_` px across; while it's moved, the other beside
    // it on the side it comes from (the phone's window clips both).
    // Page 2's items (4..7, the PC's two lower rows) drawn where page 1's
    // are: how far apart they are as laid out, measured before any is moved.
    if (page_dy_ == 0) {
        float x0 = 0, y0 = 0, x4 = 0, y4 = 0;
        scene_->screen_position(item_[0], &x0, &y0);
        scene_->screen_position(item_[kPerPage], &x4, &y4);
        page_dy_ = y4 - y0;
    }
    for (int t = 0; t < kTraits; ++t) {
        const int page = t / kPerPage;
        const bool shown = page == page_;
        const bool beside = !shown && offset_ != 0 && (offset_ < 0 ? page == page_ + 1 : page == page_ - 1);
        scene_->set_hidden(item_[t], !shown && !beside);
        if (NodeAnim* a = scene_->anim(item_[t])) {
            a->ox = offset_ + static_cast<float>(page - page_) * kPageWidth;
            a->oy = page == 1 ? -page_dy_ : 0;
        }
    }
}

int TraitsApp::item_at(float x, float y) const {
    if (root_ < 0 || scene_->hidden(root_)) return -1;
    for (int t = page_ * kPerPage; t < (page_ + 1) * kPerPage; ++t) {
        float sx = 0, sy = 0;
        scene_->screen_position(slot_[t], &sx, &sy);
        if (x >= sx - kSlotHalf && x < sx + kSlotHalf && y >= sy - kSlotHalf && y < sy + kSlotHalf) return t;
    }
    return -1;
}

} // namespace nectar::core
