#pragma once
// Her profile in the phone: the PC's profile app and its tabs (preferences,
// details, collection slots, style switches, photos), in a layout of
// Nectar's own: her picture, hearts, food and drink on the top screen (the
// phone grown upward), the tab label at the bottom, each tab's pages side by
// side, turned by swipes (core/swipe.h) or the owner's buttons, pink dots for
// the page. Preferences 2 x 2 and Details 3 x 2 at the
// PC's box size, Collection 4 x 2 on 3 pages, Style one panel a page
// (hair, outfit), Photos one page (2 x 2; Audrey's added photo makes 3 + 2).
// The game and nectar-preview (--profile) both draw it with this code.

#include "nectar/core/button_looks.h"
#include "nectar/core/scene.h"

#include <string>
#include <vector>

namespace nectar::core {

struct GirlDef;
struct GalleryGirl;

class ProfileApp {
public:
    enum Tab { kPreferences, kDetails, kCollection, kStyle, kPhotos, kTabs };
    static constexpr int kPrefs = 8;       // the PC's preference kinds
    static constexpr int kDetailBoxes = 12;   // the PC's detail kinds
    static constexpr int kSlots = 24;      // the PC's collection size
    static constexpr int kStyles = 6;      // the PC's style switches
    static constexpr int kPhotoSlots = 5;  // the PC's 4 thumbnails and Audrey's added one
    static constexpr int kMaxPages = 3;
    static constexpr float kPageWidth = 300; // px between pages side by side

    // What the page shows, as the PC's profile app and its parts fill it.
    struct Data {
        std::string name; // her first name in lower case: her icon is <name>_full
        int relationship = 1, appetite = 0, inebriation = 0; // her stats' meters
        std::string preferences[kPrefs];                     // the preference boxes' values
        std::string most_trait, least_trait;                 // lower case: cell_app_upgrades_trait_icons_<trait>
        std::string detail_titles[kDetailBoxes];                 // "" keeps the PC's (detail 2: a secret girl's title, else the usual one)
        std::string details[kDetailBoxes];                       // "???" / "---" already in place
        float detail_alpha[kDetailBoxes] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}; // 0.64 unknown, 0.5 hidden
        std::string slot_icons[kSlots];                      // her collection's items' icons ("" none)
        bool collected[kSlots] = {};
        bool buyable[kSlots] = {};      // a slot's button enabled
        bool slot_tooltip[kSlots] = {}; // its tooltip can show
        struct Style {
            std::string label;
            bool unlocked = false;
        };
        Style styles[2][kStyles]; // [0] hairstyles, [1] outfits (the style switches)
        int selected[2] = {-1, -1}; // the switch of her current hairstyle / outfit, or -1
        int photos = 4;             // thumbnails shown (5: Audrey's added photo, uncensored)
        bool earned[kPhotoSlots] = {};
        std::string small[kPhotoSlots]; // each earned photo's small sprite (her sheet's)
        int variants[kPhotoSlots] = {}; // its alternates' buttons (as the PC's photo gallery: 0 none)
    };

    // Everything Data is made from (the girl, her photos, the save), so the
    // game and the preview fill it alike.
    struct Source {
        const GirlDef* girl = nullptr;
        const GalleryGirl* photos = nullptr;       // photos.txt (+ bonus.txt) for her, or none
        std::vector<std::string> collection_icons; // her collection's items' icon sprites, in order
        std::vector<int> collection_types;         // and their item types
        int relationship = 1, appetite = 0, inebriation = 0;
        unsigned details_known = 0;          // a bit per detail, in the PC's order
        bool hide_details = false;           // all hidden while she quizzes you, as the PC
        std::vector<int> collected;          // her save's collection: indexes into her collection
        std::vector<int> photos_earned;      // indexes into her own photos
        bool bonus_earned = false;           // her added photo unlocked (the gallery's rule)
        int hairstyle = 0, outfit = 0;       // her chosen hairstyle / outfit (the save)
        std::vector<int> unlocked_hairstyles, unlocked_outfits;
        bool censored = false;
        bool female = false;       // the female player: half the alternates
        bool ending_shown = false; // the ending seen (the save): every slot's tooltip
        bool can_buy = false;      // not in a puzzle, the ending seen, room in the inventory, 10,000 hunie
    };
    static Data make_data(const Source& src);
    // As the PC titleizes a name: "_" to spaces, each word capitalized, the rest lower.
    static std::string titleize(const std::string& s);

