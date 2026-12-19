#include "nectar/core/profile_app.h"
#include "nectar/core/game_text.h"

#include "nectar/core/gallery_screen.h"
#include "nectar/core/girl.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace nectar::core {

namespace {

constexpr const char* kApp = "CellPhone/CellAppWindow/UICellApps/GirlProfileCellApp";

// The layout (Nectar's own, core/profile_app.h), bottom px. Rows 87
// units apart (0.573 px a unit down), the first under the phone's header.
constexpr float kUnitX = 0.568008f, kUnitY = 0.573333f;
constexpr float kRowY = 70.0f, kRowStep = 87 * kUnitY;
constexpr float kPrefStep = (247 + 6) * kUnitX;   // the PC's preference box (247 units) and a gap
constexpr float kDetailStep = (161 + 5) * kUnitX; // the PC's detail box (161 units) and a gap
constexpr float kSlotStep = 80 * 1.25f;           // the PC's slot spacing (units) at 1.25 (the layout's)
constexpr float kSlotY = 78.0f;
constexpr float kStyleY = 88.0f;                  // each style panel's centre (at 0.95, the layout's)
constexpr float kPhotosY = 103.5f;                // the photos' two rows' middle
constexpr float kPhotoHalfW = 38.0f, kPhotoHalfH = 30.5f; // a small photo's half size (76 x 61 px)
constexpr float kDotY = 160.0f, kDotStep = 12.0f, kDotX = 160.0f - 8.1f; // the dots' line (the Inventory's)
constexpr float kCentreX = 160.0f;

// The PC's enums, as its preference boxes titleize them.
const char* const kGiftTypes[] = {"ACADEMY", "TOYS", "FITNESS", "RAVE", "SPORTS", "ARTIST",
                                  "BAKING", "YOGA", "DANCER", "AQUARIUM", "SCUBA", "GARDEN"};
const char* const kUniqueTypes[] = {"CHEERLEADER", "JAPAN", "MEXICO", "NARCOTICS", "TRAVEL", "GAMING",
                                    "FESTIVE", "NATURE", "SEX_TOYS", "CAT_TOYS", "OUTERSPACE", "GEMSTONES"};
const char* const kFoodTypes[] = {"BREAKFAST", "DESSERT", "FRUIT", "VEGGIES", "CANDY", "JUNK_FOOD"};
const char* const kTolerances[] = {"LOW", "NORMAL", "HIGH", "INSANELY_HIGH"};
constexpr int kItemGift = 2; // the PC's gift item type

template <std::size_t N>
std::string enum_name(const char* const (&names)[N], int v) {
    return v >= 0 && v < static_cast<int>(N) ? ProfileApp::titleize(names[v]) : std::string("?");
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool contains(const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); }

} // namespace

std::string ProfileApp::titleize(const std::string& s) {
    std::string out;
    bool start = true;
    for (char c : s) {
        if (c == '_') c = ' ';
        if (c == ' ') {
            out += ' ';
            start = true;
            continue;
        }
        out += static_cast<char>(start ? std::toupper(static_cast<unsigned char>(c)) : std::tolower(static_cast<unsigned char>(c)));
        start = false;
    }
    return out;
}

