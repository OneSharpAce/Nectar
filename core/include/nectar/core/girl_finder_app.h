#pragma once
// The phone's Girl Finder app: the PC's Girl Finder and its icons. Each girl
// you know (met, or heard of: her silhouette) has an icon, in the PC's order
// (icon N is girl id N + 1); the one you're with and any with nowhere to be
// ("out of town" / "asleep" notes) are disabled. Laid out (Layout::Fit, the
// game's) 4 across, up to 3 rows, scaled to the phone's view (the PC's 3
// across by 4 at full size needs twice the height): rows filled in order, a
// short last row centred, as the PC centres its own. The game and
// nectar-preview (--finder) both draw it with this code. The Girls app (the
// PC's profiles app: met girls only, none disabled, a tap opens her profile)
// is the same grid: bind it to that app.

#include "nectar/core/scene.h"

#include <string>

namespace nectar::core {

class GirlFinderApp {
public:
    static constexpr int kIcons = 12; // the PC's icon count

    enum class Note { None, Out, Asleep };
    struct Entry {
        bool shown = false;   // met or heard of (her met status)
        bool unknown = false; // heard of only: her silhouette
        bool enabled = false; // can be travelled to
        Note note = Note::None;
        std::string name;     // her first name, lower case (icon sprites: <name>_full...)
        std::string place;    // where she is (the tooltip: the place's full name)
    };

    // How the icons are laid out (the PC's 3 x 4 fitted to the view would be
    // too small): Fit (the default), 4 across up to 3 rows at 0.62; Scroll,
    // the PC's 3 across at its size, the list dragged; Pages, 3 x 2 a page at
    // 0.9; Labels, 3 across at Fit's size, each with her place under her in
    // the travel card's title bar pill, the list scrolled.
    enum class Layout { Fit, Scroll, Pages, Labels };
    void set_layout(Layout layout) { layout_ = layout; }
    // Scroll: how far down (its units, kept within the list); Pages: the page.
    void scroll_to(float units);
    float scroll() const { return scroll_; }
    void set_page(int page);
    int page() const { return page_; }
    int pages() const { return pages_; }

    // The Girl Finder by default; the Girls app with `app` "GirlProfilesCellApp",
    // its container "GirlProfilesIconsContainer" and icons "GirlProfilesIcon".
    bool bind(Scene* scene, const char* app = "GirlFinderCellApp", const char* container = "GirlFinderIconsContainer",
              const char* icon = "GirlFinderIcon");
    bool bound() const { return root_ >= 0; }
    // The icons as the PC's Girl Finder lays them out; `busy`: the PC's
    // NotGoodTimeToTravel note over them all (disabled). None shown: the
    // NoGirlsYet note.
    void fill(const Entry (&entries)[kIcons], bool busy);
    void show(bool shown);
    // The icon (0..11) under (x, y) (bottom px), shown and enabled, or -1.
    int icon_at(float x, float y) const;
    // The icon pressed, or -1 for none: the PC's over look (its _over art)
    // and its down look (0.025 smaller), a touch being both.
    void press(int icon);
    // An icon's node (its tooltip's anchor).
    int icon_node(int icon) const { return icon >= 0 && icon < kIcons ? icons_[icon] : -1; }
    const std::string& sprite(int icon) const { return sprites_[icon >= 0 && icon < kIcons ? icon : 0]; } // its look as filled

private:
    Scene* scene_ = nullptr;
    int root_ = -1, container_ = -1, error_ = -1, error_label_ = -1, error_overlay_ = -1, error_background_ = -1;
    int icons_[kIcons] = {}, notes_[kIcons] = {};
    int pills_[kIcons] = {}, labels_[kIcons] = {}; // Labels: her place's pill and text (layout GirlFinderPlace*; -1 none)
    bool enabled_[kIcons] = {}, shown_[kIcons] = {};
    std::string sprites_[kIcons]; // each icon's look as filled (its _over: this + "_over")
    float error_label_y_ = 0, error_background_y_ = 0;
    int count_ = 0;
    bool busy_ = false;
    Layout layout_ = Layout::Fit;
    float scroll_ = 0, content_ = 0;
    int page_ = 0, pages_ = 1;
    int slot_[kIcons] = {}; // each shown icon's place in the order (row by row)
    void place();
};

} // namespace nectar::core