    bool bind(Scene* scene, ButtonLooks* looks);
    bool bound() const { return root_ >= 0; }
    int root() const { return root_; }
    void fill(const Data& data);
    // Shown (the phone on her profile) or not: the app and its top-screen parts.
    void show(bool shown);
    bool shown() const { return shown_; }
    // The phone `d` px below its open place (opening / closing), or not
    // shown at all: the grown top's parts come along (the rest is inside
    // the phone).
    void set_rise(float d, bool phone_shown);
    // Its top-screen parts hidden (a photo shows there instead).
    void hide_top(bool hidden);
    // The phone's drifting tile (units, 0..99), on the grown top too.
    void set_drift(float units);

    // As the PC's profile app refreshes: the tab's contents and label; the page
    // shown (0 first) and the dots.
    void set_tab(int tab, int page = 0);
    int tab() const { return tab_; }
    int page() const { return page_; }
    int pages() const { return pages(tab_); }
    int pages(int tab) const;
    // The pages moved by a swipe (px; the next page comes in from the right
    // for a negative offset).
    void set_offset(float px);

    // Her small photos' sheet (lazy, a sheet per girl), loaded while the
    // profile shows; false and `error` if it isn't there.
    bool load_photos(char* error, std::size_t error_size);
    void unload_photos();

    // A style switch pressed: its look and her choice (kind 0 hair,
    // 1 outfit).
    void select_style(int kind, int index);

    // Under (x, y) on the bottom screen: a tab arrow (0 left, 1 right), a
    // collection slot (0..23), a style switch (kind * kStyles + index), a
    // photo (0..4); -1 for none. Only what the tab shows.
    int arrow_at(float x, float y) const;
    const int* dots_on() const { return dots_on_; }   // the page dots (core/page_dots.h)
    const int* dots_off() const { return dots_off_; }
    int slot_at(float x, float y) const;
    int style_at(float x, float y) const;
    int photo_at(float x, float y) const;
    int slot_node(int slot) const { return slot >= 0 && slot < kSlots ? slots_[slot].node : -1; }
    int arrow_node(int k) const { return k == 0 || k == 1 ? arrows_[k] : -1; }
    int switch_node(int kind, int k) const { return kind >= 0 && kind < 2 && k >= 0 && k < kStyles ? switches_[kind][k].node : -1; }
    // The open photo's variant buttons (the PC gallery's alt buttons), one
    // for each of its Data::variants, `shown` dimmed, in a column right of
    // the photos; hidden while no photo with variants is open.
    void show_variants(int photo, int shown);
    void hide_variants();
    int variant_at(float x, float y) const; // 0.. or -1
    int variants_shown() const { return variant_count_; }
    int variant_node(int k) const { return k >= 0 && k < 4 ? alts_[k] : -1; }
    int photo_node(int photo) const { return photo >= 0 && photo < kPhotoSlots ? photos_[photo].frame : -1; }
    const Data& data() const { return data_; }

private:
    struct Box {
        int node = -1, title = -1, label = -1;
    };
    struct Slot {
        int node = -1, icon = -1;
    };
    struct Photo {
        int frame = -1, art = -1; // the PC's slot (its empty frame) and ours over it
    };
    Scene* scene_ = nullptr;
    ButtonLooks* looks_ = nullptr;
    int root_ = -1, icon_ = -1, stats_ = -1, header_ = -1, arrows_[2] = {-1, -1};
    int tabs_[kTabs] = {-1, -1, -1, -1, -1};
    Box prefs_[kPrefs], details_[kDetailBoxes];
    int trait_icons_[2] = {-1, -1};
    float trait_dx_[2] = {}, trait_dy_[2] = {}; // their offsets from the first two boxes (the PC's)
    int slots_container_ = -1;
    Slot slots_[kSlots];
    int style_panels_[2] = {-1, -1};
    Box switches_[2][kStyles];
    Photo photos_[kPhotoSlots];
    float photo_step_[2] = {}; // the PC's 2 x 2 spacing (px)
    int dots_on_[kMaxPages] = {-1, -1, -1}, dots_off_[kMaxPages] = {-1, -1, -1};
    int top_parts_[4] = {-1, -1, -1, -1}; // the grown phone's top strip, its rims and background (top screen)
    int top_tile_ = -1; // ProfTopTile: the drifting tile over the top (a child of ProfTopBg)
    int alts_[4] = {-1, -1, -1, -1}; // the variant buttons
    int variant_count_ = 0, variant_shown_ = -1;
    int meters_[3][12] = {};
    int meter_count_[3] = {5, 12, 12};
    Data data_;
    bool shown_ = false, photos_loaded_ = false, top_hidden_ = false, phone_shown_ = true;
    void show_top();
    int tab_ = 0, page_ = 0;
    float offset_ = 0;
    void place();
    void place_photos();
    bool under(int node, float x, float y, float half_w, float half_h) const;
};

} // namespace nectar::core