ProfileApp::Data ProfileApp::make_data(const Source& src) {
    Data d;
    if (!src.girl) return d;
    const GirlDef& g = *src.girl;
    d.name = lower(g.name);
    d.relationship = src.relationship;
    d.appetite = src.appetite;
    d.inebriation = src.inebriation;

    // The preference boxes (in the PC's order; the PC shows her loved gift
    // type in its unique-gift box and her unique type in the loved-gift box,
    // whose titles say so).
    d.preferences[0] = g.most_trait.empty() ? "?" : titleize(g.most_trait);
    d.preferences[1] = g.least_trait.empty() ? "?" : titleize(g.least_trait);
    d.preferences[2] = enum_name(kGiftTypes, g.loves_gift);
    d.preferences[3] = enum_name(kUniqueTypes, g.unique_gift);
    d.preferences[4] = enum_name(kGiftTypes, g.likes_gift1) + ", " + enum_name(kGiftTypes, g.likes_gift2);
    d.preferences[5] = enum_name(kFoodTypes, g.loves_food) + ", " + enum_name(kFoodTypes, g.likes_food);
    d.preferences[6] = g.drink.empty() ? "?" : titleize(g.drink);
    d.preferences[7] = enum_name(kTolerances, g.alcohol_tolerance);
    d.most_trait = lower(g.most_trait);
    d.least_trait = lower(g.least_trait);

    // The detail boxes.
    for (int k = 0; k < kDetailBoxes; ++k) {
        // Detail 2: a secret girl's title, else the PC's usual one (set both
        // ways, or a girl after Kyu or Venus kept the secret girls' title).
        if (k == 2) d.detail_titles[k] = g.secret ? "Homeworld" : "Education";
        if (src.hide_details) {
            d.details[k] = "---";
            d.detail_alpha[k] = 0.5f;
        } else if (src.details_known & (1u << k)) {
            d.details[k] = g.details[k];
        } else {
            d.details[k] = "???";
            d.detail_alpha[k] = 0.64f;
        }
    }

    // The collection slots: their items, buttons and tooltips, as the PC.
    for (int k = 0; k < kSlots; ++k) {
        if (k < static_cast<int>(src.collection_icons.size())) d.slot_icons[k] = src.collection_icons[static_cast<std::size_t>(k)];
        d.collected[k] = contains(src.collected, k);
        const int type = k < static_cast<int>(src.collection_types.size()) ? src.collection_types[static_cast<std::size_t>(k)] : -1;
        d.buyable[k] = !d.slot_icons[k].empty() && type == kItemGift && src.can_buy;
        d.slot_tooltip[k] = !d.slot_icons[k].empty() && (d.collected[k] || src.ending_shown);
    }

    // The style switches: her styles, "???" while locked; past them the
    // Random choice, open once she has two unlocked. Her current one selected.
    for (int kind = 0; kind < 2; ++kind) {
        const std::vector<std::string>& names = kind == 0 ? g.hairstyle_names : g.outfit_names;
        const std::vector<int>& unlocked = kind == 0 ? src.unlocked_hairstyles : src.unlocked_outfits;
        const int current = kind == 0 ? src.hairstyle : src.outfit;
        for (int k = 0; k < kStyles; ++k) {
            Data::Style& s = d.styles[kind][k];
            if (k >= static_cast<int>(names.size())) {
                s.label = game_text(GameText::Random);
                s.unlocked = unlocked.size() > 1;
            } else if (contains(unlocked, k)) {
                s.label = names[static_cast<std::size_t>(k)];
                s.unlocked = true;
            } else {
                s.label = "???";
            }
            if (s.unlocked && k == current) d.selected[kind] = k;
        }
    }

    // The profile app's photos: each earned one's small sprite (the
    // censored one for a photo with alternates when censored). Her added
    // photo (bonus.txt) only uncensored, earned by the gallery's rule.
    if (src.photos) {
        int n = 0;
        for (const GalleryPhoto& p : src.photos->photos) {
            if (n >= kPhotoSlots || p.cover) continue;
            if (p.bonus && src.censored) continue;
            const int own = n;
            const bool earned = p.bonus ? src.bonus_earned : contains(src.photos_earned, own);
            if (!p.small.empty()) {
                d.small[n] = p.small[p.has_alts && src.censored && p.small.size() > 1 ? 1 : 0];
            }
            d.earned[n] = earned && !d.small[n].empty();
            // As the PC's photo gallery: alternates only uncensored; half
            // for the female player (Mathf.RoundToInt of an integer division).
            if (p.has_alts && !src.censored) d.variants[n] = src.female ? p.alt_count / 2 : p.alt_count;
            ++n;
        }
        d.photos = std::max(4, n);
    }
    return d;
}

// ---- Binding and filling --------------------------------------------------

