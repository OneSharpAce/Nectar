#include "nectar/core/girl_finder_app.h"
#include "nectar/core/game_text.h"

#include "nectar/platform/gfx.h"

#include <cstdio>

namespace nectar::core {

namespace {
// The PC's spacing (its Girl Finder: 136 across, 148 down) and an
// icon's height (162). Fit: 4 across at the scale that fits 3 rows in the
// 291 units of app the phone shows; Scroll: the PC's 3 across at its size;
// Pages: 3 x 2 at 0.9.
constexpr float kStepX = 136, kStepY = 148, kIconH = 162, kVisible = 291, kMargin = 8;
struct Grid {
    int columns, rows_per_page; // 0: no pages
    float scale;
    float step_x = kStepX, step_y = kStepY; // between icons (the container's units)
};
// Labels: the pill under a portrait (its middle below the icon's, the
// container's units) and the row's added height for it.
constexpr float kPillY = 108, kPillRoom = 82;
Grid grid_of(GirlFinderApp::Layout l) {
    switch (l) {
        case GirlFinderApp::Layout::Scroll: return {3, 0, 1.0f};
        case GirlFinderApp::Layout::Pages: return {3, 2, 0.9f};
        case GirlFinderApp::Layout::Labels: return {3, 0, 0.62f, 290, kStepY + kPillRoom};
        default: return {4, 0, 0.62f};
    }
}
// The middle of what the phone shows of the app (its units: 12 down to 303;
// the PC's container sits mid-way down its 584, at 304), across its middle.
constexpr float kCentreX = 262, kCentreY = 12 + 291 * 0.5f;
// The error box raised to the middle of the phone's view (as Messages').
constexpr float kErrorRaise = (584 - 291) * 0.5f;
constexpr float kDownScale = 0.975f; // the PC's button down transition (-0.025)
constexpr float kNoteAlpha = 0.62f;  // the PC's note alpha on an icon
} // namespace

bool GirlFinderApp::bind(Scene* scene, const char* app, const char* container, const char* icon) {
    scene_ = scene;
    Scene& s = *scene;
    char path[96];
    std::snprintf(path, sizeof path, "CellPhone/CellAppWindow/UICellApps/%s", app);
    root_ = s.find_path(path);
    container_ = root_ >= 0 ? s.find_child(root_, container) : -1;
    if (container_ < 0) {
        root_ = -1;
        return false;
    }
    error_ = s.find_path("CellPhone/CellAppWindow/CellAppError");
    error_label_ = error_ >= 0 ? s.find_child(error_, "CellAppErrorLabel") : -1;
    error_overlay_ = error_ >= 0 ? s.find_child(error_, "CellAppErrorOverlay") : -1;
    error_background_ = error_ >= 0 ? s.find_child(error_, "CellAppErrorBackground") : -1;
    if (const NodeAnim* a = s.anim(error_label_)) error_label_y_ = a->y;
    if (const NodeAnim* a = s.anim(error_background_)) error_background_y_ = a->y;
    for (int i = 0; i < kIcons; ++i) {
        char name[32];
        std::snprintf(name, sizeof name, "%s%d", icon, i);
        icons_[i] = s.find_child(container_, name);
        notes_[i] = icons_[i] >= 0 ? s.find_child(icons_[i], "GirlFinderIconNote") : -1;
        std::snprintf(name, sizeof name, "GirlFinderPlacePill%d", i);
        pills_[i] = icons_[i] >= 0 ? s.find_child(icons_[i], name) : -1;
        std::snprintf(name, sizeof name, "GirlFinderPlaceLabel%d", i);
        labels_[i] = icons_[i] >= 0 ? s.find_child(icons_[i], name) : -1;
        s.set_hidden(pills_[i], true);
        s.set_hidden(labels_[i], true);
    }
    return true;
}

void GirlFinderApp::fill(const Entry (&entries)[kIcons], bool busy) {
    if (!bound()) return;
    Scene& s = *scene_;
    int shown = 0;
    for (const Entry& e : entries) shown += e.shown ? 1 : 0;
    count_ = shown;
    busy_ = busy;
    int n = 0;
    for (int i = 0; i < kIcons; ++i) {
        const Entry& e = entries[i];
        const int icon = icons_[i];
        shown_[i] = e.shown;
        enabled_[i] = e.shown && e.enabled && !busy;
        s.set_hidden(icon, !e.shown);
        if (!e.shown || icon < 0) continue;
        slot_[i] = n++;
        // Her icon: the silhouette if only heard of, the disabled look when
        // she can't be travelled to.
        std::string sprite = e.name + (e.unknown ? "_unknown" : "_full");
        if (!enabled_[i]) sprite += "_disabled";
        s.set_sprite(icon, sprite.c_str());
        sprites_[i] = sprite;
        // Labels: her place under her (none when she's nowhere to be).
        const bool labelled = layout_ == Layout::Labels && !e.place.empty();
        s.set_hidden(pills_[i], !labelled);
        s.set_hidden(labels_[i], !labelled);
        if (labelled) s.set_text(labels_[i], e.place.c_str());
        // Out of town / asleep (only on a disabled icon that isn't hers).
        s.set_hidden(notes_[i], e.note == Note::None);
        if (e.note != Note::None) {
            s.set_sprite(notes_[i], e.note == Note::Out ? "cell_app_finder_icon_note_out" : "cell_app_finder_icon_note_asleep");
            if (NodeAnim* a = s.anim(notes_[i])) a->alpha = kNoteAlpha;
        }
    }
    const Grid g = grid_of(layout_);
    const int per_page = g.rows_per_page ? g.columns * g.rows_per_page : kIcons;
    pages_ = shown > 0 ? (shown + per_page - 1) / per_page : 1;
    page_ = 0;
    scroll_ = 0;
    place();
}

void GirlFinderApp::place() {
    // Row by row, a short last row centred (as the PC centres its own); the
    // grid centred in the view, or (Scroll) from its top, moved by the scroll.
    Scene& s = *scene_;
    const Grid g = grid_of(layout_);
    const int per_page = g.rows_per_page ? g.columns * g.rows_per_page : kIcons;
    const int first = g.rows_per_page ? page_ * per_page : 0;
    const int on = count_ - first < per_page ? count_ - first : per_page; // icons laid out now
    const int rows = on > 0 ? (on + g.columns - 1) / g.columns : 0;
    const float last_h = kIconH + (layout_ == Layout::Labels ? kPillRoom : 0);
    content_ = rows > 0 ? (static_cast<float>(rows - 1) * g.step_y + last_h + 2 * kMargin) * g.scale : 0;
    float top_row_y; // the first row's middle (app units)
    if ((layout_ == Layout::Scroll || layout_ == Layout::Labels) && content_ > kVisible) {
        top_row_y = 12 + (kMargin + kIconH * 0.5f) * g.scale - scroll_;
    } else {
        top_row_y = kCentreY - static_cast<float>(rows - 1) * 0.5f * g.step_y * g.scale;
    }
    // (Its scale is the layout's: layouts/location.txt GirlFinderIconsContainer,
    // which the converter sizes the icons by; set here too it would double:
    // the icons a third of the PC's size.)
    if (NodeAnim* a = s.anim(container_)) {
        a->x = kCentreX;
        a->y = top_row_y;
    }
    for (int i = 0; i < kIcons; ++i) {
        if (!shown_[i] || icons_[i] < 0) continue;
        const int k = slot_[i] - first;
        const bool here = k >= 0 && k < on;
        s.set_hidden(icons_[i], !here);
        if (!here) continue;
        const int row = k / g.columns, col = k % g.columns;
        const int in_row = row < rows - 1 ? g.columns : on - row * g.columns;
        if (NodeAnim* a = s.anim(icons_[i])) {
            a->x = (static_cast<float>(col) - static_cast<float>(in_row - 1) * 0.5f) * g.step_x;
            a->y = static_cast<float>(row) * g.step_y;
        }
    }
}

void GirlFinderApp::scroll_to(float units) {
    const float most = content_ > kVisible ? content_ - kVisible : 0;
    scroll_ = units < 0 ? 0 : units > most ? most : units;
    if (bound()) place();
}

void GirlFinderApp::set_page(int page) {
    page_ = page < 0 ? 0 : page >= pages_ ? pages_ - 1 : page;
    if (bound()) place();
}

void GirlFinderApp::show(bool shown) {
    if (!bound()) return;
    Scene& s = *scene_;
    s.set_hidden(root_, !shown);
    press(-1);
    if (error_ < 0) return;
    // NotGoodTimeToTravel (over the icons, its overlay at half) or
    // NoGirlsYet (no overlay, its box at 0.32), as the PC's app error box.
    const bool error = shown && (count_ == 0 || busy_);
    s.set_hidden(error_, !error);
    if (!error) return;
    const bool overlay = count_ > 0;
    s.set_text(error_label_, overlay ? game_text(GameText::NotGoodTimeToTravel) : game_text(GameText::NoGirlsYet));
    if (NodeAnim* a = s.anim(error_overlay_)) a->alpha = overlay ? 0.5f : 0.0f;
    if (NodeAnim* a = s.anim(error_background_)) a->alpha = overlay ? 0.5f : 0.32f, a->y = error_background_y_ - kErrorRaise;
    if (NodeAnim* a = s.anim(error_label_)) a->alpha = 1, a->y = error_label_y_ - kErrorRaise;
}

int GirlFinderApp::icon_at(float x, float y) const {
    if (!bound()) return -1;
    const int hit = scene_->hit_test(gfx::Screen::Bottom, x, y);
    for (int i = 0; i < kIcons; ++i) {
        if (hit >= 0 && (hit == icons_[i] || hit == notes_[i]) && enabled_[i]) return i;
    }
    return -1;
}

void GirlFinderApp::press(int icon) {
    for (int i = 0; i < kIcons; ++i) {
        if (!shown_[i]) continue;
        const bool down = i == icon && enabled_[i];
        if (NodeAnim* a = scene_->anim(icons_[i])) a->sx = a->sy = down ? kDownScale : 1.0f;
        scene_->set_sprite(icons_[i], (down ? sprites_[i] + "_over" : sprites_[i]).c_str());
    }
}

} // namespace nectar::core