bool ProfileApp::bind(Scene* scene, ButtonLooks* looks) {
    scene_ = scene;
    looks_ = looks;
    Scene& s = *scene;
    root_ = s.find_path(kApp);
    if (root_ < 0) return false;
    auto child = [&](int parent, const char* name) { return s.find_child(parent, name); };
    icon_ = child(root_, "GirlProfileIcon");
    stats_ = child(root_, "GirlProfileGirlLiveStats");
    header_ = child(root_, "GirlProfileTabHeader");
    arrows_[0] = child(root_, "GirlProfileArrowLeft");
    arrows_[1] = child(root_, "GirlProfileArrowRight");
    static const char* const kTabNames[kTabs] = {"GirlProfileTabPreferences", "GirlProfileTabDetails",
                                                 "GirlProfileTabCollection", "GirlProfileTabStyle", "GirlProfileTabPhotos"};
    for (int t = 0; t < kTabs; ++t) tabs_[t] = child(root_, kTabNames[t]);
    char name[64];
    for (int k = 0; k < kPrefs; ++k) {
        std::snprintf(name, sizeof name, "GirlProfilePreference%d", k);
        prefs_[k].node = child(tabs_[kPreferences], name);
        prefs_[k].title = child(prefs_[k].node, "GirlProfilePreferenceTitle");
        prefs_[k].label = child(prefs_[k].node, "GirlProfilePreferenceLabel");
    }
    trait_icons_[0] = child(tabs_[kPreferences], "GirlProfileMostTraitIcons");
    trait_icons_[1] = child(tabs_[kPreferences], "GirlProfileLeastTraitIcons");
    for (int k = 0; k < kDetailBoxes; ++k) {
        std::snprintf(name, sizeof name, "GirlProfileDetail%d", k);
        details_[k].node = child(tabs_[kDetails], name);
        details_[k].title = child(details_[k].node, "GirlProfileDetailTitle");
        details_[k].label = child(details_[k].node, "GirlProfileDetailLabel");
    }
    slots_container_ = child(tabs_[kCollection], "GirlProfileTabCollectionSlots");
    for (int k = 0; k < kSlots; ++k) {
        std::snprintf(name, sizeof name, "GirlProfileCollectionSlot%d", k);
        slots_[k].node = child(slots_container_, name);
        slots_[k].icon = child(slots_[k].node, "GirlProfileCollectionSlotItemIcon");
    }
    style_panels_[0] = child(tabs_[kStyle], "GirlProfileStyleHaircut");
    style_panels_[1] = child(tabs_[kStyle], "GirlProfileStyleOutfit");
    for (int kind = 0; kind < 2; ++kind) {
        const int switches = child(style_panels_[kind], "GirlProfileStyleSwitches");
        for (int k = 0; k < kStyles; ++k) {
            std::snprintf(name, sizeof name, "GirlProfileStyleSwitch%d", k);
            switches_[kind][k].node = child(switches, name);
            switches_[kind][k].label = child(switches_[kind][k].node, "GirlProfileStyleSwitchLabel");
        }
    }
    for (int k = 0; k < kPhotoSlots; ++k) {
        std::snprintf(name, sizeof name, k < 4 ? "GirlProfilePhoto%d" : "ProfilePhotoNone%d", k);
        photos_[k].frame = k < 4 ? child(tabs_[kPhotos], name) : s.find(name);
        std::snprintf(name, sizeof name, "ProfilePhoto%d", k);
        photos_[k].art = s.find(name);
    }
    for (int k = 0; k < kMaxPages; ++k) {
        std::snprintf(name, sizeof name, "ProfileDotOn%d", k);
        dots_on_[k] = s.find(name);
        std::snprintf(name, sizeof name, "ProfileDotOff%d", k);
        dots_off_[k] = s.find(name);
    }
    for (int k = 0; k < 4; ++k) {
        std::snprintf(name, sizeof name, "ProfileAlt%d", k);
        alts_[k] = s.find(name);
    }
    top_parts_[0] = s.find("ProfTopStrip");
    top_parts_[1] = s.find("ProfTopSideL");
    top_parts_[2] = s.find("ProfTopSideR");
    top_parts_[3] = s.find("ProfTopBg");
    top_tile_ = s.find("ProfTopTile");
    static const char* const kMeters[3] = {"GirlLiveStatsRelationshipMeter%d", "GirlLiveStatsAppetiteMeter%d",
                                           "GirlLiveStatsInebriationMeter%d"};
    for (int m = 0; m < 3; ++m) {
        for (int k = 0; k < meter_count_[m]; ++k) {
            std::snprintf(name, sizeof name, kMeters[m], k);
            meters_[m][k] = child(stats_, name);
        }
    }

    // Where the PC puts things relative to each other: the trait icons by the
    // first two preference boxes, the photos' spacing.
    s.update();
    for (int k = 0; k < 2; ++k) {
        float bx = 0, by = 0, ix = 0, iy = 0;
        s.screen_position(prefs_[k].node, &bx, &by);
        s.screen_position(trait_icons_[k], &ix, &iy);
        trait_dx_[k] = ix - bx;
        trait_dy_[k] = iy - by;
    }
    float p[3][2] = {};
    for (int k = 0; k < 3; ++k) s.screen_position(photos_[k].frame, &p[k][0], &p[k][1]);
    photo_step_[0] = p[1][0] - p[0][0];
    photo_step_[1] = p[2][1] - p[0][1];
    if (photo_step_[0] <= 0 || photo_step_[1] <= 0) {
        photo_step_[0] = 78.5f; // the layout's
        photo_step_[1] = 63.0f;
    }
    bool ok = icon_ >= 0 && stats_ >= 0 && header_ >= 0 && arrows_[0] >= 0 && arrows_[1] >= 0 && slots_container_ >= 0;
    for (int t : tabs_) ok = ok && t >= 0;
    for (const Photo& ph : photos_) ok = ok && ph.frame >= 0 && ph.art >= 0;
    for (int k = 0; k < kMaxPages; ++k) ok = ok && dots_on_[k] >= 0 && dots_off_[k] >= 0;

    if (!ok) root_ = -1;
    show(false);
    return ok;
}

void ProfileApp::fill(const Data& data) {
    data_ = data;
    Scene& s = *scene_;
    char name[96];
    std::snprintf(name, sizeof name, "%s_full", data.name.c_str());
    s.set_sprite(icon_, name);

    // Her stats: a meter lit for each heart, food or drink.
    const int value[3] = {data.relationship, data.appetite, data.inebriation};
    for (int m = 0; m < 3; ++m) {
        for (int k = 0; k < meter_count_[m]; ++k) {
            if (NodeAnim* a = s.anim(meters_[m][k])) a->alpha = k < value[m] ? 1.0f : 0.0f;
        }
    }

    for (int k = 0; k < kPrefs; ++k) s.set_text(prefs_[k].label, data.preferences[k].c_str());
    const std::string* traits[2] = {&data.most_trait, &data.least_trait};
    for (int k = 0; k < 2; ++k) {
        std::snprintf(name, sizeof name, "cell_app_upgrades_trait_icons_%s", traits[k]->c_str());
        const bool found = !traits[k]->empty() && s.set_sprite(trait_icons_[k], name);
        s.set_hidden(trait_icons_[k], !found);
    }

    for (int k = 0; k < kDetailBoxes; ++k) {
        if (!data.detail_titles[k].empty()) s.set_text(details_[k].title, data.detail_titles[k].c_str());
        s.set_text(details_[k].label, data.details[k].c_str());
        if (NodeAnim* a = s.anim(details_[k].node)) a->group_alpha = data.detail_alpha[k];
    }

    // The collection: her items, those she hasn't given black at 25%.
    for (int k = 0; k < kSlots; ++k) {
        const bool has_icon = !data.slot_icons[k].empty() && s.set_sprite(slots_[k].icon, data.slot_icons[k].c_str());
        s.set_hidden(slots_[k].icon, !has_icon);
        if (NodeAnim* a = s.anim(slots_[k].icon)) {
            const float lit = data.collected[k] ? 1.0f : 0.0f;
            a->tint[0] = a->tint[1] = a->tint[2] = lit;
            a->alpha = data.collected[k] ? 1.0f : 0.25f;
        }
        if (looks_) looks_->set_enabled(slots_[k].node, data.buyable[k]);
    }

    // The style switches: locked ones at half alpha with no look of their
    // own (the PC turns their transitions off); the current one selected
    // (Disabled).
    for (int kind = 0; kind < 2; ++kind) {
        for (int k = 0; k < kStyles; ++k) {
            const Data::Style& st = data.styles[kind][k];
            const Box& b = switches_[kind][k];
            s.set_text(b.label, st.label.c_str());
            if (NodeAnim* a = s.anim(b.node)) a->group_alpha = st.unlocked ? 1.0f : 0.5f;
            if (looks_) {
                looks_->apply(b.node, ButtonState::Normal);
                looks_->set_disabled_flag(b.node, !st.unlocked);
            }
        }
        if (data.selected[kind] >= 0) select_style(kind, data.selected[kind]);
    }

    place_photos();
    place();
}

void ProfileApp::show(bool shown) {
    if (root_ < 0) return;
    shown_ = shown;
    Scene& s = *scene_;
    s.set_hidden(root_, !shown);
    if (!shown) top_hidden_ = false;
    show_top();
    for (int k = 0; k < kMaxPages; ++k) {
        if (!shown) s.set_hidden(dots_on_[k], true), s.set_hidden(dots_off_[k], true);
    }
    if (shown) set_tab(tab_, page_);
    else unload_photos();
    if (!shown) hide_variants();
}

void ProfileApp::show_top() {
    for (int n : top_parts_) scene_->set_hidden(n, !shown_ || top_hidden_ || !phone_shown_);
    for (int n : {icon_, stats_}) scene_->set_hidden(n, top_hidden_);
}

void ProfileApp::hide_top(bool hidden) {
    if (root_ < 0 || hidden == top_hidden_) return;
    top_hidden_ = hidden;
    show_top();
}

void ProfileApp::set_drift(float units) {
    // As the bottom's CellAppScroller: a unit left and up a step, around at
    // a tile (its parent's clip hides the edge).
    if (NodeAnim* a = top_tile_ >= 0 ? scene_->anim(top_tile_) : nullptr) {
        a->x = -units;
        a->y = -units;
    }
}

void ProfileApp::set_rise(float d, bool phone_shown) {
    if (root_ < 0) return;
    if (phone_shown != phone_shown_) {
        phone_shown_ = phone_shown;
        show_top();
    }
    for (int n : top_parts_) {
        if (NodeAnim* a = scene_->anim(n)) a->oy = d;
    }
}

// ---- Tabs and pages ------------------------------------------------------------

int ProfileApp::pages(int tab) const {
    switch (tab) {
    case kPreferences: return 2;
    case kDetails: return 2;
    case kCollection: return 3;
    case kStyle: return 2;
    default: return 1;
    }
}

void ProfileApp::set_tab(int tab, int page) {
    static const char* const kHeaders[kTabs] = {"cell_app_profile_header_preferences", "cell_app_profile_header_details",
                                                "cell_app_profile_header_collection", "cell_app_profile_header_style",
                                                "cell_app_profile_header_photos"};
    tab_ = tab < 0 || tab >= kTabs ? 0 : tab;
    page_ = std::clamp(page, 0, pages(tab_) - 1);
    offset_ = 0;
    if (root_ < 0) return;
    Scene& s = *scene_;
    s.set_sprite(header_, kHeaders[tab_]);
    for (int t = 0; t < kTabs; ++t) s.set_hidden(tabs_[t], t != tab_);
    place();
}

void ProfileApp::set_offset(float px) {
    offset_ = px;
    place();
}

void ProfileApp::place() {
    if (root_ < 0) return;
    Scene& s = *scene_;
    // Each page kPageWidth to the right of the one before; the tab slid so
    // the page shown is in view (plus the swipe).
    const float slide = -static_cast<float>(page_) * kPageWidth + offset_;
    for (int t = 0; t < kTabs; ++t) {
        if (NodeAnim* a = s.anim(tabs_[t])) a->ox = t == kPhotos ? 0 : slide;
    }
    // Only the page in view is drawn, and while it's moved the one coming in
    // beside it (the others cost time off screen).
    auto in_view = [&](int pg) {
        return pg == page_ || (offset_ < 0 && pg == page_ + 1) || (offset_ > 0 && pg == page_ - 1);
    };
    switch (tab_) {
    case kPreferences:
        for (int k = 0; k < kPrefs; ++k) {
            const int pg = k / 4, col = k % 2, row = (k % 4) / 2;
            const float x = kCentreX + (static_cast<float>(col) - 0.5f) * kPrefStep + static_cast<float>(pg) * kPageWidth;
            const float y = kRowY + static_cast<float>(row) * kRowStep;
            s.set_pos(prefs_[k].node, x, y);
            s.set_hidden(prefs_[k].node, !in_view(pg));
            if (k < 2) {
                s.set_pos(trait_icons_[k], x + trait_dx_[k], y + trait_dy_[k]);
                // (fill hides an icon her trait hasn't)
                if (!data_.most_trait.empty() && !data_.least_trait.empty()) s.set_hidden(trait_icons_[k], !in_view(pg));
            }
        }
        break;
    case kDetails:
        for (int k = 0; k < kDetailBoxes; ++k) {
            const int pg = k / 6, col = k % 3, row = (k % 6) / 3;
            s.set_pos(details_[k].node, kCentreX + static_cast<float>(col - 1) * kDetailStep + static_cast<float>(pg) * kPageWidth,
                      kRowY + static_cast<float>(row) * kRowStep);
            s.set_hidden(details_[k].node, !in_view(pg));
        }
        break;
    case kCollection:
        for (int k = 0; k < kSlots; ++k) {
            const int pg = k / 8, col = k % 4, row = (k % 8) / 4;
            s.set_pos(slots_[k].node,
                      kCentreX + (static_cast<float>(col) - 1.5f) * kSlotStep * kUnitX + static_cast<float>(pg) * kPageWidth,
                      kSlotY + static_cast<float>(row) * kSlotStep * kUnitY);
            s.set_hidden(slots_[k].node, !in_view(pg));
        }
        break;
    case kStyle:
        for (int kind = 0; kind < 2; ++kind) {
            s.set_pos(style_panels_[kind], kCentreX + static_cast<float>(kind) * kPageWidth, kStyleY);
            s.set_hidden(style_panels_[kind], !in_view(kind));
        }
        break;
    default:
        break;
    }
    // The dots: one a page, the page shown lit; none for a single page.
    const int n = pages(tab_);
    for (int k = 0; k < kMaxPages; ++k) {
        const bool on = n > 1 && k < n;
        const float x = kDotX - static_cast<float>(n - 1) * kDotStep * 0.5f + static_cast<float>(k) * kDotStep;
        s.set_pos(dots_on_[k], x, kDotY);
        s.set_pos(dots_off_[k], x, kDotY);
        s.set_hidden(dots_on_[k], !(on && k == page_));
        s.set_hidden(dots_off_[k], !(on && k != page_));
    }
}

void ProfileApp::place_photos() {
    // The PC's 2 x 2; five: three on top, two below, each row centred.
    Scene& s = *scene_;
    const int n = data_.photos;
    for (int k = 0; k < kPhotoSlots; ++k) {
        const bool used = k < n;
        int row = k / 2, col = k % 2, in_row = 2;
        if (n == 5) {
            row = k < 3 ? 0 : 1;
            col = k < 3 ? k : k - 3;
            in_row = k < 3 ? 3 : 2;
        }
        const float x = kCentreX + (static_cast<float>(col) - static_cast<float>(in_row - 1) * 0.5f) * photo_step_[0];
        const float y = kPhotosY + (static_cast<float>(row) - 0.5f) * photo_step_[1];
        s.set_pos(photos_[k].frame, x, y);
        s.set_pos(photos_[k].art, x, y);
        const bool art = used && data_.earned[k] && photos_loaded_ && s.set_sprite(photos_[k].art, data_.small[k].c_str());
        s.set_hidden(photos_[k].art, !art);
        // The empty dotted frame only where no photo shows (the PC swaps the
        // slot's sprite; ours draws over it, and its dots would show around the
        // inset photo).
        s.set_hidden(photos_[k].frame, !used || art);
        if (looks_ && k < 4) looks_->set_enabled(photos_[k].frame, art);
    }
}

bool ProfileApp::load_photos(char* error, std::size_t error_size) {
    if (root_ < 0 || data_.name.empty()) return false;
    bool any = false;
    for (int k = 0; k < data_.photos; ++k) any = any || data_.earned[k];
    if (!any) {
        unload_photos();
        place_photos();
        return true;
    }
    // Her sheet (AllPhotoIconsSpriteCollection.<name>), through any of the
    // photo nodes: they share the collection, so all draw from it.
    photos_loaded_ = scene_->load_lazy(photos_[0].art, data_.name.c_str(), error, error_size);
    place_photos();
    return photos_loaded_;
}

void ProfileApp::unload_photos() {
    if (root_ < 0) return;
    if (photos_loaded_) scene_->unload_lazy(photos_[0].art);
    photos_loaded_ = false;
    for (const Photo& p : photos_) scene_->set_hidden(p.art, true);
}

void ProfileApp::select_style(int kind, int index) {
    // A hair or outfit switch pressed, as the PC: the one before
    // enabled again, this one disabled (its selected look).
    if (kind < 0 || kind > 1 || index < 0 || index >= kStyles) return;
    const int was = data_.selected[kind];
    if (looks_ && was >= 0 && was != index) looks_->set_enabled(switches_[kind][was].node, true);
    data_.selected[kind] = index;
    if (looks_) looks_->set_enabled(switches_[kind][index].node, false);
}

// ---- The open photo's variants -------------------------------------------

void ProfileApp::show_variants(int photo, int shown) {
    // A column right of the photos, centred on them, one button an
    // alternate, the one showing disabled.
    hide_variants();
    if (root_ < 0 || photo < 0 || photo >= data_.photos) return;
    const int n = std::min(4, data_.variants[photo]);
    if (n <= 1) return; // the PC's gallery: buttons only for two or more
    variant_count_ = n;
    Scene& s = *scene_;
    constexpr float kButton = 29.0f, kGap = 4.0f;
    float right = 0;
    for (int k = 0; k < data_.photos; ++k) {
        float x = 0, y = 0;
        s.screen_position(photos_[k].frame, &x, &y);
        right = std::max(right, x + kPhotoHalfW);
    }
    const float x = (right + 309.0f) * 0.5f, dy = kButton + kGap;
    const float y0 = kPhotosY - dy * static_cast<float>(n - 1) * 0.5f;
    for (int k = 0; k < n; ++k) {
        s.set_pos(alts_[k], x, y0 + dy * static_cast<float>(k));
        s.set_hidden(alts_[k], false);
        if (NodeAnim* a = s.anim(alts_[k])) a->alpha = k == shown ? 0.45f : 1.0f;
    }
    variant_shown_ = shown;
}

void ProfileApp::hide_variants() {
    if (root_ < 0) return;
    for (int n : alts_) scene_->set_hidden(n, true);
    variant_count_ = 0;
}

int ProfileApp::variant_at(float x, float y) const {
    for (int k = 0; k < variant_count_; ++k) {
        if (under(alts_[k], x, y, 14.5f, 14.5f)) return k;
    }
    return -1;
}

// ---- Hits -----------------------------------------------------------------------

int ProfileApp::arrow_at(float x, float y) const {
    if (!shown_) return -1;
    const int b = scene_->hit_test(gfx::Screen::Bottom, x, y);
    return b == arrows_[0] ? 0 : b == arrows_[1] ? 1 : -1;
}

int ProfileApp::slot_at(float x, float y) const {
    if (!shown_ || tab_ != kCollection) return -1;
    const int b = scene_->hit_test(gfx::Screen::Bottom, x, y);
    for (int k = 0; k < kSlots; ++k) {
        if (b == slots_[k].node && k / 8 == page_) return k;
    }
    return -1;
}

int ProfileApp::style_at(float x, float y) const {
    if (!shown_ || tab_ != kStyle) return -1;
    const int b = scene_->hit_test(gfx::Screen::Bottom, x, y);
    for (int k = 0; k < kStyles; ++k) {
        if (b == switches_[page_][k].node) return page_ * kStyles + k;
    }
    return -1;
}

int ProfileApp::photo_at(float x, float y) const {
    if (!shown_ || tab_ != kPhotos) return -1;
    for (int k = 0; k < data_.photos; ++k) {
        if (data_.earned[k] && photos_loaded_ && under(photos_[k].frame, x, y, kPhotoHalfW, kPhotoHalfH)) return k;
    }
    return -1;
}

bool ProfileApp::under(int node, float x, float y, float half_w, float half_h) const {
    float cx = 0, cy = 0;
    scene_->screen_position(node, &cx, &cy);
    return x >= cx - half_w && x <= cx + half_w && y >= cy - half_h && y <= cy + half_h;
}

} // namespace nectar::core
