#include "nectar/core/location_screen.h"
#include "nectar/core/game_text.h"

#include "nectar/core/quit_menu.h"

#include "nectar/core/sound.h"
#include "nectar/core/ease.h"
#include "nectar/core/page_dots.h"
#include "nectar/core/profile.h"

#include "nectar/platform/fs.h"
#include "nectar/platform/platform.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace nectar::core {
namespace {

// The background's enlargement (layouts/location.txt scale=) and the art's
// height (every location's backgrounds are 1264 x 948): the PC's
// per-place height offset moves it at most this far (stage units), so it always
// fills the screen.
constexpr float kBackgroundScale = 1.25f;  // (1.1867 filled the 5:3 screen; 1.25 leaves the pan's 30 units each side; the drift is Nectar's own)
constexpr float kPanUnits = 30.0f;          // the PC's background pans 30 .. -30 with the mouse
constexpr float kGirlPanUnits = 15.0f;      // the PC's girl pans 15 .. -15, the same way (half as far)
constexpr float kPanPeriod = 15.0f;         // seconds there and back
// Motion: Gyro. The console's turn stands in for the PC's mouse x: turned
// kGyroRange degrees to the left is the mouse at the left edge (the place
// +30), and to the right the right edge. The turn eases back to straight
// ahead over a few seconds (the gyro measures turning, not where it points,
// so how you hold it becomes the middle).
constexpr float kGyroRange = 2.0f;          // degrees each way for the full pan (a hand's small movements show)
constexpr float kGyroRecentre = 3.0f;       // seconds: the turn's time constant back to the middle
// Bonus Round Cheats: the bonus round bar's drain as a share of the PC's speed.
float bonus_drain_speed(BonusDrain d) { return d == BonusDrain::None ? 0.0f : d == BonusDrain::Half ? 0.5f : 1.0f; }
constexpr float kBackgroundShiftMax = (948.0f * kBackgroundScale - 900.0f) / 2;
constexpr const char* kDaytimes[4] = {"Morning", "Afternoon", "Evening", "Night"};

// The gift bubble (layouts/location.txt): the
// PC's gift tooltip turned over, 213 x 44 px under its tail (tip on the top middle). Where a
// drop gives the item: the bubble's width, from its bottom edge to the top of
// the screen, so quick flicks up count (Nectar's own).
constexpr float kBubbleHalfWidth = 106.5f, kBubbleBottom = 49.5f;
constexpr float kBubbleRise = 56.0f;   // up off the screen when away (px)
constexpr float kBubbleSlide = 0.25f;  // down / up (out cubic)
constexpr float kBubblePop = 0.1f;     // the finger over it: 1.06x (out sine)
constexpr float kBubblePopScale = 0.06f;
constexpr float kGiftBack = 0.2f;      // a let-go gift's flight back (out cubic)
constexpr float kGiftGiven = 0.2f;     // a given item fades into the bubble
constexpr float kOverlayFade = 0.2f;   // the HunieBee tab dims while giving (the PC's top bar)
constexpr float kOverlayLocked = 0.64f;
constexpr float kRevealTime = 0.3f;    // the bottom screen after the arrival
constexpr float kSlotHalf = 17.0f;     // a slot's touch area (34 px at 1.2x)
constexpr float kHeldScale = 1.74f;    // layouts/location.txt GiftHeld (the slots' icons' size)
const gfx::Color kBottomGrey = {128, 128, 128, 255}; // layouts/location.txt's bottom fill

// The item bubble: the PC's item tooltip at 2.4x while an item is held over
// the bottom row, its tail on the held item (following it smoothly; the
// bubble moves in at the screen's edges; Nectar's own). Built from the PC's
// tooltip_background (layouts/location.txt ItemBubble*): the top, the middle
// stretched to the bubble's height, and the bottom edge in pieces around the
// PC's own joint and tail, so the tail joins the bubble as the PC draws it
// anywhere along it. Units are the PC's (297 x 168 + the tooltip content's
// padding, the tail's tip 12 above its bottom).
constexpr float kInfoScale = 2.4f;
constexpr float kInfoUnit = 0.266667f * kInfoScale; // px per PC unit
constexpr float kInfoW = 297.0f;
constexpr float kInfoTip = 204.0f;     // the tail's tip: 1 px above the slots (seen from y 205)
constexpr float kRowTop = 204.0f;
constexpr float kSlotDisabled = 0.64f;  // a date gift slot's button disabled: its children at 0.64
// The lasting effects (Nectar's own column): the PC's effect slot show / hide
// 0.5 s (alpha linear, scale 0.2 out / in back), the gift slot's art behind
// at 65%, and a given gift's ghost at 35%.
constexpr float kEffectTween = 0.5f, kEffectFrom = 0.2f;
constexpr float kEffectBack = 0.65f;
constexpr float kEffectGhost = 0.35f;
constexpr float kInfoIn = 0.25f, kInfoOut = 0.125f; // the PC's tooltip show / hide
// The pieces' widths (PC units; layouts/location.txt crops).
constexpr float kInfoCorner = 24.0f, kInfoJoint = 36.0f, kInfoJointMid = 18.0f, kInfoBand = 8.0f;
constexpr float kInfoTopH = 32.0f, kInfoBottomH = 66.0f, kInfoMidH = 8.0f;

// The item tooltip: per item type (food .. misc) the type line's
// start and the labels' colours (name, type, value).
const char* const kFoodTypes[] = {"Breakfast", "Dessert", "Fruit", "Veggies", "Candy", "Junk Food"};
const char* const kGiftTypes[] = {"Academy", "Toys", "Fitness", "Rave", "Sports", "Artist",
                                  "Baking", "Yoga", "Dancer", "Aquarium", "Scuba", "Garden"};
const char* const kUniqueTypes[] = {"Cheerleader", "Japan", "Mexico", "Narcotics", "Travel", "Gaming",
                                    "Festive", "Nature", "Sex Toys", "Cat Toys", "Outerspace", "Gemstones"};
const char* const kDateGiftTypes[] = {"Jewelery", "Cosmetics", "Heels", "Flowers", "Plushies", "Perfume"};
const char* const kAccessoryTypes[] = {"Music", "Beach", "France", "Kinky", "Winter", "Nursing", "Treasure", "Casino"};
const std::uint32_t kItemColors[9][3] = {
    {0xB8562C, 0xCC7962, 0x9E6A42}, // food
    {0x326CB3, 0x528CDB, 0x508591}, // drink
    {0xA63E6E, 0xC06E94, 0xA16799}, // gift
    {0x9E6B21, 0xB3884F, 0},        // unique gift
    {0x337D91, 0x48A1AA, 0x3E89AF}, // date gift
    {0x3A722A, 0x598949, 0},        // accessory
    {0x803BA1, 0x9364B3, 0},        // panties
    {0xA33434, 0xB55E62, 0x3E89AF}, // present
    {0xA33434, 0xB55E62, 0},        // misc
};
gfx::Color hex_color(std::uint32_t v) {
    return {static_cast<std::uint8_t>(v >> 16), static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v), 255};
}
template <std::size_t N>
const char* pick(const char* const (&names)[N], int i) {
    return i >= 0 && i < static_cast<int>(N) ? names[i] : "";
}

// The phone's apps (kPhoneApps, in the PC's footer order) the code knows by index.
constexpr int kGirlFinderApp = 0;
constexpr int kGirlsApp = 1;
constexpr int kMessagesApp = 2;
constexpr int kInventoryApp = 3;
constexpr int kStoreApp = 4;
constexpr int kTraitsApp = 5;
constexpr int kSettingsApp = 6;
// A girl's met status: met, unknown, locked.
constexpr int kMetStatusMet = 3, kMetStatusUnknown = 2, kMetStatusLocked = 0;
// Kyu (the PC's fairy girl) and the Kickstarter file's love potion
// (items.txt 292).
constexpr int kKyu = 9, kLovePotion = 292;

std::string currency(int v) {
    // The PC's money format without the sign: 99,999.
    char digits[16];
    std::snprintf(digits, sizeof digits, "%d", v < 0 ? 0 : v);
    std::string out;
    const int len = static_cast<int>(std::strlen(digits));
    for (int i = 0; i < len; ++i) {
        out += digits[i];
        const int left = len - 1 - i;
        if (left > 0 && left % 3 == 0) out += ',';
    }
    return out;
}

bool read_text_file(const char* path, std::vector<char>* text, std::uint32_t* got) {
    // As big as the file (talk.txt is over 256 KB).
    std::uint32_t size = 0;
    if (!fs::file_size(path, &size)) size = 256 * 1024;
    text->resize(size + 1);
    return fs::read_file(path, text->data(), static_cast<std::uint32_t>(text->size()), got);
}

} // namespace

bool LocationScreen::load_location(int location_id, char* error, std::size_t error_size) {
    close();
    const std::uint64_t t0 = platform::now_us();
    std::vector<char> text;
    std::uint32_t got = 0;
    char path[96];
    std::snprintf(path, sizeof path, "%s/locations.txt", Scene::content_dir());
    if (!read_text_file(path, &text, &got) || !parse_locations(text.data(), got, &locations_)) {
        std::snprintf(error, error_size, "can't read %s%s (convert again)", fs::root(), path);
        return false;
    }
    std::uint32_t size = 0;
    if (!read_text_file("layouts/location.txt", &layout_, &size)) {
        std::snprintf(error, error_size, "can't read %slayouts/location.txt", fs::root());
        return false;
    }
    const std::uint64_t t1 = platform::now_us();
    if (!scene_.load("location", layout_.data(), size, error, error_size)) return false;
    for (const LocationDef& l : locations_) {
        if (l.id == location_id) location_ = &l;
    }
    if (!location_ || location_->collection.empty()) {
        std::snprintf(error, error_size, "location: no location %d in the converted data", location_id);
        close();
        return false;
    }
    background_node_ = scene_.find("LocationBackground");
    if (const NodeAnim* a = scene_.anim(background_node_)) background_base_y_ = a->y;
    bottom_background_node_ = scene_.find("BottomBackground");
    scene_.set_hidden(bottom_background_node_, true);
    girl_place_known_ = false;
    // The PC's background for a place: lowered by the place's offset
    // (y up), enlarged with the picture and clamped at its edge.
    if (NodeAnim* a = scene_.anim(background_node_)) {
        float shift = location_->background_y_offset * kBackgroundScale;
        shift = shift > kBackgroundShiftMax ? kBackgroundShiftMax : shift < -kBackgroundShiftMax ? -kBackgroundShiftMax : shift;
        a->y -= shift;
    }
    // The main girl's (Stage/Girl): the alt girl has a bubble of the same name,
    // found first by name (else hers would be hidden and popped instead).
    bubble_ = scene_.find_path("Girl/GirlSpeechBubbleNormal");
    bubble_label_ = scene_.find_path("Girl/GirlSpeechBubbleNormal/GirlSpeechBubbleLabel");
    if (bubble_ >= 0) scene_.anim(bubble_)->group_alpha = 0;
    setup_duo();
    setup_gifts();
    setup_notices();
    setup_focus();
    // The tap hint shows only while a line waits for a tap (game code): hidden
    // from the load on (else it shows through the loading).
    for (const char* n : {"TapHintStylus", "TapHintShadow", "TapHintRipple"}) scene_.set_hidden(scene_.find(n), true);
    // The date's puzzle: its UI and the bottom's column, until a date
    // (in the layout they aren't hidden, so their art is in the sheets).
    for (const char* n : {"PuzzleUI", "SideChecker", "PhoneSlotBack", "PhoneSlotIcon"}) scene_.set_hidden(scene_.find_path(n), true);
    QuitMenu::hide_pieces(&scene_); // START's menu, until START
    puzzle_bound_ = puzzle_.bind(&scene_, sounds_, &particles_);
    if (!puzzle_bound_) platform::log("puzzle: the board isn't in this scene (convert again)");
    setup_effect_slots();
    if (!looks_.init(&scene_, &tweens_)) {
        std::snprintf(error, error_size, "out of memory loading the location");
        close();
        return false;
    }
    setup_menu();
    setup_answers();
    setup_phone();
    setup_stereo_order();
    setup_inventory();
    setup_store();
    // The Traits app: its items, and the upgrade box's hunie icons.
    traits_.bind(&scene_, &looks_);
    traits_swipe_.cancel();
    trait_hold_ = TraitHold{};
    upgrade_icon_[0] = scene_.find("UpgradeIconL");
    upgrade_icon_[1] = scene_.find("UpgradeIconR");
    for (int n : upgrade_icon_) scene_.set_hidden(n, true);
    setup_messages();
    setup_finder();
    if (effects_) particles_.attach(&scene_, effects_, 1.6f); // layouts/location.txt FX_*: scale 1.6
    setup_meters();
    setup_reward();
    random_.init_state(static_cast<std::uint32_t>(platform::now_us()));
    card_.active = false;
    close_request_ = false;
    was_touching_ = true;
    platform::log("load: locations.txt %.0f ms, the scene %.0f ms", (t1 - t0) / 1000.0, (platform::now_us() - t1) / 1000.0);
    return true;
}

bool LocationScreen::load_girl(int girl_id, char* error, std::size_t error_size) {
    const std::uint64_t t0 = platform::now_us();
    std::vector<char> text;
    std::uint32_t got = 0;
    char path[96];
    std::snprintf(path, sizeof path, "%s/girls.txt", Scene::content_dir());
    if (!read_text_file(path, &text, &got) || !(parse_girls(text.data(), got, &girls_) && (parse_secrets(text.data(), got, &secrets_), true))) {
        std::snprintf(error, error_size, "can't read %s%s (convert again)", fs::root(), path);
        return false;
    }
    const std::uint64_t t1 = platform::now_us();
    for (const GirlDef& g : girls_) {
        if (g.id == girl_id) girl_def_ = &g;
    }
    if (!girl_def_) {
        std::snprintf(error, error_size, "location: no girl %d in the converted data", girl_id);
        return false;
    }
    if (!girl_.bind(&scene_, girl_def_, error, error_size)) return false;
    // Her art: one girl's sheet at a time (layout `chosen`): the texture
    // mod's version when the converter found one with the game's own and the
    // Mods setting is on (a change there reloads it: reload_girl_art).
    const bool mod_art = settings_->mod == ModChoice::On && content_mod().state == ContentMod::State::Both;
    Scene::set_mod(mod_art ? content_mod().id : "");
    const bool loaded = scene_.load_chosen(scene_.find("GirlBodyArt"), girl_def_->collection.c_str(), error, error_size);
    Scene::set_mod("");
    if (!loaded) return false;
    set_girl_depth(0, girl_def_);
    // Girl Scale: Default is the layout's place (layouts/location.txt); Full
    // Hair is 8% bigger than the PC with the highest hair (Lola's) 2 px below
    // the top edge, so every hairstyle shows whole (all 12 girls).
    // Her container's origin is at screen (40, 0) at the PC's
    // size: x' = 1.08x - 23.12, y' = 1.08y - 8.584.
    // Her place as laid out (read once a scene: travel loads her again).
    if (!girl_place_known_) girl_place_known_ = scene_.place(scene_.find_path("Girl/GirlContainer"), &girl_place_[0], &girl_place_[1], &girl_place_[2]);
    apply_girl_scale();
    set_girl_picture();
    if (mode_ == Mode::Game) load_talk();
    platform::log("load: girls.txt %.0f ms, her art %.0f ms", (t1 - t0) / 1000.0, (platform::now_us() - t1) / 1000.0);
    return true;
}

bool LocationScreen::load(int girl_id, int location_id, char* error, std::size_t error_size) {
    if (!load_location(location_id, error, error_size)) return false;
    if (!load_girl(girl_id, error, error_size)) {
        close();
        return false;
    }
    return true;
}

bool LocationScreen::open_game(int slot, char* error, std::size_t error_size) {
    // Continue: the PC's game session begins, then
    // its travel to the save's location and girl with no location
    // before it. Nectar's order: the scene and the
    // card first, so the day, time and location show at once; the girl, her
    // art and the background load behind the card (finish_game_load).
    mode_ = Mode::Game;
    slot_ = slot;
    // The scripted scenes (once a run).
    if (scripted_.empty()) {
        std::vector<char> text;
        std::uint32_t got = 0;
        char path[96];
        std::snprintf(path, sizeof path, "%s/scenes.txt", Scene::content_dir());
        std::string perr;
        if (!read_text_file(path, &text, &got) || !parse_scenes(text.data(), got, &scripted_, &perr)) {
            platform::log("scenes: can't read %s %s (convert again)", path, perr.c_str());
        }
    }
    if (!store_->game().slot(slot).started) new_game();
    const save::SlotSummary s = store_->game().slot(slot);
    if (!s.started) {
        std::snprintf(error, error_size, "slot %d isn't started", slot + 1);
        return false;
    }
    // A new game session, as the PC's save load: nothing remembered from the
    // last one (its tossed items, her last lines).
    tossed_items_.clear();
    reaction_log_.clear();
    convert_unique_gifts();
    tutorial_complete_ = s.tutorial_complete;
    tutorial_step_ = s.tutorial_step;
    phone_unlocked_ = s.cellphone_unlocked;
    pauseable_ = phone_unlocked_; // (as the PC: pauseable once the phone is unlocked)
    script_ = Script{};
    tab_fade_ = -1;
    strip_rise_ = -1;
    if (!load_location(s.location, error, error_size)) return false;
    slot_ = slot;
    game_girl_ = s.girl;
    girl_pending_ = true;
    hair_pick_ = outfit_pick_ = -1;
    daytime_ = static_cast<int>(save::daytime(s.minutes));
    set_labels(s.minutes, s.money, s.hunie);
    game_minutes_ = s.minutes;
    travel_ = Travel{};
    travel_load_pending_ = false;
    game_difficulty_ = s.difficulty >= 0 && s.difficulty <= 2 ? s.difficulty : 1;
    alpha_mode_ = store_->game().slot_bool(slot_, "alphaModeActive");
    game_gender_ = s.gender == 1 ? 1 : 0;
    fill_gifts();
    fill_inventory();
    fill_store();
    store_->game().trait_levels(slot_, trait_levels_);
    // The save's texts (newest first), the tab's pulse if the newest is unread.
    messages_ = store_->game().message_list(slot_);
    refresh_message_alert();
    show_gifts(false);
    {
        const gfx::Color black = {0, 0, 0, 255};
        scene_.override_fill(gfx::Screen::Bottom, &black);
    }
    // The bottom screen black under the card, its picture too (loaded behind
    // the card at full strength), then back over the top's
    // black's second, as a travel's arrival (update_card).
    travel_.bottom = travel_.bottom_to = 0;
    if (NodeAnim* a = scene_.anim(bottom_background_node_)) a->alpha = 0;
    start_card(s.minutes);
    active_ = true;
    fade_ = 0; // the card's own black covers both screens
    platform::log("game: slot %d at %s (%s), the card first", slot + 1, location_->name.c_str(), kDaytimes[daytime_]);
    return true;
}

void LocationScreen::convert_unique_gifts() {
    // Her unique gifts as the PC saves them: positions in her unique gift
    // list (0..), once each. Nectar 1.0.3 and older saved item ids there:
    // those become their positions (anything else is dropped).
    save::SaveGame& game = store_->game();
    if (girls_.empty()) { // (the girls not read yet: the first game this run)
        std::vector<char> text;
        std::uint32_t got = 0;
        char path[96];
        std::snprintf(path, sizeof path, "%s/girls.txt", Scene::content_dir());
        if (!read_text_file(path, &text, &got) || !parse_girls(text.data(), got, &girls_)) return;
    }
    for (const GirlDef& g : girls_) {
        save::SaveGame::GirlState st;
        if (!game.girl_state(slot_, g.id, &st)) continue;
        std::vector<int> fixed;
        bool changed = false;
        for (int u : st.unique_gift_positions) {
            int pos = u >= 0 && u < static_cast<int>(g.unique_gift_list.size()) ? u : -1;
            if (pos < 0) {
                for (std::size_t k = 0; k < g.unique_gift_list.size(); ++k) {
                    if (g.unique_gift_list[k] == u) pos = static_cast<int>(k);
                }
                changed = true;
            }
            if (pos >= 0 && std::find(fixed.begin(), fixed.end(), pos) == fixed.end()) fixed.push_back(pos);
            else changed = true;
        }
        if (!changed) continue;
        game.set_girl_list(slot_, g.id, "uniqueGifts", fixed);
        platform::log("save: %s's unique gifts saved as item ids: now their positions (%d)", g.name.c_str(),
                      static_cast<int>(fixed.size()));
    }
}

void LocationScreen::finish_game_load() {
    // The girl in her look from the save (as the PC shows her) and the background,
    // behind the card (it stands still meanwhile).
    girl_pending_ = false;
    const std::uint64_t t0 = platform::now_us();
    char error[160] = "";
    if (!load_girl(game_girl_, error, sizeof error)) {
        platform::log("game: %s", error);
        close_request_ = true; // back to the title
        return;
    }
    // She starts off to the right (600 units across).
    if (NodeAnim* n = scene_.anim(card_.girl)) card_.girl_x = n->x;
    arrive_girl();
    show_daytime(daytime_);
    load_background();
    card_.ready = true;
    card_.ready_at = card_.t;
    platform::log("game: %s loaded behind the card in %.0f ms", girl_def_->name.c_str(), (platform::now_us() - t0) / 1000.0);
}

void LocationScreen::arrive_girl() {
    // The PC's girl shown in her saved look, her stats in the panel, off to the
    // right to slide in, the gift bubble's give line.
    const save::SlotSummary s = store_->game().slot(slot_);
    save::SaveGame::GirlLook look;
    store_->game().girl_look(slot_, girl_def_->id, &look);
    GirlLookChoice choice;
    choice.met_status = look.met_status;
    choice.hairstyle = look.hairstyle;
    choice.outfit = look.outfit;
    choice.unlocked_hairstyles = look.hairstyles;
    choice.unlocked_outfits = look.outfits;
    choice.location_type = location_->type;
    choice.location_id = location_->id;
    choice.outfit_override = location_->outfit_override;
    choice.tutorial_complete = s.tutorial_complete;
    choice.disguise = !tutorial_complete_ && tutorial_step_ < 0 && girl_def_->id == kKyu;
    look_ = choice;
    // Her stats panel rises for a met girl once the tutorial is done; at a
    // date place the puzzle's status is the panel that rises (card_.stats
    // names it there) and hers stays down, dropped at the departure
    // (the PC's arrival; else hers rises and shows whole for a moment).
    stats_up_ = (tutorial_complete_ && look.met_status == kMetStatusMet) || location_->type != 0;
    if (location_->type != 0) {
        if (NodeAnim* n = scene_.anim(scene_.find_path("GirlUI/GirlStatsUI"))) n->oy = 70.0f; // (kStatsFrom, defined below)
        show_date_column(true);
        puzzle_.prepare(); // (after the column: it starts off screen, sliding in with the grid)
        // The game made at the next between_frames, behind the card (the PC's
        // game start at the departure): its status rises showing 0 of
        // its goal (made at the arrival, the bar would rise unclipped,
        // full, and empty as the board drops). The travel set date_ to
        // Travelling, so between_frames doesn't reveal the grid; that waits
        // for date_grid_in.
        puzzle_start_ = true;
    }
    show_look();
    if (puzzle_bound_) puzzle_.set_girl(&girl_, scene_.find_path("Girl/GirlContainer")); // (a scene give's end on her)
    // Her stats this session (Talk With Her changes them): the panel's
    // meters as the save has them, the hunie label at the save's.
    {
        save::SaveGame::GirlState st;
        her_ = HerStats{};
        if (store_->game().girl_state(slot_, girl_def_->id, &st)) {
            her_.appetite = st.appetite;
            her_.inebriation = st.inebriation;
            her_.relationship = st.relationship_level;
            her_.unique_gifts = st.unique_gifts;
        }
        her_.hunie = s.hunie;
        her_.money = s.money;
        her_.shown = static_cast<float>(s.hunie);
        her_.ticked = s.hunie;
        her_.money_shown = static_cast<float>(s.money);
        her_.money_ticked = s.money;
        her_.money_t = -1;
        her_.loaded = true;
        refresh_meters(false);
    }
    if (NodeAnim* n = scene_.anim(card_.girl)) n->x = card_.girl_x + 600.0f;
    duo_.main_shown = true;
    set_girl_picture();
    // The gift bubble: the gift zone's give-to line + her first name.
    scene_.set_text(gifts_.label, (game_text(GameText::GiveTo) + girl_def_->name).c_str());
}

// ---- The travel card and the arrival (as the PC's, on travelling
// to a place) ----------------------------------------------------------
// The PC's card (Continue's form): the bar in over 1 s, the day and time drop
// in at 1.5 s, the location rises in at 2.25 s; all still from 2.5 s until the
// fade-out at 3.5 s. Nectar loads the girl, her art and the background in that
// still moment (Nectar's own), so a long load
// frame shows nothing moving; if it takes longer than the PC's second, the card
// waits for it, then 0.25 s more. No title bar or "Game Saved"
// (those come with travel between locations and dates). Layout: 1.2x, the
// black over the whole 5:3 screen, the note on the bottom screen.

namespace {
constexpr float kCardIn = 2.5f;               // everything in: the girl loads now
constexpr float kCardOutAt = 3.5f;            // the PC's fade-out (fullDuration + 1)
constexpr float kCardAfterLoad = 0.25f;       // a beat after a load that ran late
constexpr float kCardFade = 1.0f;             // everything fades out (the PC's 1 s)
constexpr float kArrive = 1.0f;               // the black fades, the background grows to 1
constexpr float kSlide = 1.0f;                // the girl slides in
constexpr float kStatsRise = 0.75f;           // the stats bar rises
constexpr float kGirlFrom = 600.0f;           // the girl's pieces from 600 across
constexpr float kStatsFrom = 70.0f;           // the panel from below the screen (px)
constexpr float kStripRise = 0.5f;            // the bottom row's strip up at the first unlock
constexpr float kStripDrop = 45.0f;           // from below the screen (its 45 px)
// The labels' PC offsets (y up) as ours (y down).
constexpr float kDayDrop = 16.0f, kTimeDrop = 16.0f, kLocationRise = 17.0f;
constexpr float kTitleRise = 16.0f; // the date's title bar: height 564 -> 580

// A tween from `at` lasting `duration`: its eased progress at time t.
float progress(float t, float at, float duration, Ease e) {
    if (t <= at) return 0;
    if (t >= at + duration) return 1;
    return ease(e, t - at, duration);
}
} // namespace

void LocationScreen::start_card(int minutes) {
    Card& c = card_;
    c = Card{};
    c.active = true;
    c.overlay = scene_.find("TransitionScreenOverlay");
    c.mid_bar = scene_.find("TransitionScreenMidBar");
    c.day = scene_.find("TransitionScreenDay");
    c.time = scene_.find("TransitionScreenTime");
    c.location = scene_.find("TransitionScreenLocationLabel");
    c.girl = scene_.find_path("Girl/GirlContainer/GirlPieceContainers");
    c.stats = scene_.find_path("GirlUI/GirlStatsUI");
    c.backgrounds = scene_.find_path("Background/LocationBackgrounds");
    // The labels (the PC's day label; the time; the location's full name).
    static const char* const kWeekdayNames[7] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
    char day[24];
    const int calendar = save::calendar_day(minutes, true);
    const int weekday = save::weekday(minutes, true);
    if (calendar > 0) std::snprintf(day, sizeof day, "%s %02d", kWeekdayNames[weekday % 7], calendar);
    else std::snprintf(day, sizeof day, "%s", kWeekdayNames[weekday % 7]);
    scene_.set_text(scene_.find("TransitionScreenDayLabel"), day);
    scene_.set_text(scene_.find("TransitionScreenTimeLabel"), kDaytimes[daytime_]);
    scene_.set_text(c.location, location_->name.c_str());
    // Where they rest (as laid out), then the starting state.
    if (c.day >= 0) c.day_y = scene_.anim(c.day)->y;
    if (c.time >= 0) c.time_y = scene_.anim(c.time)->y;
    if (c.location >= 0) c.location_y = scene_.anim(c.location)->y;
    scene_.set_hidden(scene_.find("TransitionScreenTitleBar"), true);
    scene_.set_hidden(scene_.find("TransitionScreenSavedNote"), true);
    update_card(0);
}

void LocationScreen::update_card(float dt) {
    Card& c = card_;
    if (!c.active) return;
    // A load's long frame doesn't skip the card ahead.
    c.t += dt < 0.05f ? dt : 0.05f;
    const float t = c.t;
    // When the card goes (0.25 s after the girl's load, not before the PC's
    // fade-out time), then the transition's end: the arrival.
    float out_at = 1e9f;
    const float out_least = c.travel ? c.full + 1.0f : kCardOutAt; // the PC's fade-out (fullDuration + 1)
    if (c.ready) out_at = c.ready_at + kCardAfterLoad > out_least ? c.ready_at + kCardAfterLoad : out_least;
    const float done_at = out_at + kCardFade;
    auto alpha = [&](int node, float a) {
        if (NodeAnim* n = scene_.anim(node)) n->alpha = a;
    };
    auto group = [&](int node, float a) {
        if (NodeAnim* n = scene_.anim(node)) n->group_alpha = a;
    };
    const float out = 1 - progress(t, out_at, kCardFade, Ease::Linear); // the card's fade-out
    // The middle bar: in over 1 s, linear.
    alpha(c.mid_bar, progress(t, 0, 1, Ease::Linear) * out);
    if (c.travel) {
        // The old day, time and place in over 1 s; one that changes out at
        // its time (0.25 s, in sine), the new one in 0.25 s later (out sine).
        const float in = progress(t, 0, 1, Ease::Linear);
        auto swap_at = [&](float at, bool changes, bool* swapped, int label, const std::string& text, float* a, float* k) {
            *a = in;
            *k = 0;
            if (!changes) return;
            const float o = progress(t, at, 0.25f, Ease::InSine), i = progress(t, at + 0.5f, 0.25f, Ease::OutSine);
            if (t >= at + 0.25f && !*swapped) {
                *swapped = true;
                scene_.set_text(label, text.c_str());
            }
            *a = t < at + 0.25f ? in * (1 - o) : i;
            *k = t < at + 0.25f ? o : 1 - i;
        };
        float a = 0, k = 0;
        swap_at(1.5f, c.day_changes, &c.day_swapped, c.day_label, c.to_day, &a, &k);
        group(c.day, a * out);
        if (NodeAnim* n = scene_.anim(c.day)) n->y = c.day_y + kDayDrop * k;
        swap_at(1.5f, c.time_changes, &c.time_swapped, c.time_label, c.to_time, &a, &k);
        group(c.time, a * out);
        if (NodeAnim* n = scene_.anim(c.time)) n->y = c.time_y + kTimeDrop * k;
        swap_at(2.75f, c.place_changes, &c.place_swapped, c.location, c.to_place, &a, &k);
        alpha(c.location, a * out);
        if (NodeAnim* n = scene_.anim(c.location)) n->y = c.location_y - kLocationRise * k;
        // The date's title bar: at 1.5 s, in and up (0.25 s, out sine).
        if (c.titled) {
            const float ti = progress(t, 1.5f, 0.25f, Ease::OutSine);
            group(c.title, ti * out);
            if (NodeAnim* n = scene_.anim(c.title)) n->y = c.title_y + kTitleRise * (1 - ti);
        }
        // "Game Saved": to 0.75 from 1 s (0.5 s), away from 2.5 s.
        if (c.saved) alpha(c.saved_note, 0.75f * (progress(t, 1, 0.5f, Ease::OutSine) - progress(t, 2.5f, 0.5f, Ease::InSine)));
        if (!c.music && t >= c.full + 0.25f && location_) {
            c.music = true;
            if (sounds_) sounds_->play_location_music(location_->id, daytime_);
        }
    } else {
    // Day and time: at 1.5 s, in and down to their places (0.25 s, out sine).
    const float dt_in = progress(t, 1.5f, 0.25f, Ease::OutSine);
    group(c.day, dt_in * out);
    group(c.time, dt_in * out);
    if (NodeAnim* n = scene_.anim(c.day)) n->y = c.day_y + kDayDrop * (1 - dt_in);
    if (NodeAnim* n = scene_.anim(c.time)) n->y = c.time_y + kTimeDrop * (1 - dt_in);
    // The location: at 2.25 s, in and up to its place.
    const float loc_in = progress(t, 2.25f, 0.25f, Ease::OutSine);
    if (!c.music && t >= 2.75f && location_) {
        c.music = true;
        if (sounds_) sounds_->play_location_music(location_->id, daytime_);
    }
    alpha(c.location, loc_in * out);
    if (NodeAnim* n = scene_.anim(c.location)) n->y = c.location_y - kLocationRise * (1 - loc_in);
    }
    // The arrival: the black fades out (1 s, out cubic) while the
    // background grows from 0.95 to 1.
    const float arrive = progress(t, done_at, kArrive, Ease::OutCubic);
    alpha(c.overlay, 1 - arrive);
    if (t >= done_at && travel_.bottom_to != 1) { // the bottom screen back as the black lifts, over the same second
        travel_.bottom_seconds = kArrive;
        travel_.bottom_to = 1;
    }
    if (!c.travel) fade_bottom(dt); // (Continue's arrival: no travel runs it)
    if (NodeAnim* n = scene_.anim(c.backgrounds)) n->sx = n->sy = 0.95f + 0.05f * arrive;
    // Arrived: the girl slides in from the right (1 s, out cubic),
    // the stats bar rises (0.75 s).
    if (c.ready) {
        const float slide = progress(t, done_at + kArrive, kSlide, Ease::OutCubic);
        if (NodeAnim* n = scene_.anim(c.girl)) n->x = c.girl_x + kGirlFrom * (1 - slide);
    }
    const float rise = progress(t, done_at + kArrive, kStatsRise, Ease::OutCubic);
    if (NodeAnim* n = scene_.anim(c.stats)) n->oy = stats_up_ ? kStatsFrom * (1 - rise) : kStatsFrom;
    if (t >= done_at + kArrive + kSlide) {
        // Settled at the place (on_settled: her greeting, a scene or the date).
        c.active = false;
        settled_ = true;
        scene_.set_hidden(scene_.find("TransitionScreen"), true);
        platform::log("game: arrived");
        if (c.travel) {
            travel_.bottom_to = travel_.bottom = 0.999f; // (a last step to 1 below)
            travel_.bottom_to = 1;
            fade_bottom(1);
            travel_.state = Travel::State::None;
            if (!in_date()) { // (not at a date place: its menu stays away)
                menu_.out_t = -1;
                menu_.t = -1; // the menu again
            }
        }
        on_settled();
    }
}

void LocationScreen::new_game() {
    // The PC's load on a slot not started: the PC's
    // fresh-file values are in the unused slot already (Kyu at the Bar &
    // Lounge, the tutorial step -1, the phone locked, items 289 and 290); started,
    // its counters at 0, a new day rolled (the Store, the girls), the
    // Kickstarter file's love potions, and saved.
    save::SaveGame& game = store_->game();
    // The girls and items (the day's roll and the Store use them), before
    // the arrival loads them.
    if (girls_.empty()) {
        std::vector<char> text;
        std::uint32_t got = 0;
        char path[96];
        std::snprintf(path, sizeof path, "%s/girls.txt", Scene::content_dir());
        if (!read_text_file(path, &text, &got) || !(parse_girls(text.data(), got, &girls_) && (parse_secrets(text.data(), got, &secrets_), true))) platform::log("game: can't read %s", path);
    }
    fill_gifts(); // (items.txt)
    game.set_slot_bool(slot_, "started", true);
    game.set_slot_int(slot_, "failureDateCount", 0);
    game.set_slot_int(slot_, "drinksGivenOut", 0);
    game.set_slot_int(slot_, "chatSessionCount", 0);
    roll_new_day();
    const int potions = store_->bonus_love_potions();
    if (potions > 0) {
        std::vector<save::SaveGame::ItemEntry> inv = game.item_list(slot_, "inventory");
        // Each into the last empty slot, as the PC adds them (from the end).
        int given = 0;
        for (auto e = inv.rbegin(); e != inv.rend(); ++e) {
            if (given >= potions) break;
            if (e->item == 0) e->item = kLovePotion, ++given;
        }
        game.set_item_list(slot_, "inventory", inv);
    }
    const bool saved = store_->write();
    platform::log("game: a new game in slot %d (%s; %d love potions)%s", slot_ + 1,
                  game.slot(slot_).gender == 1 ? "female" : "male", potions > 0 ? potions : 0, saved ? ", saved" : "");
}

void LocationScreen::load_puzzle_abilities() {
    if (!puzzle_abilities_.defs.empty()) return;
    // The date gifts' abilities (abilities.txt) and the trails a
    // scene give ends with.
    std::vector<char> text;
    std::string error;
    char path[96];
    std::snprintf(path, sizeof path, "%s/abilities.txt", Scene::content_dir());
    std::uint32_t got = 0;
    if (!read_text_file(path, &text, &got)) text.clear();
    if (text.empty() || !parse_puzzle_abilities(text.data(), got, &puzzle_abilities_, &error)) {
        platform::log("puzzle: no abilities (%s; convert again): the date gifts do nothing", error.empty() ? "no content/abilities.txt" : error.c_str());
    } else {
        platform::log("puzzle: %d abilities, %d trails", static_cast<int>(puzzle_abilities_.defs.size()), static_cast<int>(puzzle_abilities_.trails.size()));
    }
}

void LocationScreen::start_puzzle() {
    // The game made by the PC's travel to a date place: the board (the
    // date's greeting, end and money come with the date itself).
    if (!puzzle_bound_ || !location_) return;
    if (puzzle_defs_.empty()) {
        std::vector<char> text;
        std::string error;
        char path[96];
        std::snprintf(path, sizeof path, "%s/puzzle.txt", Scene::content_dir());
        std::uint32_t got = 0;
        if (!read_text_file(path, &text, &got)) text.clear();
        if (text.empty() || !parse_puzzle_tokens(text.data(), got, &puzzle_defs_, &error)) {
            platform::log("puzzle: no tokens (%s; convert again)", error.empty() ? "no content/puzzle.txt" : error.c_str());
            return;
        }
        if (!parse_puzzle_extras(text.data(), got, &puzzle_extras_)) platform::log("puzzle: no end pieces in puzzle.txt (convert again)");
        puzzle_.set_extras(puzzle_extras_);
    }
    load_puzzle_abilities();
    PuzzleSetup setup;
    setup.defs = puzzle_defs_;
    setup.abilities = puzzle_abilities_;
    // The opening's date is the PC's tutorial: its
    // fixed tutorial board, locked until its scene's waits unlock a
    // match; the scene (opening 2) plays once the board settles.
    setup.tutorial = !tutorial_complete_;
    setup.bonus_round = location_->bonus_round;
    // Nectar's Puzzle Cheats (Settings).
    setup.cheat_unlimited_moves = (settings_->cheats & kCheatUnlimitedMoves) != 0;
    setup.cheat_max_sentiment = (settings_->cheats & kCheatMaxSentiment) != 0;
    setup.cheat_instant_passion = (settings_->cheats & kCheatInstantPassion) != 0;
    setup.bonus_drain_speed = bonus_drain_speed(settings_->bonus_drain); // (Bonus Round Cheats)
    for (int t = 0; t < kTraitCount && t < TraitsApp::kTraits; ++t) setup.trait_levels[t] = trait_levels_[t];
    save::SaveGame& game = store_->game();
    save::SaveGame::GirlState her;
    if (girl_def_ && game.girl_state(slot_, girl_def_->id, &her)) {
        setup.appetite = her.appetite;
        setup.inebriation = her.inebriation;
        // Nectar's Always Full / Always Drunk (the Cheats frame): her appetite
        // and intoxication at 12 for the game's extra moves and starting
        // sentiment too.
        if (settings_->cheats & kCheatAlwaysFull) setup.appetite = 12;
        if (settings_->cheats & kCheatAlwaysDrunk) setup.inebriation = 12;
        setup.love_potion = her.love_potion_used;
    }
    // Her desired traits (by their names, in the PC's trait order).
    static const char* const kTraitNames[kTraitCount] = {"talent", "flirtation", "romance", "sexuality",
                                                         "passion", "sensitivity", "charisma", "luck"};
    auto trait_of = [](const std::string& name) {
        for (int t = 0; t < kTraitCount; ++t) {
            const std::size_t n = std::strlen(kTraitNames[t]);
            if (name.size() != n) continue;
            bool same = true;
            for (std::size_t i = 0; i < n; ++i) same = same && std::tolower(static_cast<unsigned char>(name[i])) == kTraitNames[t][i];
            if (same) return t;
        }
        return -1;
    };
    if (girl_def_) {
        setup.most_desired = trait_of(girl_def_->most_trait);
        setup.least_desired = trait_of(girl_def_->least_trait);
    }
    setup.difficulty = game_difficulty_ == 0 ? PuzzleDifficulty::Easy : game_difficulty_ == 2 ? PuzzleDifficulty::Hard : PuzzleDifficulty::Normal;
    setup.trail_limit = settings_->particles == ParticleLimit::Low ? 0 : settings_->particles == ParticleLimit::Medium ? 6 : 12;
    // Her panties can come off: the mod's art under the game's (the mod on),
    // the January 23 build too (2026-12-25, your call: its art is the same).
    setup.panties_come_off = girl_.has_game_underwear();
    bonus_mod_undress_ = setup.panties_come_off;
    // The affection goal and the money's levels.
    std::vector<PuzzleGoalGirl> goal_girls;
    // (The bonus round's goal: the PC's count of girls whose panties you've won.)
    int her_level = 1, panties_won = 0;
    for (const GirlDef& g : girls_) {
        save::SaveGame::GirlState st;
        if (!game.girl_state(slot_, g.id, &st)) continue;
        goal_girls.push_back({st.met_status == kMetStatusMet, st.relationship_level});
        if (st.got_panties) ++panties_won;
        if (girl_def_ && g.id == girl_def_->id) her_level = st.relationship_level;
    }
    setup.goal = location_->bonus_round ? puzzle_bonus_goal(panties_won)
                                        : puzzle_affection_goal(goal_girls, her_level, setup.difficulty, alpha_mode_, game.slot_int(slot_, "alphaModeWins"));
    if (!tutorial_complete_) setup.goal = 100; // (the tutorial's goal, any difficulty)
    puzzle_last_us_ = puzzle_worst_us_ = puzzle_start_us_ = 0;
    // Her, for the trails' ends and her surge.
    puzzle_.set_girl(&girl_, scene_.find_path("Girl/GirlContainer"));
    char error[160] = "";
    if (!puzzle_.start(setup, &random_, *location_, daytime_, error, sizeof error)) {
        platform::log("puzzle: %s", error);
        return;
    }
    // Her match lines picked at the match, as the PC's (their random draw
    // before the new tokens'): for a good match when she isn't talking,
    // for a broken-heart match (index 1) at once.
    if (PuzzleGame* g = puzzle_.game()) {
        g->set_dialog_hook(
                [](void* self, int index) {
                    auto* s = static_cast<LocationScreen*>(self);
                    if (index == 1 || !s->talk_state_.active) s->say_alone(s->talk_.match_token, index);
                },
                this);
    }
    // The bottom row down meanwhile (the date's column has the gifts).
    show_gifts(false);
    date_.tutorial = !tutorial_complete_;
    reset_effects();
}

void LocationScreen::update_puzzle(float dt, const input::State& in) {
    // The date's worst frame (wall time between its updates), for the log:
    // from 1 s in (past its grid art's load), not counting pauses over 1 s
    // (the HOME or Rosalina menu).
    const auto now = static_cast<std::int64_t>(platform::now_us());
    if (puzzle_start_us_ == 0) puzzle_start_us_ = now;
    const std::int64_t gap = puzzle_last_us_ > 0 ? now - puzzle_last_us_ : 0;
    if (now - puzzle_start_us_ > 1000000 && gap < 1000000 && gap > puzzle_worst_us_) puzzle_worst_us_ = gap;
    puzzle_last_us_ = now;
    // The Puzzle Cheats as set now (they can change in the
    // HunieBee mid-date).
    if (PuzzleGame* g = puzzle_.game()) {
        g->set_cheats((settings_->cheats & kCheatUnlimitedMoves) != 0, (settings_->cheats & kCheatMaxSentiment) != 0,
                      (settings_->cheats & kCheatInstantPassion) != 0);
        g->set_bonus_drain_speed(bonus_drain_speed(settings_->bonus_drain));
    }
    puzzle_.update(dt, in);
    update_effect_slots(dt);
    using K = PuzzleGame::Event::Kind;
    for (const PuzzleGame::Event& e : puzzle_.take_events()) {
        switch (e.kind) {
        case K::Complete: {
            PuzzleGame* g = puzzle_.game();
            platform::log("puzzle: done, %s, %d / %d affection, %d moves left; its worst frame %.1f ms (cpu %s)",
                          g->victorious() ? "won" : "lost", g->affection(), g->goal(), g->moves(),
                          puzzle_worst_us_ / 1000.0, platform::fast_cpu() ? "fast" : "slow");
            puzzle_last_us_ = puzzle_worst_us_ = puzzle_start_us_ = 0;
            date_complete();
            break;
        }
        case K::NotifierShown:
            // The PC's date each frame: the jackpot; the bonus round's fade out
            // instead.
            if (puzzle_.game() && puzzle_.game()->bonus_round()) {
                begin_bonus_fade();
            } else {
                date_.state = Date::State::Jackpot;
                puzzle_.begin_jackpot(date_.money, date_.victory, date_.victory ? 4.0f : 2.5f);
            }
            break;
        case K::JackpotRolled:
            set_money(her_.money + date_.money); // the jackpot rolled up: the player's money
            break;
        case K::JackpotDone: date_valediction(); break;
        case K::GridHidden:
            puzzle_stop_ = true;
            date_return();
            break;
        case K::OpeningScene:
            // The board settled (the tutorial, its board settled): the
            // opening's scene for the step (Kyu's lesson) plays over the board.
            if (!tutorial_complete_ && !play_scene("opening " + std::to_string(tutorial_step_))) {
                platform::log("tutorial: no opening scene %d (convert again)", tutorial_step_);
            }
            break;
        case K::Ready:
            // The game ready again (the tutorial's move made and settled):
            // the PC's scene then locks the board again and goes on.
            if (PuzzleGame* g = puzzle_.game()) g->tutorial_lock();
            if (script_.waiting_ready) {
                script_.waiting_ready = false;
                talk_step();
            }
            break;
        case K::Dialog: // (her match lines: the dialog hook, at the match)
            break;
        case K::AbilityDone:
            if (PuzzleGame* g = puzzle_.game()) {
                platform::log("gifts: the ability's done; %d lasting effects", static_cast<int>(g->active_effects().size()));
            }
            break;
        // The PC hides the bra: the bonus round past half; with a mod's art
        // under her panties, the bra past 30% and the panties past 60%
        // (Nectar's own). The January 23 build's underwear stays on through
        // the bonus round without the mod (the bra's fade came with the
        // Valentine's update); with the mod it comes off as the later
        // build's does (2026-12-25).
        case K::HideBra:
            if (!store_->january() || bonus_mod_undress_) girl_.hide_bra();
            break;
        case K::HidePanties:
            if (bonus_mod_undress_ && girl_.hide_panties()) platform::log("date: the bonus round past 60%%: her panties go");
            break;
        case K::TrailLanded:
            // A token's energy trail done (the bonus round): a sound of hers when
            // she isn't reading, the set by the meter's quarter, one up or down.
            if (PuzzleGame* g = puzzle_.game(); g && g->bonus_round() && !talk_state_.active) {
                bonus_sounds(bonus_sound_set(g->affection(), g->goal(), random_.range(-1, 2)));
            }
            break;
        case K::EffectsChanged:
            // The lasting effects: their slots on the top screen and the
            // given gifts' ghosts (Nectar's own).
            if (PuzzleGame* g = puzzle_.game()) {
                std::string items;
                for (int id : g->active_effects()) items += (items.empty() ? "" : ", ") + std::to_string(id);
                platform::log("gifts: lasting effects now: %s", items.empty() ? "none" : items.c_str());
            }
            refresh_effects();
            break;
        default: break;
        }
    }
    // Her bubble shrinks away a second after a line read in the date
    // (as the PC), unless another's begun.
    if (date_.bubble_out >= 0) {
        date_.bubble_out -= dt;
        if (date_.bubble_out < 0 && !talk_state_.active) {
            talk_state_.bubble_t = 0;
            talk_state_.bubble_in = false;
        }
    }
}

// ---- The date (the PC's date and travel) ------------------------------------

void LocationScreen::place_date_slots(bool column) {
    // The 6 slots in the column (x 295.5, or 24.5 with Gift Column Left) at
    // 1.1, evenly (core/gift_column.h): under the phone slot at the top (the
    // phone near X, which opens it), or, before the
    // HunieBee is unlocked (the tutorial's date), the 6 alone over the same
    // span; or back at the bottom row's places. Their
    // parent (her stats panel) is down on a date, so its offset is taken back
    // either way while the date lasts.
    Gifts& g = gifts_;
    const NodeAnim* panel = scene_.anim(scene_.find_path("GirlUI/GirlStatsUI"));
    for (int k = 0; k < Gifts::kSlots; ++k) {
        if (g.slot[k] < 0) continue;
        if (column) scene_.set_place(g.slot[k], column_x(), gift_column::gift_y(k, phone_unlocked_), gift_column::kScale);
        else scene_.set_place(g.slot[k], column_slot_x_[k], column_slot_y_[k], column_slot_scale_[k]);
        if (NodeAnim* a = scene_.anim(g.slot[k])) {
            a->oy = column_ && panel ? -panel->oy : 0;
            a->ox = 0;
            a->group_alpha = 1;
        }
    }
}

void LocationScreen::show_date_column(bool on) {
    // (On: the date's slots filled from the date gifts, as the PC.)
    if (on && !column_) {
        for (int k = 0; k < Inv::kRow; ++k) column_gifts_[k] = date_gifts_[k];
    }
    // On: the slots into the column with the date gifts in them; off: the
    // bottom row's places and gifts again.
    Gifts& g = gifts_;
    if (on == column_) return;
    column_ = on;
    if (on) {
        for (int k = 0; k < Gifts::kSlots; ++k) {
            if (g.slot[k] >= 0) scene_.place(g.slot[k], &column_slot_x_[k], &column_slot_y_[k], &column_slot_scale_[k]);
        }
    }
    if (on) apply_gift_column();
    place_date_slots(on);
    refresh_bottom_row(); // (on a date: the date gifts)
    if (on) scene_.set_hidden(g.root, false);
    const bool phone = phone_unlocked_;
    std::vector<int> column;
    for (int k = 0; k < Gifts::kSlots; ++k) column.push_back(g.slot[k]);
    for (const char* n : {"PhoneSlotBack", "PhoneSlotIcon"}) {
        const int node = scene_.find_path(n);
        scene_.set_hidden(node, !(on && phone));
        if (on && phone) column.push_back(node);
    }
    puzzle_.set_column(on ? column : std::vector<int>{});
    if (!on && date_row_) show_date_row(false);
}

bool LocationScreen::column_left() const { return settings_ && settings_->gift_column_left; }

void LocationScreen::apply_gift_column() {
    // Gift Column (Nectar's own): the board, the checker and the
    // column's slide by side (PuzzleView); the phone slot at the column's
    // top, its art placed by its top-left (the slot's middle less 19.6, the
    // phone's less 10.5, 13); the slots, if the column shows, at its x.
    puzzle_.set_column_left(column_left());
    constexpr float kPhoneY = gift_column::kTop;
    scene_.set_place(scene_.find_path("PhoneSlotBack"), column_x() - 19.6f, kPhoneY - 19.6f, 1.75f);
    scene_.set_place(scene_.find_path("PhoneSlotIcon"), column_x() - 10.5f, kPhoneY - 13.0f, 3.75f);
    if (column_ && !date_row_) place_date_slots(true);
}

void LocationScreen::setup_effect_slots() {
    // The PC's PuzzleStatusEffect<n> (PuzzleStatusEffectBackground and
    // -Icon), placed by the layout; the background the gift slot's art.
    EffectSlots& e = effect_slots_;
    for (int i = 0; i < EffectSlots::kSlots; ++i) {
        char path[160];
        std::snprintf(path, sizeof path, "PuzzleUI/PuzzleStatus/PuzzleStatusEffectsContainer/PuzzleStatusEffect%d", i);
        e.slot[i] = scene_.find_path(path);
        std::snprintf(path, sizeof path, "PuzzleUI/PuzzleStatus/PuzzleStatusEffectsContainer/PuzzleStatusEffect%d/PuzzleStatusEffectIcon", i);
        e.icon[i] = scene_.find_path(path);
        std::snprintf(path, sizeof path, "PuzzleUI/PuzzleStatus/PuzzleStatusEffectsContainer/PuzzleStatusEffect%d/PuzzleStatusEffectBackground", i);
        const int back = scene_.find_path(path);
        if (e.slot[i] < 0 || e.icon[i] < 0 || back < 0) {
            platform::log("effects: the effect slots aren't in this scene (convert again)");
            e.slot[i] = -1;
            continue;
        }
        if (!scene_.set_sprite(back, "ui_puzzle_status_item_background")) platform::log("effects: no slot art for the effects (convert again)");
        if (NodeAnim* a = scene_.anim(back)) a->alpha = kEffectBack;
        e.scale[i] = scene_.anim(e.slot[i])->sx;
        scene_.set_hidden(e.slot[i], true);
    }
}

void LocationScreen::reset_effects() {
    // A date's start or end: the slots empty and away, no gifts given yet.
    EffectSlots& e = effect_slots_;
    for (int i = 0; i < EffectSlots::kSlots; ++i) {
        e.item[i] = 0;
        e.showing[i] = false;
        e.t[i] = kEffectTween;
        if (e.slot[i] >= 0) scene_.set_hidden(e.slot[i], true);
    }
    bool had_ghost = false;
    for (int k = 0; k < Gifts::kSlots; ++k) {
        had_ghost = had_ghost || ghost_[k] != 0;
        given_[k] = given_order_[k] = ghost_[k] = 0;
    }
    given_count_ = 0;
    ghost_peek_ = -1;
    if (had_ghost) refresh_bottom_row();
}

void LocationScreen::refresh_effects() {
    // The PC's date status effects: slot i the i-th effect's gift
    // (shown as one comes, its icon swapped as the
    // list shifts, hidden as it empties).
    static const std::vector<int> kNone;
    const PuzzleGame* game = puzzle_.game();
    const std::vector<int>& items = game ? game->active_effects() : kNone;
    EffectSlots& e = effect_slots_;
    for (int i = 0; i < EffectSlots::kSlots; ++i) {
        if (e.slot[i] < 0) continue;
        const int item = i < static_cast<int>(items.size()) ? items[static_cast<std::size_t>(i)] : 0;
        const ItemDef* def = item_def(item);
        if (def) {
            scene_.set_sprite(e.icon[i], def->icon.c_str());
            scene_.set_hidden(e.icon[i], false);
            if (!e.showing[i]) {
                e.showing[i] = true;
                e.t[i] = 0;
                scene_.set_hidden(e.slot[i], false);
            }
        } else if (e.showing[i]) {
            e.showing[i] = false;
            e.t[i] = 0;
            scene_.set_hidden(e.icon[i], true); // (the PC's item_blank as it goes)
        }
        e.item[i] = def ? item : 0;
    }
    // The ghosts: as many of a gift's slots as it has effects running, the
    // newest given first (an effect that ends, the PC's oldest of its type,
    // takes the oldest ghost).
    int ghost[Gifts::kSlots] = {};
    bool done[Gifts::kSlots] = {};
    for (int n = 0; n < Gifts::kSlots; ++n) {
        int best = -1;
        for (int k = 0; k < Gifts::kSlots; ++k) {
            if (!done[k] && given_[k] != 0 && (best < 0 || given_order_[k] > given_order_[best])) best = k;
        }
        if (best < 0) break;
        done[best] = true;
        int running = 0, shown = 0;
        for (int item : items) running += item == given_[best] ? 1 : 0;
        for (int k = 0; k < Gifts::kSlots; ++k) shown += ghost[k] == given_[best] ? 1 : 0;
        if (shown < running) ghost[best] = given_[best];
    }
    bool changed = false;
    for (int k = 0; k < Gifts::kSlots; ++k) {
        changed = changed || ghost[k] != ghost_[k];
        ghost_[k] = ghost[k];
    }
    if (ghost_peek_ >= 0 && !peek_greyed_ && ghost_[ghost_peek_] == 0) ghost_peek_ = -1;
    if (changed) refresh_bottom_row();
}

void LocationScreen::update_effect_slots(float dt) {
    // The show / hide tweens (paused with the game, as the PC's sequence).
    EffectSlots& e = effect_slots_;
    for (int i = 0; i < EffectSlots::kSlots; ++i) {
        if (e.slot[i] < 0 || e.t[i] >= kEffectTween) continue;
        if (!puzzle_.paused()) e.t[i] = std::min(e.t[i] + dt, kEffectTween);
        NodeAnim* a = scene_.anim(e.slot[i]);
        const float k = e.t[i] / kEffectTween;
        const float s = e.showing[i] ? kEffectFrom + (1 - kEffectFrom) * ease(Ease::OutBack, e.t[i], kEffectTween)
                                     : 1 - (1 - kEffectFrom) * ease(Ease::InBack, e.t[i], kEffectTween);
        a->sx = a->sy = e.scale[i] * s;
        a->group_alpha = e.showing[i] ? k : 1 - k;
        if (!e.showing[i] && e.t[i] >= kEffectTween) scene_.set_hidden(e.slot[i], true);
    }
}

void LocationScreen::show_date_row(bool on) {
    // The bottom row up with the phone on a date: the slots at the row's
    // places (the date gifts still in them), the strip and the tab shown
    // (refresh_phone_lock: gifts_.shown), the phone slot away; off: the
    // column again.
    if (on == date_row_) return;
    date_row_ = on;
    date_drop_ = on ? kStripDrop : 0;
    place_date_slots(!on);
    gifts_.shown = on;
    for (const char* n : {"PhoneSlotBack", "PhoneSlotIcon"}) scene_.set_hidden(scene_.find_path(n), on || !phone_unlocked_);
    if (on) puzzle_.set_column({});
    else {
        std::vector<int> column;
        for (int k = 0; k < Gifts::kSlots; ++k) column.push_back(gifts_.slot[k]);
        for (const char* n : {"PhoneSlotBack", "PhoneSlotIcon"}) column.push_back(scene_.find_path(n));
        puzzle_.set_column(column);
    }
    refresh_phone_lock();
}

void LocationScreen::update_date_phone(const input::State& in) {
    // The phone slot (the column's top place) pressed and let go
    // over it opens the HunieBee (as the PC opens it: the game pauses), when
    // she isn't talking, the arrival is over, no token is held and the date
    // isn't ending.
    Phone& p = phone_;
    if (!column_ || !phone_unlocked_ || p.root < 0) return;
    // PhoneSlotBack: 84 units at 1.75, its middle the column's x and y 19.
    const float x0 = column_x() - 19.5f, x1 = column_x() + 20.5f, y0 = 0, y1 = 38;
    auto inside = [&](float x, float y) { return x >= x0 && x < x1 && y >= y0 && y < y1; };
    // (puzzle_.begun(): the slot's spot is fixed here, while the column is
    // off screen until the board drops; the game is made behind the card.)
    // Her lines don't hold it back: the PC pauses them.
    const bool can = settled_ && pauseable_ && p.state == Phone::State::Closed &&
                     puzzle_.active() && puzzle_.begun() && !puzzle_.ending() && puzzle_.game() && !puzzle_.game()->bonus_round() &&
                     puzzle_.game()->moving_token() < 0 &&
                     puzzle_.game()->state() == PuzzleState::Waiting && gifts_.holding < 0 && gifts_.returning < 0;
    if (in.touch.down && !was_touching_ && can && inside(static_cast<float>(in.touch.x), static_cast<float>(in.touch.y))) {
        phone_slot_pressed_ = true;
    } else if (!in.touch.down && was_touching_ && phone_slot_pressed_) {
        phone_slot_pressed_ = false;
        if (can && inside(static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_))) {
            puzzle_.set_paused(true);
            show_date_row(true);
            open_phone();
        }
    } else if ((in.pressed & input::kX) && can && !phone_slot_pressed_) {
        // X: the phone slot pressed (on a date the tab X presses elsewhere is
        // away). The tab closes it.
        puzzle_.set_paused(true);
        show_date_row(true);
        open_phone();
    }
}

void LocationScreen::ask_on_date() {
    // The action menu's Ask Her Out: no appetite,
    // her hungry line; a full inventory, her line for it; else one of her
    // date places for the daytime at random (not the one this daytime used
    // last), logged, her day dated, and off to it (the PC's travel to a date).
    // After the ending, with her panties, the choice is the player's: her
    // places for the daytime as the talk window's answers, by their full
    // names, in her list's order, no way back (the PC's forced answers).
    if (!girl_def_ || (talk_state_.active && !talk_state_.standalone) || travel_.state != Travel::State::None) return;
    cut_line(); // (her line on its own: replaced, as the PC's single lines)
    save::SaveGame& game = store_->game();
    save::SaveGame::GirlState her;
    if (!game.girl_state(slot_, girl_def_->id, &her)) return;
    auto line_alone = [&](int id, const char* what) {
        const TalkReaction* r = talk_.reaction(id);
        const TalkLine* line = reaction_line(id, 0);
        platform::log("date: %s", what);
        if (!line) return;
        Talk& t = talk_state_;
        t.active = true;
        t.standalone = true;
        t.stack.clear();
        t.standalone_passive = !(r && r->skippable);
        read_line(*line);
    };
    if ((her_.loaded ? her_.appetite : her.appetite) == 0) { // (her live appetite: a talk lowers it before the save has it)
        line_alone(talk_.hungry, "she's hungry");
        return;
    }
    if (inventory_full()) {
        line_alone(talk_.inventory_full, "the inventory is full");
        return;
    }
    std::vector<int> places;
    for (const GirlDef::DateOutfit& d : girl_def_->dates) {
        const LocationDef* l = location_def(d.location);
        if (l && l->type != 0 && d.daytime == daytime_) places.push_back(d.location);
    }
    if (her.got_panties && game.slot_bool(slot_, "endingSceneShown") && !places.empty()) {
        TalkStep& step = date_choice_.step;
        step = TalkStep{};
        step.kind = TalkStep::Kind::Options;
        step.keep_order = true;
        date_choice_.places.clear();
        for (int p : places) {
            if (date_choice_.places.size() >= static_cast<std::size_t>(Answers::kMax)) break;
            TalkOption o;
            o.text = location_def(p)->name; // (names.txt: the PC's full name)
            step.options.push_back(std::move(o));
            date_choice_.places.push_back(p);
        }
        date_choice_.shown = true;
        platform::log("date: %s's places to choose from (%d)", girl_def_->name.c_str(), static_cast<int>(date_choice_.places.size()));
        // The menu hides first; the places come in once it's gone (the PC's windows:
        // the incoming window shows on the active one hidden).
        menu_.out_t = 0;
        date_choice_.pending = true;
        return;
    }
    const int logged = daytime_ >= 0 && daytime_ < 4 ? date_log_[daytime_] : -1;
    if (logged >= 0 && places.size() > 1) {
        for (std::size_t i = 0; i < places.size(); ++i) {
            if (places[i] == logged) {
                places.erase(places.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
    }
    if (places.empty()) {
        platform::log("date: %s has no date place for this daytime", girl_def_->name.c_str());
        return;
    }
    go_on_date(places[static_cast<std::size_t>(random_.range(0, static_cast<int>(places.size())))]);
}

void LocationScreen::go_on_date(int place) {
    // Going to a date place: the place logged for the daytime, her day dated,
    // and off to it (the PC's travel to a date).
    save::SaveGame& game = store_->game();
    if (daytime_ >= 0 && daytime_ < 4) date_log_[daytime_] = place;
    game.set_girl_bool(slot_, girl_def_->id, "dayDated", true);
    // Travel: the menu goes and she answers (her ask-on-date set); she
    // leaves once it's read (the departure).
    date_ = Date{};
    date_.state = Date::State::Travelling;
    date_.return_location = location_ ? location_->id : -1;
    travel_ = Travel{};
    travel_.girl = girl_def_->id;
    travel_.location = place;
    travel_.with_top = true; // (the bottom with the top's black)
    if (phone_.state != Phone::State::Closed) close_phone(); // (closing a shut phone would play its fall from the top)
    platform::log("date: with %s at %s", girl_def_->name.c_str(), location_def(place)->name.c_str());
    if (menu_.out_t < 0) menu_.out_t = 0; // (already going with the place choice)
    const TalkReaction* r = talk_.reaction(talk_.ask_on_date);
    const TalkLine* line = reaction_line(talk_.ask_on_date, 0);
    if (!line) {
        depart();
        return;
    }
    Talk& t = talk_state_;
    t.active = true;
    t.standalone = true;
    t.stack.clear();
    t.standalone_passive = !(r && r->skippable);
    travel_.state = Travel::State::Goodbye;
    read_line(*line);
}

void LocationScreen::start_date() {
    // The PC's date start (the arrival settled at a date place):
    // her greeting for the place (her date greeting sets: one per date
    // place in her list, the 13th the bonus round's), the grid once it's
    // read; the tutorial's date has the grid at once (its scene plays
    // inside). The phone on her profile (the arrival). The
    // game was made behind the card (arrive_girl); the grid comes with
    // date_grid_in.
    menu_.out_t = 0;
    if (girl_def_) {
        profile_girl_ = girl_def_->id;
        profile_ = true;
        profile_app_.set_tab(ProfileApp::kPreferences);
        phone_app_ = kGirlsApp;
    }
    if (tutorial_complete_ && location_) {
        int index = 0;
        if (location_->bonus_round) {
            index = 12;
        } else {
            for (std::size_t i = 0; i < girl_def_->dates.size(); ++i) {
                if (girl_def_->dates[i].location == location_->id) {
                    index = static_cast<int>(i);
                    break;
                }
            }
        }
        const TalkReaction* r = talk_.reaction(talk_.date_greeting);
        const TalkLine* line = reaction_line(talk_.date_greeting, index);
        if (line) {
            Talk& t = talk_state_;
            t.active = true;
            t.standalone = true;
            t.stack.clear();
            t.standalone_passive = !(r && r->skippable);
            date_.state = Date::State::Greeting;
            read_line(*line);
            return;
        }
    }
    date_grid_in();
}

void LocationScreen::date_grid_in() {
    // The grid shown: in (the view reveals it, then Begin); with the
    // game not made yet (the tutorial: no greeting), between_frames reveals
    // it as it makes it.
    date_.state = Date::State::Playing;
    date_.bubble_out = 1.0f;
    if (puzzle_.active()) puzzle_.reveal();
}

void LocationScreen::date_complete() {
    // The date over: won (not the tutorial), her level up, the count,
    // her outfit for the place unlocked, the bonus round next at level 5 at
    // night; lost, that count; then the notifier.
    PuzzleGame* g = puzzle_.game();
    if (!g || !girl_def_) return;
    save::SaveGame& game = store_->game();
    date_.victory = g->victorious();
    date_.state = Date::State::Ending;
    pauseable_ = false;
    save::SaveGame::GirlState her;
    const bool has = game.girl_state(slot_, girl_def_->id, &her);
    if (date_.victory && !date_.tutorial && has) {
        if (!g->bonus_round()) {
            // Her level, capped at 5 (the PC's level setter:
            // Mathf.Min(value, 5)); so a night date won at 5 is a bonus round
            // every time.
            const int new_level = her.relationship_level + 1 < 5 ? her.relationship_level + 1 : 5;
            game.set_girl_int(slot_, girl_def_->id, "relationshipLevel", new_level);
            her_.relationship = new_level;
            game.set_slot_int(slot_, "successfulDateCount", game.slot_int(slot_, "successfulDateCount") + 1);
            if (game.slot_bool(slot_, "alphaModeActive")) {
                game.set_slot_int(slot_, "alphaModeWins", game.slot_int(slot_, "alphaModeWins") + 1);
            }
            int outfit = 0;
            for (const GirlDef::DateOutfit& d : girl_def_->dates) {
                if (d.location == location_->id) {
                    outfit = d.outfit;
                    break;
                }
            }
            save::SaveGame::GirlLook look;
            if (outfit < static_cast<int>(girl_def_->outfits.size()) && game.girl_look(slot_, girl_def_->id, &look)) {
                bool unlocked = false;
                for (int o : look.outfits) unlocked = unlocked || o == outfit;
                if (!unlocked) {
                    look.outfits.push_back(outfit);
                    game.set_girl_list(slot_, girl_def_->id, "outfits", look.outfits);
                    platform::log("date: %s's outfit %d unlocked", girl_def_->name.c_str(), outfit);
                    if (outfit < static_cast<int>(girl_def_->outfit_names.size())) {
                        notify(2, game_text(GameText::Unlocked) + possessive(girl_def_->name) + " \"" + girl_def_->outfit_names[static_cast<std::size_t>(outfit)] + game_text(GameText::OutfitEnd));
                    }
                }
            }
            if (new_level == 5 && daytime_ == 3) {
                date_.go_bonus = true;
                platform::log("date: the bonus round follows (level 5 at night)");
            }
        } else {
            // The bonus round won: the first time, the panties marked got, her
            // 4th photo (photo index 3) and her panties into the inventory
            // (room allowing) with the notice; again, the panties once more
            // unless they're held or turned in.
            const int panties = girl_def_->panties_item;
            const std::string got = game_text(GameText::YouGot) + possessive(girl_def_->name) + game_text(GameText::PantiesEnd);
            if (!her.got_panties) {
                game.set_girl_bool(slot_, girl_def_->id, "gotPanties", true);
                date_.first_bonus = true;
                std::vector<int> earned = game.photos_earned(slot_, girl_def_->id);
                bool has_photo = false;
                for (int e : earned) has_photo = has_photo || e == 3;
                if (!has_photo) {
                    earned.push_back(3);
                    game.set_girl_list(slot_, girl_def_->id, "photosEarned", earned);
                }
                if (panties > 0 && add_inventory_item(panties)) notify(1, got);
                platform::log("date: the bonus round won the first time: %s's panties (item %d) and photo 4", girl_def_->name.c_str(), panties);
            } else if (store_->january()) {
                // (The January 23 build: her panties come the first time only.)
                platform::log("date: the bonus round won again");
            } else {
                bool turned = false;
                for (int id : game.slot_int_list(slot_, "pantiesTurnedIn")) turned = turned || id == panties;
                const bool held = holding_item(panties);
                if (panties > 0 && !turned && !held && add_inventory_item(panties)) notify(1, got);
                platform::log("date: the bonus round won again (%s)", turned ? "the panties turned in" : held ? "the panties held" : "the panties again");
            }
        }
    } else if (!date_.victory) {
        game.set_slot_int(slot_, "failureDateCount", game.slot_int(slot_, "failureDateCount") + 1);
    }
    // The date's money reward (the tutorial's 1000), from every girl's
    // levels past the first, added up now: after the level up, as the PC
    // pays it.
    int levels = 0;
    for (const GirlDef& gd : girls_) {
        save::SaveGame::GirlState st;
        if (game.girl_state(slot_, gd.id, &st)) levels += st.relationship_level - 1 > 0 ? st.relationship_level - 1 : 0;
    }
    date_.money = date_.tutorial ? 1000 : g->money_reward(levels);
    platform::log("date: %d munie (the girls' levels past the first: %d)", date_.money, levels);
    puzzle_.begin_end(date_.victory);
    if (g->bonus_round()) bonus_sounds(4); // her last sound, as the PC's complete notifier shows
}

void LocationScreen::date_valediction() {
    // The date's goodbye: her line (sets: won, lost, on to the
    // bonus round; the tutorial's the won set's 5th line), the grid away
    // once it's read.
    int set = date_.victory ? 0 : 1, line_index = -1;
    if (date_.victory && date_.go_bonus) set = 2;
    else if (date_.victory && date_.tutorial) line_index = 4;
    const TalkReaction* r = talk_.reaction(talk_.date_valediction);
    const TalkLine* line = reaction_line(talk_.date_valediction, set, line_index);
    date_.bubble_out = -1;
    if (!line) {
        date_.state = Date::State::Hiding;
        puzzle_.begin_hide();
        return;
    }
    Talk& t = talk_state_;
    t.active = true;
    t.standalone = true;
    t.stack.clear();
    t.standalone_passive = !(r && r->skippable);
    date_.state = Date::State::Valediction;
    read_line(*line);
}

void LocationScreen::date_return() {
    // Leaving a date: on to the bonus round (a travel to a date:
    // its bedroom, a date), from it to the morning after's place (a plain
    // travel, its greeting kept), else back where the date was asked, the
    // greeting there skipped (not after the tutorial's date); the leave as
    // any (the departure: she slides out, the status drops, the black).
    const bool from_bonus = location_ && location_->bonus_round && post_bonus_location() >= 0;
    const bool to_bonus = !from_bonus && date_.go_bonus && bonus_location() >= 0;
    int back = date_.return_location >= 0 && location_def(date_.return_location) ? date_.return_location
               : location_ ? location_->id : -1;
    if (from_bonus) back = post_bonus_location();
    else if (to_bonus) back = bonus_location();
    date_.state = Date::State::Returning;
    date_.bubble_out = -1;
    if (!date_.tutorial && !from_bonus && !to_bonus) skip_greeting_ = true;
    travel_ = Travel{};
    travel_.girl = girl_def_ ? girl_def_->id : -1;
    travel_.location = back;
    travel_.bottom_to = 0;
    platform::log("date: over, %s %s", from_bonus ? "the morning after at" : to_bonus ? "on to the bonus round at" : "back to",
                  back >= 0 ? location_def(back)->name.c_str() : "?");
    depart();
}

bool LocationScreen::bonus_look() const {
    // The PC's bonus-round look (its bra and panties, her bonus
    // expression): at the bonus round's place on a date.
    return mode_ == Mode::Game && location_ && location_->type != 0 && location_->bonus_round;
}

int LocationScreen::bonus_location() const {
    for (const LocationDef& l : locations_) {
        if (l.type != 0 && l.bonus_round) return l.id;
    }
    return -1;
}

int LocationScreen::post_bonus_location() const {
    for (const LocationDef& l : locations_) {
        if (l.post_bonus_round) return l.id;
    }
    return -1;
}

bool LocationScreen::add_inventory_item(int item) {
    // The PC's add item: the first empty inventory slot.
    for (ItemEntry& e : inventory_) {
        if (e.item == 0 && e.present == 0) {
            e.item = item;
            return true;
        }
    }
    return false;
}

void LocationScreen::add_to_collection(int item) {
    // Added to her collection: her collection's index of the item,
    // once (her saved collection).
    if (!girl_def_) return;
    int index = -1;
    for (std::size_t k = 0; k < girl_def_->collection_items.size(); ++k) {
        if (girl_def_->collection_items[k] == item) index = static_cast<int>(k);
    }
    if (index < 0) return;
    save::SaveGame& game = store_->game();
    save::SaveGame::GirlState her;
    if (!game.girl_state(slot_, girl_def_->id, &her)) return;
    for (int c : her.collection) {
        if (c == index) return;
    }
    her.collection.push_back(index);
    game.set_girl_list(slot_, girl_def_->id, "collection", her.collection);
    // Every third item in her collection (3, 6, 9...): one of her locked
    // hairstyles at random unlocked, with its notice, as the PC's.
    save::SaveGame::GirlLook look;
    if (her.collection.size() % 3 != 0 || !game.girl_look(slot_, girl_def_->id, &look)) return;
    std::vector<int> locked;
    for (int h = 0; h < static_cast<int>(girl_def_->hairstyles.size()); ++h) {
        bool unlocked = false;
        for (int u : look.hairstyles) unlocked = unlocked || u == h;
        if (!unlocked) locked.push_back(h);
    }
    if (locked.empty()) return;
    const int pick = locked[static_cast<std::size_t>(random_.range(0, static_cast<int>(locked.size())))];
    look.hairstyles.push_back(pick);
    game.set_girl_list(slot_, girl_def_->id, "hairstyles", look.hairstyles);
    platform::log("collection: %s's hairstyle %d unlocked (%d items)", girl_def_->name.c_str(), pick,
                  static_cast<int>(her.collection.size()));
    // (The notice needs its ending from the player's files: files from an
    // older Setup have none, and then it's left out.)
    const std::string end = game_text(GameText::HairstyleEnd);
    if (!end.empty() && pick < static_cast<int>(girl_def_->hairstyle_names.size())) {
        notify(2, game_text(GameText::Unlocked) + possessive(girl_def_->name) + " \"" +
                          girl_def_->hairstyle_names[static_cast<std::size_t>(pick)] + end);
    }
}

void LocationScreen::remove_item(int item) {
    // The PC's remove item: every slot holding it, in the inventory and the gift
    // slots (and the date gifts), emptied.
    for (ItemEntry& e : inventory_) {
        if (e.item == item) e.item = 0, e.present = 0;
    }
    for (int k = 0; k < Gifts::kSlots; ++k) {
        if (gifts_.item[k] == item) gifts_.item[k] = 0;
    }
    for (int k = 0; k < Inv::kRow; ++k) {
        if (date_gifts_[k] == item) date_gifts_[k] = 0;
    }
    refresh_bottom_row();
}

bool LocationScreen::give_item(int slot) {
    // The PC's gift giving (a gift dropped on her bubble): by the item's type,
    // her line from the set the outcome picks, and when taken its effect, the
    // trail's end on her (the splash, her surge, its label: no flight, as the
    // puzzle's, Nectar's own) and the success sound; refused, the failure
    // sound and the item back. Kyu takes her trades and, after the ending,
    // the panties; accessories, presents and date gifts are refused.
    Gifts& g = gifts_;
    const ItemDef* it = slot >= 0 && slot < Gifts::kSlots ? item_def(g.item[slot]) : nullptr;
    if (!it || !girl_def_ || mode_ != Mode::Game) return false;
    load_puzzle_abilities();
    save::SaveGame& game = store_->game();
    save::SaveGame::GirlState her;
    if (!game.girl_state(slot_, girl_def_->id, &her)) return false;
    const GirlDef& d = *girl_def_;
    const std::vector<PuzzleTokenDef::Trail>& trails = puzzle_abilities_.trails;
    auto trail_at = [&](int n) -> const PuzzleTokenDef::Trail* {
        return n >= 0 && n < static_cast<int>(trails.size()) ? &trails[static_cast<std::size_t>(n)] : nullptr;
    };
    auto clamp12 = [](int v) { return v < 0 ? 0 : v > 12 ? 12 : v; };
    int reaction = -1, index = 0;
    bool taken = true;
    const PuzzleTokenDef::Trail* trail = nullptr;
    std::string label, extra;
    const char* what = "";
    switch (it->type) {
    case 0: // Food: full, loved, liked, other
        reaction = talk_.given_food;
        if (her_.appetite == 12) {
            index = 0;
            taken = false;
            what = "she's full";
        } else if (it->subtype == d.loves_food) {
            index = 1;
            what = "her loved food";
        } else if (it->subtype == d.likes_food) {
            index = 2;
            what = "a liked food";
        } else {
            index = 3;
            taken = false;
            what = "not her food";
        }
        if (taken) {
            her_.appetite = clamp12(her_.appetite + it->value);
            game.set_girl_int(slot_, d.id, "appetite", her_.appetite);
            trail = trail_at(puzzle_abilities_.food_trail);
            label = "+" + std::to_string(it->value) + game_text(GameText::Nutrition);
        }
        break;
    case 1: { // Drink: drunk, hungry, not a drinking place (unless she drinks anytime), taken
        reaction = talk_.given_drink;
        const bool drinking_place = location_ && location_->drinking;
        if (her_.inebriation == 12) {
            index = 0;
            taken = false;
            what = "she's drunk";
        } else if (her_.appetite == 0) {
            index = 1;
            taken = false;
            what = "she's hungry";
        } else if (!drinking_place) {
            index = 2;
            taken = d.drinks_anytime;
            what = taken ? "not a drinking place, but she drinks anytime" : "not a drinking place";
        } else {
            index = 3;
            what = "a drink";
        }
        if (taken) {
            // Her tolerance (her alcohol tolerance: low 1.33, normal 1,
            // high 0.66, insanely high 0.33; Mathf.RoundToInt).
            int n = it->value;
            if (d.alcohol_tolerance == 0) n = unity_round_to_int(static_cast<float>(n) * 1.33f);
            else if (d.alcohol_tolerance == 2) n = unity_round_to_int(static_cast<float>(n) * 0.66f);
            else if (d.alcohol_tolerance == 3) n = unity_round_to_int(static_cast<float>(n) * 0.33f);
            her_.inebriation = clamp12(her_.inebriation + n);
            game.set_girl_int(slot_, d.id, "inebriation", her_.inebriation);
            trail = trail_at(puzzle_abilities_.drink_trail);
            label = "+" + std::to_string(n) + game_text(GameText::Intoxication);
            if (it->id == d.fav_drink_item) {
                // Her favourite: hunie, 180 and 180 more a unique gift of hers.
                const int hunie = 180 + 180 * her.unique_gifts;
                her_.hunie = her_.hunie + hunie > 99999 ? 99999 : her_.hunie + hunie; // (the PC's hunie: 99,999 at most)
                extra = "+" + std::to_string(hunie) + game_text(GameText::Hunie);
                if (const PuzzleTokenDef::Trail* gift = trail_at(puzzle_abilities_.gift_trail); gift && !trail) trail = gift;
            }
            game.set_slot_int(slot_, "drinksGivenOut", game.slot_int(slot_, "drinksGivenOut") + 1);
        }
        break;
    }
    case 2: // Gift: loved (a present back), liked 1, liked 2, refused; hungry first
        reaction = talk_.given_gift;
        if (her_.appetite == 0) {
            reaction = talk_.hungry;
            index = 0;
            taken = false;
            what = "she's hungry";
        } else if (it->subtype == d.loves_gift) {
            index = 0;
            what = "her loved gift";
            // The fairy's present: a date gift you don't hold, wrapped, into
            // the inventory (room allowing), its notice and Kyu's text 39.
            if (!inventory_full()) {
                std::vector<int> gifts, presents;
                for (const ItemDef& x : items_) {
                    if (x.type == 4 && !holding_item(x.id)) gifts.push_back(x.id);
                    if (x.type == 7) presents.push_back(x.id);
                }
                if (!gifts.empty()) {
                    const int pick = gifts[static_cast<std::size_t>(random_.range(0, static_cast<int>(gifts.size())))];
                    for (ItemEntry& e : inventory_) {
                        if (e.item != 0 || e.present != 0) continue;
                        e.item = pick;
                        e.present = presents.empty() ? 0 : presents[static_cast<std::size_t>(random_.range(0, static_cast<int>(presents.size())))];
                        break;
                    }
                    static const GameText kFairyNotices[3] = {GameText::PresentReceived, GameText::PresentSent, GameText::PresentArrived};
                    notify(1, game_text(kFairyNotices[random_.range(0, 3)]));
                    if (!has_message(39)) add_message(39);
                    platform::log("gifts: a present (date gift %d) from the fairy", pick);
                }
            }
        } else if (it->subtype == d.likes_gift1) {
            index = 1;
            what = "a liked gift";
        } else if (it->subtype == d.likes_gift2) {
            index = 2;
            what = "a liked gift";
        } else {
            index = 4;
            taken = false;
            what = "not her gift";
        }
        if (taken) {
            // Hunie: its value x 100, a tenth more a point of her drunkenness.
            const int hunie = unity_round_to_int(static_cast<float>(it->value * 100) * (1.0f + static_cast<float>(her_.inebriation) * 0.1f));
            her_.hunie = her_.hunie + hunie > 99999 ? 99999 : her_.hunie + hunie; // (the PC's hunie: 99,999 at most)
            add_to_collection(it->id);
            trail = trail_at(puzzle_abilities_.gift_trail);
            label = "+" + std::to_string(hunie) + game_text(GameText::Hunie);
        }
        break;
    case 3: // A unique gift: hers (set 3) or refused; hungry first
        reaction = talk_.given_gift;
        if (her_.appetite == 0) {
            reaction = talk_.hungry;
            index = 0;
            taken = false;
            what = "she's hungry";
        } else if (it->subtype == d.unique_gift) {
            index = 3;
            what = "her unique gift";
        } else {
            index = 4;
            taken = false;
            what = "not her unique gift";
        }
        if (taken) {
            // Her unique gifts as the PC keeps them: the item's position in
            // her unique gift list, once (an item not in it isn't added).
            int pos = -1;
            for (std::size_t k = 0; k < d.unique_gift_list.size(); ++k) {
                if (d.unique_gift_list[k] == it->id) pos = static_cast<int>(k);
            }
            const auto& had = her.unique_gift_positions;
            if (pos >= 0 && std::find(had.begin(), had.end(), pos) == had.end()) {
                her.unique_gift_positions.push_back(pos);
                game.set_girl_list(slot_, d.id, "uniqueGifts", her.unique_gift_positions);
            }
            her_.unique_gifts = static_cast<int>(her.unique_gift_positions.size());
            add_to_collection(it->id);
            trail = trail_at(puzzle_abilities_.unique_trail);
        }
        break;
    case 8: // Misc: the love potion once (the date gift's taken line); Kyu's trades
        reaction = talk_.given_gift;
        if (it->id == kLovePotion && !her.love_potion_used) {
            reaction = talk_.given_date_gift;
            index = 0;
            game.set_girl_bool(slot_, d.id, "lovePotionUsed", true);
            trail = trail_at(puzzle_abilities_.gift_trail);
            what = "the love potion";
        } else if (d.id != secrets_.fairy) {
            index = 4;
            taken = false;
            what = "not a thing she takes";
        } else if (inventory_full() && (girls_full() || !store_->january())) {
            // (The January 23 build: only with the gift slots full too.)
            reaction = talk_.inventory_full;
            index = 0;
            taken = false;
            what = "the inventory's full";
        } else if (it->id == secrets_.magazine && secrets_.weird_thing > 0) {
            // Her magazine: the Weird Thing into a gift slot (room there) or
            // the inventory, with its notice (Celeste's key).
            index = 5;
            bool placed = false;
            for (int k = 0; k < Gifts::kSlots && !placed; ++k) {
                if (gifts_.item[k] == 0) gifts_.item[k] = secrets_.weird_thing, placed = true;
            }
            if (!placed) add_inventory_item(secrets_.weird_thing);
            refresh_bottom_row();
            notify(1, game_text(GameText::WeirdThingFromKyu));
            trail = trail_at(puzzle_abilities_.gift_trail);
            what = "her magazine: the Weird Thing back";
        } else if (it->id == secrets_.tissue_box && secrets_.plushie > 0) {
            reaction = talk_.kyu_special;
            index = 13;
            add_inventory_item(secrets_.plushie);
            notify(1, game_text(GameText::KyuPlushieFromKyu));
            trail = trail_at(puzzle_abilities_.gift_trail);
            what = "her tissues: the plushie back";
        } else {
            index = 4;
            taken = false;
            what = "not a thing she takes";
        }
        break;
    case 6: { // Panties: Kyu's, after the ending, each girl's once; the twelfth brings Alpha Mode
        std::vector<int> turned = game.slot_int_list(slot_, "pantiesTurnedIn");
        bool before = false;
        for (int id : turned) before = before || id == it->id;
        if (d.id != secrets_.fairy || !game.slot_bool(slot_, "endingSceneShown") || before) {
            reaction = talk_.given_gift;
            index = 4;
            taken = false;
            what = before ? "those panties are turned in" : "not a thing she takes (yet)";
            break;
        }
        reaction = talk_.kyu_special;
        index = it->id - 277; // her line by the girl (the panties' ids run 277..288)
        turned.push_back(it->id);
        game.set_slot_int_list(slot_, "pantiesTurnedIn", turned);
        what = "her panties turned in";
        if (turned.size() == 12) {
            index = 12;
            game.set_slot_bool(slot_, "alphaModeActive", true);
            game.set_slot_int(slot_, "settingsDifficulty", 1); // medium
            game_difficulty_ = 1;
            alpha_mode_ = true;
            notify(0, game_text(GameText::AlphaModeActivated));
            what = "the twelfth panties: Alpha Mode";
        }
        trail = trail_at(puzzle_abilities_.gift_trail);
        break;
    }
    default: // accessory, present, date gift
        reaction = talk_.given_gift;
        index = 4;
        taken = false;
        what = "not a thing she takes";
        break;
    }
    platform::log("gifts: slot %d, item %d (%s, type %d): %s: %s", slot, it->id, it->name.c_str(), it->type, taken ? "taken" : "refused", what);
    if (reaction >= 0) say_alone(reaction, index);
    if (taken) {
        set_labels(game_minutes_, her_.money, her_.hunie);
        refresh_meters(true);
        if (trail) puzzle_.give_end(*trail, label, extra);
        if (sounds_) sounds_->play_ui("UIGirl.itemGiveSuccessSound");
    } else if (sounds_) {
        sounds_->play_ui("UIGirl.itemGiveFailureSound");
    }
    refresh_menu(); // (the PC refreshes the menu after every gift: its counts and her hunie)
    return taken;
}

bool LocationScreen::holding_item(int item) const {
    // Items of a type from every inventory: the inventory, the gift slots
    // and the date gifts.
    for (const ItemEntry& e : inventory_) {
        if (e.item == item) return true;
    }
    for (int k = 0; k < Gifts::kSlots; ++k) {
        if (gifts_.item[k] == item) return true;
    }
    for (int k = 0; k < Inv::kRow; ++k) {
        if (date_gifts_[k] == item) return true;
    }
    return false;
}

int LocationScreen::secret_girl_due_now() {
    // The PC's secret girl check: its facts from here and the save; the girl due.
    if (mode_ != Mode::Game || secrets_.fairy < 0) return -1;
    save::SaveGame& game = store_->game();
    SecretCheck c;
    c.at_post_bonus = location_ && location_->post_bonus_round;
    c.at_alien_place = location_ && secrets_.alien_location >= 0 && location_->id == secrets_.alien_location;
    c.outdoor = location_ && location_->outdoor;
    c.night = daytime_ == 3;
    c.morning = daytime_ == 0;
    auto locked = [&](int id) {
        save::SaveGame::GirlState st;
        return id > 0 && game.girl_state(slot_, id, &st) && st.met_status == kMetStatusLocked;
    };
    c.kyu_locked = locked(secrets_.fairy);
    c.venus_locked = locked(secrets_.goddess);
    c.celeste_locked = locked(secrets_.alien);
    c.momo_locked = locked(secrets_.cat);
    for (const GirlDef& g : girls_) {
        save::SaveGame::GirlState st;
        if (!game.girl_state(slot_, g.id, &st) || st.met_status != kMetStatusMet || !st.got_panties) continue;
        ++c.girls_with_panties;
        if (!g.secret || g.id == secrets_.fairy) ++c.main_girls_with_panties;
        if (!g.secret) ++c.plain_girls_with_panties;
    }
    c.january = store_->january();
    c.with_venus = girl_def_ && girl_def_->id == secrets_.goddess;
    if (c.with_venus) {
        save::SaveGame::GirlState st;
        c.venus_panties = game.girl_state(slot_, secrets_.goddess, &st) && st.got_panties;
    }
    c.ending_shown = game.slot_bool(slot_, "endingSceneShown");
    c.has_weird_thing = secrets_.weird_thing > 0 && holding_item(secrets_.weird_thing);
    for (int t : tossed_items_) c.tossed_fish = c.tossed_fish || (secrets_.bag_of_fish > 0 && t == secrets_.bag_of_fish);
    bool ending = false;
    const int kind = secret_girl_due(c, &ending);
    ending_pending_ = ending;
    const int ids[5] = {-1, secrets_.fairy, secrets_.goddess, secrets_.alien, secrets_.cat};
    if (kind > 0) {
        platform::log("secret: %s is due here%s (panties: %d girls, %d main; weird thing %s; fish %s)",
                      girl_by_id(ids[kind]) ? girl_by_id(ids[kind])->name.c_str() : "?", ending ? " (the ending)" : "", c.girls_with_panties,
                      c.main_girls_with_panties, c.has_weird_thing ? "held" : "no", c.tossed_fish ? "tossed" : "no");
    }
    return ids[kind];
}

void LocationScreen::start_reveal() {
    // A secret girl's reveal: she takes the place of the girl who left; the
    // place, the clock and the music as they are (no departure: nothing
    // rolls, nothing is saved). Her art loads between frames, then she
    // slides in (update_travel's Reveal).
    // This session's state into the save first (the PC's player data lives
    // on through a reveal: the hunie, the money and the girl leaving's talk
    // as they are now, not as the last save point had them).
    commit_session();
    Travel& v = travel_;
    v.state = Travel::State::Reveal;
    v.t = 0;
    v.girl = v.reveal_girl;
    v.reveal_girl = -1;
    v.location = location_ ? location_->id : v.location;
    v.saved = false;
    v.bottom_to = 1; // the bottom row back as she comes (it went with the goodbye)
    reveal_load_pending_ = true;
    scene_.set_hidden(scene_.find("TransitionScreen"), true); // (depart() readied it for a black that doesn't come)
    platform::log("secret: %s comes in place of the travel", girl_by_id(v.girl) ? girl_by_id(v.girl)->name.c_str() : "?");
}

void LocationScreen::finish_reveal_load() {
    // Between frames: her definition and art, as finish_travel_load loads a
    // girl (the place and the daytime stay), off to the right to slide in.
    reveal_load_pending_ = false;
    const std::uint64_t t0 = platform::now_us();
    game_girl_ = travel_.girl;
    hair_pick_ = outfit_pick_ = -1;
    char error[160] = "";
    if (!load_girl(game_girl_, error, sizeof error)) {
        platform::log("secret: %s", error);
        close_request_ = true;
        return;
    }
    arrive_girl();
    platform::log("secret: %s loaded in %.0f ms", girl_def_ ? girl_def_->name.c_str() : "?", (platform::now_us() - t0) / 1000.0);
}

void LocationScreen::setup_focus() {
    Focus& f = focus_;
    f = Focus{};
    for (int k = 0; k < 4; ++k) {
        char name[16];
        std::snprintf(name, sizeof name, "FocusEdge%d", k);
        f.edge[k] = scene_.find(name);
        scene_.set_hidden(f.edge[k], true);
    }
}

void LocationScreen::focus_candidates(std::vector<int>* out) const {
    // What the D-pad can reach now: with the phone shut, the talk's
    // answers when they're up, else the action menu's live buttons and the
    // HunieBee tab; nothing while she speaks, a travel runs or an item is
    // held. The phone's own pages follow.
    if (mode_ != Mode::Game || !settled_ || travel_.state != Travel::State::None) return;
    if (phone_.state == Phone::State::Open) {
        // The phone's page: its enabled buttons and the slots and
        // icons its app hit-tests by place, and the tab (the back button);
        // nothing while an item is held or a page slides.
        if (inventory_busy() || gifts_.holding >= 0 || gifts_.returning >= 0) return;
        // A place: a node shown on the bottom screen, inside the phone's
        // window, that the app's own hit test answers to at its middle (so a
        // hidden box, another tab's or page's, can't take the frame).
        auto add_if = [&](int n, auto hits) {
            float x0, y0, x1, y1;
            if (n < 0 || !scene_.on_bottom(n) || !focus_rect(n, &x0, &y0, &x1, &y1)) return;
            const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
            if (cy > 204 || cx < 0 || cx > 320) return; // (the bottom row under the phone)
            if (!hits(cx, cy)) return;
            for (int o : *out) { // one frame a place: a slot and its button
                float a0, b0, a1, b1;
                if (focus_rect(o, &a0, &b0, &a1, &b1) && std::fabs((a0 + a1) / 2 - cx) < 3 && std::fabs((b0 + b1) / 2 - cy) < 3) return;
            }
            out->push_back(n);
        };
        auto add = [&](int n) { add_if(n, [](float, float) { return true; }); };
        // On a date the Inventory, Store and Traits are greyed out under the
        // not-on-a-date note: the back tab alone.
        if (date_app_locked()) {
            add(phone_.tab);
            return;
        }
        switch (phone_app_) {
            case kSettingsApp:
                // The frame's switches and the meters' buttons the app takes
                // now (SettingsApp::button_active: not the copy beside it, the
                // other frames or the hidden meters).
                if (!settings_app_.sliding()) {
                    for (int i = 0; i < scene_.node_count(); ++i) {
                        if (scene_.is_button(i) && settings_app_.button_active(i)) add(i);
                    }
                }
                break;
            case kInventoryApp:
                for (int i = inv_.page * Inv::kPerPage; i < (inv_.page + 1) * Inv::kPerPage; ++i) {
                    add_if(inv_.slot[i], [&, i](float x, float y) { return inventory_slot_at(x, y) == i; });
                }
                add(inv_.tab_arrow[0]); // (gifts / date gifts: no other way on the Old 3DS)
                add(inv_.tab_arrow[1]);
                break;
            case kStoreApp:
                for (int k = 0; k < Store::kItems; ++k) {
                    if (!scene_.hidden(shop_.item[k])) add(shop_.slot[k]); // (an empty entry isn't shown)
                }
                break;
            case kGirlFinderApp:
                for (int k = 0; k < GirlFinderApp::kIcons; ++k) {
                    add_if(finder_app_.icon_node(k), [&, k](float x, float y) { return finder_app_.icon_at(x, y) == k; });
                }
                break;
            case kGirlsApp:
                if (profile_) {
                    // Her profile: only what its touch takes on the tab shown
                    // (the tab arrows, her collection, the style switches, the
                    // photos and their variants; preferences and details have
                    // no presses).
                    const ProfileApp& pa = profile_app_;
                    for (int k = 0; k < 2; ++k) add_if(pa.arrow_node(k), [&, k](float x, float y) { return pa.arrow_at(x, y) == k; });
                    for (int k = 0; k < ProfileApp::kSlots; ++k) add_if(pa.slot_node(k), [&, k](float x, float y) { return pa.slot_at(x, y) == k; });
                    for (int kind = 0; kind < 2; ++kind) {
                        for (int k = 0; k < ProfileApp::kStyles; ++k) {
                            const int code = kind * ProfileApp::kStyles + k;
                            add_if(pa.switch_node(kind, k), [&, code](float x, float y) { return pa.style_at(x, y) == code; });
                        }
                    }
                    for (int k = 0; k < ProfileApp::kPhotoSlots; ++k) add_if(pa.photo_node(k), [&, k](float x, float y) { return pa.photo_at(x, y) == k; });
                    for (int k = 0; k < pa.variants_shown(); ++k) add_if(pa.variant_node(k), [&, k](float x, float y) { return pa.variant_at(x, y) == k; });
                } else {
                    for (int k = 0; k < GirlFinderApp::kIcons; ++k) {
                        add_if(girls_app_.icon_node(k), [&, k](float x, float y) { return girls_app_.icon_at(x, y) == k; });
                    }
                }
                break;
            case kTraitsApp:
                // (The slot's square: the item's icon spills past it.)
                for (int t = 0; t < TraitsApp::kTraits; ++t) add_if(traits_.slot(t), [&, t](float x, float y) { return traits_.item_at(x, y) == t; });
                break;
            case kMessagesApp:
                for (int m = 0; m < MessagesApp::kMessages; ++m) {
                    add_if(messages_app_.photo_button(m), [&, m](float x, float y) { return messages_app_.photo_button_at(x, y) == m; });
                }
                break;
            default: break;
        }
        add(phone_.tab);
        // The bottom row's six slots beside the tab (under the phone's
        // window, so past add's cut): the Inventory's alone,
        // where items move between them (elsewhere the frame gets lost down
        // there).
        for (int k = 0; k < Gifts::kSlots && phone_app_ == kInventoryApp; ++k) {
            float x0, y0, x1, y1;
            if (scene_.on_bottom(gifts_.slot[k]) && focus_rect(gifts_.slot[k], &x0, &y0, &x1, &y1)) out->push_back(gifts_.slot[k]);
        }
        return;
    }
    if (phone_.state != Phone::State::Closed) return;
    if (answers_.t >= 0 && answers_.out_t < 0) {
        for (int k = 0; k < answers_.count; ++k) {
            if (answers_.option[k] >= 0) out->push_back(answers_.option[k]);
        }
        return;
    }
    if (in_date()) {
        // A date: the board's cells, then its gifts in the column
        // (X opens the phone).
        if (board_places()) {
            for (int k = 0; k < PuzzleGame::kSquares; ++k) out->push_back(kCellPlace + k);
        }
        if (column_ && gifts_.holding < 0 && gifts_.returning < 0 && gifts_.given_t < 0) {
            for (int k = 0; k < Gifts::kSlots; ++k) {
                float x0, y0, x1, y1;
                if ((column_gifts_[k] != 0 || ghost_[k] != 0) && focus_rect(gifts_.slot[k], &x0, &y0, &x1, &y1)) out->push_back(gifts_.slot[k]);
            }
        }
        return;
    }
    if (talk_state_.active || gifts_.holding >= 0 || gifts_.returning >= 0 || gifts_.given_t >= 0) return;
    const Menu& m = menu_;
    if (menu_shown()) {
        for (int i = 0; i < Menu::kButtons; ++i) {
            if (m.button[i] >= 0 && m.enabled[i]) out->push_back(m.button[i]);
        }
        // The bottom row's six slots (to give her; the empty ones
        // too, so the frame can cross the row).
        for (int k = 0; k < Gifts::kSlots; ++k) {
            float x0, y0, x1, y1;
            if (focus_rect(gifts_.slot[k], &x0, &y0, &x1, &y1)) out->push_back(gifts_.slot[k]);
        }
    }
    if (phone_unlocked_ && phone_.tab >= 0 && !scene_.hidden(phone_.tab) && pauseable_) out->push_back(phone_.tab);
}

bool LocationScreen::focus_rect(int node, float* x0, float* y0, float* x1, float* y1) const {
    if (node >= kCellPlace) { // a board cell
        const int k = node - kCellPlace;
        return puzzle_.cell_rect(k / PuzzleGame::kCols, k % PuzzleGame::kCols, x0, y0, x1, y1);
    }
    // A place with a "...Background" child (the profile's collection slots,
    // the style switches) is framed on it: the item icon over a slot spills
    // past it. Looked up once a node.
    auto it = focus_bg_.find(node);
    if (it == focus_bg_.end()) {
        int bg = -1;
        for (int k = 0; k < scene_.node_count() && bg < 0; ++k) {
            if (scene_.parent(k) != node) continue;
            const char* n = scene_.node_name(k);
            const std::size_t len = n ? std::strlen(n) : 0;
            if (len >= 10 && std::strcmp(n + len - 10, "Background") == 0) bg = k;
        }
        it = focus_bg_.emplace(node, bg).first;
    }
    if (it->second >= 0 && scene_.node_rect(it->second, x0, y0, x1, y1)) {
        // The bottom row's slots: their art is 30 px of the 40 px sprite
        // (measured: 12.8% padding all round; the date column's
        // larger slots alike).
        for (int k = 0; k < Gifts::kSlots; ++k) {
            if (node != gifts_.slot[k]) continue;
            const float ix = 0.128f * (*x1 - *x0), iy = 0.128f * (*y1 - *y0);
            *x0 += ix, *x1 -= ix, *y0 += iy, *y1 -= iy;
        }
        return true;
    }
    return scene_.button_rect(node, x0, y0, x1, y1) || scene_.node_rect(node, x0, y0, x1, y1);
}

void LocationScreen::place_focus_frame(float x0, float y0, float x1, float y1, float pad) {
    // Two px wide, `pad` px outside the rectangle (3, as the gallery frames its
    // chosen thumbnail); the edges are 20-unit flat pieces at the bottom's scale.
    constexpr float kWidth = 2.0f, kPiece = 20.0f * 0.266667f;
    const float fx0 = x0 - pad, fy0 = y0 - pad, fx1 = x1 + pad, fy1 = y1 + pad;
    const float boxes[4][4] = {{fx0, fy0, fx1 - fx0, kWidth},          // top
                               {fx0, fy1 - kWidth, fx1 - fx0, kWidth}, // bottom
                               {fx0, fy0, kWidth, fy1 - fy0},          // left
                               {fx1 - kWidth, fy0, kWidth, fy1 - fy0}}; // right
    for (int k = 0; k < 4; ++k) {
        const int n = focus_.edge[k];
        if (n < 0) continue;
        scene_.set_hidden(n, false);
        scene_.set_place(n, boxes[k][0], boxes[k][1], 1.0f);
        if (NodeAnim* a = scene_.anim(n)) {
            a->sx = boxes[k][2] / kPiece;
            a->sy = boxes[k][3] / kPiece;
        }
    }
}

void LocationScreen::update_focus(float dt, input::State* in) {
    (void)dt;
    Focus& f = focus_;
    if (in->touch.down && f.tap == 0) f.shown = false; // the stylus takes over
    std::vector<int> cands;
    focus_candidates(&cands);
    // An edge roll's landing: once the next page's places are up (a frame on),
    // the one in the row it left, at the side it comes in from.
    if (f.roll_dir != 0) {
        f.roll_wait -= dt;
        if (f.roll_wait < 0.95f && !cands.empty()) {
            int best = -1;
            float best_dy = 0, best_x = 0;
            for (int c : cands) {
                float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                if (c == phone_.tab || !focus_rect(c, &x0, &y0, &x1, &y1)) continue;
                const float dy = std::fabs((y0 + y1) / 2 - f.roll_y), x = (x0 + x1) / 2;
                const bool nearer = best < 0 || dy < best_dy - 4 ||
                                    (dy < best_dy + 4 && (f.roll_dir > 0 ? x < best_x : x > best_x));
                if (nearer) best = c, best_dy = dy, best_x = x;
            }
            if (best >= 0) f.node = best;
            f.roll_dir = 0;
        } else if (f.roll_wait <= 0) {
            f.roll_dir = 0;
        }
    }
    // An info-only place looked at: its tooltip kept up (the finger held on
    // it) until A or B (or the D-pad), then the finger moved off it a frame
    // and let go there, so it's never a press.
    if (f.peek) {
        if (in->touch.down) {
            f.peek = 0;
        } else {
            if (f.peek == 1 && (in->pressed & (input::kA | input::kB | input::kUp | input::kDown | input::kLeft | input::kRight))) f.peek = 2;
            in->pressed = 0;
            if (f.peek == 1) {
                in->touch.down = true;
                in->touch.x = f.peek_x;
                in->touch.y = f.peek_y;
            } else if (f.peek == 2) {
                in->touch.down = true; // off every place, a frame
                in->touch.x = -40;
                in->touch.y = -40;
                f.peek = 3;
            } else {
                in->touch.down = false; // let go there
                in->touch.x = -40;
                in->touch.y = -40;
                f.peek = 0;
            }
            float x0, y0, x1, y1;
            if (f.node >= 0 && focus_rect(f.node, &x0, &y0, &x1, &y1)) place_focus_frame(x0, y0, x1, y1);
            return;
        }
    }
    // An item held by the buttons: the finger kept down where it is; the
    // D-pad moves it between the places it can be let go, A lets go, B puts
    // it back; a real touch ends it.
    if (f.hold) {
        if (in->touch.down) {
            f.hold = false;
        } else {
            std::vector<int> targets;
            hold_targets(&targets);
            const unsigned dirs = in->pressed & (input::kUp | input::kDown | input::kLeft | input::kRight);
            bool moved_now = false; // (a let-go waits a frame after any move: judged where the finger was)
            if (dirs && !f.release) {
                float cx0, cy0, cx1, cy1;
                if (hold_rect(f.hold_at, &cx0, &cy0, &cx1, &cy1)) {
                    const float cx = (cx0 + cx1) / 2, cy = (cy0 + cy1) / 2;
                    int best = -100;
                    float best_score = 0;
                    for (int t : targets) {
                        if (t == f.hold_at) continue;
                        float x0, y0, x1, y1;
                        if (!hold_rect(t, &x0, &y0, &x1, &y1)) continue;
                        const float dx = (x0 + x1) / 2 - cx, dy = (y0 + y1) / 2 - cy;
                        const float row = 0.5f * std::max(cy1 - cy0, y1 - y0);
                        float score = -1;
                        if ((dirs & input::kRight) && dx > 4 && std::fabs(dy) <= row) score = dx + 2 * std::fabs(dy);
                        if ((dirs & input::kLeft) && dx < -4 && std::fabs(dy) <= row) score = -dx + 2 * std::fabs(dy);
                        if ((dirs & input::kDown) && dy > 4) score = dy + 2 * std::fabs(dx);
                        if ((dirs & input::kUp) && dy < -4) score = -dy + 2 * std::fabs(dx);
                        if (score >= 0 && (best == -100 || score < best_score)) best = t, best_score = score;
                    }
                    // Up with nothing above: the drop zone; down from it: home.
                    if (best == -100 && (dirs & input::kUp) && f.hold_home < kCellPlace) best = -2;
                    if (best == -100 && (dirs & input::kDown) && f.hold_at == -2) best = f.hold_home;
                    if (best != -100) {
                        float x0, y0, x1, y1;
                        hold_rect(best, &x0, &y0, &x1, &y1);
                        f.hold_at = best;
                        f.hold_x = (x0 + x1) / 2;
                        f.hold_y = (y0 + y1) / 2;
                        f.at_t = 0;
                        moved_now = true;
                    }
                }
            }
            in->pressed &= ~dirs;
            if (in->pressed & input::kA) f.release = true;
            bool moved_home = false;
            if ((in->pressed & input::kB) && !f.release) {
                // Back home, held there a frame before letting go: a release
                // is judged where the finger was the frame before, and B must
                // never place it where it was taken.
                f.release = true;
                moved_home = f.hold_at != f.hold_home;
                f.hold_at = f.hold_home;
                f.hold_x = f.home_x;
                f.hold_y = f.home_y;
            }
            // While an item is held, every other button waits (else X closes the
            // phone under it, L / R switch the app).
            in->pressed = 0;
            f.at_t += dt;
            // Let go once the box it's over is down (0.125 s; a moment more).
            const bool go = f.release && !moved_home && !moved_now && (f.hold_at != -2 || f.at_t >= 0.3f);
            in->touch.down = !go;
            in->touch.x = f.hold_x;
            in->touch.y = f.hold_y;
            if (go) {
                f.hold = f.release = false;
                // The frame where it was placed (home after B; the slot it
                // went to after A; the drop zone isn't a place: home).
                f.node = f.hold_at >= 0 ? f.hold_at : f.hold_home;
            }
            float x0, y0, x1, y1;
            if (f.hold && hold_rect(f.hold_at, &x0, &y0, &x1, &y1)) place_focus_frame(x0, y0, x1, y1);
            else for (int n : f.edge) scene_.set_hidden(n, true);
            return;
        }
    }
    bool has = false;
    for (int c : cands) has = has || c == f.node;
    // A board cell keeps the frame through the board's cascade (it takes no
    // input meanwhile; the frame would come back at the first cell).
    const bool board_wait = f.node >= kCellPlace && in_date() && puzzle_.active() && puzzle_.begun() && !puzzle_.ending();
    if (cands.empty() && !board_wait) {
        // A moment with nowhere to go (an item flying back, a gift given):
        // the frame kept, hidden, unless it lasts.
        f.lost_t += dt;
        if (f.lost_t > 1.5f && f.roll_dir == 0) {
            f.shown = false;
            f.node = -1;
        }
    } else {
        f.lost_t = 0;
        if (!has && !board_wait && f.node >= 0) {
            // Its place gone: the nearest to where it was.
            int best = -1;
            float best_d = 0;
            for (int c : cands) {
                float x0, y0, x1, y1;
                if (!focus_rect(c, &x0, &y0, &x1, &y1)) continue;
                const float dx = (x0 + x1) / 2 - f.last_x, dy = (y0 + y1) / 2 - f.last_y;
                if (best < 0 || dx * dx + dy * dy < best_d) best = c, best_d = dx * dx + dy * dy;
            }
            f.node = best;
        }
    }
    const unsigned dirs = in->pressed & (input::kUp | input::kDown | input::kLeft | input::kRight);
    bool return_edge = false;
    // A phone page with nothing to pick but the back tab (a finished unique
    // tab): left / right turn it at once.
    bool page_empty = phone_.state == Phone::State::Open;
    for (int c : cands) page_empty = page_empty && c == phone_.tab;
    if (dirs && page_empty && (dirs & (input::kLeft | input::kRight))) {
        f.roll_dir = (dirs & input::kRight) ? 1 : -1;
        f.roll_y = 0;
        f.roll_wait = 1.0f;
        f.shown = true;
        return_edge = true;
        in->pressed &= ~(input::kUp | input::kDown);
    } else if (dirs && !cands.empty()) {
        if (!f.shown || f.node < 0) {
            // The first press shows the frame, where it was or on the first button.
            if (f.node < 0) f.node = cands[0];
            f.shown = true;
        } else {
            float cx0 = 0, cy0 = 0, cx1 = 0, cy1 = 0;
            if (focus_rect(f.node, &cx0, &cy0, &cx1, &cy1)) {
                const float cx = (cx0 + cx1) / 2, cy = (cy0 + cy1) / 2;
                int best = -1;
                float best_score = 0;
                for (int c : cands) {
                    if (c == f.node) continue;
                    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                    if (!focus_rect(c, &x0, &y0, &x1, &y1)) continue;
                    const float dx = (x0 + x1) / 2 - cx, dy = (y0 + y1) / 2 - cy;
                    // Left / right keep to the row: a place whose middle is
                    // within the taller one's half height (not the arrows below
                    // before the page's edge).
                    const float row = 0.5f * std::max(cy1 - cy0, y1 - y0);
                    float score = -1;
                    if ((dirs & input::kRight) && dx > 4 && std::fabs(dy) <= row) score = dx + 2 * std::fabs(dy);
                    if ((dirs & input::kLeft) && dx < -4 && std::fabs(dy) <= row) score = -dx + 2 * std::fabs(dy);
                    if ((dirs & input::kDown) && dy > 4) score = dy + 2 * std::fabs(dx);
                    if ((dirs & input::kUp) && dy < -4) score = -dy + 2 * std::fabs(dx);
                    if (score >= 0 && (best < 0 || score < best_score)) best = c, best_score = score;
                }
                if (best < 0 && in_date() && f.node >= kCellPlace && (dirs & (input::kLeft | input::kRight))) {
                    // A date's board toward its column with no gift level with
                    // the frame (the phone's place at the top, an empty slot):
                    // the column's nearest gift by height (else the top row
                    // can't reach the column).
                    for (int c : cands) {
                        if (c >= kCellPlace) continue;
                        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                        if (!focus_rect(c, &x0, &y0, &x1, &y1)) continue;
                        const float dx = (x0 + x1) / 2 - cx, dy = std::fabs((y0 + y1) / 2 - cy);
                        if (!((dirs & input::kRight) ? dx > 4 : dx < -4)) continue;
                        if (best < 0 || dy < best_score) best = c, best_score = dy;
                    }
                }
                if (best >= 0) f.node = best;
                if (best < 0 && (dirs & (input::kLeft | input::kRight)) && phone_.state == Phone::State::Open) {
                    // The edge: the page turns (its own handler, below), the
                    // frame lands in this row of the next one.
                    f.roll_dir = (dirs & input::kRight) ? 1 : -1;
                    f.roll_y = cy;
                    f.roll_wait = 1.0f;
                }
                // Left / right with nothing further that way: the page's own
                // turn (the next page, frame or tab).
                if (best < 0) in->pressed &= ~(dirs & (input::kUp | input::kDown));
                else in->pressed &= ~dirs;
                return_edge = best < 0;
            }
        }
        if (!return_edge) in->pressed &= ~dirs;
    }
    // A on an item: it's picked up and held.
    if (f.shown && f.node >= 0 && f.tap == 0 && (in->pressed & input::kA) && item_place(f.node)) {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (focus_rect(f.node, &x0, &y0, &x1, &y1)) {
            f.hold = true;
            f.release = false;
            f.hold_home = f.hold_at = f.node;
            f.home_x = f.hold_x = (x0 + x1) / 2;
            f.home_y = f.hold_y = (y0 + y1) / 2;
            f.at_t = 0;
            in->pressed &= ~input::kA;
            in->touch.down = true;
            in->touch.x = f.hold_x;
            in->touch.y = f.hold_y;
            return;
        }
    }
    // A on an info-only place: its tooltip, kept until A or B.
    if (f.shown && f.node >= 0 && f.tap == 0 && (in->pressed & input::kA) && info_place(f.node)) {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (focus_rect(f.node, &x0, &y0, &x1, &y1)) {
            f.peek = 1;
            f.peek_x = (x0 + x1) / 2;
            f.peek_y = (y0 + y1) / 2;
            in->pressed &= ~input::kA;
            in->touch.down = true;
            in->touch.x = f.peek_x;
            in->touch.y = f.peek_y;
            return;
        }
    }
    // A: a tap on it, two frames (the touch, then its release where it was).
    if (f.shown && f.node >= 0 && f.tap == 0 && (in->pressed & input::kA)) {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (focus_rect(f.node, &x0, &y0, &x1, &y1)) {
            f.tap = 2;
            f.tap_x = (x0 + x1) / 2;
            f.tap_y = (y0 + y1) / 2;
            in->pressed &= ~input::kA;
        }
    }
    if (f.tap > 0) {
        in->touch.down = f.tap == 2;
        in->touch.x = f.tap_x;
        in->touch.y = f.tap_y;
        --f.tap;
    }
    // The frame.
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (f.shown && f.node >= 0 && (!cands.empty() || board_wait) && focus_rect(f.node, &x0, &y0, &x1, &y1)) {
        f.last_x = (x0 + x1) / 2;
        f.last_y = (y0 + y1) / 2;
        // The tab's thin art takes the frame close; the
        // finder's and girls' portraits sit 3-4 px inside their sprites
        // (measured), so their box is the frame.
        bool portrait = false;
        for (int k = 0; k < GirlFinderApp::kIcons; ++k) {
            portrait = portrait || f.node == finder_app_.icon_node(k) || f.node == girls_app_.icon_node(k);
        }
        place_focus_frame(x0, y0, x1, y1, f.node == phone_.tab ? 0.5f : portrait ? 0.0f : 3.0f);
    } else {
        for (int n : f.edge) scene_.set_hidden(n, true);
    }
}

bool LocationScreen::board_places() const {
    const PuzzleGame* g = puzzle_.active() ? puzzle_.game() : nullptr;
    return g && puzzle_.begun() && !puzzle_.ending() && !puzzle_.paused() &&
           (g->state() == PuzzleState::Waiting || g->state() == PuzzleState::Targeting) && phone_.state == Phone::State::Closed;
}

bool LocationScreen::item_place(int node) {
    // A token on the board while it waits: grabbed and slid; a
    // gift waiting for its target takes a tap there instead.
    if (node >= kCellPlace) {
        const PuzzleGame* g = puzzle_.game();
        return g && g->state() == PuzzleState::Waiting;
    }
    // A place whose item A picks up: the bottom row's gifts (or a date's), the
    // inventory's slots with an item, the store's items for sale, the traits.
    for (int k = 0; k < Gifts::kSlots; ++k) {
        if (node != gifts_.slot[k]) continue;
        // (With the phone open only the Inventory moves the row's items.)
        if (phone_.state == Phone::State::Open && phone_app_ != kInventoryApp) return false;
        if (phone_.state == Phone::State::Open) return slot_shown_item(Inv::kSlots + k) != 0;
        return in_date() ? column_gifts_[k] != 0 : gifts_.item[k] != 0;
    }
    if (phone_.state != Phone::State::Open) return false;
    if (phone_app_ == kInventoryApp) {
        for (int i = 0; i < Inv::kSlots; ++i) {
            if (node == inv_.slot[i]) return slot_shown_item(i) != 0;
        }
    }
    if (phone_app_ == kStoreApp) {
        for (int k = 0; k < Store::kItems; ++k) {
            if (node == shop_.slot[k]) return !store_lists_[shop_.tab][k].sold_out;
        }
    }
    if (phone_app_ == kTraitsApp) {
        for (int t = 0; t < TraitsApp::kTraits; ++t) {
            if (node == traits_.slot(t)) return trait_levels_[t] < TraitsApp::kMaxLevel; // (a maxed one only looks)
        }
    }
    if (phone_app_ == kGirlFinderApp) { // (picked up to travel: the Travel box)
        for (int k = 0; k < GirlFinderApp::kIcons; ++k) {
            if (node == finder_app_.icon_node(k)) return true;
        }
    }
    return false;
}

bool LocationScreen::info_place(int node) {
    // Places whose press only shows their tooltip: her collection's slots, a
    // maxed trait, a sold-out item in the store; on a date, a given gift's
    // ghost in the column (Nectar's own).
    if (in_date() && column_ && phone_.state == Phone::State::Closed) {
        for (int k = 0; k < Gifts::kSlots; ++k) {
            if (node == gifts_.slot[k]) return column_gifts_[k] == 0 && ghost_[k] != 0;
        }
    }
    if (phone_.state != Phone::State::Open || item_place(node)) return false;
    if (phone_app_ == kGirlsApp && profile_) {
        for (int k = 0; k < ProfileApp::kSlots; ++k) {
            if (node == profile_app_.slot_node(k)) return true;
        }
    }
    if (phone_app_ == kTraitsApp) {
        for (int t = 0; t < TraitsApp::kTraits; ++t) {
            if (node == traits_.slot(t)) return true;
        }
    }
    if (phone_app_ == kStoreApp) {
        for (int k = 0; k < Store::kItems; ++k) {
            if (node == shop_.slot[k]) return true;
        }
    }
    return false;
}

void LocationScreen::hold_targets(std::vector<int>* out) const {
    // Where a held item can be let go: home and the drop zone at the top (the
    // give bubble, the toss / buy / upgrade box); from the inventory, its
    // other slots on the page and the bottom row too.
    out->push_back(focus_.hold_home);
    if (focus_.hold_home >= kCellPlace) {
        // A token: the cells of its row and column (the game slides the line).
        const int k = focus_.hold_home - kCellPlace, row = k / PuzzleGame::kCols, col = k % PuzzleGame::kCols;
        for (int c = 0; c < PuzzleGame::kCols; ++c) {
            if (c != col) out->push_back(kCellPlace + row * PuzzleGame::kCols + c);
        }
        for (int r = 0; r < PuzzleGame::kRows; ++r) {
            if (r != row) out->push_back(kCellPlace + r * PuzzleGame::kCols + col);
        }
        return;
    }
    out->push_back(-2);
    if (phone_.state == Phone::State::Open && phone_app_ == kInventoryApp) {
        for (int i = inv_.page * Inv::kPerPage; i < (inv_.page + 1) * Inv::kPerPage; ++i) {
            if (inv_.slot[i] != focus_.hold_home) out->push_back(inv_.slot[i]);
        }
        for (int k = 0; k < Gifts::kSlots; ++k) out->push_back(gifts_.slot[k]);
    }
}

bool LocationScreen::hold_rect(int target, float* x0, float* y0, float* x1, float* y1) const {
    if (target == -2) { // the drop zone: the bubble / box at the top, centred
        *x0 = 120, *y0 = 6, *x1 = 200, *y1 = 36;
        return true;
    }
    return focus_rect(target, x0, y0, x1, y1);
}

void LocationScreen::bonus_sounds(int set) {
    // The PC's bonus-round sounds (her sexual sound sets, no bubble):
    // a line of the set on its own, voice only, at her base volume for them.
    if (talk_.sexual_sounds < 0) return;
    const TalkReaction* r = talk_.reaction(talk_.sexual_sounds);
    const TalkLine* line = reaction_line(talk_.sexual_sounds, set);
    if (!line) return;
    Talk& t = talk_state_;
    t.active = true;
    t.standalone = true;
    t.stack.clear();
    t.standalone_passive = !(r && r->skippable);
    date_.bubble_out = -1;
    read_line(*line, false, true);
}

void LocationScreen::begin_bonus_fade() {
    // The PC's bonus round fade-out: the black over the screens from 0.5 s
    // (2.5 s, out sine), 8 s in all with the music down to 32% over 10 s the
    // first time, 10 s with the music stopping over 10 s again; then her
    // photo (the first time) or the grid away under the black.
    Date& d = date_;
    d.state = Date::State::BonusFade;
    d.fade_t = 0;
    d.fade_seconds = d.first_bonus ? 8.0f : 10.0f;
    d.bubble_out = -1;
    if (sounds_) {
        if (d.first_bonus) sounds_->music_level(0.32f, 10.0f);
        else sounds_->fade_music(10.0f);
    }
    // The transition screen's black alone (as depart() readies it).
    scene_.set_hidden(scene_.find("TransitionScreen"), false);
    auto alpha = [&](int node, float a) {
        if (NodeAnim* n = scene_.anim(node)) n->alpha = a;
    };
    auto group = [&](int node, float a) {
        if (NodeAnim* n = scene_.anim(node)) n->group_alpha = a;
    };
    alpha(card_.overlay, 0);
    alpha(card_.mid_bar, 0);
    group(card_.day, 0);
    group(card_.time, 0);
    alpha(card_.location, 0);
    scene_.set_hidden(scene_.find("TransitionScreenTitleBar"), true);
    scene_.set_hidden(scene_.find("TransitionScreenSavedNote"), true);
    travel_.bottom_seconds = 2.5f; // the bottom's black with the top's
    platform::log("date: the bonus round's fade out (%s)", d.first_bonus ? "the first time: her photo next" : "again");
}

void LocationScreen::update_bonus_end(float dt, const input::State& in) {
    Date& d = date_;
    if (d.state == Date::State::BonusFade) {
        d.fade_t += dt < 0.05f ? dt : 0.05f;
        if (NodeAnim* n = scene_.anim(card_.overlay)) n->alpha = progress(d.fade_t, 0.5f, 2.5f, Ease::OutSine);
        if (d.fade_t >= 0.5f) travel_.bottom_to = 0;
        if (d.fade_t >= d.fade_seconds) {
            if (d.first_bonus) {
                open_bonus_photo();
            } else {
                d.state = Date::State::Hiding; // (the grid hidden: leaving the date next)
                puzzle_.begin_hide();
            }
        }
        return;
    }
    if (d.state != Date::State::BonusPhoto) return;
    // The PC's photo gallery in single-photo mode: in from the black over 4 s (in
    // sine), then a tap (or A, B) sends it back the same way (4 s, out sine;
    // the music stops over 4 s) and the round's over (Nectar's own).
    PhotoView& v = photo_view_;
    if (v.loaded.empty() || v.loaded != v.wanted) return; // (loading between frames)
    if (v.fade_t < 0) v.fade_t = 0;
    v.fade_t += dt;
    const float k = v.fade_t < 4 ? v.fade_t / 4 : 1.0f;
    const float alpha = v.closing ? 1 - ease(Ease::OutSine, k, 1) : ease(Ease::InSine, k, 1);
    if (NodeAnim* a = scene_.anim(v.node)) a->alpha = alpha;
    if (NodeAnim* a = scene_.anim(v.back)) a->alpha = alpha; // (the gallery's bands with it)
    if (!v.closing && v.fade_t >= 4 && ((!in.touch.down && was_touching_) || (in.pressed & (input::kA | input::kB)))) {
        v.closing = true;
        v.fade_t = 0;
        if (sounds_) sounds_->fade_music(4.0f);
        platform::log("photo: the bonus round's closed");
    } else if (v.closing && v.fade_t >= 4) {
        close_photo();
        v.bonus = false;
        v.closing = false;
        v.fade_t = -1;
        if (NodeAnim* a = scene_.anim(v.node)) a->alpha = 1;
        if (NodeAnim* a = scene_.anim(v.back)) a->alpha = 1;
        scene_.clear_color_override(v.back); // (the texts' blue again)
        d.state = Date::State::Hiding;
        puzzle_.begin_hide();
    }
}

void LocationScreen::open_bonus_photo() {
    // The fade-out done, the first time: her new photo (the 4th)
    // on its own, on the top screen with the bottom black.
    PhotoView& v = photo_view_;
    if (photo_girls_.empty()) load_photo_girls();
    const GalleryPhoto* photo = nullptr;
    std::string collection;
    for (const GalleryGirl& g : photo_girls_) {
        if (!girl_def_ || g.id != girl_def_->id || g.photos.size() < 4) continue;
        photo = &g.photos[3];
        collection = g.collection;
    }
    if (!photo || photo->full.empty() || v.node < 0) {
        platform::log("photo: none for the bonus round (girl %d, photo 4)", girl_def_ ? girl_def_->id : -1);
        date_.state = Date::State::Hiding;
        puzzle_.begin_hide();
        return;
    }
    if (v.message >= 0 || v.profile >= 0) close_photo();
    v.message = -1;
    v.profile = -1;
    v.bonus = true;
    v.closing = false;
    v.fade_t = -1;
    // (The PC's single-photo mode opens on the version its gallery would.)
    v.wanted = collection + "." + photo->full[static_cast<std::size_t>(photo_open_index(*photo, !store_->uncensored(), game_gender_ == 1))];
    date_.state = Date::State::BonusPhoto;
    platform::log("photo: %s (the bonus round's)", v.wanted.c_str());
}

void LocationScreen::on_settled() {
    // The PC's place, settled: while the tutorial runs, a step more; a met
    // girl greets you; before the tutorial is done, its opening scene for the
    // step; a girl you haven't met, her intro scene. A date place starts
    // the date; the ending, when due, plays first.
    if (mode_ != Mode::Game) return;
    if (!tutorial_complete_) ++tutorial_step_;
    if (phone_unlocked_) pauseable_ = true;
    // A date place (the PC's date state): the game starts.
    if (location_ && location_->type != 0) {
        if (date_.state != Date::State::Travelling) {
            date_ = Date{};
            date_.state = Date::State::Travelling;
            date_.return_location = -1;
        }
        start_date();
        return;
    }
    save::SaveGame::GirlState st;
    const bool met = girl_def_ && store_->game().girl_state(slot_, girl_def_->id, &st) && st.met_status == kMetStatusMet;
    if (ending_pending_) {
        // The PC's place each frame, just settled: the ending (Kyu, the morning
        // after Venus's bonus round), shown once (its saved flag).
        ending_pending_ = false;
        store_->game().set_slot_bool(slot_, "endingSceneShown", true);
        platform::log("secret: the ending");
        if (play_scene("ending")) return;
    }
    if (met) {
        if (skip_greeting_) skip_greeting_ = false; // the greeting skipped: back from a date
        else greet();
        return;
    }
    if (!tutorial_complete_) {
        if (play_scene("opening " + std::to_string(tutorial_step_))) return;
    }
    // Meeting her: her intro scene (her definition's,
    // scenes.txt "scene intro <id>"; Kyu at her side as its alt girl).
    if (girl_def_ && play_scene("intro " + std::to_string(girl_def_->id))) return;
    platform::log("game: %s isn't met and has no intro scene (convert again)", girl_def_ ? girl_def_->name.c_str() : "?");
}

bool LocationScreen::play_scene(const std::string& name) {
    // The PC's scene playing: the menu goes, its steps one by one.
    for (const ScriptedScene& sc : scripted_) {
        if (sc.name != name) continue;
        Talk& t = talk_state_;
        t.active = true;
        t.standalone = false;
        t.stack.clear();
        t.stack.push_back({&sc.steps, -1});
        script_ = Script{};
        script_.active = true;
        menu_.out_t = 0;
        platform::log("scene: %s", name.c_str());
        talk_step();
        return true;
    }
    platform::log("scene: no %s in scenes.txt (convert again)", name.c_str());
    return false;
}

void LocationScreen::refresh_phone_lock() {
    // The bottom row's checkered strip: only under something, the gift
    // slots (they ride on her panel, down while it is) or the HunieBee tab
    // (in the opening neither is up). The first
    // unlock slides it up from below the screen, then the tab fades in.
    if (gifts_.strip >= 0) {
        scene_.set_hidden(gifts_.strip, !(gifts_.shown && (phone_unlocked_ || stats_up_)));
        if (NodeAnim* a = scene_.anim(gifts_.strip)) {
            a->oy = (strip_rise_ >= 0 ? kStripDrop * (1 - progress(strip_rise_, 0, 1, Ease::OutCubic)) : 0) + (date_row_ ? date_drop_ : 0);
        }
    }
    // The HunieBee tab: hidden until Kyu hands the phone over (the PC's
    // HunieBee button at alpha 0), fading in as she does (0.5 s); and with
    // the bottom screen through a travel's fade to black (fade_bottom).
    if (phone_.tab < 0) return;
    scene_.set_hidden(phone_.tab, !(gifts_.shown && phone_unlocked_));
    if (NodeAnim* a = scene_.anim(phone_.tab)) {
        a->group_alpha = (strip_rise_ >= 0 ? 0.0f : tab_fade_ >= 0 ? tab_fade_ : 1.0f) * travel_.bottom;
    }
}

void LocationScreen::show_look() {
    // The PC's girl shown, then her profile's hair and outfit picks on top,
    // so a re-show (a Nude Cheats or Mods change) never drops them.
    GirlLookChoice look = look_;
    look.bonus_round = bonus_look();
    // The Nude Cheats: Always, nude in normal scenes too; Sex Start and
    // Always, the bonus round without its underwear from the start.
    look.nude = !bonus_look() && settings_->nude == NudeCheat::Always;
    look.underwear_off = bonus_look() && settings_->nude != NudeCheat::Normal;
    girl_.show(look, &random_);
    if (hair_pick_ >= 0) girl_.set_style(hair_pick_);
    if (outfit_pick_ >= 0 && !bonus_look() && !look.nude) girl_.set_style(outfit_pick_);
    if (duo_.def) { // the alt girl in a scene under way: the same cheats
        duo_.girl.show(look_for(*duo_.def), &random_);
        apply_styles(duo_.girl, duo_.styles, settings_->nude == NudeCheat::Always);
    }
}

void LocationScreen::close() {
    // Before the scene goes: its animations (they write into its pieces)
    // and a date's puzzle (it frees its grid's art from the scene).
    tweens_.kill_all();
    for (auto& girl : meter_tween_)
        for (auto& meter : girl)
            for (Tweens::Handle& h : meter) h = {};
    if (puzzle_.active()) puzzle_.stop();
    particles_.detach();
    if (sounds_) {
        sounds_->stop_voice("the place closed");
        sounds_->pause_voice(false); // (the pause ends with the place: the next session's voices aren't held)
        sounds_->stop_music();
    }
    looks_.release();
    scene_.unload();
    girls_.clear();
    locations_.clear();
    girl_def_ = nullptr;
    location_ = nullptr;
    background_wanted_.clear();
    background_loaded_.clear();
    active_ = false;
    settled_ = false;
    card_ = Card{};
    if (led_applied_) { // the console's light off with the game
        led_applied_ = led_state_ = 0;
        platform::set_message_led(0, kLedColors[0].led);
    }
}

bool LocationScreen::take_close_request() {
    const bool r = close_request_;
    close_request_ = false;
    return r;
}

bool LocationScreen::take_screen_mode_request() {
    const bool r = screen_mode_request_;
    screen_mode_request_ = false;
    if (r) top_reload_ = true;
    return r;
}

void LocationScreen::set_labels(int minutes, int money, int hunie) {
    // The PC's top bar clock: the day and the time; munie and hunie.
    static const char* const kWeekdays[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    char day[16];
    const int calendar = save::calendar_day(minutes, true);
    const int weekday = save::weekday(minutes, true);
    if (calendar > 0) std::snprintf(day, sizeof day, "%s %02d", kWeekdays[weekday % 7], calendar);
    else std::snprintf(day, sizeof day, "%s", kWeekdays[weekday % 7]);
    scene_.set_text(scene_.find("DayLabel"), day);
    scene_.set_text(scene_.find("DaytimeLabel"), kDaytimes[daytime_]);
    scene_.set_text(scene_.find("MoneyLabel"), currency(money).c_str());
    scene_.set_text(scene_.find("HunieLabel"), currency(hunie).c_str());
}

void LocationScreen::set_girl_picture() {
    // Her picture in the girl panel ("<first name>_full").
    std::string pic = girl_def_->name;
    for (char& c : pic) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    pic += "_full";
    if (!scene_.set_sprite(scene_.find("GirlStatsPic"), pic.c_str())) platform::log("location: no picture %s", pic.c_str());
}

void LocationScreen::show_daytime(int daytime) {
    daytime_ = (daytime + 4) % 4;
    background_wanted_ = location_->background(daytime_);
    scene_.set_hidden(background_node_, true); // until it loads, between frames
    if (scene_.find("DaytimeLabel") >= 0) scene_.set_text(scene_.find("DaytimeLabel"), kDaytimes[daytime_]);
}

void LocationScreen::between_frames() {
    // The date's puzzle: its grid art loads or goes here.
    if (puzzle_stop_) {
        puzzle_stop_ = false;
        puzzle_.stop();
        reset_effects();
    }
    if (puzzle_start_) {
        puzzle_start_ = false;
        start_puzzle();
        if (date_.state == Date::State::Playing) puzzle_.reveal(); // (the grid asked for already)
    }
    // Screen View: the top's art for the new mode, everything else kept.
    if (top_reload_) {
        top_reload_ = false;
        char error[160] = "";
        if (!scene_.reload_top(error, sizeof error)) platform::log("location: %s", error);
        background_loaded_.clear(); // the background's sheet again
        girl_art_reload_ = true;
    }
    // The Messages photo in place of her art, or her art again.
    load_photo();
    // Her profile's small photos (her sheet), once it shows.
    if (profile_load_) {
        profile_load_ = false;
        char error[160] = "";
        if (!profile_app_.load_photos(error, sizeof error)) platform::log("profile: photos: %s", error);
    }
    // The phone's busiest pages into fast memory (after its app shows).
    if (hot_pending_) {
        hot_pending_ = false;
        const std::uint32_t moved = scene_.move_hot_textures();
        platform::log("fast memory: %.2f MB of textures moved, %.2f MB free", moved / 1048576.0,
                      gfx::fast_memory_free() / 1048576.0);
    }
    if (girl_art_reload_ && !photo_view_.girl_freed) {
        girl_art_reload_ = false;
        reload_girl_art();
        // Her look again with the art she has now (else Nude Cheats
        // Always with Mods on, then Mods off, gives her the bra
        // back as well as the panties: the strip runs on the mod's layers
        // only). As a Nude Cheats change does (Action::GirlLook).
        if (girl_look_again_ && girl_def_) show_look();
        girl_look_again_ = false;
    }
    // Continue: the girl once the card is all in (it stands still while she loads).
    if (active_ && mode_ == Mode::Game && girl_pending_ && card_.t >= kCardIn) finish_game_load();
    if (active_ && mode_ == Mode::Game && travel_load_pending_ && card_.active && card_.travel && card_.t >= card_.full) finish_travel_load();
    if (active_ && mode_ == Mode::Game && reveal_load_pending_) finish_reveal_load();
    load_background();
}

void LocationScreen::load_background() {
    if (!active_ && background_wanted_.empty()) return;
    if (background_wanted_.empty()) return;
    if (background_wanted_ == background_loaded_) {
        // The same picture (a secret girl's reveal, a travel to the same place):
        // shown again (show_daytime hides it until its load; else the
        // place goes missing after Momo's reveal).
        scene_.set_hidden(background_node_, false);
        return;
    }
    char error[160] = "";
    if (!scene_.load_lazy(background_node_, background_wanted_.c_str(), error, sizeof error, location_->collection.c_str())) {
        platform::log("location: %s", error);
        background_wanted_.clear();
        return;
    }
    background_loaded_ = background_wanted_;
    scene_.set_sprite(background_node_, background_loaded_.c_str());
    scene_.set_hidden(background_node_, false);
    // The bottom's blurred copy of it (its own collection, <name>-blur6).
    if (bottom_background_node_ >= 0) {
        const std::string blurred = location_->collection + "-blur6";
        if (scene_.load_lazy(bottom_background_node_, background_loaded_.c_str(), error, sizeof error, blurred.c_str())) {
            scene_.set_sprite(bottom_background_node_, background_loaded_.c_str());
            scene_.set_hidden(bottom_background_node_, false);
        } else {
            platform::log("location: no blurred bottom (%s; convert again)", error);
            scene_.set_hidden(bottom_background_node_, true);
        }
    }
}

void LocationScreen::setup_stereo_order() {
    // World z (more negative nearer): the main girl's pieces -222 .. -228,
    // the other's -279 .. -285; the top bar -300 and the puzzle's status
    // -359, over both girls as the PC's, at depth 1.6, just nearer than the
    // girls' layers (layouts/location.txt; 2026-12-23, testers' ask: the HUD
    // in front again). The chat boxes in front of both girls too (in the PC
    // each girl's is under the other girl): -300 / -302, their prompts -310 /
    // -312 (in front of each); at depth 2.7, nearer than any girl. Own z =
    // target - its parents'.
    static const struct { const char* path; float world; } kTargets[] = {
        {"Girl/GirlSpeechBubbleNormal", -300}, {"Girl/GirlSpeechBubbleDate", -300},
        {"Girl/GirlSpeechBubbleNormalPrompt", -310}, {"Girl/GirlSpeechBubbleDatePrompt", -310},
        {"AltGirl/GirlSpeechBubbleNormal", -302}, {"AltGirl/GirlSpeechBubbleDate", -302},
        {"AltGirl/GirlSpeechBubbleNormalPrompt", -312}, {"AltGirl/GirlSpeechBubbleDatePrompt", -312},
    };
    // The girls as one picture (3D Style Curved) reach nearer than the HUD:
    // under it her picture is held just behind it (core/girl_depth.h).
    set_hud_depth_ceiling(scene_);
    stereo_z_.clear();
    stereo_order_ = false;
    for (const auto& t : kTargets) {
        const int node = scene_.find_path(t.path);
        const NodeAnim* a = scene_.anim(node);
        if (!a) continue;
        float parents = 0;
        for (int p = scene_.parent(node); p >= 0; p = scene_.parent(p)) {
            if (const NodeAnim* pa = scene_.anim(p)) parents += pa->z;
        }
        stereo_z_.push_back(StereoZ{node, a->z, t.world - parents});
    }
}

void LocationScreen::update_stereo_order() {
    const bool on = gfx::stereo() > 0;
    if (on == stereo_order_) return;
    stereo_order_ = on;
    for (const StereoZ& s : stereo_z_) {
        if (NodeAnim* a = scene_.anim(s.node)) a->z = on ? s.stereo : s.flat;
    }
    platform::log("3d: the chat boxes %s", on ? "in front of both girls" : "as the PC's");
}

void LocationScreen::update(float dt, const input::State& raw) {
    if (!active_) return;
    update_stereo_order();
    // The hidden menus' code (as on the title); its B and A do nothing else.
    input::State in = raw;
    for (unsigned key : {input::kUp, input::kDown, input::kLeft, input::kRight, input::kB, input::kA}) {
        const bool shown = phone_.state == Phone::State::Open && phone_app_ == kSettingsApp;
        if ((in.pressed & key) && settings_app_.code_key(key, shown)) in.pressed &= ~key;
    }
    update_focus(dt, &in); // button navigation: the D-pad's frame, A as a tap on it
    // The scene is walked once a frame, after the logic (run.cpp): hit tests
    // and positions here are the last frame's. (A second walk here costs
    // 17 ms a frame on the Old 3DS's CPU.)
    if (mode_ == Mode::Game) {
        // Nectar's Always Full / Always Drunk (the Cheats frame):
        // her appetite and intoxication held at 12, whatever a talk, a gift
        // or the day's roll did; the panel follows.
        if (girl_def_ && her_.loaded) {
            bool pinned = false;
            if ((settings_->cheats & kCheatAlwaysFull) && her_.appetite != 12) her_.appetite = 12, pinned = true;
            if ((settings_->cheats & kCheatAlwaysDrunk) && her_.inebriation != 12) her_.inebriation = 12, pinned = true;
            if (pinned) refresh_meters(true);
        }
        // (The way back to the title is START's menu, run.cpp; Nectar's own.)
        update_card(dt);
        update_travel(dt);
        // The phone open (from its opening to its closed): the girls and the
        // place's drift hold still, as the PC's pause stops every display
        // object but the phone, top bar and notices.
        const bool paused = phone_.state != Phone::State::Closed;
        // (Not while a photo has her art unloaded: her blinks would ask for
        // sprites that aren't there, a log line each.)
        if (!girl_pending_ && !paused && !photo_view_.girl_freed) girl_.update(dt, &random_); // (before her load: the last session's girl)
        if (duo_.def && !paused) duo_.girl.update(dt, &random_);
        update_duo(dt);
        if (met_rise_t_ >= 0) { // her panel up as a scene meets her
            met_rise_t_ += dt;
            if (NodeAnim* n = scene_.anim(card_.stats)) n->oy = kStatsFrom * (1 - progress(met_rise_t_, 0, 0.5f, Ease::OutSine));
            if (met_rise_t_ >= 0.5f) met_rise_t_ = -1;
        }
        // The pan (the Motion setting; Nectar's own): the PC pans the place
        // 30 units each way and the girl showing 15, the same way, with the
        // mouse while the place is settled: toward the mouse's spot, 1/40 of
        // the way a step, a step at most every 0.01 s. Auto: a slow swing on
        // its own. Gyro: the PC's own steps, the console's turn for the mouse.
        const bool movable = settled_ && travel_.state == Travel::State::None && !paused;
        if (movable) pan_t_ += dt;
        float phase = std::sin(pan_t_ * 2 * 3.14159265f / kPanPeriod);
        if (settings_->motion == Motion::Gyro) {
            gyro_turn_ += in.turn_dps * dt;
            gyro_turn_ -= gyro_turn_ * std::min(1.0f, dt / kGyroRecentre);
            gyro_turn_ = std::max(-kGyroRange, std::min(kGyroRange, gyro_turn_));
            gyro_step_t_ += dt;
            if (movable && gyro_step_t_ >= 0.01f) {
                gyro_step_t_ = 0;
                gyro_pan_ += (gyro_turn_ / kGyroRange - gyro_pan_) / 40.0f;
            }
            phase = gyro_pan_;
        } else {
            gyro_turn_ = 0, gyro_pan_ = phase; // (switched to Gyro: it starts from where the swing is)
        }
        const bool place_moves = settings_->motion != Motion::Off, girls_move = place_moves;
        if (NodeAnim* a = scene_.anim(card_.backgrounds)) a->ox = place_moves ? kPanUnits * 0.266667f * kBackgroundScale * phase : 0;
        const float girl_pan = kGirlPanUnits * 0.266667f * (settings_->girl_full_hair ? 1.08f : 1.2f) * phase;
        if (NodeAnim* g = scene_.anim(card_.girl)) g->ox = girls_move && duo_.main_shown ? girl_pan : 0;
        if (duo_.def) {
            if (NodeAnim* g = scene_.anim(duo_.container)) g->ox = girls_move && duo_.shown ? girl_pan : 0;
        }
        if (in_date() || puzzle_.active()) {
            // A date: the menu's slide-out finishing (else it stays
            // on screen through the date), her lines on their own (the
            // greeting, the goodbye) and the game (the phone's place in it).
            update_menu(dt, in);
            // (Her places chosen: their buttons going, the date begun; else
            // they stay on screen.)
            if (!phone_busy() && answers_.out_t >= 0) update_answers(dt, in);
            update_phone(dt, in);
            update_date_phone(in);
            if (!phone_busy() && !date_row_) update_date_gifts(dt, in);
            if (!phone_busy()) update_talk(dt, in); // (paused with the phone open, as the PC's)
            update_bonus_end(dt, in);
            if (puzzle_.active()) {
                const profile::Scope scope(profile::kPuzzle);
                update_puzzle(dt, in);
            }
        } else {
            update_phone(dt, in);
            if (!phone_busy()) {
                if (travel_.state == Travel::State::None) update_gifts(dt, in);
                update_menu(dt, in);
                update_answers(dt, in);
                update_talk(dt, in);
            }
            // (With the phone open her line waits, as the PC's pause
            // has the girl's: every display object but the phone and top bar is
            // pausable; the tab doesn't wait for a talk.)
        }
        update_reward(dt);
        {
            const profile::Scope scope(profile::kParticles);
            particles_.update(dt);
        }
        update_hunie_label(dt);
        update_money_label(dt);
        update_notices(dt);
        if (led_t_ >= 0) { // the light's flash done: its pulse until the text is read
            led_t_ += dt;
            if (led_t_ >= 1.2f) {
                led_t_ = -1;
                led_state_ = 2;
            }
        }
        {
            // The console's light as wanted, when the Message Light setting
            // allows. The console plays a pattern once and holds its last
            // frame (bright, then dim for good), so
            // the pulse is sent again as each 3.2 s cycle ends.
            const int want = settings_->message_led ? led_state_ : 0;
            // (LED Color: a new colour is sent at once.)
            const int color = settings_->led_color >= 0 && settings_->led_color < kLedColorCount ? settings_->led_color : 0;
            if (want != led_applied_ || (want != 0 && color != led_color_applied_)) {
                led_applied_ = want;
                led_color_applied_ = color;
                led_cycle_ = 0;
                platform::set_message_led(want, kLedColors[color].led);
            } else if (led_applied_ == 2) {
                led_cycle_ += dt;
                if (led_cycle_ >= 3.2f) {
                    led_cycle_ = 0;
                    platform::set_message_led(2, kLedColors[color].led);
                }
            }
        }
        {
            const profile::Scope scope(profile::kTweens);
            tweens_.update(dt);
        }
        // Where the finger last was: a release (no position of its own) is
        // judged there, by the menu and the answers alike.
        if (in.touch.down) {
            last_touch_x_ = in.touch.x;
            last_touch_y_ = in.touch.y;
        }
        if (!in.touch.down) gift_touch_ = false; // (its let-go seen by all)
        was_touching_ = in.touch.down;
        return;
    }
}

bool LocationScreen::menu_allowed() const {
    return active_ && mode_ == Mode::Game && !card_.active && travel_.state == Travel::State::None && !close_request_;
}

void LocationScreen::set_menu_paused(bool paused) {
    // (With the phone open her voice is already held; it stays so.)
    if (sounds_ && (paused || phone_.state == Phone::State::Closed)) sounds_->pause_voice(paused);
}

void LocationScreen::draw(gfx::Screen screen) {
    if (!active_) return;
    if (mode_ == Mode::Game && screen == gfx::Screen::Bottom) {
        // All the scene's: black through the card (the fill overridden),
        // "Game Saved", the bottom row, the gift bubble and the action menu.
        scene_.draw(screen);
        return;
    }
    scene_.draw(screen);
    if (fade_ > 0.001f) {
        gfx::fill_rect(0, 0, gfx::screen_width(screen), gfx::kScreenHeight,
                       {0, 0, 0, static_cast<std::uint8_t>(fade_ * 255 + 0.5f)});
    }
}

// ---- The bottom row and giving an item -----------------------------------------
// The PC's item give: pressing a slot with an item picks it up at once (the
// cursor carries its icon, the slot's icon hidden, the phone locked: the
// HunieBee tab dims). Nectar's gift bubble (its own, not the PC's) is where it
// goes: the PC drops it on the girl, who is on the other screen.
// Let go: over the bubble, given (give_item: her reaction; taken, the slot
// empties and commit_session saves it); refused or let go anywhere else, it
// flies back to its slot (0.2 s, out cubic).

void LocationScreen::setup_gifts() {
    Gifts& g = gifts_;
    g = Gifts{};
    g.root = scene_.find_path("GirlUI/GirlStatsUI/GirlUIItems");
    for (int k = 0; k < Gifts::kSlots; ++k) {
        char path[64];
        std::snprintf(path, sizeof path, "GirlUI/GirlStatsUI/GirlUIItems/GirlUIItem%d", k);
        g.slot[k] = scene_.find_path(path);
        char name[16];
        std::snprintf(name, sizeof name, "GiftIcon%d", k);
        g.icon[k] = scene_.find(name);
    }
    g.strip = scene_.find("BottomStrip");
    g.bee = scene_.find_path("TopUI/HuniebeeButton");
    g.bee_overlay = scene_.find_path("TopUI/HuniebeeButtonOverlay");
    g.held = scene_.find("GiftHeld");
    g.bubble = scene_.find_path("Tooltip");
    g.body = scene_.find("GiftBubble");
    g.label = scene_.find("TooltipMessageContent");
    if (!item_bubble_.bind(&scene_)) platform::log("item bubble: not in this scene (convert again)");
    scene_.set_hidden(g.held, true);
    scene_.set_hidden(g.bubble, true);
    if (NodeAnim* a = scene_.anim(g.bee_overlay)) a->alpha = 0;
    show_gifts(false); // the bottom row comes in after the card (update_gifts)
}

void LocationScreen::show_gifts(bool shown) {
    gifts_.shown = shown;
    for (int n : {gifts_.root, gifts_.bee_overlay}) scene_.set_hidden(n, !shown);
    if (column_) scene_.set_hidden(gifts_.root, false); // (the slots are the date's column)
    refresh_phone_lock(); // the tab and the strip: only when there's something to show
}

void LocationScreen::fill_gifts() {
    Gifts& g = gifts_;
    // items.txt: what each item id draws.
    if (items_.empty()) {
        std::vector<char> text;
        std::uint32_t got = 0;
        char path[96];
        std::snprintf(path, sizeof path, "%s/items.txt", Scene::content_dir());
        if (read_text_file(path, &text, &got)) {
            const char* p = text.data();
            const char* end = p + got;
            while (p < end) {
                const char* eol = static_cast<const char*>(std::memchr(p, '\n', static_cast<std::size_t>(end - p)));
                if (!eol) eol = end;
                const std::string line(p, eol);
                ItemDef it;
                char icon[64];
                int used = 0;
                if (std::sscanf(line.c_str(), "item %d %d %d %d %63s %n", &it.id, &it.type, &it.subtype, &it.value, icon, &used) == 5) {
                    it.icon = icon;
                    it.name = line.substr(static_cast<std::size_t>(used));
                    items_.push_back(std::move(it));
                } else if (line.rfind("store ", 0) == 0 && !items_.empty()) {
                    // The Store's price and short name.
                    int cost = 0, used2 = 0;
                    if (std::sscanf(line.c_str(), "store %d %n", &cost, &used2) >= 1) {
                        items_.back().cost = cost;
                        if (used2 > 0 && used2 < static_cast<int>(line.size())) {
                            std::string sn = line.substr(static_cast<std::size_t>(used2));
                            while (!sn.empty() && (sn.back() == '\r' || sn.back() == ' ')) sn.pop_back();
                            items_.back().short_name = sn;
                        }
                    }
                } else if (line.rfind("ability ", 0) == 0 && !items_.empty()) {
                    items_.back().ability = std::atoi(line.c_str() + 8); // a date gift's (abilities.txt)
                } else if (line.rfind("desc ", 0) == 0 && !items_.empty()) {
                    // A line break was written as the two characters \n.
                    std::string d;
                    for (std::size_t k = 5; k < line.size(); ++k) {
                        if (line[k] == '\\' && k + 1 < line.size() && line[k + 1] == 'n') {
                            d += '\n';
                            ++k;
                        } else if (line[k] != '\r') {
                            d += line[k];
                        }
                    }
                    items_.back().desc = d;
                }
                p = eol + 1;
            }
        }
        if (items_.empty()) platform::log("gifts: can't read %s (convert again)", path);
    }
    const std::vector<int> saved = store_->game().gifts(slot_);
    for (int k = 0; k < Gifts::kSlots; ++k) {
        g.item[k] = k < static_cast<int>(saved.size()) ? saved[static_cast<std::size_t>(k)] : 0;
        const ItemDef* def = item_def(g.item[k]);
        const char* icon = def ? def->icon.c_str() : nullptr;
        if (g.item[k] != 0 && !icon) platform::log("gifts: no item %d in items.txt", g.item[k]);
        if (!icon || !scene_.set_sprite(g.icon[k], icon)) g.item[k] = 0;
        scene_.set_hidden(g.icon[k], g.item[k] == 0);
    }
    platform::log("gifts: %d %d %d %d %d %d", g.item[0], g.item[1], g.item[2], g.item[3], g.item[4], g.item[5]);
}

bool LocationScreen::over_bubble(float x, float y) const {
    return x >= 160.0f - kBubbleHalfWidth && x <= 160.0f + kBubbleHalfWidth && y <= kBubbleBottom;
}

void LocationScreen::update_gifts(float dt, const input::State& in) {
    if (mode_ != Mode::Game) return;
    Gifts& g = gifts_;
    if (!settled_) return;
    // The bottom screen comes in after the arrival.
    if (g.reveal < 1) {
        if (g.reveal == 0) show_gifts(true);
        g.reveal = g.reveal + dt / kRevealTime < 1 ? g.reveal + dt / kRevealTime : 1;
        const float r = g.reveal;
        const gfx::Color c = {static_cast<std::uint8_t>(kBottomGrey.r * r + 0.5f), static_cast<std::uint8_t>(kBottomGrey.g * r + 0.5f),
                              static_cast<std::uint8_t>(kBottomGrey.b * r + 0.5f), 255};
        if (r < 1) scene_.override_fill(gfx::Screen::Bottom, &c);
        else scene_.override_fill(gfx::Screen::Bottom, nullptr);
        for (int n : {g.root, g.bee, g.bee_overlay, g.strip}) {
            if (NodeAnim* a = scene_.anim(n)) a->group_alpha = r;
        }
        if (r < 1) return;
    }
    const bool touching = in.touch.down;
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    // Pick up: pressing a slot with an item (as the PC), while she
    // reads a line on her own too (a gift's reaction, her greeting): the PC
    // doesn't wait for her, and giving starts her next reaction. Not in a
    // talk or a story scene, nor her goodbye. That
    // touch's let-go doesn't move her line on (gift_touch_).
    const bool her_line = talk_state_.active && talk_state_.standalone && travel_.state != Travel::State::Goodbye;
    if (touching && !was_touching_ && g.holding < 0 && g.returning < 0 && g.given_t < 0 && (!talk_state_.active || her_line)) {
        for (int k = 0; k < Gifts::kSlots; ++k) {
            if (g.item[k] == 0) continue;
            float sx = 0, sy = 0;
            scene_.screen_position(g.slot[k], &sx, &sy);
            if (tx >= sx - kSlotHalf && tx < sx + kSlotHalf && ty >= sy - kSlotHalf && ty < sy + kSlotHalf) {
                g.holding = k;
                if (const ItemDef* def = item_def(g.item[k])) {
                    scene_.set_sprite(g.held, def->icon.c_str());
                    fill_item_bubble(*def);
                }
                scene_.set_hidden(g.icon[k], true);
                scene_.set_hidden(g.held, false);
                if (NodeAnim* a = scene_.anim(g.held)) a->alpha = 1;
                scene_.set_hidden(g.bubble, false);
                gift_touch_ = true;
                platform::log("gifts: picked up slot %d (item %d)", k, g.item[k]);
                if (sounds_) sounds_->play_ui("UIGirl.pickUpItemSound");
                break;
            }
        }
    }
    if (g.holding >= 0) {
        if (touching) {
            g.x = tx;
            g.y = ty;
        } else {
            // Let go: given over the bubble, else back to its slot.
            const int k = g.holding;
            g.holding = -1;
            if (over_bubble(g.x, g.y) && give_item(k)) {
                // Taken (the PC's give accepted): the slot's item used up
                // (the slot consumed), the icon fading where it was let go.
                g.item[k] = 0;
                g.given_t = 0;
            } else {
                // Refused, or let go elsewhere: back to its slot.
                g.returning = k;
                g.from_x = g.x;
                g.from_y = g.y;
                g.back_t = 0;
            }
        }
    }
    update_held_gift(dt);
}

void LocationScreen::update_date_gifts(float dt, const input::State& in) {
    // The column's date gifts (the PC's date gift slot pressed,
    // picked up and let go): a slot pressed lifts its gift when the
    // game allows (waiting, moves left, the sentiment for it); her bubble
    // drops from the top of the screen, centred, as for the bottom row's
    // gifts (Nectar's own); dropped on it, the gift's ability runs
    // or waits for the player's pick; refused (too few of its targets), her
    // line and the icon back; let go elsewhere, back.
    if (mode_ != Mode::Game || !settled_ || !column_) return;
    Gifts& g = gifts_;
    PuzzleGame* game = puzzle_.game();
    // The slots are her panel's children: its offset taken back each frame,
    // wherever the panel is (taken once at the arrival, they'd sit
    // off the screen when the panel moves after).
    // (Their parent is her panel, not card_.stats, which names the puzzle's
    // status at a date place: that one puts them 70 px low.)
    if (const NodeAnim* panel = scene_.anim(scene_.find_path("GirlUI/GirlStatsUI"))) {
        for (int k = 0; k < Gifts::kSlots; ++k) {
            if (NodeAnim* a = scene_.anim(g.slot[k])) a->oy = -panel->oy;
        }
    }
    // (Her talking doesn't gate the slots, as the PC's buttons aren't: the
    // tutorial waits for the gift with its scene active and no line up, and
    // a date's lines are passive. The tutorial's lock covers her lessons.)
    const bool can = game && !game->bonus_round() && !puzzle_.paused() && !puzzle_.ending(); // (none in the bonus round)
    // The slots' look (as the PC refreshes them): a slot that can't be used now
    // at 0.64, the PC's button disabled (its disable transition).
    for (int k = 0; k < Gifts::kSlots; ++k) {
        const ItemDef* def = item_def(column_gifts_[k]);
        const bool enabled = can && def && game->gift_slot_enabled(def->value);
        if (NodeAnim* a = scene_.anim(g.slot[k])) a->group_alpha = !def || enabled ? 1.0f : kSlotDisabled;
    }
    const bool touching = in.touch.down;
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    if (touching && !was_touching_ && can && g.holding < 0 && g.returning < 0 && g.given_t < 0) {
        for (int k = 0; k < Gifts::kSlots; ++k) {
            const ItemDef* def = item_def(column_gifts_[k]);
            if (!def || !game->gift_slot_enabled(def->value)) continue;
            float sx = 0, sy = 0;
            scene_.screen_position(g.slot[k], &sx, &sy);
            if (!(tx >= sx - kSlotHalf && tx < sx + kSlotHalf && ty >= sy - kSlotHalf && ty < sy + kSlotHalf)) continue;
            if (!game->item_begin()) break;
            g.holding = k;
            scene_.set_sprite(g.held, def->icon.c_str());
            fill_item_bubble(*def);
            scene_.set_hidden(g.icon[k], true);
            scene_.set_hidden(g.held, false);
            if (NodeAnim* a = scene_.anim(g.held)) a->alpha = 1;
            scene_.set_hidden(g.bubble, false);
            platform::log("gifts: picked up date gift %d (%s, ability %d, %d sentiment)", k, def->name.c_str(), def->ability, def->value);
            if (sounds_) sounds_->play_ui("UIGirl.pickUpItemSound");
            break;
        }
    }
    // A ghost held: only its tooltip, the already-active note in place of the
    // sentiment it needs (Nectar's own); it isn't picked up. A greyed gift
    // held the same way: its tooltip, as the PC's shows over a disabled slot
    // (the PC's date gift slot tooltip: an item, the date on, not the
    // bonus round), the sentiment note in red while there's too little
    // (the item tooltip's BC3939).
    if (touching && !was_touching_ && g.holding < 0 && g.returning < 0 && ghost_peek_ < 0) {
        for (int k = 0; k < Gifts::kSlots; ++k) {
            const bool ghost = column_gifts_[k] == 0;
            const ItemDef* def = ghost ? item_def(ghost_[k]) : (can ? item_def(column_gifts_[k]) : nullptr);
            if (!def || (!ghost && game->gift_slot_enabled(def->value))) continue;
            float sx = 0, sy = 0;
            scene_.screen_position(g.slot[k], &sx, &sy);
            if (!(tx >= sx - kSlotHalf && tx < sx + kSlotHalf && ty >= sy - kSlotHalf && ty < sy + kSlotHalf)) continue;
            ghost_peek_ = k;
            peek_greyed_ = !ghost;
            fill_item_bubble(*def);
            if (ghost) {
                scene_.set_text(item_bubble_.value_label(), "Already Active");
                info_value_text_ = "Already Active";
            }
            break;
        }
    }
    if (ghost_peek_ >= 0 && (!touching || (peek_greyed_ ? !can || column_gifts_[ghost_peek_] == 0 : ghost_[ghost_peek_] == 0))) {
        ghost_peek_ = -1;
    }
    if (ghost_peek_ >= 0 && peek_greyed_) {
        // (Red while she can't afford it: kept up to date as the PC's
        // tooltip refreshes with the slots.)
        const ItemDef* def = item_def(column_gifts_[ghost_peek_]);
        const bool short_of = def && game->sentiment() < def->value;
        scene_.set_color_override(item_bubble_.value_label(), hex_color(short_of ? 0xBC3939 : 0x3E89AF));
    }
    if (g.holding >= 0) {
        if (touching) {
            g.x = tx;
            g.y = ty;
        } else {
            const int k = g.holding;
            g.holding = -1;
            const ItemDef* def = item_def(column_gifts_[k]);
            bool given = false;
            float bx = 0, by = 0;
            if (over_bubble(g.x, g.y) && def && game && puzzle_.to_board(g.x, g.y, &bx, &by)) {
                if (game->item_give(def->ability, def->value, bx, by)) {
                    // Taken: the gift gone (its icon fades into the bubble), the
                    // success sound, her line for it (not in the tutorial or the
                    // bonus round).
                    given = true;
                    platform::log("gifts: gave %s (ability %d, %d sentiment)%s", def->name.c_str(), def->ability, def->value,
                                  game->targeting() ? ": tap a token for it" : "");
                    given_[k] = column_gifts_[k]; // (its ghost while its effect lasts, if it has one)
                    given_order_[k] = ++given_count_;
                    // Used for this date only (the PC's let-go empties the slot, not
                    // the saved date gifts).
                    column_gifts_[k] = 0;
                    g.given_t = 0;
                    refresh_bottom_row();
                    if (sounds_) sounds_->play_ui("UIGirl.itemGiveSuccessSound");
                    if (!game->tutorial() && !game->bonus_round()) say_alone(talk_.given_date_gift, 0);
                } else {
                    // Refused: too few of its targets on the board.
                    platform::log("gifts: %s refused (too few of its targets)", def->name.c_str());
                    if (sounds_) sounds_->play_ui("UIGirl.itemGiveFailureSound");
                    if (!game->tutorial() && !game->bonus_round()) say_alone(talk_.given_date_gift, 1);
                }
            } else if (game) {
                game->item_cancel();
            }
            if (!given) {
                g.returning = k;
                g.from_x = g.x;
                g.from_y = g.y;
                g.back_t = 0;
            }
        }
    }
    update_held_gift(dt);
}

void LocationScreen::update_held_gift(float dt) {
    Gifts& g = gifts_;
    const bool date = in_date();
    // The held item: under the finger, flying back, or fading into the bubble.
    if (g.holding >= 0) {
        scene_.set_place(g.held, g.x, g.y, kHeldScale);
    } else if (g.returning >= 0) {
        g.back_t += dt;
        const float e = progress(g.back_t, 0, kGiftBack, Ease::OutCubic);
        float sx = 0, sy = 0;
        scene_.screen_position(g.slot[g.returning], &sx, &sy);
        scene_.set_place(g.held, g.from_x + (sx - g.from_x) * e, g.from_y + (sy - g.from_y) * e, kHeldScale);
        if (g.back_t >= kGiftBack) {
            scene_.set_hidden(g.icon[g.returning], false);
            scene_.set_hidden(g.held, true);
            g.returning = -1;
            if (date && puzzle_.game()) puzzle_.game()->item_landed(); // (the give done: the game goes on)
        }
    } else if (g.given_t >= 0) {
        g.given_t += dt;
        if (NodeAnim* a = scene_.anim(g.held)) a->alpha = 1 - progress(g.given_t, 0, kGiftGiven, Ease::Linear);
        if (g.given_t >= kGiftGiven) {
            scene_.set_hidden(g.held, true);
            g.given_t = -1;
        }
    }
    // The bubble: down while an item is held or on its way, then back up;
    // a pop while the finger is over it.
    const bool giving = g.holding >= 0 || g.returning >= 0 || g.given_t >= 0;
    const bool down = g.holding >= 0; // it goes up as the item is let go
    g.bubble_t = down ? (g.bubble_t + dt < kBubbleSlide ? g.bubble_t + dt : kBubbleSlide)
                      : (g.bubble_t - dt > 0 ? g.bubble_t - dt : 0);
    const bool over = g.holding >= 0 && over_bubble(g.x, g.y);
    g.pop_t = over ? (g.pop_t + dt < kBubblePop ? g.pop_t + dt : kBubblePop) : (g.pop_t - dt > 0 ? g.pop_t - dt : 0);
    if (NodeAnim* a = scene_.anim(g.bubble)) {
        a->oy = -kBubbleRise * (1 - ease(Ease::OutCubic, g.bubble_t, kBubbleSlide));
        a->sx = a->sy = 1 + kBubblePopScale * ease(Ease::OutSine, g.pop_t, kBubblePop);
    }
    if (g.bubble_t <= 0 && !down) scene_.set_hidden(g.bubble, true);
    // The item bubble: over the bottom row (on a date, the column) with the
    // item held (the PC's slot tooltip), its tail on the finger; in and out
    // as the PC's tooltip shows and hides.
    // With an item held the give bubble is down: a date's tooltips keep
    // under its foot (its art's, 53.6 px down: the layout's Tooltip and
    // GiftBubble), beside the column while the tail still reaches the slot,
    // else below it (the top gift's under the phone).
    constexpr float kGiveBubbleFoot = 53.6f;
    item_bubble_.set_top_limit(date && g.holding >= 0 ? kGiveBubbleFoot : 0);
    // Aimed at the item's art (the held icon under the finger, or the
    // ghost's in its slot), its tail kTailGap from it.
    auto art = [&](int node, float fx, float fy, float* cx, float* cy, float* hw, float* hh) {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (scene_.node_rect(node, &x0, &y0, &x1, &y1) && x1 > x0) {
            *cx = (x0 + x1) / 2, *cy = (y0 + y1) / 2, *hw = (x1 - x0) / 2, *hh = (y1 - y0) / 2;
        } else {
            *cx = fx, *cy = fy, *hw = *hh = 15.4f; // (a gift's icon at the column's 1.1)
        }
    };
    float cx = g.x, cy = g.y, hw = 0, hh = 0;
    if (date && ghost_peek_ >= 0 && column_) { // a ghost's tooltip, pointing at its slot
        float sx = 0, sy = 0;
        scene_.screen_position(g.slot[ghost_peek_], &sx, &sy);
        art(g.icon[ghost_peek_], sx, sy, &cx, &cy, &hw, &hh);
        run_item_bubble(dt, true, cx - ItemBubble::hug(hw), cy - ItemBubble::hug(hh), cx + ItemBubble::hug(hw),
                        cy + ItemBubble::hug(hh), cx, cy, true);
    } else if (date) {
        // (Over the board, beside the column: its left, or its right with Gift Column Left.)
        const bool in_column = g.x >= column_x0() && g.x < column_x1();
        if (g.holding >= 0) art(g.held, g.x, g.y, &cx, &cy, &hw, &hh);
        run_item_bubble(dt, g.holding >= 0 && in_column, cx - ItemBubble::hug(hw), cy - ItemBubble::hug(hh),
                        cx + ItemBubble::hug(hw), cy + ItemBubble::hug(hh), cx, cy, true);
    } else {
        if (g.holding >= 0) art(g.held, g.x, g.y, &cx, &cy, &hw, &hh);
        run_item_bubble(dt, g.holding >= 0 && g.y >= kRowTop, cx - ItemBubble::hug(hw), cy - ItemBubble::hug(hh),
                        cx + ItemBubble::hug(hw), cy + ItemBubble::hug(hh), cx, cy);
    }
    item_bubble_.set_top_limit(0); // (other screens' tooltips as they were)
    // The phone locked while giving: the HunieBee tab dims (0.64, 0.2 s linear).
    const float target = giving ? kOverlayLocked : 0.0f;
    const float step = dt * kOverlayLocked / kOverlayFade;
    g.overlay = g.overlay < target ? (g.overlay + step < target ? g.overlay + step : target)
                                   : (g.overlay - step > target ? g.overlay - step : target);
    if (NodeAnim* a = scene_.anim(g.bee_overlay)) a->alpha = g.overlay;
}

const LocationScreen::ItemDef* LocationScreen::item_def(int id) const {
    for (const ItemDef& it : items_) {
        if (it.id == id) return &it;
    }
    return nullptr;
}

void LocationScreen::fill_item_bubble(const ItemDef& it) {
    // The item tooltip for a gift slot's item (no store or
    // collection lines).
    item_bubble_.set_simple(false);
    char type[64] = "", value[48] = "";
    switch (it.type) {
        case 0: std::snprintf(type, sizeof type, "%s%s", game_text(GameText::FoodType), pick(kFoodTypes, it.subtype));
                std::snprintf(value, sizeof value, "%s%d", game_text(GameText::NutritionValue), it.value); break;
        case 1: std::snprintf(type, sizeof type, "%sDrink", game_text(GameText::FoodType));
                std::snprintf(value, sizeof value, "%s%d", game_text(GameText::AlcoholicValue), it.value); break;
        case 2: std::snprintf(type, sizeof type, "Gift  |  %s", pick(kGiftTypes, it.subtype));
                std::snprintf(value, sizeof value, "%s%d", game_text(GameText::GiftValue), it.value); break;
        case 3: std::snprintf(type, sizeof type, "Unique Gift  |  %s", pick(kUniqueTypes, it.subtype)); break;
        case 4: std::snprintf(type, sizeof type, "Date Gift  |  %s", pick(kDateGiftTypes, it.subtype));
                std::snprintf(value, sizeof value, "%s%d", game_text(GameText::SentimentNeeded), it.value); break;
        case 5: std::snprintf(type, sizeof type, "Accessory  |  %s", pick(kAccessoryTypes, it.subtype)); break;
        case 6: std::snprintf(type, sizeof type, "%s", game_text(GameText::GirlsUnderwear)); break;
        case 7: std::snprintf(type, sizeof type, "%s", game_text(GameText::PresentFromSkyGarden));
                std::snprintf(value, sizeof value, "%s", game_text(GameText::ClickToOpenPresent)); break;
        default: std::snprintf(type, sizeof type, "%s", game_text(GameText::SpecialItem)); break;
    }
    const std::uint32_t* col = kItemColors[it.type >= 0 && it.type < 9 ? it.type : 8];
    const int name = item_bubble_.name_label(), kind = item_bubble_.type_label(), desc = item_bubble_.desc_label(),
              value_label = item_bubble_.value_label();
    scene_.set_text(name, it.name.c_str());
    scene_.set_text(kind, type);
    // The item tooltip: the description's colour tags flattened onto 545454
    // (its "[[Hunie]hunie]" in the PC's pink, and the like). The bag of
    // fish's, while Momo is locked: the PC's hint at how she's met.
    std::string description = it.desc;
    if (it.type == 2 /* a gift */ && it.id == secrets_.bag_of_fish && mode_ == Mode::Game && slot_ >= 0 && secrets_.cat > 0) {
        save::SaveGame::GirlState st;
        const char* hint = game_text(GameText::StrayCatsHint);
        if (hint[0] && store_->game().girl_state(slot_, secrets_.cat, &st) && st.met_status == kMetStatusLocked) description = hint;
    }
    scene_.set_text(desc, flatten_color_bunches(description, "545454").c_str());
    scene_.set_color_override(name, hex_color(col[0]));
    scene_.set_color_override(kind, hex_color(col[1]));
    scene_.set_color_override(desc, hex_color(0x545454));
    const bool has_value = value[0] != 0;
    info_value_text_ = has_value ? value : "";
    scene_.set_hidden(value_label, !has_value);
    if (has_value) {
        scene_.set_text(value_label, value);
        scene_.set_color_override(value_label, hex_color(col[2]));
    }
}

void LocationScreen::run_item_bubble(float dt, bool show, float x0, float y0, float x1, float y1, float ax, float ay, bool left_only) {
    Gifts& g = gifts_;
    if (show != g.info_shown) {
        g.info_shown = show;
        g.info_t = 0;
        if (show) item_bubble_.set_hidden(false);
    }
    g.info_t += dt;
    // (left_only: a date's column, the bubble over the board: on the right
    // with Gift Column Left. Hiding keeps its last place.)
    if (show) item_bubble_.layout(x0, y0, x1, y1, ax, ay, left_only && !column_left(), left_only && column_left());
    if (!g.info_shown && g.info_t >= kInfoOut) item_bubble_.set_hidden(true);
    else place_item_bubble();
}

void LocationScreen::place_item_bubble() {
    Gifts& g = gifts_;
    // The PC's tooltip tween: in, alpha (out sine) and scale from 0.5 (out back)
    // over 0.25 s; out, both to 0 / 0.5 over 0.125 s (out sine); about the
    // tooltip's origin, the tail's tip.
    float alpha, k;
    if (g.info_shown) {
        alpha = ease(Ease::OutSine, g.info_t < kInfoIn ? g.info_t : kInfoIn, kInfoIn);
        k = 0.5f + 0.5f * ease(Ease::OutBack, g.info_t < kInfoIn ? g.info_t : kInfoIn, kInfoIn);
    } else {
        const float e = ease(Ease::OutSine, g.info_t < kInfoOut ? g.info_t : kInfoOut, kInfoOut);
        alpha = 1 - e;
        k = 1 - 0.5f * e;
    }
    item_bubble_.place(k, alpha);
}

// ---- The action menu (as the PC's) -----------------------------------------------

namespace {
constexpr float kMenuStagger = 0.05f; // the menu shown: a button every 0.05 s
constexpr float kMenuFade = 0.25f;    // its alpha to 1 (0.75 disabled), linear
constexpr float kMenuDrop = 0.5f;     // from 32 below, out back
constexpr float kMenuFrom = 32.0f;
const char* const kOrdinals[10] = {"First", "Second", "Third", "Fourth", "Fifth",
                                   "Sixth", "Seventh", "Eighth", "Ninth", "Tenth"}; // the PC's number words, titleized
} // namespace

bool LocationScreen::menu_shown() const {
    return menu_.t >= (Menu::kButtons - 1) * kMenuStagger + kMenuDrop && menu_.out_t < 0;
}

void LocationScreen::setup_menu() {
    Menu& m = menu_;
    m = Menu{};
    m.window = scene_.find_path("UIWindows/ActionMenuWindow");
    // actionmenu.txt: each button's definition (as the PC sets them up).
    std::vector<char> text;
    std::uint32_t got = 0;
    char path[96];
    std::snprintf(path, sizeof path, "%s/actionmenu.txt", Scene::content_dir());
    if (!read_text_file(path, &text, &got)) platform::log("menu: can't read %s (convert again)", path);
    for (int i = 0; i < Menu::kButtons; ++i) {
        char p[96];
        std::snprintf(p, sizeof p, "UIWindows/ActionMenuWindow/ActionMenuButtonsContainer/ActionMenuButton%d", i);
        m.button[i] = scene_.find_path(p);
        m.icon[i] = scene_.find_child(m.button[i], "ActionMenuButtonIcon");
        m.label[i] = scene_.find_child(m.button[i], "ActionMenuButtonLabel");
        m.sub[i] = scene_.find_child(m.button[i], "ActionMenuButtonSubLabel");
        if (NodeAnim* a = scene_.anim(m.button[i])) m.base_y[i] = a->y;
        // Its line: button ActionMenuButton<i> <action> <subtitle> <icon> <x> <y> <label>
        char key[48];
        std::snprintf(key, sizeof key, "button ActionMenuButton%d ", i);
        const std::string all(text.data(), got);
        const std::size_t at = all.find(key);
        if (at == std::string::npos) continue;
        const std::size_t eol = all.find('\n', at);
        const std::string line = all.substr(at + std::strlen(key), (eol == std::string::npos ? all.size() : eol) - at - std::strlen(key));
        char icon[64];
        int ox = 0, oy = 0, used = 0;
        if (std::sscanf(line.c_str(), "%d %d %63s %d %d %n", &m.action[i], &m.subtitle[i], icon, &ox, &oy, &used) < 5) continue;
        scene_.set_text(m.label[i], line.substr(static_cast<std::size_t>(used)).c_str());
        scene_.set_sprite(m.icon[i], icon);
        if (NodeAnim* a = scene_.anim(m.icon[i])) {
            a->x += static_cast<float>(ox);
            a->y -= static_cast<float>(oy); // the PC's y is up
        }
    }
    scene_.set_hidden(m.window, true);
}

void LocationScreen::refresh_menu() {
    // The buttons' subtitles and enabled states, from the live values as
    // the PC's (this session's inventory, Store and her stats; the rest as
    // saved).
    Menu& m = menu_;
    const save::SlotSummary s = store_->game().slot(slot_);
    save::SaveGame::GirlState her;
    store_->game().girl_state(slot_, game_girl_, &her);
    for (int i = 0; i < Menu::kButtons; ++i) {
        char t[48] = "";
        switch (m.subtitle[i]) {
            case 0: { // talk with her
                std::snprintf(t, sizeof t, "+%d Hunie", her_.loaded ? her_reward(50.0f) : 50);
                break;
            }
            case 1: // ask on a date (disabled once she's been dated today)
                m.enabled[i] = !her.day_dated;
                if (!m.enabled[i]) std::snprintf(t, sizeof t, "%s", game_text(GameText::Finished));
                else if (her.relationship_level < 5) {
                    const int n = her.relationship_level - 1;
                    std::snprintf(t, sizeof t, "%s Date", kOrdinals[n < 0 ? 0 : n > 9 ? 9 : n]);
                } else {
                    std::snprintf(t, sizeof t, "%s", save::daytime(s.minutes) == save::Daytime::Night ? game_text(GameText::NightDate) : game_text(GameText::DayDate));
                }
                break;
            case 2: // view the inventory (30 slots)
            {
                int full = 0;
                for (const ItemEntry& e : inventory_) full += e.item != 0 ? 1 : 0;
                std::snprintf(t, sizeof t, "%d%% Full", full * 100 / 30);
            }
                break;
            case 3: { // the Girl Finder: met girls somewhere in 6 hours, and unknown ones
                const int later = game_minutes_ + 360;
                const int weekday = save::weekday(later, true);
                const int daytime = static_cast<int>(save::daytime(later));
                int n = 0;
                for (const GirlDef& g : girls_) {
                    save::SaveGame::GirlState st;
                    if (g.id == game_girl_ || !store_->game().girl_state(slot_, g.id, &st)) continue;
                    if (st.met_status == 0 || st.met_status == 1) continue; // locked, unmet
                    if (st.met_status == 3 && g.schedule[weekday % 7][daytime & 3] < 0) continue;
                    ++n;
                }
                std::snprintf(t, sizeof t, "%d Available", n);
                break;
            }
            case 4: { // check her profile: her name made possessive
                const std::string& name = girl_def_ ? girl_def_->name : std::string();
                std::snprintf(t, sizeof t, "%s%s Info", name.c_str(), !name.empty() && name.back() == 's' ? "'" : "'s");
                break;
            }
            case 5: { // shop for her
                int n = 0; // (the gifts tab)
                for (int k = 0; k < Store::kItems; ++k) n += store_lists_[0][k].sold_out ? 0 : 1;
                if (n > 0) std::snprintf(t, sizeof t, "%d%s", n, game_text(GameText::InStock));
                else std::snprintf(t, sizeof t, "%s", game_text(GameText::OutOfStock));
                break;
            }
            default: break;
        }
        scene_.set_text(m.sub[i], t);
        looks_.set_enabled(m.button[i], m.enabled[i]);
    }
}

void LocationScreen::update_menu(float dt, const input::State& in) {
    Menu& m = menu_;
    // (Its hide runs on while leaving for travel.)
    if (mode_ != Mode::Game || (!settled_ && m.out_t < 0)) return;
    if (m.out_t >= 0) {
        // The menu hidden (a talk began): from the last button, every
        // 0.05 s, down 32 (in back, 0.5 s), fading after 0.25 s (0.25 s).
        m.out_t += dt;
        m.pressed = -1;
        bool done = true;
        for (int i = 0; i < Menu::kButtons; ++i) {
            const float ti = m.out_t - (Menu::kButtons - 1 - i) * kMenuStagger;
            const float to = m.enabled[i] ? 1.0f : 0.75f;
            NodeAnim* a = scene_.anim(m.button[i]);
            if (!a) continue;
            a->y = m.base_y[i] + kMenuFrom * progress(ti, 0, kMenuDrop, Ease::InBack);
            a->group_alpha = to * (1 - progress(ti, kMenuDrop - kMenuFade, kMenuFade, Ease::Linear));
            if (ti < kMenuDrop) done = false;
        }
        if (done) scene_.set_hidden(m.window, true);
        return;
    }
    if (talk_state_.active && !talk_state_.standalone) return;
    if (m.t < 0) {
        // Shown with the bottom screen after the arrival (the PC's default
        // window), and again after a talk.
        refresh_menu();
        scene_.set_hidden(m.window, false);
        m.t = 0;
    }
    m.t += dt;
    for (int i = 0; i < Menu::kButtons; ++i) {
        const float ti = m.t - i * kMenuStagger;
        const float to = m.enabled[i] ? 1.0f : 0.75f;
        NodeAnim* a = scene_.anim(m.button[i]);
        if (!a) continue;
        a->group_alpha = to * progress(ti, 0, kMenuFade, Ease::Linear);
        a->y = m.base_y[i] + kMenuFrom * (1 - progress(ti, 0, kMenuDrop, Ease::OutBack));
    }
    // Presses: the PC's look while held, counted when let go over the same
    // button; not while giving an item.
    const bool shown = m.t >= (Menu::kButtons - 1) * kMenuStagger + kMenuDrop;
    const bool giving = gifts_.holding >= 0 || gifts_.returning >= 0 || gifts_.given_t >= 0;
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    auto which = [&](int node) {
        for (int i = 0; i < Menu::kButtons; ++i) {
            if (node >= 0 && node == m.button[i]) return i;
        }
        return -1;
    };
    if (in.touch.down && !was_touching_ && shown && !giving && m.pressed < 0) {
        const int i = which(scene_.hit_test(gfx::Screen::Bottom, tx, ty));
        if (i >= 0 && m.enabled[i]) {
            // The PC's hover look while the finger is down: its hover art and a
            // 2.5% grow. Its down look only takes the grow back, so on a touch
            // screen it would show nothing (Nectar's own).
            m.pressed = i;
            looks_.apply(m.button[i], ButtonState::Over);
        }
    } else if (!in.touch.down && was_touching_ && m.pressed >= 0) {
        const int i = m.pressed;
        m.pressed = -1;
        looks_.apply(m.button[i], ButtonState::Normal);
        float lx = static_cast<float>(last_touch_x_), ly = static_cast<float>(last_touch_y_);
        if (which(scene_.hit_test(gfx::Screen::Bottom, lx, ly)) == i) press_menu(i);
    }
}

// ---- The HunieBee phone -----------------------------------------------------

namespace {
constexpr float kPhoneX = 8.36f, kPhoneOpenY = 1.56f;   // layouts/location.txt Stage/CellPhone
constexpr float kPhoneTravel = 240.0f;                 // closed: a screen below its place
constexpr float kPhoneSlide = 0.5f;                    // the PC's phone open / close
constexpr float kCaseX = -10.90f, kCaseY = 199.0f;                      // PhoneCase: from the bottom strip's visible top
constexpr float kStripX = 29.10f, kStripOpenY = 202.0f;  // PhoneTopStrip on the top screen (with the frame's 2.130 width)
// Her profile's title on the top screen: the frame's rims beside it
// (layouts/location.txt PhoneHdrSideL/R).
constexpr float kHeaderSideX[2] = {29.10f, 323.33f}, kHeaderSideY = 110.19f;
// Each app's header colours from its own (the grey art's white made them):
// the bars this far to white, the arrows and symbols this far; the title its own.
constexpr float kBarWhite = 0.62f, kArrowWhite = 0.3f;
constexpr float kDimAlpha = 0.5f, kDimTime = 0.25f;    // the PC's pause overlay
constexpr float kDriftStep = 0.03f;                    // the PC's phone, each frame
} // namespace

// The PC's apps in its footer's order (the phone's seven app buttons and
// their definitions): the header's name and icons (its
// sprite offset), the drifting tile, and the background's plain base
// colour (no frills; Store's green).
struct PhoneApp {
    const char* name;
    const char* icons;
    int icons_offset;
    const char* tile;
    std::uint8_t color[3];
    const char* icon_node; // its grey symbols (layouts/location.txt HdrIcon_*)
};
constexpr PhoneApp kPhoneApps[] = {
    {"GIRL FINDER", "cellphone_header_icons_finder", 6, "cell_app_scroller_finder", {0x25, 0x8c, 0x83}, "HdrIcon_finder"},
    {"GIRLS", "cellphone_header_icons_girls", 7, "cell_app_scroller_girl", {0xa8, 0x51, 0x8c}, "HdrIcon_girls"},
    {"MESSAGES", "cellphone_header_icons_messages", 6, "cell_app_scroller_messages", {0x3c, 0x89, 0xa4}, "HdrIcon_messages"},
    {"INVENTORY", "cellphone_header_icons_inventory", 4, "cell_app_scroller_inventory", {0xb6, 0x62, 0x3b}, "HdrIcon_inventory"},
    {"STORE", "cellphone_header_icons_store", 6, "cell_app_scroller_store", {0x66, 0x84, 0x52}, "HdrIcon_store"},
    {"TRAITS", "cellphone_header_icons_traits", 6, "cell_app_scroller_traits", {0x98, 0x3e, 0x68}, "HdrIcon_traits"},
    {"SETTINGS", "cellphone_header_icons_settings", 6, "cell_app_scroller_settings", {0x53, 0x77, 0x8f}, "HdrIcon_settings"},
};
constexpr int kPhoneAppCount = static_cast<int>(sizeof kPhoneApps / sizeof kPhoneApps[0]);
// PhoneAppColor's own colour (tooltip_background's light middle, #f1eee7):
// the tint that makes it each app's colour is that colour over it.
constexpr std::uint8_t kAppColorBase[3] = {0xf1, 0xee, 0xe7};
// The row for the other apps: the tab 3 px lower (3 px of the case above and
// below it), the case 6 px; the slots drop out of sight.
constexpr float kRowTab = 3.0f, kRowCase = 6.0f, kSlotsDrop = 48.0f;
constexpr float kRowTime = 0.2f;
// The header's arrows: where a touch picks them (the header band's ends).
constexpr int kArrowX[2][2] = {{0, 64}, {256, 320}};
constexpr int kArrowY1 = 32;

// ---- The phone's item apps: the Inventory's and the Store's constants ----------

namespace {
constexpr int kInventoryPageTop = 68;              // layouts/location.txt: the slots' rows
constexpr float kInvSlotHalf = 18.0f;              // a grid slot (63 units at 0.573 px)
constexpr float kPageArrowX[2] = {27.19f, 289.81f}; // the page arrows' centres (1.25x)
// Swipes: a page's width (the phone's window), the edge zones
// that turn the page while an item is held there, the faint arrow's least
// and most alpha as the hold fills.
constexpr float kPageWidth = 300.0f;
constexpr float kEdgeZone = 34.0f;
constexpr float kEdgeHintFrom = 0.3f, kEdgeHintTo = 0.85f;
constexpr float kPageArrowY = 98.0f;              // the 5 x 3 grid's middle
constexpr float kArrowTouch = 22.0f;               // touch reach from an arrow's centre (px)
constexpr float kPageHover = 0.5f;                 // held over a page arrow: the page turns
constexpr float kInvHeldScale = 2.15f;             // the held icon at the grid's size
constexpr float kGhostAlpha = 0.25f;               // a picked-up slot's icon at 0.25
constexpr float kRefuseAlpha = 0.5f;               // Refresh: a slot that can't take it
constexpr float kGridPx = 0.573333f;               // the phone's px per PC unit
// The toss box (layouts/location.txt TossIcon*): the gift bubble 13 px higher
// (its bottom just above the grid), #4a4a4a at 80%, its label white and
// 8.7 units lower (centred in what shows of it).
constexpr float kTossLift = 13.0f;
constexpr float kTossBottom = kBubbleBottom - kTossLift;
constexpr float kTossLabelDown = 8.7f;
constexpr gfx::Color kTossColor = {0x4a, 0x4a, 0x4a, 0xcc};
// Item types: what each equipment tab takes (as the PC's slots). The
// January 23 build's gift slots don't take panties (they came to be given
// with the Valentine's update).
bool tab_takes(int tab, int type, bool january) {
    if (tab == 1) return type == 4;                                                     // date gifts
    if (type == 6) return !january;                                                     // panties
    return type == 0 || type == 1 || type == 2 || type == 3 || type == 8;               // food .. misc
}
} // namespace

// ---- The Store app (as the PC's) -----------------------------------------------

namespace {
// The PC's tabs and their lists (in the save).
const char* const kStoreHeaders[4] = {"cell_app_shop_header_gifts", "cell_app_shop_header_unique",
                                      "cell_app_shop_header_food", "cell_app_shop_header_drinks"};
const char* const kStoreLists[4] = {"storeGifts", "storeUnique", "storeFood", "storeDrinks"};
constexpr float kStoreSlotHalf = 18.0f;
constexpr float kSoldStamp = 0.9f;   // the SOLD OUT stamp over a sold slot (readable)
constexpr float kSoldIcon = 0.15f;   // the PC's store entry: a sold item's icon
constexpr float kSoldSlot = 0.5f;    // and its slot
// The price line's colours: the PC's Flirtation green, its "stop" red.
const char* const kPriceColor = "^C4A7521FF";
const char* const kStopColor = "^CBC3939FF";
} // namespace

void LocationScreen::setup_store() {
    Store& st = shop_;
    const int keep_tab = st.tab;
    st = Store{};
    st.tab = keep_tab;
    st.root = scene_.find_path("CellPhone/CellAppWindow/UICellApps/StoreCellApp");
    for (int k = 0; k < Store::kItems; ++k) {
        char path[128];
        std::snprintf(path, sizeof path, "CellPhone/CellAppWindow/UICellApps/StoreCellApp/StoreItemsContainer/StoreItem%d", k);
        st.item[k] = scene_.find_path(path);
        st.slot[k] = scene_.find_child(st.item[k], "StoreItemSlot");
        st.icon[k] = scene_.find_child(st.slot[k], "StoreItemSlotItemIcon");
        st.slot_bg[k] = scene_.find_child(st.slot[k], "StoreItemSlotBackground");
        st.info[k] = scene_.find_child(st.item[k], "StoreItemInfo");
        st.star[k] = scene_.find_child(st.info[k], "StoreItemStarIcon");
        st.soldout[k] = scene_.find_child(st.item[k], "StoreItemSoldout");
    }
    st.header = scene_.find_path("CellPhone/CellAppWindow/UICellApps/StoreCellApp/StoreHeader");
    st.arrow[0] = scene_.find_path("CellPhone/CellAppWindow/UICellApps/StoreCellApp/StoreArrowLeft");
    st.arrow[1] = scene_.find_path("CellPhone/CellAppWindow/UICellApps/StoreCellApp/StoreArrowRight");
    if (st.root < 0) platform::log("store: not in this scene (convert again)");
    scene_.set_hidden(st.root, true);
}

void LocationScreen::fill_store() {
    for (int t = 0; t < Store::kTabs; ++t) {
        const std::vector<save::SaveGame::StoreEntry> list = store_->game().store_list(slot_, kStoreLists[t]);
        for (int k = 0; k < Store::kItems; ++k) {
            store_lists_[t][k] = k < static_cast<int>(list.size()) ? list[static_cast<std::size_t>(k)] : save::SaveGame::StoreEntry{};
        }
    }
}

void LocationScreen::setup_messages() {
    // messages.txt: each text's sender, words and photo (once a run).
    if (message_defs_.empty()) {
        std::vector<char> text;
        std::uint32_t got = 0;
        char path[96];
        std::snprintf(path, sizeof path, "%s/messages.txt", Scene::content_dir());
        if (read_text_file(path, &text, &got)) {
            // A line break was written as the two characters \n.
            auto unescape = [](const std::string& line, std::size_t from) {
                std::string d;
                for (std::size_t k = from; k < line.size(); ++k) {
                    if (line[k] == '\\' && k + 1 < line.size() && line[k + 1] == 'n') {
                        d += '\n';
                        ++k;
                    } else if (line[k] != '\r') {
                        d += line[k];
                    }
                }
                return d;
            };
            const char* p = text.data();
            const char* end = p + got;
            while (p < end) {
                const char* eol = static_cast<const char*>(std::memchr(p, '\n', static_cast<std::size_t>(end - p)));
                if (!eol) eol = end;
                const std::string line(p, eol);
                MessageDef m;
                int sender = 0, photo = 0, index = 0;
                char first[32] = "";
                if (std::sscanf(line.c_str(), "message %d %d %d %d %31s", &m.id, &sender, &photo, &index, first) == 5) {
                    m.sender = first;
                    m.sender_id = sender;
                    m.photo_index = index;
                    m.photo = photo != 0;
                    message_defs_.push_back(std::move(m));
                } else if (line.rfind("text ", 0) == 0 && !message_defs_.empty()) {
                    message_defs_.back().text = unescape(line, 5);
                } else if (line.rfind("alt ", 0) == 0 && !message_defs_.empty()) {
                    message_defs_.back().alt = unescape(line, 4);
                }
                p = eol + 1;
            }
        }
        if (message_defs_.empty()) platform::log("messages: can't read %s (convert again)", path);
    }
    if (!messages_app_.bind(&scene_)) platform::log("messages: no Messages app in this scene (convert again)");
    messages_app_.show(false);
    photo_view_ = PhotoView{};
    photo_view_.node = scene_.find("MessagePhoto");
    photo_view_.back = scene_.find("MessagePhotoBack");
    if (const NodeAnim* a = scene_.anim(photo_view_.node)) photo_view_.node_z = a->z;
    if (const NodeAnim* a = scene_.anim(photo_view_.back)) photo_view_.back_z = a->z;
    scene_.set_hidden(photo_view_.node, true);
    scene_.set_hidden(photo_view_.back, true);
    // The tab's word in blue and the bubble (layouts/location.txt
    // HuniebeeAlert, HuniebeeMessageIcon), out until a text.
    alert_ = MessageAlert{};
    alert_.node = scene_.find("HuniebeeAlert");
    alert_.icon = scene_.find("HuniebeeMessageIcon");
    if (NodeAnim* a = scene_.anim(alert_.node)) a->alpha = 0;
    scene_.set_hidden(alert_.icon, true);
}

void LocationScreen::show_messages(bool shown) {
    if (!messages_app_.bound()) return;
    if (shown) {
        // The PC's Messages app: the texts as they stand (unread ones "New"),
        // then all of them read and the alert refreshed.
        static const char* const kWeekdays[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
        std::vector<MessagesApp::Entry> list;
        shown_messages_.clear();
        for (const save::SaveGame::MessageEntry& m : messages_) {
            if (static_cast<int>(list.size()) >= MessagesApp::kMessages) break;
            const MessageDef* def = nullptr;
            for (const MessageDef& d : message_defs_) {
                if (d.id == m.id) def = &d;
            }
            if (def) shown_messages_.push_back(static_cast<int>(def - message_defs_.data()));
            if (!def) {
                platform::log("messages: no text %d in messages.txt", m.id);
                continue;
            }
            MessagesApp::Entry e;
            // The female player's words where there are some (the save's gender setting).
            e.text = game_gender_ == 1 && !def->alt.empty() ? def->alt : def->text;
            e.sender = def->sender;
            e.photo = def->photo;
            e.viewed = m.viewed;
            char when[48];
            const int calendar = save::calendar_day(m.timestamp, true);
            const int weekday = save::weekday(m.timestamp, true);
            if (calendar > 0) std::snprintf(when, sizeof when, "%s %02d | %s", kWeekdays[weekday % 7], calendar,
                                            kDaytimes[static_cast<int>(save::daytime(m.timestamp))]);
            else std::snprintf(when, sizeof when, "%s | %s", kWeekdays[weekday % 7], kDaytimes[static_cast<int>(save::daytime(m.timestamp))]);
            e.when = when;
            list.push_back(std::move(e));
        }
        messages_app_.fill(list);
        // Read: the ones shown (the newest 20), as the PC marks them.
        for (std::size_t k = 0; k < messages_.size() && k < 20; ++k) messages_[k].viewed = true;
        refresh_message_alert();
        platform::log("messages: %d shown", static_cast<int>(list.size()));
    }
    message_scroll_.dragging = false;
    if (!shown && photo_view_.message >= 0) close_photo(); // leaving Messages closes its photo
    photo_view_.pressed = -1;
    messages_app_.show(shown);
}

void LocationScreen::update_messages(float dt, const input::State& in) {
    // The list dragged with the finger (no scroll bar; Nectar's own), within
    // what the phone shows of it; the D-pad's up and down too.
    constexpr float kUnitPx = 0.573333f; // the phone's px a unit
    constexpr float kListBottom = 205;   // the bottom row's case
    constexpr float kPadSpeed = 600;     // units a second
    MessageScroll& m = message_scroll_;
    const float ty = static_cast<float>(in.touch.y);
    // View Photo: pressed and let go over the same one without dragging the
    // list; the one showing closes its photo, another shows its own.
    PhotoView& v = photo_view_;
    constexpr float kTapSlop = 6; // px the finger may move and still tap
    const float tx = static_cast<float>(in.touch.x);
    if (in.touch.down && !was_touching_) {
        v.pressed = messages_app_.photo_button_at(tx, ty);
        v.press_x = tx;
        v.press_y = ty;
        if (v.pressed >= 0 && v.pressed != v.message) looks_.apply(messages_app_.photo_button(v.pressed), ButtonState::Over);
    } else if (in.touch.down && v.pressed >= 0 &&
               ((tx - v.press_x) * (tx - v.press_x) + (ty - v.press_y) * (ty - v.press_y) > kTapSlop * kTapSlop)) {
        if (v.pressed != v.message) looks_.apply(messages_app_.photo_button(v.pressed), ButtonState::Normal);
        v.pressed = -1; // a drag, not a tap
    } else if (!in.touch.down && was_touching_ && v.pressed >= 0) {
        const int k = v.pressed;
        v.pressed = -1;
        const bool over = messages_app_.photo_button_at(static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_)) == k;
        if (k != v.message) looks_.apply(messages_app_.photo_button(k), ButtonState::Normal);
        if (over) {
            if (sounds_) sounds_->play_sound(scene_.node_sound(messages_app_.photo_button(k), formats::NodeSoundKind::ButtonClick));
            if (k == v.message) close_photo();
            else open_photo(k);
        }
    }
    if (in.touch.down && !was_touching_ && in.touch.y >= kArrowY1 && ty < kListBottom) {
        m.dragging = true;
        m.from_y = ty;
        m.from_scroll = messages_app_.scroll();
    } else if (in.touch.down && m.dragging) {
        messages_app_.scroll_to(m.from_scroll + (m.from_y - ty) / kUnitPx);
    } else if (!in.touch.down) {
        m.dragging = false;
    }
    if (!m.dragging) {
        if (in.held & input::kUp) messages_app_.scroll_to(messages_app_.scroll() - kPadSpeed * dt);
        if (in.held & input::kDown) messages_app_.scroll_to(messages_app_.scroll() + kPadSpeed * dt);
    }
}

void LocationScreen::refresh_message_alert() {
    // The top bar's message alert: on while any text is unread.
    MessageAlert& a = alert_;
    bool unread = false; // any text Messages shows (the newest 20) unread (the PC: the newest; Nectar's own)
    for (std::size_t k = 0; k < messages_.size() && k < 20; ++k) unread = unread || !messages_[k].viewed;
    if (unread == a.active) return;
    a.active = unread;
    a.pulsing = false;
    a.from = a.alpha;
    a.to = unread ? 1.0f : 0.0f;
    a.t = 0;
    led_state_ = unread ? 2 : 0; // (the console's light pulses while a text waits)
    led_t_ = -1;
    platform::log("messages: alert %s", unread ? "on" : "off");
}

void LocationScreen::update_message_alert(float dt) {
    MessageAlert& a = alert_;
    if (a.node < 0) return;
    constexpr float kTime = 1.0f;
    a.t += dt;
    if (a.pulsing) {
        // 1 to 0.25 and back, a second each way (in-out sine, yoyo).
        const float cycle = std::fmod(a.t, 2 * kTime);
        const float k = cycle < kTime ? cycle : 2 * kTime - cycle;
        a.alpha = 1 + (0.25f - 1) * ease(Ease::InOutSine, k, kTime);
    } else {
        // In or out over a second (out sine); in, then the pulse.
        a.alpha = a.from + (a.to - a.from) * ease(Ease::OutSine, a.t < kTime ? a.t : kTime, kTime);
        if (a.active && a.t >= kTime) {
            a.pulsing = true;
            a.t = 0;
        }
    }
    // The bubble in place of the phone icon while a text waits and the
    // phone is shut (open, the tab is the back button); the word's
    // pulse with it, the light on or off, in the LED Color (the word
    // converted grey, tinted here).
    const bool shut = phone_.state == Phone::State::Closed;
    if (NodeAnim* n = scene_.anim(a.node)) {
        n->alpha = shut ? a.alpha : 0.0f;
        const int color = settings_->led_color >= 0 && settings_->led_color < kLedColorCount ? settings_->led_color : 0;
        for (int c = 0; c < 3; ++c) n->tint[c] = kLedColors[color].ui[c] / 255.0f;
    }
    scene_.set_hidden(a.icon, !(a.active && shut));
}

void LocationScreen::open_photo(int message) {
    // A text's photo (the gallery's full sprite for her photo index).
    PhotoView& v = photo_view_;
    if (message < 0 || message >= static_cast<int>(shown_messages_.size())) return;
    const MessageDef& def = message_defs_[static_cast<std::size_t>(shown_messages_[static_cast<std::size_t>(message)])];
    if (photo_girls_.empty()) {
        std::vector<char> text;
        std::uint32_t got = 0;
        char path[96];
        std::snprintf(path, sizeof path, "%s/photos.txt", Scene::content_dir());
        if (!read_text_file(path, &text, &got) || !parse_gallery_photos(text.data(), got, &photo_girls_)) {
            platform::log("photo: can't read %s (convert again)", path);
            return;
        }
    }
    const GalleryPhoto* photo = nullptr;
    std::string collection;
    for (const GalleryGirl& g : photo_girls_) {
        if (g.id != def.sender_id || def.photo_index < 0 || def.photo_index >= static_cast<int>(g.photos.size())) continue;
        photo = &g.photos[static_cast<std::size_t>(def.photo_index)];
        collection = g.collection;
    }
    if (!photo || photo->full.empty()) {
        platform::log("photo: none for text %d (girl %d, photo %d)", def.id, def.sender_id, def.photo_index);
        return;
    }
    // The gallery's sounds: open, or flip to another photo.
    if (sounds_) sounds_->play_ui(v.message < 0 ? "UIPhotoGallery.openSound" : "UIPhotoGallery.flipSound");
    if (v.message >= 0) looks_.apply(messages_app_.photo_button(v.message), ButtonState::Normal);
    v.message = message;
    v.profile = -1;
    // (the PC's big photo: the version the PC's gallery opens on.)
    v.wanted = collection + "." + photo->full[static_cast<std::size_t>(photo_open_index(*photo, !store_->uncensored(), game_gender_ == 1))];
    // The one showing keeps its lit look.
    looks_.apply(messages_app_.photo_button(message), ButtonState::Over);
    platform::log("photo: %s", v.wanted.c_str());
}

void LocationScreen::close_photo() {
    PhotoView& v = photo_view_;
    // (The bonus round's photo has no message or profile behind it, and closes
    // here too, else it stays on the top screen through the travel.)
    if (v.message < 0 && v.profile < 0 && !v.bonus) return;
    if (sounds_ && !v.bonus) sounds_->play_ui("UIPhotoGallery.closeSound"); // (the single-photo mode's close is silent)
    if (v.message >= 0) looks_.apply(messages_app_.photo_button(v.message), ButtonState::Normal);
    v.message = -1;
    v.profile = -1;
    profile_app_.hide_variants();
    v.wanted.clear();
    v.pressed = -1;
    platform::log("photo: closed");
}

namespace {
constexpr float kBonusPhotoZ = -800.0f; // in front of the card's overlay (-728)
} // namespace

void LocationScreen::load_photo() {
    // Between frames: the photo in place of the girl's art (one or the
    // other in memory), and her art again once it's closed.
    PhotoView& v = photo_view_;
    if (v.node < 0 || v.wanted == v.loaded) return;
    scene_.unload_lazy(v.node);
    scene_.set_hidden(v.node, true);
    scene_.set_hidden(v.back, true);
    v.loaded.clear();
    if (v.wanted.empty()) {
        if (v.girl_freed) {
            v.girl_freed = false;
            reload_girl_art();
        }
        return;
    }
    if (!v.girl_freed) {
        scene_.unload_lazy(scene_.find("GirlBodyArt"));
        v.girl_freed = true;
    }
    const std::size_t dot = v.wanted.find('.');
    const std::string collection = v.wanted.substr(0, dot), sprite = v.wanted.substr(dot + 1);
    char error[160] = "";
    if (!scene_.load_lazy(v.node, sprite.c_str(), error, sizeof error, collection.c_str(), "gallery")) {
        platform::log("photo: %s", error);
        close_photo(); // her art again next time
        return;
    }
    v.loaded = v.wanted;
    scene_.set_sprite(v.node, sprite.c_str());
    if (settings_->layers_3d) scene_.free_depth_mesh(v.node); // (3D Style Layers: flat)
    else scene_.load_depth_mesh(v.node, sprite.c_str()); // (3D: bent by its depth; none, flat)
    scene_.set_hidden(v.node, false);
    scene_.set_hidden(v.back, false);
    // The bonus round's photo in front of the travel card's black (its
    // overlay at z -728 stays black under it: the photo at its layout's -600
    // is drawn behind it, unseen), the others where they were.
    if (NodeAnim* a = scene_.anim(v.node)) a->z = v.bonus ? kBonusPhotoZ : v.node_z;
    if (NodeAnim* a = scene_.anim(v.back)) a->z = v.bonus ? kBonusPhotoZ + 1 : v.back_z;
    if (v.bonus) {
        // The bonus round's photo between black bands, both in from the
        // black (update_bonus_end).
        scene_.set_color_override(v.back, hex_color(0x000000));
        if (NodeAnim* a = scene_.anim(v.node)) a->alpha = 0;
        if (NodeAnim* a = scene_.anim(v.back)) a->alpha = 0;
    }
}

// ---- Girl Finder and travel (the PC's Girl Finder,
// travel, leaving and departure) -----------------------------------------------------

namespace {
constexpr int kDaytimeMinutes = 360;       // the clock's step to the next daytime
constexpr float kLeaveGirl = 1.0f;         // she slides out to 600 (in cubic)
constexpr float kLeaveStatsAt = 0.25f;     // the stats bar drops from 0.25 s
constexpr float kLeaveStats = 0.75f;
constexpr float kLeaveBlack = 1.0f;        // then the black in (in cubic), the background to 0.95
constexpr float kLeaveMusic = 4.0f;        // the music stopped over 4 s
constexpr float kFinderHalfW = 74 * 0.62f * 0.568008f, kFinderHalfH = 81 * 0.62f * 0.573333f; // an icon's half size (px)
// Kyu's tips (message ids) sent on the way (the departure).
constexpr int kTipRelationship = 42, kTipNightDrinks = 41, kTipEnding = 43;
constexpr int kTipFirstDate = 38, kTipSecondDate = 39; // Kyu's texts after the first two dates
constexpr int kTipHungry = 40; // Kyu's text when a talk leaves her hungry
} // namespace

int LocationScreen::girl_place_at(const GirlDef& g, int met_status, int minutes) const {
    // Where she is at a time (her intro place until she's met).
    if (met_status != kMetStatusMet) return g.intro_location;
    const int w = save::weekday(minutes, true), d = static_cast<int>(save::daytime(minutes));
    return g.schedule[(w % 7 + 7) % 7][d & 3];
}

const LocationDef* LocationScreen::location_def(int id) const {
    for (const LocationDef& l : locations_) {
        if (l.id == id) return &l;
    }
    return nullptr;
}

const GirlDef* LocationScreen::girl_by_id(int id) const {
    for (const GirlDef& g : girls_) {
        if (g.id == id) return &g;
    }
    return nullptr;
}

void LocationScreen::setup_finder() {
    finder_press_ = FinderPress{};
    finder_held_ = scene_.find("FinderHeld");
    scene_.set_hidden(finder_held_, true); // (hidden from the load, else it shows until the finder runs)
    if (!finder_app_.bind(&scene_)) platform::log("finder: no Girl Finder in this scene (convert again)");
    finder_app_.show(false);
    girls_pressed_ = -1;
    if (!girls_app_.bind(&scene_, "GirlProfilesCellApp", "GirlProfilesIconsContainer", "GirlProfilesIcon")) {
        platform::log("girls: no Girls app in this scene (convert again)");
    }
    girls_app_.show(false);
    // Her profile (core/profile_app.h).
    profile_ = false;
    profile_girl_ = -1;
    profile_load_ = false;
    profile_bubble_slot_ = -1;
    profile_press_ = ProfilePress{};
    profile_swipe_.cancel();
    if (!profile_app_.bind(&scene_, &looks_)) {
        platform::log("profile: no GirlProfileCellApp in this scene (convert again)");
        scene_.set_hidden(scene_.find_path("CellPhone/CellAppWindow/UICellApps/GirlProfileCellApp"), true);
    }
}

void LocationScreen::show_girls(bool shown) {
    // The PC's profiles app: an icon for each girl you've met, in the
    // Girl Finder's grid; none yet: the NoGirlsYet note.
    if (!girls_app_.bound()) return;
    girls_pressed_ = -1;
    if (shown) {
        GirlFinderApp::Entry entries[GirlFinderApp::kIcons];
        for (int i = 0; i < GirlFinderApp::kIcons; ++i) {
            GirlFinderApp::Entry& e = entries[i];
            const GirlDef* g = girl_by_id(i + 1);
            save::SaveGame::GirlState st;
            if (!g || mode_ != Mode::Game || !store_->game().girl_state(slot_, g->id, &st)) continue;
            e.shown = e.enabled = st.met_status == kMetStatusMet;
            e.name = g->name;
            for (char& c : e.name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        girls_app_.fill(entries, false);
    }
    girls_app_.show(shown);
}

void LocationScreen::update_girls(const input::State& in) {
    // An icon pressed (the PC's over and down looks), let go on it: her
    // profile.
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    if (in.touch.down && !was_touching_) {
        girls_pressed_ = girls_app_.icon_at(tx, ty);
    } else if (!in.touch.down && was_touching_ && girls_pressed_ >= 0) {
        const int k = girls_pressed_;
        girls_pressed_ = -1;
        girls_app_.press(-1);
        if (girls_app_.icon_at(static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_)) == k) {
            if (sounds_) sounds_->play_sound(scene_.node_sound(girls_app_.icon_node(k), formats::NodeSoundKind::ButtonClick));
            particles_.click(girls_app_.icon_node(k), true, static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_));
            // An icon pressed: her profile, its first tab.
            open_profile(k + 1);
        }
        return;
    }
    const bool over = girls_pressed_ >= 0 && in.touch.down && girls_app_.icon_at(tx, ty) == girls_pressed_;
    girls_app_.press(over ? girls_pressed_ : -1);
}

// ---- Her profile (core/profile_app.h) -----------------------------------------

namespace {
constexpr int kOrderHunie = 10000; // a collection slot's order price
constexpr int kItemGift = 2, kItemPresent = 7; // the gift and present item types
constexpr float kProfileSlotHalf = 22.0f; // a collection slot's art, half its size (px; measured: the tail meets its edge)
} // namespace

void LocationScreen::open_profile(int girl_id) {
    // The girl and her first tab remembered (as the PC's phone), then the app.
    profile_girl_ = girl_id;
    profile_ = true;
    profile_app_.set_tab(ProfileApp::kPreferences);
    show_app(kGirlsApp);
}

void LocationScreen::show_profile(bool shown) {
    if (!profile_app_.bound()) return;
    profile_press_ = ProfilePress{};
    profile_swipe_.cancel();
    if (shown) {
        fill_profile();
        profile_app_.show(true);
        profile_load_ = true; // her small photos, between frames
        const GirlDef* g = girl_by_id(profile_girl_);
        platform::log("profile: %s", g ? g->name.c_str() : "?");
        return;
    }
    if (photo_view_.profile >= 0) close_photo();
    // Leaving with the item bubble up or fading: gone at once.
    if (profile_app_.shown()) {
        run_item_bubble(0, false, 0, 0, 0, 0, 0, 0);
        item_bubble_.set_hidden(true);
    }
    profile_bubble_slot_ = -1;
    profile_load_ = false;
    profile_app_.show(false);
}

void LocationScreen::fill_profile() {
    // The PC's profile app: her definition, her player data (this
    // session's where it's ahead of the save), the photos she has sent.
    const GirlDef* g = girl_by_id(profile_girl_);
    if (!g) {
        platform::log("profile: no girl %d", profile_girl_);
        return;
    }
    auto contains = [](const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); };
    load_photo_girls();
    ProfileApp::Source src;
    src.girl = g;
    for (const GalleryGirl& pg : photo_girls_) {
        if (pg.id == g->id) src.photos = &pg;
    }
    for (int id : g->collection_items) {
        const ItemDef* it = item_def(id);
        src.collection_icons.push_back(it ? it->icon : std::string());
        src.collection_types.push_back(it ? it->type : -1);
    }
    const save::SaveGame& game = store_->game();
    const bool playing = mode_ == Mode::Game && slot_ >= 0;
    save::SaveGame::GirlState st;
    if (playing && game.girl_state(slot_, g->id, &st)) {
        src.relationship = st.relationship_level;
        src.appetite = st.appetite;
        src.inebriation = st.inebriation;
        src.details_known = st.details;
        src.collected = st.collection;
    }
    const bool her = girl_def_ && girl_def_->id == g->id;
    if (her && her_.loaded) {
        src.relationship = her_.relationship;
        src.appetite = her_.appetite;
        src.inebriation = her_.inebriation;
    }
    if (her && talk_state_.loaded) src.details_known = talk_state_.details;
    // Her details never hidden: the PC hides hers during a quiz, and the
    // phone stays shut while she talks.
    src.hide_details = false;
    if (playing) src.photos_earned = game.photos_earned(slot_, g->id);
    if (src.photos) {
        // Her added photo, by the gallery's rule: all her own photos, and
        // her last text (the message of her last photo that has one).
        int last = -1, own = 0;
        for (const GalleryPhoto& p : src.photos->photos) {
            if (p.bonus || p.cover) continue;
            if (p.message >= 0) last = p.message;
            ++own;
        }
        bool all = playing;
        for (int k = 0; k < own && all; ++k) all = contains(src.photos_earned, k);
        src.bonus_earned = all && (last < 0 || has_message(last));
    }
    save::SaveGame::GirlLook look;
    if (playing && game.girl_look(slot_, g->id, &look)) {
        src.hairstyle = look.hairstyle;
        src.outfit = look.outfit;
        src.unlocked_hairstyles = look.hairstyles;
        src.unlocked_outfits = look.outfits;
    }
    for (const StylePick& p : style_picks_) {
        if (p.girl != g->id) continue;
        if (p.hairstyle >= 0) src.hairstyle = p.hairstyle;
        if (p.outfit >= 0) src.outfit = p.outfit;
    }
    src.censored = !store_->uncensored();
    src.female = game_gender_ == 1;
    src.ending_shown = playing && game.slot_bool(slot_, "endingSceneShown");
    // (Not on a date: the PC orders only outside one.)
    src.can_buy = src.ending_shown && !in_date() && !inventory_full() && (her_.hunie >= kOrderHunie || (settings_->cheats & kCheatUnlimitedHunie));
    profile_app_.fill(ProfileApp::make_data(src));
}

void LocationScreen::profile_page(int dir) {
    // L / R: a page on, the new one sliding in from that side (none past the ends).
    const int to = profile_app_.page() + dir;
    if (to < 0 || to >= profile_app_.pages()) return;
    if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
    profile_swipe_.slide_from(dir > 0 ? ProfileApp::kPageWidth : -ProfileApp::kPageWidth);
    profile_app_.set_tab(profile_app_.tab(), to);
    profile_app_.set_offset(profile_swipe_.offset());
}

void LocationScreen::press_style(int kind, int index) {
    // The hairstyle and outfit switches.
    const ProfileApp::Data& d = profile_app_.data();
    if (!d.styles[kind][index].unlocked || d.selected[kind] == index) return;
    if (sounds_) sounds_->play_sound(scene_.node_sound(profile_app_.switch_node(kind, index), formats::NodeSoundKind::ButtonClick));
    profile_app_.select_style(kind, index);
    StylePick* pick = nullptr;
    for (StylePick& p : style_picks_) {
        if (p.girl == profile_girl_) pick = &p;
    }
    if (!pick) {
        style_picks_.push_back(StylePick{profile_girl_, -1, -1});
        pick = &style_picks_.back();
    }
    (kind == 0 ? pick->hairstyle : pick->outfit) = index;
    // On her at once: her own profile at a normal location, one of her
    // styles (-Random- waits for the next time she's shown); an outfit not
    // where the location sets hers.
    const GirlDef* g = girl_by_id(profile_girl_);
    if (!g || !girl_def_ || g->id != girl_def_->id || !location_ || location_->type != 0) return;
    if (kind == 0 && index < static_cast<int>(g->hairstyles.size())) {
        look_.hairstyle = index;
        hair_pick_ = g->hairstyles[static_cast<std::size_t>(index)];
        girl_.set_style(hair_pick_);
    } else if (kind == 1 && location_->outfit_override <= 0 && index < static_cast<int>(g->outfits.size())) {
        look_.outfit = index;
        outfit_pick_ = g->outfits[static_cast<std::size_t>(index)];
        if (!bonus_look() && settings_->nude != NudeCheat::Always) girl_.set_style(outfit_pick_);
    }
    platform::log("profile: %s %d", kind == 0 ? "hairstyle" : "outfit", index);
}

void LocationScreen::order_item(int slot) {
    // A collection slot pressed (after the ending): the item, wrapped as a
    // present (a random present item), into the first empty
    // inventory slot, for 10,000 hunie.
    const GirlDef* g = girl_by_id(profile_girl_);
    if (!g || slot < 0 || slot >= static_cast<int>(g->collection_items.size()) || !profile_app_.data().buyable[slot]) return;
    const int id = g->collection_items[static_cast<std::size_t>(slot)];
    std::vector<int> presents;
    for (const ItemDef& d : items_) {
        if (d.type == kItemPresent) presents.push_back(d.id);
    }
    bool placed = false;
    for (ItemEntry& e : inventory_) {
        if (placed || e.item != 0 || e.present != 0) continue;
        e.item = id;
        e.present = presents.empty() ? 0 : presents[static_cast<std::size_t>(random_.range(0, static_cast<int>(presents.size())))];
        placed = true;
    }
    if (!placed) return;
    // The hunie label counts down to it (as it counts up).
    her_.from = her_.shown;
    if (!(settings_->cheats & kCheatUnlimitedHunie)) her_.hunie -= kOrderHunie; // (Unlimited Hunie: nothing spent)
    her_.count_t = 0;
    her_.count_seconds = 2.5f;
    if (sounds_) sounds_->play_ui("GirlProfileCellApp.orderItemSound");
    // One of the PC's three present notices, at random.
    static const GameText kPresentNotices[3] = {GameText::PresentReceived, GameText::PresentSent, GameText::PresentArrived};
    notify(1, game_text(kPresentNotices[random_.range(0, 3)]));
    platform::log("profile: ordered item %d (%d hunie left)", id, her_.hunie);
    fill_profile();
}

const GalleryPhoto* LocationScreen::profile_photo(int photo, std::string* collection) const {
    // Her photos in the profile's order (ProfileApp::make_data): her own,
    // then her added one uncensored.
    const bool censored = !store_->uncensored();
    for (const GalleryGirl& g : photo_girls_) {
        if (g.id != profile_girl_) continue;
        int n = 0;
        for (const GalleryPhoto& p : g.photos) {
            if (p.cover || (p.bonus && censored)) continue;
            if (n++ == photo) {
                *collection = g.collection;
                return &p;
            }
        }
    }
    return nullptr;
}

void LocationScreen::open_profile_photo(int photo, int alt) {
    // A photo pressed: the photo on the top screen as
    // Messages' View Photo shows one (Nectar's own; the PC shows its whole
    // gallery), on variant `alt` (the PC's big photo: the female
    // player's second is the third), its variant buttons beside the photos.
    std::string collection;
    const GalleryPhoto* ph = profile_photo(photo, &collection);
    if (!ph || ph->full.empty()) return;
    PhotoView& v = photo_view_;
    if (sounds_) sounds_->play_ui(v.profile < 0 ? "UIPhotoGallery.openSound" : "UIPhotoGallery.flipSound");
    int index = alt;
    if (game_gender_ == 1 && index != 0) index = 2;
    if (index >= static_cast<int>(ph->full.size())) index = static_cast<int>(ph->full.size()) - 1;
    v.message = -1;
    v.profile = photo;
    v.alt = alt;
    v.wanted = collection + "." + ph->full[static_cast<std::size_t>(index)];
    profile_app_.show_variants(photo, alt);
    platform::log("photo: %s", v.wanted.c_str());
}

void LocationScreen::update_profile(float dt, const input::State& in_raw) {
    ProfilePress& pr = profile_press_;
    // The dots first: a press on them nothing else took (an arrow, a photo,
    // its variants, a slot, a style switch), then the finger along the row.
    input::State in = in_raw;
    {
        const float px = static_cast<float>(in.touch.x), py = static_cast<float>(in.touch.y);
        bool taken = false;
        const bool free = profile_app_.arrow_at(px, py) < 0 && profile_app_.variant_at(px, py) < 0 &&
                          profile_app_.photo_at(px, py) < 0 && profile_app_.slot_at(px, py) < 0 &&
                          profile_app_.style_at(px, py) < 0;
        const int to = dot_touch(in_raw, profile_app_.dots_on(), profile_app_.dots_off(), profile_app_.pages(), free, &taken);
        if (taken) in.touch.down = false;
        if (to >= 0 && to != profile_app_.page()) {
            if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
            profile_swipe_.cancel();
            profile_swipe_.slide_from(to > profile_app_.page() ? ProfileApp::kPageWidth : -ProfileApp::kPageWidth);
            profile_app_.set_tab(profile_app_.tab(), to);
            profile_app_.set_offset(profile_swipe_.offset());
        }
    }
    const bool touching = in.touch.down;
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    const float lx = static_cast<float>(last_touch_x_), ly = static_cast<float>(last_touch_y_);
    const int pages = profile_app_.pages(), page = profile_app_.page();
    const ProfileApp::Data& data = profile_app_.data();
    const GirlDef* g = girl_by_id(profile_girl_);

    // A swipe: the pages follow the finger (held back past the first and
    // last); let go, a page turns or they slide back.
    if (touching && was_touching_ && profile_swipe_.tracking()) {
        if (profile_swipe_.move(tx, ty, dt)) {
            if (pr.kind == 2 || pr.kind == 3) pr = ProfilePress{}; // a swipe, not a press
            float off = profile_swipe_.offset();
            if ((page == 0 && off > 0) || (page == pages - 1 && off < 0)) off *= 0.3f;
            profile_app_.set_offset(off);
        }
    } else if (!touching && was_touching_ && profile_swipe_.swiping()) {
        const float off = profile_swipe_.offset();
        int dir = profile_swipe_.end(ProfileApp::kPageWidth);
        if (dir != 0 && (page + dir < 0 || page + dir >= pages)) {
            dir = 0;
            profile_swipe_.slide_from(off * 0.3f);
        }
        if (dir) {
            if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
            profile_app_.set_tab(profile_app_.tab(), page + dir);
            platform::log("profile: swiped to page %d", page + dir + 1);
        }
        profile_app_.set_offset(profile_swipe_.offset());
    } else if (!touching && profile_swipe_.tracking()) {
        profile_swipe_.cancel();
    }
    if (profile_swipe_.settling()) {
        profile_swipe_.settle(dt);
        profile_app_.set_offset(profile_swipe_.offset());
    }

    // A press: the tab arrows, the open photo's variants, a photo; on a
    // page, a slot or a style switch (unless it becomes a swipe).
    if (touching && !was_touching_ && !profile_swipe_.settling()) {
        pr = ProfilePress{};
        int k;
        if ((k = profile_app_.arrow_at(tx, ty)) >= 0) {
            pr = ProfilePress{1, k};
        } else if ((k = profile_app_.variant_at(tx, ty)) >= 0) {
            pr = ProfilePress{5, k};
        } else if ((k = profile_app_.photo_at(tx, ty)) >= 0) {
            pr = ProfilePress{4, k};
        } else {
            if ((k = profile_app_.slot_at(tx, ty)) >= 0) {
                pr = ProfilePress{2, k};
                // The tooltip over the slot: its item (the item tooltip, the
                // collection's lines after the ending).
                const ItemDef* it = g && k < static_cast<int>(g->collection_items.size())
                                        ? item_def(g->collection_items[static_cast<std::size_t>(k)]) : nullptr;
                if (it && data.slot_tooltip[k]) {
                    fill_item_bubble(*it);
                    if (it->type == kItemGift && store_->game().slot_bool(slot_, "endingSceneShown")) {
                        // The item tooltip for a collection item after the
                        // ending: its value, then whether it can be ordered,
                        // flattened in the value's colour (A16799), the label white.
                        const char* line = in_date() ? game_text(GameText::CantOrderWhileDatingTagged)
                                           : inventory_full() ? game_text(GameText::InventoryFullTagged)
                                           : her_.hunie >= kOrderHunie || (settings_->cheats & kCheatUnlimitedHunie)
                                               ? game_text(GameText::ClickToOrderTagged)
                                               : game_text(GameText::NotEnoughHunieTagged);
                        const std::string text = flatten_color_bunches(info_value_text_ + "\n" + line, "A16799");
                        scene_.set_hidden(item_bubble_.value_label(), false);
                        scene_.set_color_override(item_bubble_.value_label(), gfx::Color{255, 255, 255, 255});
                        scene_.set_text(item_bubble_.value_label(), text.c_str());
                    }
                }
            } else if ((k = profile_app_.style_at(tx, ty)) >= 0) {
                pr = ProfilePress{3, k};
            }
            if (pages > 1) profile_swipe_.begin(tx, ty);
        }
    }
    // The item's info while its slot is held, as the Inventory's
    // (update_held_ui: over its own slot, the tail following the finger; let
    // go, the tooltip's hide to the end). No drop box.
    {
        const bool holding = pr.kind == 2 && touching && data.slot_tooltip[pr.index];
        update_held_ui(dt, holding, tx, ty, holding ? profile_app_.slot_node(pr.index) : -1, kProfileSlotHalf, 0, 0);
        profile_bubble_slot_ = holding ? pr.index : -1;
    }
    // Let go over what was pressed: its action.
    if (!touching && was_touching_ && pr.kind) {
        const ProfilePress p = pr;
        pr = ProfilePress{};
        switch (p.kind) {
        case 1:
            if (profile_app_.arrow_at(lx, ly) == p.index) {
                // An arrow pressed: the tab before or after, around the ends.
                if (sounds_) sounds_->play_sound(scene_.node_sound(profile_app_.arrow_node(p.index), formats::NodeSoundKind::ButtonClick));
                const int tab = (profile_app_.tab() + (p.index == 0 ? ProfileApp::kTabs - 1 : 1)) % ProfileApp::kTabs;
                if (photo_view_.profile >= 0) close_photo();
                profile_swipe_.cancel();
                profile_app_.set_tab(tab);
                platform::log("profile: tab %d", tab);
            }
            break;
        case 2:
            if (profile_app_.slot_at(lx, ly) == p.index && data.buyable[p.index]) order_item(p.index);
            break;
        case 3:
            if (profile_app_.style_at(lx, ly) == p.index) press_style(p.index / ProfileApp::kStyles, p.index % ProfileApp::kStyles);
            break;
        case 4:
            if (profile_app_.photo_at(lx, ly) == p.index) {
                // The one showing closes; another shows (on its last variant, as the PC opens one).
                if (photo_view_.profile == p.index) close_photo();
                else open_profile_photo(p.index, data.variants[p.index] > 0 ? data.variants[p.index] - 1 : 0);
            }
            break;
        case 5:
            if (profile_app_.variant_at(lx, ly) == p.index && p.index != photo_view_.alt) open_profile_photo(photo_view_.profile, p.index);
            break;
        default:
            break;
        }
    }
    // L / R and the D-pad's left and right: the pages.
    if (!touching && !profile_swipe_.swiping() && (in.pressed & (input::kLeft | input::kRight))) {
        profile_page((in.pressed & input::kLeft) ? -1 : 1);
    }
    // ZL / ZR: her pages where the tab has more than one, else the tab arrows
    // at the bottom.
    if (!touching && !profile_swipe_.swiping() && (in.pressed & (input::kZL | input::kZR))) {
        const int dir = (in.pressed & input::kZL) ? -1 : 1;
        if (profile_app_.pages() > 1) profile_page(dir);
        else profile_tab_step(dir);
    }
}

void LocationScreen::profile_tab_step(int dir) {
    // The tab before or after, as the tab arrows at the bottom (ZL / ZR on a
    // single page; L / R).
    if (sounds_) sounds_->play_sound(scene_.node_sound(profile_app_.arrow_node(dir < 0 ? 0 : 1), formats::NodeSoundKind::ButtonClick));
    const int tab = (profile_app_.tab() + (dir < 0 ? ProfileApp::kTabs - 1 : 1)) % ProfileApp::kTabs;
    if (photo_view_.profile >= 0) close_photo();
    profile_swipe_.cancel();
    profile_app_.set_tab(tab);
    platform::log("profile: tab %d", tab);
}

void LocationScreen::show_finder(bool shown) {
    if (!finder_app_.bound()) return;
    end_finder_drag(true); // (an app switched under a drag: nothing left behind)
    finder_press_ = FinderPress{};
    if (shown) {
        // The PC's Girl Finder: where each girl you know will be once
        // there (a daytime on: 360 minutes later).
        GirlFinderApp::Entry entries[GirlFinderApp::kIcons];
        const int then = game_minutes_ + kDaytimeMinutes;
        for (int i = 0; i < GirlFinderApp::kIcons; ++i) {
            GirlFinderApp::Entry& e = entries[i];
            const GirlDef* g = girl_by_id(i + 1);
            save::SaveGame::GirlState st;
            if (!g || mode_ != Mode::Game || !store_->game().girl_state(slot_, g->id, &st)) continue;
            e.shown = st.met_status == kMetStatusMet || st.met_status == kMetStatusUnknown;
            if (!e.shown) continue;
            e.unknown = st.met_status == kMetStatusUnknown;
            e.name = g->name;
            for (char& c : e.name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            const int place = girl_place_at(*g, st.met_status, then);
            // Hers (the one you're with) and nowhere to be: disabled, the
            // latter noted out of town or asleep. A silhouette (a girl you
            // know of, not met) leads to her intro place (as the PC's icon).
            const bool current = g->id == game_girl_;
            e.enabled = !current && place >= 0;
            if (!current && place < 0) e.note = g->leaves_town ? GirlFinderApp::Note::Out : GirlFinderApp::Note::Asleep;
            if (const LocationDef* l = location_def(place)) e.place = l->name;
        }
        // Not now (the Girl Finder's not-a-good-time note): before the
        // arrival's end or with a talk under way (the PC: not settled, or the
        // default window not up), on a date, and while her places are up to
        // choose from (the talk window: not the default one) or on their way.
        const bool busy = !settled_ || travel_.state != Travel::State::None || (talk_state_.active && !talk_state_.standalone) || in_date() ||
                          date_choice_.shown || date_choice_.pending;
        finder_app_.fill(entries, busy);
        for (int i = 0; i < GirlFinderApp::kIcons; ++i) finder_places_[i] = entries[i].place;
    }
    finder_app_.show(shown);
    if (!shown) {
        // Her bubble gone at once: nothing runs its fade once the finder's
        // away (else it stays up over the next tab).
        item_bubble_.set_hidden(true);
        gifts_.info_shown = false;
        finder_press_.shown_for = -1;
    }
}

void LocationScreen::update_finder(float dt, const input::State& in) {
    // A press on her shows where she'll be (the PC's tooltip on hover); a tap
    // only looks. Dragged off her icon, the Travel box slides down from the
    // top (the toss / buy box's look) and her portrait follows the finger;
    // let go over the box, the travel; elsewhere, nothing (Nectar's own).
    // The frame resting on her shows her bubble too.
    FinderPress& f = finder_press_;
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    if (in.touch.down && !was_touching_) {
        f.icon = finder_app_.icon_at(tx, ty);
        f.dragged = false;
    } else if (!in.touch.down && was_touching_ && f.icon >= 0) {
        const int k = f.icon;
        const bool go = f.dragged && box_down(4) && over_toss(static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_));
        if (go) put_box_away(); // (the phone closes: nothing would slide it up)
        end_finder_drag(false);  // (else the box slides back up: update_held_ui below)
        f.icon = -1;
        finder_app_.press(-1);
        if (go) {
            if (sounds_) sounds_->play_sound(scene_.node_sound(finder_app_.icon_node(k), formats::NodeSoundKind::ButtonClick));
            particles_.click(finder_app_.icon_node(k), true, static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_));
            item_bubble_.set_hidden(true); // its tooltip gone with the phone
            gifts_.info_shown = false;
            travel_to(k + 1);
            return;
        }
    }
    const bool holding = f.icon >= 0 && in.touch.down;
    const int node = f.icon >= 0 ? finder_app_.icon_node(f.icon) : -1;
    float cx = 0, cy = 0;
    if (node >= 0) scene_.screen_position(node, &cx, &cy);
    const bool on_icon = holding && finder_app_.icon_at(tx, ty) == f.icon;
    if (holding && !on_icon && !f.dragged) {
        f.dragged = true;
        if (NodeAnim* a = scene_.anim(node)) a->alpha = 0.45f; // her place, empty while she's held
        scene_.set_sprite(finder_held_, finder_app_.sprite(f.icon).c_str());
        scene_.set_hidden(finder_held_, false);
    }
    // At her slot's size, as a held item keeps its slot's (measured: 1.32 is
    // the icons' 52 px).
    if (f.dragged && holding) scene_.set_place(finder_held_, tx, ty, 1.32f);
    finder_app_.press(on_icon ? f.icon : -1);
    // Her bubble while pressed on her (by the buttons, once A picks her up:
    // not while the frame only rests on her).
    const int look = on_icon ? f.icon : -1;
    if (look >= 0 && f.shown_for != look) {
        f.shown_for = look;
        item_bubble_.set_simple(true);
        scene_.set_text(item_bubble_.name_label(), finder_places_[look].c_str());
        scene_.set_color_override(item_bubble_.name_label(), hex_color(0x545454));
    }
    if (look < 0) f.shown_for = -1;
    float lx = cx, ly = cy;
    if (look >= 0) scene_.screen_position(finder_app_.icon_node(look), &lx, &ly);
    if (holding) {
        // Pressed on her: the Travel box (box_look 4) down at once, as an
        // item's, her bubble while the finger's on her.
        update_held_ui(dt, true, tx, ty, node, kFinderHalfW, 4, 0);
    } else {
        if (box_mode_ == 4) {
            // The Travel box's slide back up after a let-go elsewhere (as
            // update_held_ui's, without its tooltip: hers runs below).
            Gifts& g = gifts_;
            g.bubble_t = g.bubble_t - dt > 0 ? g.bubble_t - dt : 0;
            g.pop_t = 0;
            if (NodeAnim* a = scene_.anim(g.bubble)) {
                a->oy = -kBubbleRise * (1 - ease(Ease::OutCubic, g.bubble_t, kBubbleSlide)) - kTossLift;
                a->sx = a->sy = 1;
            }
            if (g.bubble_t <= 0) put_box_away();
        }
        // (Her portrait, its tip kTailGap from it, as every tooltip's.)
        const float aw = ItemBubble::hug(kFinderHalfW), ah = ItemBubble::hug(kFinderHalfH);
        run_item_bubble(dt, look >= 0, lx - aw, ly - ah, lx + aw, ly + ah, lx, ly - ah);
    }
}

void LocationScreen::end_finder_drag(bool box_now) {
    FinderPress& f = finder_press_;
    if (f.icon >= 0) {
        if (NodeAnim* a = scene_.anim(finder_app_.icon_node(f.icon))) a->alpha = 1;
    }
    scene_.set_hidden(finder_held_, true);
    if (box_now && box_mode_ == 4) put_box_away();
    f.dragged = false;
}

void LocationScreen::put_box_away() {
    // update_held_ui's end, at once: the box hidden, at rest, back to the gift
    // bubble's look.
    Gifts& g = gifts_;
    g.bubble_t = 0;
    g.pop_t = 0;
    scene_.set_hidden(g.bubble, true);
    if (NodeAnim* a = scene_.anim(g.bubble)) {
        a->oy = 0;
        a->sx = a->sy = 1;
    }
    box_look(0, 0);
}

void LocationScreen::travel_to(int girl_id) {
    // A Girl Finder icon pressed: to where she'll be, the
    // phone closed (the PC's travel and phone close).
    const GirlDef* g = girl_by_id(girl_id);
    save::SaveGame::GirlState st;
    if (!g || !store_->game().girl_state(slot_, girl_id, &st)) return;
    const int place = girl_place_at(*g, st.met_status, game_minutes_ + kDaytimeMinutes);
    if (place < 0 || !location_def(place)) return;
    travel_ = Travel{};
    travel_.girl = girl_id;
    travel_.location = place;
    travel_.with_top = true; // the bottom screen to black with the top's
    if (phone_.state != Phone::State::Closed) close_phone();
    platform::log("travel: to %s at %s", g->name.c_str(), location_def(place)->name.c_str());
    // Travel: the menu goes and she says goodbye for the daytime; she
    // leaves once it's read (her line read: the departure). The January 23
    // build's goodbye is only from her menu (its default window): with
    // another up (her talk's answers) she leaves without one.
    const bool menu_up = menu_.t >= 0 && menu_.out_t < 0;
    menu_.out_t = 0;
    const TalkLine* line = store_->january() && !menu_up ? nullptr : reaction_line(talk_.valediction, daytime_);
    if (!line) {
        depart();
        return;
    }
    Talk& t = talk_state_;
    const TalkReaction* r = talk_.reaction(talk_.valediction);
    t.active = true;
    t.standalone = true;
    t.stack.clear();
    t.standalone_passive = !(r && r->skippable);
    travel_.state = Travel::State::Goodbye;
    read_line(*line);
}

void LocationScreen::depart() {
    unload_alt_girl(); // (a scene leaves her hidden; her sheet goes with the place)
    // The departure: leaving a normal place for another, a secret girl due
    // takes the place of the one leaving (the PC's reveal): no
    // travel, the music on.
    travel_.reveal_girl = -1;
    if (mode_ == Mode::Game && location_ && location_->type == 0) clear_notices(-1); // (the PC's travel from a normal place)
    if (mode_ == Mode::Game && location_ && location_->type == 0) {
        const LocationDef* dest = location_def(travel_.location);
        if (dest && dest->type == 0) travel_.reveal_girl = secret_girl_due_now();
    }
    // The departure: her bubble shrinks away, she slides out right (1 s, in
    // cubic), the stats bar drops (from 0.25 s), then the black comes in
    // (1 s, in cubic) as the background shrinks to 0.95; the music fades
    // over 4 s.
    travel_.state = Travel::State::Leaving;
    travel_.t = 0;
    travel_.black_drawn = false;
    settled_ = false;
    Talk& t = talk_state_;
    t.active = false;
    t.standalone = false;
    t.bubble_t = 0;
    t.bubble_in = false;
    update_tap_hint(0, false);
    if (sounds_ && travel_.reveal_girl < 0) sounds_->fade_music(kLeaveMusic);
    {
        const int screen = scene_.find("TransitionScreen");
        const NodeAnim* o = scene_.anim(card_.overlay);
        travel_.black_from = !scene_.hidden(screen) && o && travel_.reveal_girl < 0 ? o->alpha : 0.0f;
    }
    scene_.set_hidden(scene_.find("TransitionScreen"), false);
    auto alpha = [&](int node, float a) {
        if (NodeAnim* n = scene_.anim(node)) n->alpha = a;
    };
    auto group = [&](int node, float a) {
        if (NodeAnim* n = scene_.anim(node)) n->group_alpha = a;
    };
    alpha(card_.overlay, travel_.black_from);
    alpha(card_.mid_bar, 0);
    group(card_.day, 0);
    group(card_.time, 0);
    alpha(card_.location, 0);
    scene_.set_hidden(scene_.find("TransitionScreenTitleBar"), true);
    scene_.set_hidden(scene_.find("TransitionScreenSavedNote"), true);
    platform::log(travel_.black_from > 0 ? "travel: leaving (from the black)" : "travel: leaving");
}

void LocationScreen::fade_bottom(float dt) {
    // The bottom screen toward black or back (0.5 s, as the reveal after
    // Continue): the bottom row, the HunieBee tab and the screen's grey.
    Travel& v = travel_;
    if (v.with_top) {
        // Held, then the top's black (the departure's, in cubic) as it comes.
        const float r = v.state == Travel::State::Leaving && v.reveal_girl < 0
                            ? 1 - (v.black_from + (1 - v.black_from) * progress(v.t, kLeaveGirl, kLeaveBlack, Ease::InCubic)) : 1.0f;
        if (r == v.bottom) return;
        v.bottom = v.bottom_to = r;
    } else {
        if (v.bottom == v.bottom_to) return;
        const float step = (dt < 0.05f ? dt : 0.05f) / v.bottom_seconds; // (0.5 s; the bonus round's end 2.5)
        v.bottom = v.bottom < v.bottom_to ? (v.bottom + step < v.bottom_to ? v.bottom + step : v.bottom_to)
                                          : (v.bottom - step > v.bottom_to ? v.bottom - step : v.bottom_to);
    }
    apply_bottom(v.bottom);
}

void LocationScreen::apply_bottom(float r) {
    Gifts& g = gifts_;
    const gfx::Color c = {static_cast<std::uint8_t>(kBottomGrey.r * r + 0.5f), static_cast<std::uint8_t>(kBottomGrey.g * r + 0.5f),
                          static_cast<std::uint8_t>(kBottomGrey.b * r + 0.5f), 255};
    scene_.override_fill(gfx::Screen::Bottom, r < 1 ? &c : nullptr);
    show_gifts(r > 0 && !in_date()); // (a date's bottom is the grid and its column)
    for (int n : {g.root, g.bee, g.bee_overlay, g.strip}) {
        if (NodeAnim* a = scene_.anim(n)) a->group_alpha = r;
    }
    if (NodeAnim* a = scene_.anim(bottom_background_node_)) a->alpha = r; // the picture with the screen
    if (column_) { // the date's phone slot fades with the screen too
        for (const char* n : {"PhoneSlotBack", "PhoneSlotIcon"}) {
            if (NodeAnim* a = scene_.anim(scene_.find_path(n))) a->alpha = r;
        }
    }
    if (r >= 1) g.reveal = 1; // shown: nothing more for the reveal after Continue
}

void LocationScreen::update_travel(float dt) {
    Travel& v = travel_;
    if (v.state != Travel::State::None) fade_bottom(dt);
    if (v.state == Travel::State::Reveal) {
        // A secret girl's reveal (as the PC's): once the girl
        // leaving is off and the secret girl's art has loaded (between
        // frames), the arrival's slide in from the right (1 s, out
        // cubic) and the stats' rise, then the settle (her intro, or the
        // ending). No black: the place and its music go on (Nectar's own).
        if (reveal_load_pending_) return;
        v.t += dt < 0.05f ? dt : 0.05f;
        const float t = v.t;
        const float slide = progress(t, 0, kSlide, Ease::OutCubic);
        if (NodeAnim* n = scene_.anim(card_.girl)) n->x = card_.girl_x + kGirlFrom * (1 - slide);
        const float rise = progress(t, 0, kStatsRise, Ease::OutCubic);
        if (NodeAnim* n = scene_.anim(card_.stats)) n->oy = stats_up_ ? kStatsFrom * (1 - rise) : kStatsFrom;
        if (t >= kSlide) {
            v.state = Travel::State::None;
            settled_ = true;
            if (!in_date()) {
                menu_.out_t = -1;
                menu_.t = -1; // the menu again (a scene takes it back at once)
            }
            platform::log("secret: %s is here", girl_def_ ? girl_def_->name.c_str() : "?");
            on_settled();
        }
        return;
    }
    if (v.state != Travel::State::Leaving) return;
    v.t += dt < 0.05f ? dt : 0.05f;
    const float t = v.t;
    const bool reveal = v.reveal_girl >= 0; // a secret girl next: she slides out, no black
    if (NodeAnim* n = scene_.anim(card_.girl)) n->x = card_.girl_x + 600.0f * progress(t, 0, kLeaveGirl, Ease::InCubic);
    if (NodeAnim* n = scene_.anim(card_.stats)) n->oy = stats_up_ ? 70.0f * progress(t, kLeaveStatsAt, kLeaveStats, Ease::InCubic) : 70.0f;
    const float from = v.black_from;
    const float black = reveal ? 0.0f : from + (1 - from) * progress(t, kLeaveGirl, kLeaveBlack, Ease::InCubic);
    if (NodeAnim* n = scene_.anim(card_.overlay)) n->alpha = black;

    if (NodeAnim* n = scene_.anim(card_.backgrounds)) n->sx = n->sy = 1 - 0.05f * black;
    if (reveal && t >= kLeaveGirl) {
        start_reveal();
        return;
    }
    if (t >= kLeaveGirl + kLeaveBlack) {
        // Full black shown on both screens for a frame first (the bottom's
        // fade read the last frame's time), then the departure: its save
        // holds the screens on the last frame drawn, which is then black.
        if (!v.black_drawn) {
            v.black_drawn = true;
            if (v.with_top) {
                v.bottom = v.bottom_to = 0;
                apply_bottom(0);
            }
            return;
        }
        on_departure();
    }
}

void LocationScreen::roll_new_daytime() {
    // A new daytime: each girl's appetite 2 toward 6, inebriation 2
    // down (0..12).
    save::SaveGame& game = store_->game();
    for (const GirlDef& g : girls_) {
        save::SaveGame::GirlState st;
        if (!game.girl_state(slot_, g.id, &st)) continue;
        int appetite = st.appetite;
        if (appetite > 6) appetite = appetite - 2 > 6 ? appetite - 2 : 6;
        else if (appetite < 6) appetite = appetite + 2 < 6 ? appetite + 2 : 6;
        const int inebriation = st.inebriation - 2 > 0 ? st.inebriation - 2 : 0;
        game.set_girl_int(slot_, g.id, "appetite", appetite);
        game.set_girl_int(slot_, g.id, "inebriation", inebriation);
    }
    tossed_items_.clear(); // (a new daytime: the tossed items forgotten)
}

void LocationScreen::roll_new_day() {
    // A new day: the Store restocked, each girl's appetite 6,
    // inebriation 0, not dated today.
    save::SaveGame& game = store_->game();
    for (int t = 0; t < Store::kTabs; ++t) roll_store_list(t);
    for (const GirlDef& g : girls_) {
        game.set_girl_int(slot_, g.id, "appetite", 6);
        game.set_girl_int(slot_, g.id, "inebriation", 0);
        // Not dated today, except her when it's the bonus round's place you're
        // leaving (the PC's new day: the morning after's greeting reads it).
        const bool with_her = location_ && location_->type != 0 && location_->bonus_round && girl_def_ && g.id == girl_def_->id;
        if (!with_her) game.set_girl_bool(slot_, g.id, "dayDated", false);
    }
    fill_store();
    platform::log("travel: a new day (the Store restocked)");
}

void LocationScreen::roll_store_list(int tab) {
    // The Store's new lists: gifts up to a value the girls' relationships
    // raise (6 + half their levels past 1, 6..18), all food or drinks, or
    // each girl's first unique gift you haven't got or given (secret girls
    // once met); shuffled, 12 at most, the rest empty (-1, sold out).
    save::SaveGame& game = store_->game();
    static constexpr int kTabType[Store::kTabs] = {2, 3, 0, 1}; // the save's gift, unique, food and drink lists
    std::vector<int> list;
    if (kTabType[tab] != 3) {
        int most = 1 << 30;
        if (kTabType[tab] == 2) {
            int total = 0;
            for (const GirlDef& g : girls_) {
                save::SaveGame::GirlState st;
                if (game.girl_state(slot_, g.id, &st)) total += st.relationship_level - 1 > 0 ? st.relationship_level - 1 : 0;
            }
            most = 6 + total / 2;
            most = most < 6 ? 6 : most > 18 ? 18 : most;
        }
        for (const ItemDef& it : items_) {
            if (it.type == kTabType[tab] && it.value <= most) list.push_back(it.id);
        }
    } else {
        auto have = [&](int id) {
            for (const ItemEntry& e : inventory_) {
                if (e.item == id) return true;
            }
            for (int k = 0; k < Gifts::kSlots; ++k) {
                if (gifts_.item[k] == id) return true;
            }
            for (int d : date_gifts_) {
                if (d == id) return true;
            }
            return false;
        };
        for (const GirlDef& g : girls_) {
            save::SaveGame::GirlState st;
            if (!game.girl_state(slot_, g.id, &st)) continue;
            if (g.secret && st.met_status != kMetStatusMet) continue;
            for (std::size_t k = 0; k < g.unique_gift_list.size(); ++k) {
                const int id = g.unique_gift_list[k];
                bool given = false;
                for (int u : st.unique_gift_positions) given = given || u == static_cast<int>(k);
                if (!have(id) && !given) {
                    list.push_back(id);
                    break;
                }
            }
        }
    }
    // The PC's shuffle (Fisher-Yates from the end).
    for (int n = static_cast<int>(list.size()); n > 1;) {
        --n;
        const int k = random_.range(0, n + 1);
        const int swap = list[static_cast<std::size_t>(k)];
        list[static_cast<std::size_t>(k)] = list[static_cast<std::size_t>(n)];
        list[static_cast<std::size_t>(n)] = swap;
    }
    std::vector<save::SaveGame::StoreEntry> entries(Store::kItems);
    for (int k = 0; k < Store::kItems; ++k) {
        if (k < static_cast<int>(list.size())) entries[static_cast<std::size_t>(k)] = {list[static_cast<std::size_t>(k)], false};
        else entries[static_cast<std::size_t>(k)] = {-1, true};
    }
    game.set_store_list(slot_, kStoreLists[tab], entries);
}

bool LocationScreen::add_message(int id) {
    // A text added: once each, newest first, unread, the time now.
    for (const save::SaveGame::MessageEntry& m : messages_) {
        if (m.id == id) return false;
    }
    save::SaveGame::MessageEntry e;
    e.id = id;
    e.timestamp = game_minutes_;
    e.viewed = false;
    messages_.insert(messages_.begin(), e);
    refresh_message_alert();
    led_state_ = 1; // the flash first, then the pulse (update)
    led_t_ = 0;
    for (const MessageDef& m : message_defs_) {
        if (m.id == id) notify(0, game_text(GameText::NewMessageFrom) + m.sender + "!");
    }
    platform::log("messages: text %d arrives", id);
    return true;
}

bool LocationScreen::has_message(int id) const {
    for (const save::SaveGame::MessageEntry& m : messages_) {
        if (m.id == id) return true;
    }
    return false;
}

void LocationScreen::commit_session() {
    // The PC's save write: this session's state into the loaded save (the
    // PC writes it at the arrival save; the save on the SD card is written
    // by SaveStore::write).
    if (mode_ != Mode::Game || slot_ < 0) return;
    save::SaveGame& game = store_->game();
    game.set_slot_int(slot_, "totalMinutesElapsed", game_minutes_);
    game.set_slot_int(slot_, "money", her_.money);
    game.set_slot_int(slot_, "hunie", her_.hunie);
    game.set_slot_int(slot_, "settingsDifficulty", game_difficulty_);
    game.set_slot_int(slot_, "settingsGender", game_gender_);
    {
        std::vector<save::SaveGame::ItemEntry> list;
        for (const ItemEntry& e : inventory_) list.push_back({e.item, e.present});
        game.set_item_list(slot_, "inventory", list);
    }
    {
        // The gifts' presents kept where the same item still sits.
        const std::vector<save::SaveGame::ItemEntry> before = game.item_list(slot_, "gifts");
        std::vector<save::SaveGame::ItemEntry> list;
        for (int k = 0; k < Gifts::kSlots; ++k) {
            const int present = k < static_cast<int>(before.size()) && before[static_cast<std::size_t>(k)].item == gifts_.item[k]
                                    ? before[static_cast<std::size_t>(k)].present : 0;
            list.push_back({gifts_.item[k], present});
        }
        game.set_item_list(slot_, "gifts", list);
    }
    {
        const std::vector<save::SaveGame::ItemEntry> before = game.item_list(slot_, "dateGifts");
        std::vector<save::SaveGame::ItemEntry> list;
        for (int k = 0; k < Inv::kRow; ++k) {
            const int present = k < static_cast<int>(before.size()) && before[static_cast<std::size_t>(k)].item == date_gifts_[k]
                                    ? before[static_cast<std::size_t>(k)].present : 0;
            list.push_back({date_gifts_[k], present});
        }
        game.set_item_list(slot_, "dateGifts", list);
    }
    for (int t = 0; t < Store::kTabs; ++t) {
        game.set_store_list(slot_, kStoreLists[t], std::vector<save::SaveGame::StoreEntry>(store_lists_[t], store_lists_[t] + Store::kItems));
    }
    for (int t = 0; t < TraitsApp::kTraits; ++t) game.set_trait_level(slot_, t, trait_levels_[t]);
    game.set_slot_int(slot_, "tutorialStep", tutorial_step_);
    game.set_slot_bool(slot_, "tutorialComplete", tutorial_complete_);
    game.set_slot_bool(slot_, "cellphoneUnlocked", phone_unlocked_);
    if (girl_def_ && her_.loaded) {
        game.set_girl_int(slot_, girl_def_->id, "appetite", her_.appetite < 0 ? 0 : her_.appetite > 12 ? 12 : her_.appetite);
        game.set_girl_int(slot_, girl_def_->id, "inebriation", her_.inebriation < 0 ? 0 : her_.inebriation > 12 ? 12 : her_.inebriation);
    }
    if (girl_def_ && talk_state_.loaded) {
        game.set_girl_details(slot_, girl_def_->id, talk_state_.details);
        game.set_girl_list(slot_, girl_def_->id, "recentQuizzes", talk_state_.recent_quizzes);
        game.set_girl_list(slot_, girl_def_->id, "recentQuestions", talk_state_.recent_questions);
    }
    if (!game.set_messages(slot_, messages_)) platform::log("save: the texts couldn't be written (no such slot)");
    // Her profile's style picks (her saved hairstyle and outfit).
    for (const StylePick& p : style_picks_) {
        if (p.hairstyle >= 0) game.set_girl_int(slot_, p.girl, "hairstyle", p.hairstyle);
        if (p.outfit >= 0) game.set_girl_int(slot_, p.girl, "outfit", p.outfit);
    }
    style_picks_.clear();
}

void LocationScreen::on_departure() {
    // The departure (a met girl, in town): a daytime on; the daytime's
    // and (a new calendar day) the day's rolls; photos and Kyu's tips sent;
    // where you are; the PC saves here. Then the travel card.
    Travel& v = travel_;
    if (v.with_top) { // (gone black with the top: from here as ever)
        v.with_top = false;
        v.bottom = v.bottom_to = 0;
    }
    save::SaveGame& game = store_->game();
    // As the PC: the tutorial done once a departure finds its step at 3.
    if (!tutorial_complete_ && tutorial_step_ >= 3) {
        tutorial_complete_ = true;
        platform::log("tutorial: complete");
    }
    commit_session();
    const int from = game_minutes_;
    const int from_girl = girl_def_ ? girl_def_->id : -1;
    const std::string from_name = location_ ? location_->name : std::string();
    const LocationDef* dest = location_def(v.location);
    const bool to_normal = dest && dest->type == 0;
    const bool from_date = location_ && location_->type != 0;
    // To a normal place: a daytime on, from a normal place, the bonus round's
    // or the tutorial's step 2 (not back from a date), once the tutorial's
    // past its first step; you and she written as where you are; the
    // daytime's and the day's rolls; Kyu's tips; the PC's save. To a date:
    // none of it (its bonus round goes to night).
    if (to_normal) {
        // To a girl you haven't met, once the tutorial's done: the clock runs
        // to her intro's daytime (the PC's departure). Else a
        // daytime on by the rule above.
        const GirlDef* to_girl = girl_by_id(v.girl);
        save::SaveGame::GirlState to_state;
        const bool to_unmet = tutorial_complete_ && to_girl && game.girl_state(slot_, to_girl->id, &to_state) &&
                              to_state.met_status != kMetStatusMet;
        const bool progress = (!from_date || (location_ && location_->bonus_round) || (!tutorial_complete_ && tutorial_step_ == 2)) &&
                              (tutorial_complete_ || tutorial_step_ != 0);
        if (to_unmet) {
            for (int k = 0; k < 4 && static_cast<int>(save::daytime(game_minutes_)) != to_girl->intro_daytime; ++k) game_minutes_ += kDaytimeMinutes;
        } else if (progress) {
            game_minutes_ += kDaytimeMinutes;
        }
        platform::log("clock: %s %s -> %s %s (%s; tutorial %s, step %d; %s)", save::date_text(from).c_str(), kDaytimes[static_cast<int>(save::daytime(from))],
                      save::date_text(game_minutes_).c_str(), kDaytimes[static_cast<int>(save::daytime(game_minutes_))],
                      to_unmet ? "to her intro's daytime" : progress ? "a daytime on" : "no change", tutorial_complete_ ? "done" : "running", tutorial_step_,
                      from_date ? "from a date" : "from a normal place");
        game.set_slot_int(slot_, "currentLocation", v.location);
        game.set_slot_int(slot_, "currentGirl", v.girl);
    } else if (dest && dest->bonus_round) {
        // To the bonus round (the departure): the clock runs on to Night.
        while (save::daytime(game_minutes_) != save::Daytime::Night) game_minutes_ += kDaytimeMinutes;
        platform::log("clock: %s %s -> %s %s (to the bonus round: night)", save::date_text(from).c_str(), kDaytimes[static_cast<int>(save::daytime(from))],
                      save::date_text(game_minutes_).c_str(), kDaytimes[static_cast<int>(save::daytime(game_minutes_))]);
    }
    if (to_normal && save::daytime(from) != save::daytime(game_minutes_)) {
        roll_new_daytime();
        // A photo for each girl you've met (not the one you're going to),
        // her latest past her relationship, at its daytime if it has one;
        // its text with it (no alternates).
        load_photo_girls();
        const int now_daytime = static_cast<int>(save::daytime(game_minutes_));
        for (const GirlDef& g : girls_) {
            save::SaveGame::GirlState st;
            if (g.id == v.girl || !game.girl_state(slot_, g.id, &st) || st.met_status != kMetStatusMet) continue;
            const GalleryGirl* pg = nullptr;
            for (const GalleryGirl& x : photo_girls_) {
                if (x.id == g.id) pg = &x;
            }
            if (!pg) continue;
            std::vector<int> earned = game.photos_earned(slot_, g.id);
            for (int k = 2; k >= 0; --k) {
                if (k >= static_cast<int>(pg->photos.size())) continue;
                const GalleryPhoto& ph = pg->photos[static_cast<std::size_t>(k)];
                bool has = false;
                for (int e : earned) has = has || e == k;
                if (has || st.relationship_level - 1 <= k || (ph.send_at_daytime && ph.send_daytime != now_daytime)) continue;
                earned.push_back(k);
                game.set_girl_list(slot_, g.id, "photosEarned", earned);
                platform::log("travel: %s's photo %d earned", g.name.c_str(), k + 1);
                if (!ph.has_alts && ph.message >= 0) add_message(ph.message);
                break;
            }
        }
    }
    if (to_normal && save::calendar_day(from, true) != save::calendar_day(game_minutes_, true)) roll_new_day();
    // Kyu's tips, once the tutorial's done: the first that applies (the
    // date ones back from a date).
    if (to_normal && tutorial_complete_) {
        save::SaveGame::GirlState her;
        const LocationDef* to = dest;
        // (The January 23 build checks the relationship tip without asking
        // whether it was sent: leaving a girl at level 4 or past, no other
        // tip comes.)
        if (from_girl >= 0 && game.girl_state(slot_, from_girl, &her) && her.relationship_level >= 4 &&
            (store_->january() || !has_message(kTipRelationship))) {
            add_message(kTipRelationship);
        } else if (from_date && !has_message(kTipFirstDate)) {
            add_message(kTipFirstDate);
        } else if (from_date && !has_message(kTipSecondDate)) {
            add_message(kTipSecondDate);
        } else if (save::daytime(game_minutes_) == save::Daytime::Night && to && to->drinking && !has_message(kTipNightDrinks)) {
            add_message(kTipNightDrinks);
        } else if (game.slot_bool(slot_, "endingSceneShown") && !has_message(kTipEnding)) {
            add_message(kTipEnding);
        }
    }
    if (date_.state == Date::State::Returning) {
        // The date's over: the bottom row comes back with the arrival. On to
        // the bonus round (a date place), a date again from here, so the row
        // stays down through the arrival (else the HunieBee tab shows
        // over the bonus round, the row having come up with the black).
        const bool to_date = dest && dest->type != 0;
        date_ = Date{};
        if (to_date) {
            date_.state = Date::State::Travelling;
            date_.return_location = -1;
        } else {
            show_date_column(false);
        }
    }
    game.set_slot_int(slot_, "totalMinutesElapsed", game_minutes_);
    game.set_messages(slot_, messages_);
    // The PC's save point, written to the SD card. The first write of a run
    // keeps the save it started from as <the save>.bak. "Game
    // Saved" shows on the card only if it was written. Only on the way to a
    // normal location, as the PC's departure (a date's, the bonus round's
    // too, isn't saved: continuing the opening from the Outdoor Lounge goes
    // back to the bedroom, its wake-up again).
    const bool save_point = to_normal;
    v.saved = save_point && store_->write();
    platform::log("travel: %s", v.saved ? "saved" : save_point ? "not saved (see above)" : "not saved (a date: the PC saves at normal places)");
    // Behind the black: the top bar's day and time (the top bar's clock).
    set_labels(game_minutes_, her_.money, her_.hunie);
    v.state = Travel::State::Card;
    // A date's title bar (the PC's travel card): its date title by her
    // level (the ordinal of the dates before, the plain title from level 5), not
    // the bonus round's place, once the tutorial's done.
    std::string title;
    save::SaveGame::GirlState to_her;
    if (const GirlDef* to_girl = girl_by_id(v.girl); dest && dest->type != 0 && !dest->bonus_round && tutorial_complete_ && to_girl &&
                                                    game.girl_state(slot_, to_girl->id, &to_her)) {
        static const char* const kOrdinals[10] = {"First", "Second", "Third", "Fourth", "Fifth", "Sixth", "Seventh", "Eighth", "Ninth", "Tenth"};
        const int n = to_her.relationship_level - 1;
        title = alpha_mode_ ? game_text(GameText::AlphaModeDate) + std::to_string(game.slot_int(slot_, "alphaModeWins") + 1)
                            : (to_her.relationship_level < 5 ? std::string(kOrdinals[n < 0 ? 0 : n > 9 ? 9 : n]) + " " : std::string()) + game_text(GameText::DateWith) + to_girl->name;
    }
    start_travel_card(from, game_minutes_, from_name, dest ? dest->name : std::string(), v.saved, title);
    // To a date: the puzzle's status rises with the arrival (and drops at
    // the leave) in the stats panel's place (the PC's date state).
    if (dest && dest->type != 0 && puzzle_.status_node() >= 0) card_.stats = puzzle_.status_node();
}

void LocationScreen::start_travel_card(int from, int to, const std::string& from_place, const std::string& to_place, bool saved,
                                       const std::string& title) {
    // The PC's travel card: the bar, the old day, time and
    // place in (1 s); each that changes out (0.25 s) and in again as the new
    // (day and time at 1.5 s, the place at 2.75 s); "Game Saved" from 1 s
    // to 3 s. The new girl and place load once it's all still.
    const float girl_x = card_.girl_x;
    Card& c = card_;
    c = Card{};
    c.active = true;
    c.travel = true;
    c.girl_x = girl_x;
    c.overlay = scene_.find("TransitionScreenOverlay");
    c.mid_bar = scene_.find("TransitionScreenMidBar");
    c.day = scene_.find("TransitionScreenDay");
    c.time = scene_.find("TransitionScreenTime");
    c.location = scene_.find("TransitionScreenLocationLabel");
    c.girl = scene_.find_path("Girl/GirlContainer/GirlPieceContainers");
    c.stats = scene_.find_path("GirlUI/GirlStatsUI");
    c.backgrounds = scene_.find_path("Background/LocationBackgrounds");
    c.day_label = scene_.find("TransitionScreenDayLabel");
    c.time_label = scene_.find("TransitionScreenTimeLabel");
    static const char* const kWeekdayNames[7] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
    auto day_text = [](int minutes) {
        char day[24];
        const int calendar = save::calendar_day(minutes, true);
        const int weekday = save::weekday(minutes, true);
        if (calendar > 0) std::snprintf(day, sizeof day, "%s %02d", kWeekdayNames[weekday % 7], calendar);
        else std::snprintf(day, sizeof day, "%s", kWeekdayNames[weekday % 7]);
        return std::string(day);
    };
    c.to_day = day_text(to);
    c.to_time = kDaytimes[static_cast<int>(save::daytime(to))];
    c.to_place = to_place;
    c.day_changes = save::calendar_day(from, true) != save::calendar_day(to, true);
    c.time_changes = save::daytime(from) != save::daytime(to);
    c.place_changes = from_place != to_place;
    c.full = c.place_changes ? 3.5f : c.day_changes || c.time_changes ? 2.25f : 1.0f;
    scene_.set_text(c.day_label, day_text(from).c_str());
    scene_.set_text(c.time_label, kDaytimes[static_cast<int>(save::daytime(from))]);
    scene_.set_text(c.location, from_place.c_str());
    if (c.day >= 0) c.day_y = scene_.anim(c.day)->y;
    if (c.time >= 0) c.time_y = scene_.anim(c.time)->y;
    if (c.location >= 0) c.location_y = scene_.anim(c.location)->y;
    c.saved_note = scene_.find("TransitionScreenSavedNote");
    scene_.set_hidden(c.saved_note, !saved);
    c.saved = saved;
    if (NodeAnim* n = scene_.anim(c.saved_note)) n->alpha = 0;
    // A date's title bar: its text, unseen and
    // 16 below its place until 1.5 s.
    c.title = scene_.find("TransitionScreenTitleBar");
    c.title_label = scene_.find("TransitionScreenTitleBarLabel");
    c.titled = !title.empty() && c.title >= 0;
    scene_.set_hidden(c.title, !c.titled);
    if (c.titled) {
        scene_.set_text(c.title_label, title.c_str());
        if (NodeAnim* n = scene_.anim(c.title)) {
            c.title_y = n->y;
            n->group_alpha = 0;
        }
    }
    travel_load_pending_ = true;
    update_card(0);
}

void LocationScreen::finish_travel_load() {
    // Behind the card: the new place and girl
    // as Continue loads them.
    travel_load_pending_ = false;
    const std::uint64_t t0 = platform::now_us();
    if (const LocationDef* l = location_def(travel_.location)) location_ = l;
    if (NodeAnim* a = scene_.anim(background_node_)) {
        float shift = location_->background_y_offset * kBackgroundScale;
        shift = shift > kBackgroundShiftMax ? kBackgroundShiftMax : shift < -kBackgroundShiftMax ? -kBackgroundShiftMax : shift;
        a->y = background_base_y_ - shift;
    }
    game_girl_ = travel_.girl;
    hair_pick_ = outfit_pick_ = -1;
    show_daytime(static_cast<int>(save::daytime(game_minutes_)));
    char error[160] = "";
    if (!load_girl(game_girl_, error, sizeof error)) {
        platform::log("travel: %s", error);
        close_request_ = true;
        return;
    }
    arrive_girl();
    load_background();
    card_.ready = true;
    card_.ready_at = card_.t;
    platform::log("travel: %s at %s loaded behind the card in %.0f ms", girl_def_->name.c_str(), location_->name.c_str(),
                  (platform::now_us() - t0) / 1000.0);
}

void LocationScreen::greet() {
    // Settled at the place (a met girl): her greeting for the daytime, the
    // menu with it (a line on its own, as the PC).
    save::SaveGame::GirlState st;
    if (mode_ != Mode::Game || !girl_def_ || !store_->game().girl_state(slot_, girl_def_->id, &st) || st.met_status != kMetStatusMet) return;
    // The morning after the bonus round (the arrival: its place, Morning,
    // dated today): the greeting's 5th set.
    const bool morning_after = location_ && location_->post_bonus_round && daytime_ == 0 && st.day_dated;
    const TalkLine* line = reaction_line(talk_.greeting, morning_after ? 4 : daytime_);
    if (!line) return;
    Talk& t = talk_state_;
    const TalkReaction* r = talk_.reaction(talk_.greeting);
    t.active = true;
    t.standalone = true;
    t.stack.clear();
    t.standalone_passive = !(r && r->skippable);
    read_line(*line);
}

void LocationScreen::load_photo_girls() {
    if (!photo_girls_.empty()) return;
    std::vector<char> text;
    std::uint32_t got = 0;
    char path[96];
    std::snprintf(path, sizeof path, "%s/photos.txt", Scene::content_dir());
    if (!read_text_file(path, &text, &got) || !parse_gallery_photos(text.data(), got, &photo_girls_)) {
        platform::log("photo: can't read %s (convert again)", path);
        return;
    }
    // Photos from outside the game (Audrey's added one; her profile shows it).
    std::snprintf(path, sizeof path, "%s/bonus.txt", Scene::content_dir());
    if (read_text_file(path, &text, &got)) parse_gallery_bonus(text.data(), got, &photo_girls_);
}

void LocationScreen::show_store(bool shown) {
    if (shop_.root < 0) return;
    scene_.set_hidden(shop_.root, !shown);
    if (shown) refresh_store();
}

bool LocationScreen::girl_takes(const ItemDef& it) const {
    // Whether she will take the item, as the PC.
    if (!girl_def_) return false;
    const GirlDef& d = *girl_def_;
    if (it.type == 2) return it.subtype == d.loves_gift || it.subtype == d.likes_gift1 || it.subtype == d.likes_gift2;
    if (it.type == 3) return it.subtype == d.unique_gift;
    if (it.type == 0) return it.subtype == d.loves_food || it.subtype == d.likes_food;
    return false;
}

bool LocationScreen::girls_full() const {
    for (int k = 0; k < Gifts::kSlots; ++k) {
        if (gifts_.item[k] == 0) return false;
    }
    return true;
}

bool LocationScreen::inventory_full() const {
    for (const ItemEntry& e : inventory_) {
        if (e.item == 0 && e.present == 0) return false;
    }
    return true;
}

bool LocationScreen::store_buyable(int k) {
    const save::SaveGame::StoreEntry& e = store_lists_[shop_.tab][k];
    const ItemDef* def = item_def(e.item);
    return def && !e.sold_out && (!girls_full() || !inventory_full()) && her_.loaded &&
           (def->cost <= her_.money || (settings_->cheats & kCheatUnlimitedMunie));
}

void LocationScreen::refresh_store() {
    Store& st = shop_;
    scene_.set_sprite(st.header, kStoreHeaders[st.tab]);
    for (int k = 0; k < Store::kItems; ++k) {
        const save::SaveGame::StoreEntry& e = store_lists_[st.tab][k];
        const ItemDef* def = item_def(e.item);
        // The PC's store entry: an empty entry isn't shown.
        scene_.set_hidden(st.item[k], def == nullptr);
        if (!def) continue;
        scene_.set_sprite(st.icon[k], def->icon.c_str());
        if (NodeAnim* a = scene_.anim(st.soldout[k])) a->alpha = e.sold_out ? kSoldStamp : 0.0f;
        if (NodeAnim* a = scene_.anim(st.icon[k])) a->alpha = e.sold_out ? kSoldIcon : k == st.from ? kGhostAlpha : 1.0f;
        if (NodeAnim* a = scene_.anim(st.slot_bg[k])) a->alpha = e.sold_out ? kSoldSlot : 1.0f;
        // Her star (she takes it) or heart (her loved gift type), after the tutorial.
        const bool star = !e.sold_out && look_.tutorial_complete && girl_takes(*def);
        scene_.set_hidden(st.star[k], !star);
        if (star) {
            const bool heart = def->type == 2 && girl_def_ && def->subtype == girl_def_->loves_gift;
            scene_.set_sprite(st.star[k], heart ? "cell_app_shop_heart" : "cell_app_shop_star");
        }
    }
}

void LocationScreen::update_store(float dt, const input::State& in) {
    if (date_app_locked()) return; // (every slot and arrow disabled: the PC's Inventory rule)
    Store& st = shop_;
    // Left / right at the page's edge (the focus frame lets them through),
    // and ZL / ZR (no pages here: the bottom arrows): the tab
    // before or after, as its arrows.
    if (st.from < 0 && st.returning < 0 && (in.pressed & (input::kLeft | input::kRight | input::kZL | input::kZR))) {
        const int k = (in.pressed & (input::kLeft | input::kZL)) ? 0 : 1;
        if (sounds_) sounds_->play_sound(scene_.node_sound(st.arrow[k], formats::NodeSoundKind::ButtonClick));
        st.tab = (st.tab + (k == 0 ? Store::kTabs - 1 : 1)) % Store::kTabs;
        refresh_store();
    }
    Gifts& g = gifts_;
    const bool touching = in.touch.down;
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    auto arrow_at = [&](float x, float y) {
        for (int k = 0; k < 2; ++k) {
            float ax = 0, ay = 0;
            scene_.screen_position(st.arrow[k], &ax, &ay);
            if ((x - ax) * (x - ax) + (y - ay) * (y - ay) <= kArrowTouch * kArrowTouch) return k;
        }
        return -1;
    };
    auto item_at = [&](float x, float y) {
        for (int k = 0; k < Store::kItems; ++k) {
            if (scene_.hidden(st.item[k])) continue;
            float sx = 0, sy = 0;
            scene_.screen_position(st.slot[k], &sx, &sy);
            if (x >= sx - kStoreSlotHalf && x < sx + kStoreSlotHalf && y >= sy - kStoreSlotHalf && y < sy + kStoreSlotHalf) return k;
        }
        return -1;
    };
    if (touching && !was_touching_ && st.from < 0 && st.returning < 0) {
        int k;
        if ((k = arrow_at(tx, ty)) >= 0) {
            st.down_arrow = k;
        } else if ((k = item_at(tx, ty)) >= 0 && !store_lists_[st.tab][k].sold_out) {
            // Picked up to look at, or to buy (dragged to the buy box).
            const ItemDef* def = item_def(store_lists_[st.tab][k].item);
            if (def) {
                st.from = k;
                st.x = tx;
                st.y = ty;
                scene_.set_sprite(g.held, def->icon.c_str());
                scene_.set_hidden(g.held, false);
                if (NodeAnim* a = scene_.anim(g.held)) a->alpha = 1;
                fill_item_bubble(*def);
                // The item tooltip for a store item: its value, then the price
                // (in green; the PC's line to click and buy), or why it
                // can't be bought, a line more (the unique gifts' instead of a value).
                const char* line;
                std::string price;
                if (girls_full() && inventory_full()) line = game_text(GameText::InventoryFull);
                else if (!her_.loaded || (def->cost > her_.money && !(settings_->cheats & kCheatUnlimitedMunie))) line = game_text(GameText::CantAffordItem);
                else {
                    price = "Price: " + currency(def->cost);
                    line = price.c_str();
                }
                const bool ok = line == price.c_str();
                std::string text;
                if (def->type != 3 && !info_value_text_.empty()) text = info_value_text_ + "\n";
                text += std::string(ok ? kPriceColor : kStopColor) + line;
                scene_.set_hidden(item_bubble_.value_label(), false);
                scene_.set_text(item_bubble_.value_label(), text.c_str());
                refresh_store();
                if (sounds_) sounds_->play_ui("InventoryCellApp.itemPickUpSound");
            }
        }
    } else if (!touching && was_touching_ && st.down_arrow >= 0) {
        const int k = st.down_arrow;
        st.down_arrow = -1;
        if (arrow_at(static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_)) == k) {
            // An arrow pressed: the tab before or after, around the ends.
            if (sounds_) sounds_->play_sound(scene_.node_sound(st.arrow[k], formats::NodeSoundKind::ButtonClick));
            st.tab = (st.tab + (k == 0 ? Store::kTabs - 1 : 1)) % Store::kTabs;
            refresh_store();
        }
    }
    if (st.from >= 0) {
        if (touching) {
            st.x = tx;
            st.y = ty;
        } else {
            const int k = st.from;
            save::SaveGame::StoreEntry& e = store_lists_[st.tab][k];
            const ItemDef* def = item_def(e.item);
            if (def && box_down(2) && over_toss(st.x, st.y) && store_buyable(k)) {
                // A store item pressed: into the gifts, or the inventory when
                // they're full; sold out; the munie paid.
                bool placed = false;
                if (!girls_full()) {
                    for (int s = 0; s < Gifts::kSlots && !placed; ++s) {
                        if (gifts_.item[s] == 0) gifts_.item[s] = def->id, placed = true;
                    }
                } else {
                    for (ItemEntry& slot : inventory_) {
                        if (!placed && slot.item == 0 && slot.present == 0) slot.item = def->id, placed = true;
                    }
                }
                e.sold_out = true;
                if (!(settings_->cheats & kCheatUnlimitedMunie)) set_money(her_.money - def->cost); // (Unlimited Munie: nothing spent)
                st.from = -1;
                scene_.set_hidden(g.held, true);
                if (sounds_) sounds_->play_ui("StoreCellApp.purchaseItemSound");
                platform::log("store: bought %s for %d (munie %d)", def->name.c_str(), def->cost, her_.money);
                refresh_store();
                refresh_bottom_row();
            } else {
                st.returning = k;
                st.from = -1;
                st.from_x = st.x;
                st.from_y = st.y;
                st.back_t = 0;
            }
        }
    }
    if (st.from >= 0) {
        scene_.set_place(g.held, st.x, st.y, kInvHeldScale);
    } else if (st.returning >= 0) {
        st.back_t += dt;
        const float e = progress(st.back_t, 0, kGiftBack, Ease::OutCubic);
        float sx = 0, sy = 0;
        scene_.screen_position(st.slot[st.returning], &sx, &sy);
        scene_.set_place(g.held, st.from_x + (sx - st.from_x) * e, st.from_y + (sy - st.from_y) * e, kInvHeldScale);
        if (st.back_t >= kGiftBack) {
            st.returning = -1;
            scene_.set_hidden(g.held, true);
            refresh_store();
        }
    }
    const bool held = st.from >= 0;
    int price = 0;
    if (held) {
        if (const ItemDef* def = item_def(store_lists_[st.tab][st.from].item)) price = def->cost;
    }
    update_held_ui(dt, held, st.x, st.y, held ? st.slot[st.from] : -1, kStoreSlotHalf, held && store_buyable(st.from) ? 2 : 0, price);
}

int LocationScreen::dot_touch(const input::State& in, const int* on, const int* off, int count, bool free, bool* taken) {
    const float x = static_cast<float>(in.touch.x), y = static_cast<float>(in.touch.y);
    int to = -1;
    if (in.touch.down && !was_touching_) {
        to = free ? page_dot_at(scene_, on, off, count, x, y, false) : -1;
        dot_scrub_ = to >= 0;
    } else if (in.touch.down && dot_scrub_) {
        to = page_dot_at(scene_, on, off, count, x, y, true);
    }
    *taken = dot_scrub_;
    if (!in.touch.down) dot_scrub_ = false;
    return to;
}

// ---- The Traits app (as the PC's) ------------------------------------------------

const LocationScreen::ItemDef* LocationScreen::trait_item(int trait) const {
    // The PC's trait items at clamp(level, 0, 5): the trait's accessory
    // items, one a level (their accessory type is the trait, their
    // function value the level they give).
    const int level = trait_levels_[trait];
    const int value = (level < TraitsApp::kMaxLevel - 1 ? level : TraitsApp::kMaxLevel - 1) + 1;
    for (const ItemDef& it : items_) {
        if (it.type == 5 && it.subtype == trait && it.value == value) return &it;
    }
    return nullptr;
}

bool LocationScreen::trait_upgradable(int trait) const {
    // A trait pressed: below level 6, and the hunie for it.
    const int cost = TraitsApp::price(trait_levels_[trait]);
    return slot_ >= 0 && cost >= 0 && (cost <= her_.hunie || (settings_->cheats & kCheatUnlimitedHunie));
}

void LocationScreen::show_traits(bool shown) {
    if (!traits_.bound()) return;
    traits_.set_hidden(!shown);
    if (shown) {
        traits_swipe_.cancel();
        traits_.set_offset(0);
        traits_.set_page(traits_.page());
        refresh_traits();
    }
}

void LocationScreen::refresh_traits() {
    const char* icons[TraitsApp::kTraits];
    for (int t = 0; t < TraitsApp::kTraits; ++t) {
        const ItemDef* def = trait_item(t);
        icons[t] = def ? def->icon.c_str() : "";
    }
    traits_.refresh(trait_levels_, icons, (settings_->cheats & kCheatUnlimitedHunie) ? 99999 : her_.hunie);
    for (int t = 0; t < TraitsApp::kTraits; ++t) {
        const bool ghost = t == trait_hold_.from && !trait_hold_.locked;
        if (NodeAnim* a = scene_.anim(traits_.icon(t))) a->alpha = ghost ? kGhostAlpha : 1.0f;
    }
}

void LocationScreen::spend_hunie(int amount) {
    // The player's hunie: the label counts to it (0.05 s a unit, 2.5 s at most).
    her_.hunie = her_.hunie - amount < 0 ? 0 : her_.hunie - amount > 99999 ? 99999 : her_.hunie - amount;
    her_.from = her_.shown;
    her_.count_t = 0;
    const float units = static_cast<float>(amount < 0 ? -amount : amount);
    her_.count_seconds = units * 0.05f < 2.5f ? units * 0.05f : 2.5f;
}

void LocationScreen::update_traits(float dt, const input::State& in_raw) {
    // ZL / ZR: a page back or on.
    if (!traits_swipe_.swiping() && !date_app_locked() && (in_raw.pressed & (input::kZL | input::kZR))) {
        const int page = traits_.page() + ((in_raw.pressed & input::kZL) ? -1 : 1);
        if (page >= 0 && page < TraitsApp::kPages) {
            if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
            traits_.set_page(page);
        }
    }
    if (date_app_locked()) return;
    TraitHold& h = trait_hold_;
    // The dots first: a press on them nothing else took (not an item, not
    // while one's held), then the finger along the row.
    input::State in = in_raw;
    {
        bool taken = false;
        const bool free = h.from < 0 && h.returning < 0 && traits_.item_at(static_cast<float>(in.touch.x), static_cast<float>(in.touch.y)) < 0;
        const int to = dot_touch(in_raw, traits_.dots_on(), traits_.dots_off(), TraitsApp::kPages, free, &taken);
        if (taken) in.touch.down = false;
        if (to >= 0 && to != traits_.page()) {
            if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
            traits_swipe_.cancel();
            traits_swipe_.slide_from(to > traits_.page() ? TraitsApp::kPageWidth : -TraitsApp::kPageWidth);
            traits_.set_page(to);
            traits_.set_offset(traits_swipe_.offset());
        }
    }
    Gifts& g = gifts_;
    const bool touching = in.touch.down;
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    auto flip = [&]() {
        if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
    };
    // A swipe from anywhere but an item: the pages follow the finger (held
    // back past the ends); let go, a page turns or they slide back.
    if (touching && was_touching_ && traits_swipe_.tracking()) {
        if (traits_swipe_.move(tx, ty, dt)) {
            float off = traits_swipe_.offset();
            const int page = traits_.page();
            if ((page == 0 && off > 0) || (page == TraitsApp::kPages - 1 && off < 0)) off *= 0.3f;
            traits_.set_offset(off);
        }
    } else if (!touching && was_touching_ && traits_swipe_.swiping()) {
        const float off = traits_swipe_.offset();
        int dir = traits_swipe_.end(TraitsApp::kPageWidth);
        const int page = traits_.page();
        if (dir != 0 && (page + dir < 0 || page + dir >= TraitsApp::kPages)) {
            dir = 0;
            traits_swipe_.slide_from(off * 0.3f);
        }
        if (dir) {
            flip();
            traits_.set_page(page + dir);
            platform::log("traits: swiped to page %d", page + dir + 1);
        }
        traits_.set_offset(traits_swipe_.offset());
    } else if (!touching && traits_swipe_.tracking()) {
        traits_swipe_.cancel();
    }
    if (traits_swipe_.settling()) {
        traits_swipe_.settle(dt);
        traits_.set_offset(traits_swipe_.offset());
    }
    // Left / right (at the page's edge, the focus frame lets them through):
    // the other page, sliding in from that side. (L / R switch the tabs.)
    if (h.from < 0 && h.returning < 0 && !traits_swipe_.swiping() && (in.pressed & (input::kLeft | input::kRight))) {
        const int dir = (in.pressed & input::kLeft) ? -1 : 1;
        const int to = traits_.page() + dir;
        if (to >= 0 && to < TraitsApp::kPages) {
            flip();
            traits_swipe_.slide_from(dir > 0 ? TraitsApp::kPageWidth : -TraitsApp::kPageWidth);
            traits_.set_page(to);
            traits_.set_offset(traits_swipe_.offset());
        }
    }
    // A press on an item: picked up, its tooltip (the item tooltip for a
    // traits item: the next upgrade, then whether it can be bought).
    if (touching && !was_touching_ && h.from < 0 && h.returning < 0 && !traits_swipe_.settling()) {
        const int t = traits_.item_at(tx, ty);
        const ItemDef* def = t >= 0 ? trait_item(t) : nullptr;
        if (def) {
            h.from = t;
            h.x = tx;
            h.y = ty;
            h.locked = trait_levels_[t] >= TraitsApp::kMaxLevel;
            if (!h.locked) {
                scene_.set_sprite(g.held, def->icon.c_str());
                scene_.set_hidden(g.held, false);
                if (NodeAnim* a = scene_.anim(g.held)) a->alpha = 1;
            }
            fill_item_bubble(*def);
            const int value = item_bubble_.value_label();
            if (trait_levels_[t] < TraitsApp::kMaxLevel) {
                // The PC's line to click and upgrade, as the drag that buys
                // it.
                const bool afford = trait_upgradable(t);
                scene_.set_hidden(value, false);
                scene_.set_text(value, afford ? "Drag it off to upgrade." : game_text(GameText::CantAffordUpgrade));
                scene_.set_color_override(value, hex_color(afford ? 0x3E89AF : 0xBC3939));
            }
            refresh_traits();
            if (sounds_ && !h.locked) sounds_->play_ui("InventoryCellApp.itemPickUpSound");
        } else {
            traits_swipe_.begin(tx, ty);
        }
    }
    if (h.from >= 0) {
        if (touching) {
            h.x = tx;
            h.y = ty;
        } else if (h.locked) {
            // Let go of a maxed one: its tooltip goes, nothing moved.
            h.from = -1;
            h.locked = false;
        } else {
            const int t = h.from;
            if (box_down(3) && over_toss(h.x, h.y) && trait_upgradable(t)) {
                // A trait pressed: the level up, the hunie paid.
                const int cost = TraitsApp::price(trait_levels_[t]);
                ++trait_levels_[t];
                if (!(settings_->cheats & kCheatUnlimitedHunie)) spend_hunie(cost); // (Unlimited Hunie: nothing spent)
                h.from = -1;
                scene_.set_hidden(g.held, true);
                if (sounds_) sounds_->play_ui("TraitsCellApp.upgradeTraitSound");
                platform::log("traits: trait %d to level %d for %d hunie (%d left)", t, trait_levels_[t], cost, her_.hunie);
                refresh_traits();
            } else {
                h.returning = t;
                h.from = -1;
                h.from_x = h.x;
                h.from_y = h.y;
                h.back_t = 0;
            }
        }
    }
    if (h.from >= 0 && !h.locked) {
        scene_.set_place(g.held, h.x, h.y, kInvHeldScale);
    } else if (h.returning >= 0) {
        h.back_t += dt;
        const float e = progress(h.back_t, 0, kGiftBack, Ease::OutCubic);
        float sx = 0, sy = 0;
        scene_.screen_position(traits_.slot(h.returning), &sx, &sy);
        scene_.set_place(g.held, h.from_x + (sx - h.from_x) * e, h.from_y + (sy - h.from_y) * e, kInvHeldScale);
        if (h.back_t >= kGiftBack) {
            h.returning = -1;
            scene_.set_hidden(g.held, true);
            refresh_traits();
        }
    }
    const bool held = h.from >= 0;
    const int price = held ? TraitsApp::price(trait_levels_[h.from]) : 0;
    update_held_ui(dt, held, h.x, h.y, held ? traits_.slot(h.from) : -1, TraitsApp::kSlotHalf,
                   held && trait_upgradable(h.from) ? 3 : 0, price);
}

// ---- The Inventory app (as the PC's) --------------------------------------


void LocationScreen::setup_inventory() {
    Inv& v = inv_;
    const int keep_tab = v.tab;
    v = Inv{};
    v.tab = keep_tab;
    v.root = scene_.find_path("CellPhone/CellAppWindow/UICellApps/InventoryCellApp");
    for (int i = 0; i < Inv::kSlots; ++i) {
        char path[128];
        std::snprintf(path, sizeof path, "CellPhone/CellAppWindow/UICellApps/InventoryCellApp/InventorySlotsContainer/InventorySlot%d", i);
        v.slot[i] = scene_.find_path(path);
        v.icon[i] = v.slot[i] >= 0 ? scene_.find_child(v.slot[i], "InventorySlotItemIcon") : -1;
    }
    v.header = scene_.find_path("CellPhone/CellAppWindow/UICellApps/InventoryCellApp/InventoryEquipmentHeader");
    v.tab_arrow[0] = scene_.find_path("CellPhone/CellAppWindow/UICellApps/InventoryCellApp/InventoryArrowLeft");
    v.tab_arrow[1] = scene_.find_path("CellPhone/CellAppWindow/UICellApps/InventoryCellApp/InventoryArrowRight");
    v.page_arrow[0] = scene_.find("PageArrowL");
    v.page_arrow[1] = scene_.find("PageArrowR");
    for (int k = 0; k < Inv::kPages; ++k) {
        char name[16];
        std::snprintf(name, sizeof name, "PageDotOn%d", k);
        v.dot_on[k] = scene_.find(name);
        std::snprintf(name, sizeof name, "PageDotOff%d", k);
        v.dot_off[k] = scene_.find(name);
    }
    v.toss_icon[0] = scene_.find("TossIconL");
    v.toss_icon[1] = scene_.find("TossIconR");
    for (int n : v.toss_icon) scene_.set_hidden(n, true);
    buy_icon_[0] = scene_.find("BuyIconL");
    buy_icon_[1] = scene_.find("BuyIconR");
    for (int n : buy_icon_) scene_.set_hidden(n, true);
    box_mode_ = 0;
    if (NodeAnim* a = scene_.anim(gifts_.label)) v.label_y = a->y;
    if (v.root < 0) platform::log("inventory: not in this scene (convert again)");
    scene_.set_hidden(v.root, true);
}

void LocationScreen::fill_inventory() {
    // The save's inventory and date gifts (the gifts are the bottom row's, fill_gifts).
    const std::vector<save::SaveGame::ItemEntry> inv = store_->game().item_list(slot_, "inventory");
    for (int i = 0; i < Inv::kSlots; ++i) {
        inventory_[i] = ItemEntry{};
        if (i < static_cast<int>(inv.size())) {
            inventory_[i].item = inv[static_cast<std::size_t>(i)].item;
            inventory_[i].present = inv[static_cast<std::size_t>(i)].present;
        }
    }
    const std::vector<save::SaveGame::ItemEntry> dates = store_->game().item_list(slot_, "dateGifts");
    for (int k = 0; k < Inv::kRow; ++k) date_gifts_[k] = k < static_cast<int>(dates.size()) ? dates[static_cast<std::size_t>(k)].item : 0;
    int count = 0;
    for (const ItemEntry& e : inventory_) count += e.item || e.present ? 1 : 0;
    platform::log("inventory: %d of 30 filled", count);
}

int& LocationScreen::slot_item(int code) {
    if (code < Inv::kSlots) return inventory_[code].item;
    return inv_.tab == 0 ? gifts_.item[code - Inv::kSlots] : date_gifts_[code - Inv::kSlots];
}

int LocationScreen::slot_shown_item(int code) {
    if (code < Inv::kSlots && inventory_[code].present) return inventory_[code].present;
    return slot_item(code);
}

int LocationScreen::slot_node(int code) const {
    return code < Inv::kSlots ? inv_.slot[code] : gifts_.slot[code - Inv::kSlots];
}

int LocationScreen::slot_icon(int code) const {
    return code < Inv::kSlots ? inv_.icon[code] : gifts_.icon[code - Inv::kSlots];
}

bool LocationScreen::slot_accepts(int target, int from) {
    // What an inventory slot takes: never onto a present; into the bottom row
    // what its tab takes; into the inventory anything, but from the bottom
    // row only over an item its tab takes (the two swap).
    const ItemDef* to = item_def(slot_shown_item(target));
    const ItemDef* it = item_def(slot_shown_item(from));
    if (!it) return false;
    if (to && to->type == 7) return false; // a present
    if (target < Inv::kSlots) {
        if (from >= Inv::kSlots && to) return tab_takes(inv_.tab, to->type, store_->january());
        return true;
    }
    return tab_takes(inv_.tab, it->type, store_->january());
}

void LocationScreen::show_inventory(bool shown) {
    if (inv_.root < 0) return;
    scene_.set_hidden(inv_.root, !shown);
    if (shown) {
        show_page(inv_.page);
        refresh_inventory();
    }
    refresh_bottom_row();
}

void LocationScreen::show_page(int page) {
    Inv& v = inv_;
    v.page = (page + Inv::kPages) % Inv::kPages;
    for (int k = 0; k < Inv::kPages; ++k) {
        scene_.set_hidden(v.dot_on[k], k != v.page);
        scene_.set_hidden(v.dot_off[k], k == v.page);
    }
    place_pages(v.swipe.offset());
}

void LocationScreen::place_pages(float offset) {
    // The page shown `offset` px across; while it's moved, the other page
    // beside it on the side it comes from (the window clips both).
    Inv& v = inv_;
    for (int i = 0; i < Inv::kSlots; ++i) {
        const int page = i / Inv::kPerPage;
        const bool shown = page == v.page;
        const bool beside = !shown && offset != 0;
        scene_.set_hidden(v.slot[i], !shown && !beside);
        if (NodeAnim* a = scene_.anim(v.slot[i])) a->ox = shown ? offset : beside ? offset + (offset < 0 ? kPageWidth : -kPageWidth) : 0;
    }
}

void LocationScreen::turn_page(int dir) {
    // L / R: a page on, the new one sliding in from that side.
    if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
    inv_.swipe.slide_from(dir > 0 ? kPageWidth : -kPageWidth);
    show_page(inv_.page + dir);
    refresh_inventory();
}

void LocationScreen::refresh_inventory() {
    Inv& v = inv_;
    scene_.set_sprite(v.header, v.tab == 0 ? "cell_app_inventory_header_gifts" : "cell_app_inventory_header_dategifts");
    for (int i = 0; i < Inv::kSlots; ++i) {
        const ItemDef* def = item_def(slot_shown_item(i));
        if (def) scene_.set_sprite(v.icon[i], def->icon.c_str());
        scene_.set_hidden(v.icon[i], def == nullptr);
    }
    // While an item is held: its icon at 25%, the slots that can't take it at half.
    const int count = Inv::kSlots + Inv::kRow;
    for (int code = 0; code < count; ++code) {
        if (NodeAnim* a = scene_.anim(slot_icon(code))) a->alpha = code == v.from ? kGhostAlpha : 1.0f;
        const bool dim = v.from >= 0 && code != v.from && !slot_accepts(code, v.from);
        if (NodeAnim* a = scene_.anim(slot_node(code))) a->group_alpha = dim ? kRefuseAlpha : 1.0f;
    }
}

void LocationScreen::refresh_bottom_row() {
    // The PC's bottom row shows the gifts; in the Inventory it's its
    // equipment slots, the gifts or (its header switched) the date gifts.
    const bool inventory = inv_.root >= 0 && phone_app_ == kInventoryApp &&
                           (phone_.state == Phone::State::Opening || phone_.state == Phone::State::Open);
    for (int k = 0; k < Gifts::kSlots; ++k) {
        int id = in_date() ? column_gifts_[k] : inventory && inv_.tab == 1 ? date_gifts_[k] : gifts_.item[k];
        // A date gift given with a lasting effect: its ghost while that lasts (Nectar's own).
        const bool ghost = in_date() && id == 0 && ghost_[k] != 0;
        if (ghost) id = ghost_[k];
        const ItemDef* def = item_def(id);
        if (def) scene_.set_sprite(gifts_.icon[k], def->icon.c_str());
        scene_.set_hidden(gifts_.icon[k], def == nullptr);
        if (!inventory) {
            if (NodeAnim* a = scene_.anim(gifts_.icon[k])) a->alpha = ghost ? kEffectGhost : 1;
            if (NodeAnim* a = scene_.anim(gifts_.slot[k])) a->group_alpha = 1;
        } else if (ghost) {
            if (NodeAnim* a = scene_.anim(gifts_.icon[k])) a->alpha = kEffectGhost;
        }
    }
}

int LocationScreen::inventory_slot_at(float x, float y) const {
    for (int i = inv_.page * Inv::kPerPage; i < (inv_.page + 1) * Inv::kPerPage; ++i) {
        float sx = 0, sy = 0;
        scene_.screen_position(inv_.slot[i], &sx, &sy);
        if (x >= sx - kInvSlotHalf && x < sx + kInvSlotHalf && y >= sy - kInvSlotHalf && y < sy + kInvSlotHalf) return i;
    }
    for (int k = 0; k < Inv::kRow; ++k) {
        float sx = 0, sy = 0;
        scene_.screen_position(gifts_.slot[k], &sx, &sy);
        if (x >= sx - kSlotHalf && x < sx + kSlotHalf && y >= sy - kSlotHalf && y < sy + kSlotHalf) return Inv::kSlots + k;
    }
    return -1;
}

void LocationScreen::drop_effect(float x, float y) {
    // The PC Inventory's drop effect emitter and sprites.
    particles_.emit(gfx::Screen::Bottom, "QuickGlimerBurst", "QuickGlimer", x, y, 0, 0, kGridPx, 1);
}

void LocationScreen::box_look(int mode, int price) {
    Inv& v = inv_;
    Gifts& g = gifts_;
    box_mode_ = mode;
    for (int n : v.toss_icon) scene_.set_hidden(n, mode != 1);
    for (int n : buy_icon_) scene_.set_hidden(n, mode != 2);
    for (int n : upgrade_icon_) scene_.set_hidden(n, mode != 3);
    if (mode == 1) {
        scene_.set_text(g.label, game_text(GameText::TossItem));
    } else if (mode == 2) {
        scene_.set_text(g.label, ("Buy for " + currency(price)).c_str());
    } else if (mode == 3) {
        scene_.set_text(g.label, ("Upgrade for " + currency(price)).c_str());
    } else if (mode == 4) {
        scene_.set_text(g.label, "Travel"); // the Girl Finder's drop
    } else if (girl_def_) {
        scene_.set_text(g.label, (game_text(GameText::GiveTo) + girl_def_->name).c_str());
    }
    if (mode) {
        scene_.set_color_override(g.label, gfx::Color{255, 255, 255, 255});
        scene_.set_color_override(g.body, kTossColor);
    } else {
        scene_.clear_color_override(g.label);
        scene_.clear_color_override(g.body);
    }
    if (NodeAnim* a = scene_.anim(g.label)) a->y = v.label_y + (mode ? kTossLabelDown : 0.0f);
}

bool LocationScreen::box_down(int mode) const {
    return box_mode_ == mode && gifts_.bubble_t >= kBubbleSlide * 0.5f;
}

void LocationScreen::update_held_ui(float dt, bool holding, float x, float y, int src, float half, int mode, int price) {
    Gifts& g = gifts_;
    float sx = 0, sy = 0;
    bool over_src = false;
    if (holding && src >= 0) {
        scene_.screen_position(src, &sx, &sy);
        over_src = x >= sx - half && x < sx + half && y >= sy - half && y < sy + half;
    }
    // The tooltip while over its own slot, pointing at it from whichever side
    // it fits on whole (core/item_bubble.h), its tail following the finger,
    // its tip kTailGap from the slot's art (`half` its half-size).
    const float aim = ItemBubble::hug(half);
    run_item_bubble(dt, over_src, sx - aim, sy - aim, sx + aim, sy + aim, x, y);
    // The drop box (toss, buy, upgrade or travel): down as soon as the
    // item's held (the tooltip places itself around it), a pop with the
    // finger over it; up, and back to the gift bubble, once it's let go or
    // back home.
    const bool down = holding && mode != 0;
    if (down && box_mode_ != mode) {
        box_look(mode, price);
        scene_.set_hidden(g.bubble, false);
    }
    if (box_mode_ != 0) {
        g.bubble_t = down ? (g.bubble_t + dt < kBubbleSlide ? g.bubble_t + dt : kBubbleSlide)
                          : (g.bubble_t - dt > 0 ? g.bubble_t - dt : 0);
        const bool over = down && over_toss(x, y);
        g.pop_t = over ? (g.pop_t + dt < kBubblePop ? g.pop_t + dt : kBubblePop) : (g.pop_t - dt > 0 ? g.pop_t - dt : 0);
        if (NodeAnim* a = scene_.anim(g.bubble)) {
            a->oy = -kBubbleRise * (1 - ease(Ease::OutCubic, g.bubble_t, kBubbleSlide)) - kTossLift;
            a->sx = a->sy = 1 + kBubblePopScale * ease(Ease::OutSine, g.pop_t, kBubblePop);
        }
        if (!down && g.bubble_t <= 0) {
            scene_.set_hidden(g.bubble, true);
            if (NodeAnim* a = scene_.anim(g.bubble)) a->oy = 0;
            box_look(0, 0);
        }
    }
}

bool LocationScreen::over_toss(float x, float y) const {
    return x >= 160.0f - kBubbleHalfWidth && x <= 160.0f + kBubbleHalfWidth && y <= kTossBottom;
}

void LocationScreen::update_inventory(float dt, const input::State& in_raw) {
    // ZL / ZR: a page back or on (the D-pad at a
    // page's edge too; the Old 3DS has no ZL / ZR).
    if (!inventory_busy() && !date_app_locked() && (in_raw.pressed & (input::kZL | input::kZR))) turn_page((in_raw.pressed & input::kZL) ? -1 : 1);
    if (date_app_locked()) return;
    Inv& v = inv_;
    Gifts& g = gifts_;
    // The dots first: a press on them nothing else took (not a slot, not
    // while an item's held), then the finger along the row.
    input::State in = in_raw;
    {
        bool taken = false;
        const bool free = v.from < 0 && v.returning < 0 &&
                          inventory_slot_at(static_cast<float>(in.touch.x), static_cast<float>(in.touch.y)) < 0;
        const int to = dot_touch(in_raw, v.dot_on, v.dot_off, Inv::kPages, free, &taken);
        if (taken) in.touch.down = false;
        if (to >= 0 && to != v.page) {
            if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
            v.swipe.cancel();
            v.swipe.slide_from(to > v.page ? kPageWidth : -kPageWidth);
            show_page(to);
            refresh_inventory();
        }
    }
    const bool touching = in.touch.down;
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    auto near = [](float x, float y, float cx, float cy) {
        return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= kArrowTouch * kArrowTouch;
    };
    auto tab_arrow_at = [&](float x, float y) {
        for (int k = 0; k < 2; ++k) {
            float ax = 0, ay = 0;
            scene_.screen_position(v.tab_arrow[k], &ax, &ay);
            if (near(x, y, ax, ay)) return k;
        }
        return -1;
    };
    auto flip = [&]() {
        if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
    };
    // A swipe: from empty space (or a present, which a swipe doesn't open),
    // the pages follow the finger; let go, a page turns or it slides back.
    if (touching && was_touching_ && v.swipe.tracking()) {
        if (v.swipe.move(tx, ty, dt)) {
            if (v.down_kind == 3) v.down_kind = 0;
            place_pages(v.swipe.offset());
        }
    } else if (!touching && was_touching_ && v.swipe.swiping()) {
        const int dir = v.swipe.end(kPageWidth);
        if (dir) {
            flip();
            show_page(v.page + dir);
            refresh_inventory();
            platform::log("inventory: swiped to page %d", v.page + 1);
        }
        place_pages(v.swipe.offset());
    } else if (!touching && v.swipe.tracking()) {
        v.swipe.cancel();
    }
    if (v.swipe.settling()) {
        v.swipe.settle(dt);
        place_pages(v.swipe.offset());
    }
    if (touching && !was_touching_ && v.from < 0 && v.returning < 0) {
        v.down_kind = 0;
        v.down_index = -1;
        int k;
        if ((k = tab_arrow_at(tx, ty)) >= 0) {
            v.down_kind = 2, v.down_index = k;
        } else if ((k = inventory_slot_at(tx, ty)) >= 0 && item_def(slot_shown_item(k)) && item_def(slot_shown_item(k))->type != 7) {
            const ItemDef* def = item_def(slot_shown_item(k));
            if (def) {
                // A slot pressed: picked up.
                v.from = k;
                v.x = tx;
                v.y = ty;
                v.hover_t = 0;
                v.hover_side = -1;
                scene_.set_sprite(g.held, def->icon.c_str());
                scene_.set_hidden(g.held, false);
                if (NodeAnim* a = scene_.anim(g.held)) a->alpha = 1;
                fill_item_bubble(*def);
                v.info_shown = false;
                v.info_t = 1;
                // Not misc or panties (as the PC; the January 23 build's
                // panties can be tossed): the toss box.
                v.toss = def->type != 8 && (def->type != 6 || store_->january());
                refresh_inventory();
                if (sounds_) sounds_->play_ui("InventoryCellApp.itemPickUpSound");
                platform::log("inventory: picked up slot %d (item %d)", k, def->id);
            }
        } else {
            // A present opens on its release (unless it becomes a swipe);
            // anywhere else on the page, a swipe may begin.
            if (k >= 0 && k < Inv::kSlots && item_def(slot_shown_item(k))) v.down_kind = 3, v.down_index = k;
            if (k < 0 || k < Inv::kSlots) v.swipe.begin(tx, ty);
        }
    } else if (!touching && was_touching_ && v.down_kind) {
        const float lx = static_cast<float>(last_touch_x_), ly = static_cast<float>(last_touch_y_);
        const int kind = v.down_kind, k = v.down_index;
        v.down_kind = 0;
        if (kind == 2 && tab_arrow_at(lx, ly) == k) {
            // An arrow pressed: the other tab (two, so either way).
            if (sounds_) sounds_->play_sound(scene_.node_sound(v.tab_arrow[k], formats::NodeSoundKind::ButtonClick));
            v.tab = 1 - v.tab;
            refresh_inventory();
            refresh_bottom_row();
        } else if (kind == 3 && inventory_slot_at(lx, ly) == k) {
            // A present pressed: unwrapped.
            inventory_[k].present = 0;
            refresh_inventory();
            float sx = 0, sy = 0;
            scene_.screen_position(v.slot[k], &sx, &sy);
            drop_effect(sx, sy);
            if (sounds_) sounds_->play_ui("InventoryCellApp.openPresentSound");
            platform::log("inventory: opened the present in slot %d (item %d)", k, inventory_[k].item);
        }
    }
    if (v.from >= 0) {
        if (touching) {
            v.x = tx;
            v.y = ty;
            // Held at an edge of the grid: the page turns every 0.5 s (the
            // faint arrow there filling in meanwhile).
            const bool rows = ty > kPageArrowY - 70 && ty < kPageArrowY + 70;
            const int side = !rows ? -1 : tx < kEdgeZone ? 0 : tx > 320 - kEdgeZone ? 1 : -1;
            if (side != v.hover_side) {
                v.hover_side = side;
                v.hover_t = 0;
            } else if (side >= 0) {
                v.hover_t += dt;
                if (v.hover_t >= kPageHover) {
                    v.hover_t = 0;
                    flip();
                    show_page(v.page + (side == 0 ? -1 : 1));
                    refresh_inventory();
                }
            }
        } else {
            // Let go: onto a slot that takes it, the two swap; else back.
            const int from = v.from;
            const int target = inventory_slot_at(v.x, v.y);
            if (v.toss && box_down(1) && over_toss(v.x, v.y)) {
                // Onto the toss zone: gone (logged as tossed), its sound
                // and the drop effect where it was let go.
                platform::log("inventory: tossed slot %d (item %d)", from, slot_shown_item(from));
                tossed_items_.push_back(slot_shown_item(from)); // logged as tossed (Momo's bag of fish)
                slot_item(from) = 0;
                if (from < Inv::kSlots) inventory_[from].present = 0;
                v.from = -1;
                scene_.set_hidden(g.held, true);
                drop_effect(v.x, v.y);
                if (sounds_) sounds_->play_ui("InventoryCellApp.itemTossSound");
                refresh_inventory();
                refresh_bottom_row();
            } else if (target >= 0 && target != from && slot_accepts(target, from)) {
                int& a = slot_item(target);
                int& b = slot_item(from);
                std::swap(a, b);
                if (target < Inv::kSlots && from < Inv::kSlots) std::swap(inventory_[target].present, inventory_[from].present);
                v.from = -1;
                scene_.set_hidden(g.held, true);
                if (sounds_) sounds_->play_ui("InventoryCellApp.itemPutDownSound");
                platform::log("inventory: slot %d <-> %d", from, target);
                refresh_inventory();
                refresh_bottom_row();
            } else {
                // Back to its slot (0.2 s, out cubic), on its page.
                if (from < Inv::kSlots && from / Inv::kPerPage != v.page) {
                    show_page(from / Inv::kPerPage);
                    refresh_inventory();
                }
                v.returning = from;
                v.from = -1;
                v.from_x = v.x;
                v.from_y = v.y;
                v.back_t = 0;
            }
        }
    }
    // The page arrows: hidden but for the hint at the edge an item is held at.
    for (int k = 0; k < 2; ++k) {
        const bool hint = v.from >= 0 && v.hover_side == k;
        scene_.set_hidden(v.page_arrow[k], !hint);
        if (NodeAnim* a = scene_.anim(v.page_arrow[k]); a && hint) {
            a->alpha = kEdgeHintFrom + (kEdgeHintTo - kEdgeHintFrom) * (v.hover_t / kPageHover);
        }
    }
    // Left / right (at the page's edge, the focus frame lets them through): a
    // page on (not while an item flies back). (L / R switch the tabs.)
    if (v.returning < 0 && !v.swipe.swiping() && (in.pressed & (input::kLeft | input::kRight))) turn_page((in.pressed & input::kLeft) ? -1 : 1);
    // The held item: under the finger, or flying back.
    if (v.from >= 0) {
        scene_.set_place(g.held, v.x, v.y, kInvHeldScale);
    } else if (v.returning >= 0) {
        v.back_t += dt;
        const float e = progress(v.back_t, 0, kGiftBack, Ease::OutCubic);
        float sx = 0, sy = 0;
        scene_.screen_position(slot_node(v.returning), &sx, &sy);
        scene_.set_place(g.held, v.from_x + (sx - v.from_x) * e, v.from_y + (sy - v.from_y) * e, kInvHeldScale);
        if (v.back_t >= kGiftBack) {
            v.returning = -1;
            scene_.set_hidden(g.held, true);
            refresh_inventory();
            refresh_bottom_row();
        }
    }
    // Its tooltip and the toss box.
    const bool held = v.from >= 0;
    update_held_ui(dt, held, v.x, v.y, held ? slot_node(v.from) : -1, held && v.from < Inv::kSlots ? kInvSlotHalf : kSlotHalf,
                   held && v.toss ? 1 : 0, 0);
}

void LocationScreen::update_settings_app(float dt, const input::State& in_raw) {
    Phone& p = phone_;
    // The dots first: a press on them nothing else took (not a button), then
    // the finger along the row, frame by frame.
    input::State in = in_raw;
    {
        const float px = static_cast<float>(in.touch.x), py = static_cast<float>(in.touch.y);
        int to = -1;
        if (in.touch.down && !was_touching_) {
            const int b = scene_.hit_test(gfx::Screen::Bottom, px, py);
            to = settings_app_.button_active(b) ? -1 : settings_app_.dot_at(px, py, false);
            dot_scrub_ = to >= 0;
            if (to >= 0) platform::log("settings: dot pressed at %d,%d: frame %d", static_cast<int>(in.touch.x), static_cast<int>(in.touch.y), to);
        } else if (in.touch.down && dot_scrub_) {
            to = settings_app_.dot_at(px, py, true);
        }
        if (dot_scrub_) in.touch.down = false;
        if (!in_raw.touch.down) dot_scrub_ = false;
        if (to >= 0 && to != settings_app_.frame()) {
            if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
            settings_swipe_.cancel();
            platform::log("settings: dots: frame %d -> %d%s", settings_app_.frame(), to, dot_scrub_ && was_touching_ ? " (dragged)" : "");
            settings_app_.jump(to);
        }
    }
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    auto flip = [&]() {
        // The gallery's arrows' page flip, as on the title.
        if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound");
    };
    // A swipe across the frame: the next or previous one; it cancels a
    // button press it began on. Swipes and dots in place of the PC's
    // arrows (Nectar's own).
    settings_app_.update_slide(dt);
    if (in.touch.down && was_touching_ && settings_swipe_.tracking() && settings_swipe_.move(tx, ty, dt)) {
        if (p.settings_pressed >= 0) {
            looks_.apply(p.settings_pressed, looks_.disabled(p.settings_pressed) ? ButtonState::Disabled : ButtonState::Normal);
            p.settings_pressed = -1;
        }
        settings_app_.drag(settings_swipe_.offset());
    }
    if (!in.touch.down && was_touching_ && settings_swipe_.swiping()) {
        const int dir = settings_swipe_.end(300);
        settings_swipe_.cancel();
        if (dir) flip();
        settings_app_.release(dir); // on out and the next in, or back
        return;
    }
    if (!in.touch.down) settings_swipe_.cancel();
    if (in.touch.down && !was_touching_) {
        settings_swipe_.begin(tx, ty);
        const int b = scene_.hit_test(gfx::Screen::Bottom, tx, ty);
        if (settings_app_.button_active(b)) {
            p.settings_pressed = b;
            looks_.apply(b, ButtonState::Down);
        }
    } else if (!in.touch.down && was_touching_ && p.settings_pressed >= 0) {
        const int b = p.settings_pressed;
        p.settings_pressed = -1;
        looks_.apply(b, looks_.disabled(b) ? ButtonState::Disabled : ButtonState::Normal);
        // Counts when released over the same button (the PC's click).
        const float lx = static_cast<float>(last_touch_x_), ly = static_cast<float>(last_touch_y_);
        if (scene_.hit_test(gfx::Screen::Bottom, lx, ly) == b && settings_app_.button_active(b)) {
            if (sounds_) sounds_->play_sound(scene_.node_sound(b, formats::NodeSoundKind::ButtonClick));
            particles_.click(b, true, lx, ly);
            settings_action(settings_app_.press(b));
            if (sounds_) sounds_->refresh(); // the PC's audio refresh: the volumes, the voice mode
        }
    }
    if ((in.pressed & (input::kLeft | input::kRight | input::kZL | input::kZR)) && !settings_app_.sliding()) {
        flip();
        settings_app_.release((in.pressed & (input::kLeft | input::kZL)) ? -1 : 1); // (ZL / ZR; L / R switch the tabs)
    }
}

void LocationScreen::settings_action(SettingsApp::Action action) {
    switch (action) {
        case SettingsApp::Action::ScreenMode:
            // Saved already; the app sets the mode, the top's art follows.
            screen_mode_request_ = true;
            break;
        case SettingsApp::Action::ModArt:
            girl_art_reload_ = true;
            girl_look_again_ = true; // (not Screen View's reload: her extras stay)
            break;
        case SettingsApp::Action::GirlLook:
            // At once: her size, and her look again (the Nude Cheats).
            apply_girl_scale();
            if (girl_def_) show_look();
            break;
        case SettingsApp::Action::Style3D:
            // At once: each girl as one picture again, or her pieces.
            set_girl_depth(0, girl_depth_def_[0]);
            set_girl_depth(1, girl_depth_def_[1]);
            break;
        case SettingsApp::Action::GiftColumn:
            // At once on a date (the phone is open over it: the column comes
            // back on that side as it closes).
            apply_gift_column();
            break;
        case SettingsApp::Action::AddMunie: {
            // Munie Cheats' Add 1,000 / 10,000: the session's munie, to the PC's cap.
            const int add = settings_app_.added_amount();
            set_money(her_.money + add);
            platform::log("cheat: munie +%d (%d)", add, her_.money);
            break;
        }
        case SettingsApp::Action::AddHunie: {
            // Hunie Cheats' Add 1,000 / 10,000: the label counting up (the player's hunie).
            const int add = settings_app_.added_amount();
            const int to = her_.hunie + add > 99999 ? 99999 : her_.hunie + add;
            spend_hunie(her_.hunie - to);
            platform::log("cheat: hunie +%d (%d)", add, her_.hunie);
            break;
        }
        default: break;
    }
}

void LocationScreen::apply_girl_scale() {
    if (!girl_place_known_) return;
    const int node = scene_.find_path("Girl/GirlContainer");
    float x = girl_place_[0], y = girl_place_[1], s = girl_place_[2];
    if (settings_->girl_full_hair) x = 1.08f * 40 - 23.12f, y = -8.584f, s = 1.08f;
    scene_.set_place(node, x, y, s);
    // The alt girl (two-girl scenes): the same size, mirrored (her art in the
    // stage's left 600 units), with the margin at the left that hers has at
    // the right.
    constexpr float kTopUnit = 0.266667f; // layout `view top`: px a unit at scale 1
    const float right_margin = 400 - (x + 1200 * kTopUnit * s);
    scene_.set_place(scene_.find_path("AltGirl/GirlContainer"), right_margin, y, s);
}

void LocationScreen::reload_girl_art() {
    if (!girl_def_) return;
    // Her collection's sheet as load_girl loads it: the mod's art when it's
    // found with the game's own and Mods is on.
    const bool mod_art = settings_->mod == ModChoice::On && content_mod().state == ContentMod::State::Both;
    Scene::set_mod(mod_art ? content_mod().id : "");
    char error[160] = "";
    if (!scene_.load_chosen(scene_.find("GirlBodyArt"), girl_def_->collection.c_str(), error, sizeof error)) {
        platform::log("location: %s", error);
    }
    if (duo_.def && !scene_.load_chosen(duo_.body, duo_.def->collection.c_str(), error, sizeof error)) {
        platform::log("duo: %s", error); // the alt girl's too (a two-girl scene under way)
    }
    Scene::set_mod("");
    set_girl_depth(0, girl_def_); // (her sheet's sprites again)
    set_girl_depth(1, duo_.def);
    platform::log("location: her art again (%s)", mod_art ? content_mod().id : "the game's");
}

void LocationScreen::show_app(int app) {
    Phone& p = phone_;
    // Settings: shown with its frame; leaving it saves what changed.
    if (p.settings_root >= 0) {
        if (phone_app_ == kSettingsApp && app != kSettingsApp) settings_app_.close();
        scene_.set_hidden(p.settings_root, app != kSettingsApp);
        settings_app_.set_note_allowed(app == kSettingsApp);
        if (app == kSettingsApp && phone_app_ != kSettingsApp) settings_app_.open();
        if (app == kSettingsApp && phone_app_ == kSettingsApp) settings_app_.open(); // reopened
    }
    p.settings_pressed = -1;
    // Another app leaves her profile (the Girls app's list when it's back).
    if (app != kGirlsApp) profile_ = false;
    phone_app_ = app;
    // An app opened clears its kind of notices, queued and showing (the PC's
    // Girls list and profile: the profile ones; Inventory; Messages).
    if (app == kGirlsApp) clear_notices(2);
    else if (app == kInventoryApp) clear_notices(1);
    else if (app == kMessagesApp) clear_notices(0);
    // The apps that write the shared note box (CellAppError: the Girls grid
    // and Messages hide it as they go, the finder writes its own notes)
    // first, the finder and the date's NotOnDate note last
    // (the Girls grid's hide, run after them, would take every note
    // away: the finder's, the hand-over's NoGirlsYet, the date's).
    show_girls(app == kGirlsApp && !profile_);
    show_profile(app == kGirlsApp && profile_);
    show_messages(app == kMessagesApp);
    show_inventory(app == kInventoryApp);
    show_store(app == kStoreApp);
    show_traits(app == kTraitsApp);
    show_finder(app == kGirlFinderApp);
    if (app != kGirlFinderApp) show_date_app_error(date_app_locked());
    // Their side trims (layouts/location.txt *TrimL / *TrimR; the profile
    // keeps the Girls fill, not the list's trims).
    for (const char* n : {"FinderFill", "FinderTrimL", "FinderTrimR"}) scene_.set_hidden(scene_.find(n), app != kGirlFinderApp);
    scene_.set_hidden(scene_.find("GirlsFill"), app != kGirlsApp);
    for (const char* n : {"GirlsTrimL", "GirlsTrimR"}) scene_.set_hidden(scene_.find(n), app != kGirlsApp || profile_);
    const PhoneApp& a = kPhoneApps[app];
    scene_.set_text(p.label, a.name);
    // The header in the app's colour: its bars, arrows and
    // symbols the PC's art made grey, the title's font too; its symbols with
    // the app's nudge (the PC's header sprite offset). On her profile only the
    // left arrow: back to the Girls list.
    auto toward_white = [&](float w) {
        gfx::Color c{255, 255, 255, 255};
        std::uint8_t* t[3] = {&c.r, &c.g, &c.b};
        for (int k = 0; k < 3; ++k) *t[k] = static_cast<std::uint8_t>(std::lround(a.color[k] + (255 - a.color[k]) * w));
        return c;
    };
    for (int n : {p.bar, p.bar_top}) scene_.set_color_override(n, toward_white(kBarWhite));
    for (int n : p.arrow) scene_.set_color_override(n, toward_white(kArrowWhite));
    for (int n : {p.label, p.title_top}) scene_.set_color_override(n, toward_white(0));
    for (int k = 0; k < kPhoneAppCount; ++k) scene_.set_hidden(p.app_icons[k], k != app);
    for (int n : {p.app_icons[app], p.icon_top}) {
        scene_.set_color_override(n, toward_white(kArrowWhite));
        if (NodeAnim* m = scene_.anim(n)) m->x = static_cast<float>(a.icons_offset);
    }
    scene_.set_hidden(p.arrow[1], app == kGirlsApp && profile_);
    scene_.set_sprite(p.scroller, a.tile);
    gfx::Color tint{255, 255, 255, 255};
    std::uint8_t* t[3] = {&tint.r, &tint.g, &tint.b};
    for (int k = 0; k < 3; ++k) {
        const int v = (a.color[k] * 255 + kAppColorBase[k] / 2) / kAppColorBase[k];
        *t[k] = static_cast<std::uint8_t>(v > 255 ? 255 : v);
    }
    scene_.set_color_override(p.color, tint);
    if (p.state == Phone::State::Open) hot_pending_ = true;
    platform::log("phone: app %s", a.name);
}

bool LocationScreen::date_app_locked() const {
    return in_date() && (phone_app_ == kInventoryApp || phone_app_ == kStoreApp || phone_app_ == kTraitsApp);
}

void LocationScreen::show_date_app_error(bool shown) {
    // The PC's app error (NotOnDate, over the app): the box over the
    // app's window, its overlay and background at half, raised to the middle
    // of the phone's screen as the 3DS shows it (the finder's kErrorRaise).
    const int error = scene_.find_path("CellPhone/CellAppWindow/CellAppError");
    if (error < 0) return;
    const int label = scene_.find_child(error, "CellAppErrorLabel");
    const int overlay = scene_.find_child(error, "CellAppErrorOverlay");
    const int background = scene_.find_child(error, "CellAppErrorBackground");
    constexpr float kRaise = (584 - 291) * 0.5f;
    if (!shown) {
        scene_.set_hidden(error, true);
        return;
    }
    // The label and box raised from their laid-out places, as the finder
    // and Messages raise them (an offset on top of the finder's
    // raise would put them above the window, clipped: the veil with no words).
    scene_.set_hidden(error, false);
    scene_.set_text(label, game_text(GameText::NotOnDate));
    if (NodeAnim* a = scene_.anim(overlay)) a->alpha = 0.5f;
    if (NodeAnim* a = scene_.anim(background)) a->alpha = 0.5f, a->y = error_background_y_ - kRaise, a->oy = 0;
    if (NodeAnim* a = scene_.anim(label)) a->alpha = 1, a->y = error_label_y_ - kRaise, a->oy = 0;
}

void LocationScreen::place_row(float row, float drop) {
    Phone& p = phone_;
    // On a date: the tab and the slots ride the row's rise and
    // fall with the phone (date_drop_), the slots' panel offset taken back;
    // while the slots are the column's they aren't the row's at all
    // (place_date_slots has them; here they'd be 48 px down).
    const float date = date_row_ ? date_drop_ : 0;
    for (int n : {p.tab, p.tab_overlay}) {
        if (NodeAnim* a = scene_.anim(n)) a->oy = kRowTab * row + date;
    }
    if (column_ && !date_row_) return;
    const NodeAnim* panel = column_ ? scene_.anim(scene_.find_path("GirlUI/GirlStatsUI")) : nullptr;
    for (int n : p.slots) {
        if (NodeAnim* a = scene_.anim(n)) a->oy = kSlotsDrop * drop + date + (panel ? -panel->oy : 0);
    }
}

void LocationScreen::setup_phone() {
    Phone& p = phone_;
    p = Phone{};
    p.root = scene_.find_path("CellPhone");
    p.top_strip = scene_.find("PhoneTopStrip");
    p.case_strip = scene_.find("PhoneCase");
    p.dim = scene_.find("PhoneDim");
    p.scroller = scene_.find_path("CellPhone/CellAppWindow/CellAppScroller");
    p.background = scene_.find_path("CellPhone/CellAppWindow/CellAppBackground");
    p.tab = scene_.find_path("TopUI/HuniebeeButton");
    p.tab_overlay = scene_.find_path("TopUI/HuniebeeButtonOverlay");
    p.label = scene_.find_path("CellPhone/CellPhoneCore/CellPhoneHeader/CellPhoneHeaderLabel");
    p.icons = scene_.find_path("CellPhone/CellPhoneCore/CellPhoneHeader/CellPhoneHeaderIcons");
    p.color = scene_.find("PhoneAppColor");
    p.arrow[0] = scene_.find("PhoneArrowL");
    p.arrow[1] = scene_.find("PhoneArrowR");
    p.bar = scene_.find("PhoneBar");
    p.bar_top = scene_.find("PhoneBarTop");
    p.title_top = scene_.find("HdrTitleTop");
    p.icon_top = scene_.find("HdrIconTop");
    p.header = scene_.find_path("CellPhone/CellPhoneCore/CellPhoneHeader");
    p.sides[0] = scene_.find("PhoneHdrSideL");
    p.sides[1] = scene_.find("PhoneHdrSideR");
    for (int k = 0; k < kPhoneAppCount; ++k) p.app_icons[k] = scene_.find(kPhoneApps[k].icon_node);
    for (int i = 0; i < 6; ++i) {
        char path[64];
        std::snprintf(path, sizeof path, "GirlUI/GirlStatsUI/GirlUIItems/GirlUIItem%d", i);
        p.slots[i] = scene_.find_path(path);
    }
    // The Settings app (the title's carousel, the PC's in-game frames too).
    p.settings_root = scene_.find_path("CellPhone/CellAppWindow/UICellApps/SettingsCellApp");
    p.settings_note = scene_.find("PhoneSettingsReloadNote");
    {
        char error[160] = "";
        if (p.settings_root < 0 ||
            !settings_app_.bind(&scene_, &looks_, settings_, store_, SettingsApp::Where::Game, scene_.find("PhoneSettingsArrowLeft"),
                                scene_.find("PhoneSettingsArrowRight"), p.settings_note, error, sizeof error)) {
            platform::log("phone: %s", p.settings_root < 0 ? "no Settings app (convert again)" : error);
            p.settings_root = -1;
        } else {
            settings_app_.set_game_choices(mode_ == Mode::Game ? &game_difficulty_ : nullptr,
                                           mode_ == Mode::Game ? &game_gender_ : nullptr, mode_ == Mode::Game ? &alpha_mode_ : nullptr);
            settings_app_.stop_slide();
            // Swipes and dots turn the frames: the arrows stay hidden.
            scene_.set_hidden(scene_.find("PhoneSettingsArrowLeft"), true);
            scene_.set_hidden(scene_.find("PhoneSettingsArrowRight"), true);
            scene_.set_hidden(p.settings_root, true);
            settings_app_.set_note_allowed(false);
        }
    }
    if (const NodeAnim* a = scene_.anim(p.scroller)) {
        p.scroller_x = a->x;
        p.scroller_y = a->y;
    }
    for (int n : {p.root, p.top_strip, p.case_strip, p.dim, p.sides[0], p.sides[1]}) scene_.set_hidden(n, true);
    if (NodeAnim* a = scene_.anim(p.dim)) a->alpha = 0;
    if (p.root < 0 || p.tab < 0) platform::log("phone: not in this scene (convert again)");
}

void LocationScreen::place_phone(float d) {
    Phone& p = phone_;
    const bool shown = d < kPhoneTravel;
    for (int n : {p.root, p.top_strip, p.case_strip}) scene_.set_hidden(n, !shown);
    if (!shown) for (int n : p.sides) scene_.set_hidden(n, true);
    profile_app_.set_rise(d, shown);
    if (!shown) return;
    // By its offset, so what the layout places inside it (pos=: the
    // Settings frames) comes along.
    if (NodeAnim* a = scene_.anim(p.root)) a->oy = d;
    if (date_row_) {
        // The bottom row with it (its 45 px below the screen as the phone's
        // 240): the strip (refresh_phone_lock places it), the tab, the slots
        // (their panel's offset taken back).
        date_drop_ = kStripDrop * d / kPhoneTravel; // (place_row puts the tab and slots by it)
        if (NodeAnim* a = scene_.anim(gifts_.bee_overlay)) a->oy = date_drop_;
    }
    if (NodeAnim* a = scene_.anim(p.settings_note)) a->oy = d;
    scene_.set_pos(p.case_strip, kCaseX, kCaseY + kRowCase * ease(Ease::InOutCubic, p.row, 1) + d);
    // Its top crosses onto the top screen as it rises past the bottom one's top
    // (her profile: higher, the phone grown upward with her picture).
    scene_.set_pos(p.top_strip, kStripX, kStripOpenY + d);
    scene_.set_hidden(p.top_strip, profile_app_.shown());
    // A photo of hers on the top screen: her profile's top is out of its way
    // (ProfileApp::hide_top), the title's copy with it.
    const bool photo = !photo_view_.loaded.empty();
    // Her profile: the title up on the top screen above her
    // picture (its copy there rides the phone, the rims are the stage's),
    // the bar below with the arrow back.
    const bool up = profile_app_.shown() && !photo;
    scene_.set_hidden(p.header, profile_app_.shown());
    scene_.set_hidden(p.bar_top, !up);
    for (int k = 0; k < 2; ++k) {
        scene_.set_pos(p.sides[k], kHeaderSideX[k], kHeaderSideY + d);
        scene_.set_hidden(p.sides[k], !up);
    }
}

void LocationScreen::open_phone() {
    Phone& p = phone_;
    p.state = Phone::State::Opening;
    p.t = 0;
    // The PC's pause (the phone opened): her line waits with the phone
    // open, its voice too (update_talk runs only with it closed); on again as
    // it's gone (the phone closed: unpaused), as the PC's.
    if (sounds_) sounds_->pause_voice(true);
    // The app it was on (the PC's first: Girl Finder).
    show_app(phone_app_ < 0 ? 0 : phone_app_);
    // The tab becomes the close button.
    scene_.set_sprite(p.tab, "ui_topbar_huniebee_back_button_up");
    scene_.set_hidden(p.dim, false);
    if (sounds_) {
        sounds_->play_ui("UICellPhone.openSound");
        sounds_->music_level(0.25f);
    }
    platform::log("phone: open");
}

void LocationScreen::close_phone() {
    Phone& p = phone_;
    p.state = Phone::State::Closing;
    p.t = 0;
    if (script_.waiting_phone) {
        // A wait for the phone to close (the phone closed): the scene goes on.
        script_.waiting_phone = false;
        talk_step();
    }
    if (phone_app_ == kSettingsApp && p.settings_root >= 0) settings_app_.close();
    close_photo();
    if (phone_app_ == kGirlsApp && profile_) {
        // Her profile's item bubble, up or fading: gone at once.
        run_item_bubble(0, false, 0, 0, 0, 0, 0, 0);
        item_bubble_.set_hidden(true);
        profile_bubble_slot_ = -1;
    }
    p.settings_pressed = -1;
    refresh_bottom_row(); // the gifts again
    if (mode_ == Mode::Game && girl_def_) refresh_menu(); // (its counts as the phone left them, as the PC's)
    scene_.set_sprite_id(p.tab, -1);
    if (sounds_) {
        sounds_->play_ui("UICellPhone.closeSound");
        sounds_->music_level(1.0f);
    }
    platform::log("phone: closed");
}

void LocationScreen::update_phone(float dt, const input::State& in) {
    Phone& p = phone_;
    if (p.root < 0 || p.tab < 0) return;
    update_message_alert(dt);
    // A scripted scene's wait (a wait step, the phone handed over), then on.
    if (script_.wait >= 0) {
        script_.wait -= dt;
        if (script_.wait < 0) talk_step();
    }
    if (strip_rise_ >= 0) {
        // The strip up first (the first unlock), then the tab's fade.
        strip_rise_ = strip_rise_ + dt / kStripRise;
        if (strip_rise_ >= 1) {
            strip_rise_ = -1;
            tab_fade_ = 0;
        }
    } else if (tab_fade_ >= 0) {
        tab_fade_ = tab_fade_ + dt / 0.5f;
        if (tab_fade_ >= 1) tab_fade_ = -1;
    }
    refresh_phone_lock();
    // The tab: pressed and let go over it opens or closes the phone (when
    // nothing is held and the arrival is over), her talks and scenes too:
    // the PC's HunieBee button asks only that the game may pause and the
    // phone isn't locked (a gift held), and opening it pauses her.
    // (Locked while the Inventory holds an item: the PC's phone lock.)
    // Not before Kyu hands it over and the game may pause (the opening).
    const bool can = settled_ && phone_unlocked_ && pauseable_ &&
                     gifts_.holding < 0 && gifts_.returning < 0 && !inventory_busy() &&
                     (p.state == Phone::State::Closed || p.state == Phone::State::Open);
    const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
    // The unread text's letter on the tab (HuniebeeMessageIcon), 3 px round
    // it: pressed and let go there, the phone opens on Messages (Nectar's
    // own); anywhere else on the tab, as ever.
    auto on_letter = [&](float x, float y) {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        return alert_.active && alert_.icon >= 0 && !scene_.hidden(alert_.icon) && scene_.node_rect(alert_.icon, &x0, &y0, &x1, &y1) &&
               x >= x0 - 3 && x < x1 + 3 && y >= y0 - 3 && y < y1 + 3;
    };
    if (in.touch.down && !was_touching_ && can && scene_.hit_test(gfx::Screen::Bottom, tx, ty) == p.tab) {
        p.tab_pressed = true;
        p.tab_on_letter = p.state == Phone::State::Closed && on_letter(tx, ty);
        if (p.state == Phone::State::Open) scene_.set_sprite(p.tab, "ui_topbar_huniebee_back_button_over");
        else looks_.apply(p.tab, ButtonState::Over);
    } else if (!in.touch.down && was_touching_ && p.tab_pressed) {
        p.tab_pressed = false;
        const bool over = scene_.hit_test(gfx::Screen::Bottom, static_cast<float>(last_touch_x_),
                                          static_cast<float>(last_touch_y_)) == p.tab;
        // The tab opens and closes the phone as ever, a text waiting or not
        // (Nectar's own; the PC's tab went to Messages itself).
        if (p.state == Phone::State::Open) {
            scene_.set_sprite(p.tab, "ui_topbar_huniebee_back_button_up");
            if (over) close_phone();
        } else {
            looks_.apply(p.tab, ButtonState::Normal);
            if (over && can) {
                if (p.tab_on_letter && on_letter(static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_))) {
                    phone_app_ = kMessagesApp;
                    platform::log("phone: the letter on the tab: Messages");
                }
                open_phone();
            }
        }
        p.tab_on_letter = false;
    }
    // X opens and closes the phone as the tab does, wherever the tab is up
    // (button navigation; a date's phone has its slot).
    if ((in.pressed & input::kX) && can && !p.tab_pressed && !scene_.hidden(p.tab)) {
        if (p.state == Phone::State::Open) close_phone();
        else open_phone();
    }
    // B closes it too.
    if (p.state == Phone::State::Open && !inventory_busy() && (in.pressed & input::kB)) {
        // B: the photo first; her profile back to the Girls list (the PC's
        // back button); then the phone.
        if (photo_view_.message >= 0 || photo_view_.profile >= 0) close_photo();
        else if (phone_app_ == kGirlsApp && profile_) {
            profile_ = false;
            show_app(kGirlsApp);
        } else close_phone();
    }
    // (No message icon in the phone: the light and the tab's bubble show it.)
    // The header's arrows: pressed and let go over the same one, the app
    // before or after (around the end), at once as the PC changes apps.
    auto arrow_at = [&](int x, int y) {
        for (int k = 0; k < 2; ++k) {
            if (y >= 0 && y < kArrowY1 && x >= kArrowX[k][0] && x < kArrowX[k][1]) return k;
        }
        return -1;
    };
    // Her profile: only the left arrow, back to
    // the Girls list (the PC's back button); L / R her tabs.
    const bool on_profile = phone_app_ == kGirlsApp && profile_;
    if (p.state == Phone::State::Open && in.touch.down && !was_touching_ && !inventory_busy()) {
        p.arrow_pressed = arrow_at(in.touch.x, in.touch.y);
        if (on_profile && p.arrow_pressed == 1) p.arrow_pressed = -1;
    } else if (!in.touch.down && was_touching_ && p.arrow_pressed >= 0) {
        const int k = p.arrow_pressed;
        p.arrow_pressed = -1;
        if (p.state == Phone::State::Open && arrow_at(last_touch_x_, last_touch_y_) == k) {
            if (sounds_) {
                const int button = scene_.find_path("CellPhone/CellPhoneCore/CellAppButtonContainer/CellAppButton0");
                sounds_->play_sound(scene_.node_sound(button, formats::NodeSoundKind::ButtonClick));
            }
            if (on_profile) {
                close_photo();
                profile_ = false;
                show_app(kGirlsApp);
                platform::log("profile: back to the Girls list");
            } else {
                show_app((phone_app_ + (k == 0 ? kPhoneAppCount - 1 : 1)) % kPhoneAppCount);
            }
        }
    }
    // L / R: the app before or after, as the header's arrows (button
    // navigation); on her profile her tabs.
    if (p.state == Phone::State::Open && p.arrow_pressed < 0 && !inventory_busy() && !finder_press_.dragged &&
        (in.pressed & (input::kL | input::kR))) {
        if (on_profile) {
            profile_tab_step((in.pressed & input::kL) ? -1 : 1);
            return;
        }
        if (sounds_) {
            const int button = scene_.find_path("CellPhone/CellPhoneCore/CellAppButtonContainer/CellAppButton0");
            sounds_->play_sound(scene_.node_sound(button, formats::NodeSoundKind::ButtonClick));
        }
        show_app((phone_app_ + ((in.pressed & input::kL) ? kPhoneAppCount - 1 : 1)) % kPhoneAppCount);
        return;
    }
    if (p.state == Phone::State::Open && phone_app_ == kSettingsApp && p.settings_root >= 0 && p.arrow_pressed < 0) {
        update_settings_app(dt, in);
    }
    if (p.state == Phone::State::Open && phone_app_ == kInventoryApp && inv_.root >= 0 && p.arrow_pressed < 0) {
        update_inventory(dt, in);
    }
    if (p.state == Phone::State::Open && phone_app_ == kStoreApp && shop_.root >= 0 && p.arrow_pressed < 0) {
        update_store(dt, in);
    }
    if (p.state == Phone::State::Open && phone_app_ == kTraitsApp && traits_.bound() && p.arrow_pressed < 0) {
        update_traits(dt, in);
    }
    if (p.state == Phone::State::Open && phone_app_ == kMessagesApp && p.arrow_pressed < 0) update_messages(dt, in);
    if (p.state == Phone::State::Open && phone_app_ == kGirlFinderApp && p.arrow_pressed < 0) update_finder(dt, in);
    if (p.state == Phone::State::Open && phone_app_ == kGirlsApp && p.arrow_pressed < 0) {
        if (profile_) update_profile(dt, in);
        else update_girls(in);
    }
    // Her photo over the top screen: the profile's grown top out of its way.
    profile_app_.hide_top(photo_view_.profile >= 0 && !photo_view_.loaded.empty());
    // The bottom row: the Inventory's (the slots) while it's open on the
    // Inventory or closed, the others' otherwise. Away from the Inventory the
    // slots drop as the tab and case lower; back, the tab and case rise, then
    // the slots.
    const bool others = (p.state == Phone::State::Opening || p.state == Phone::State::Open) && phone_app_ != kInventoryApp;
    const float step = dt / kRowTime;
    // Closing: the row waits until the phone is 80% of the way down, then
    // the tab, case and slots rise together (at once, the phone would
    // still be nearly all there; one after the other is too late); on a
    // date it stays as it is (the slots go back to the column as
    // the phone is gone). Back to the Inventory: the tab and case, then the slots.
    const float gone = p.state == Phone::State::Closing
                           ? ease(Ease::InCubic, p.t < kPhoneSlide ? p.t : kPhoneSlide, kPhoneSlide) : 1.0f;
    const bool hold = p.state == Phone::State::Closing && (date_row_ || gone < 0.8f);
    if (others) {
        p.row = p.row + step < 1 ? p.row + step : 1;
        p.drop = p.drop + step < 1 ? p.drop + step : 1;
    } else if (!hold) {
        p.row = p.row - step > 0 ? p.row - step : 0;
        if (p.row <= 0 || p.state != Phone::State::Open) p.drop = p.drop - step > 0 ? p.drop - step : 0;
    }
    place_row(ease(Ease::InOutCubic, p.row, 1), others ? ease(Ease::InCubic, p.drop, 1) : ease(Ease::OutCubic, p.drop, 1));

    float d = kPhoneTravel;
    float dim = 0;
    if (p.state == Phone::State::Opening) {
        p.t += dt;
        d = kPhoneTravel * (1 - ease(Ease::OutCubic, p.t < kPhoneSlide ? p.t : kPhoneSlide, kPhoneSlide));
        dim = kDimAlpha * (p.t < kDimTime ? p.t / kDimTime : 1);
        if (p.t >= kPhoneSlide) {
            p.state = Phone::State::Open;
            hot_pending_ = true;
        }
    } else if (p.state == Phone::State::Open) {
        d = 0;
        dim = kDimAlpha;
    } else if (p.state == Phone::State::Closing) {
        p.t += dt;
        d = kPhoneTravel * ease(Ease::InCubic, p.t < kPhoneSlide ? p.t : kPhoneSlide, kPhoneSlide);
        // The overlay goes in its second half (0.25 s from 0.25 s).
        dim = kDimAlpha * (p.t < kDimTime ? 1 : p.t < 2 * kDimTime ? 1 - (p.t - kDimTime) / kDimTime : 0);
        if (p.t >= kPhoneSlide) {
            p.state = Phone::State::Closed;
            if (sounds_) sounds_->pause_voice(false); // (the phone closed: unpaused)
            scene_.set_hidden(p.dim, true);
            if (p.settings_root >= 0) settings_app_.set_note_allowed(false);
            if (date_row_) { // the PC's phone close, on a date: the column again, the game on
                show_date_row(false);
                puzzle_.set_paused(false);
            }
        }
    }
    if (p.state != Phone::State::Closed || p.t > 0) place_phone(d);
    if (p.state == Phone::State::Closed) p.t = 0;
    if (NodeAnim* a = scene_.anim(p.dim)) a->alpha = dim;
    // The app background's drift: a unit left and up every 0.03 s, back at 100.
    if (p.state != Phone::State::Closed) {
        p.drift_t += dt;
        while (p.drift_t >= kDriftStep) {
            p.drift_t -= kDriftStep;
            p.drift = (p.drift + 1) % 100;
        }
        if (NodeAnim* a = scene_.anim(p.scroller)) {
            a->x = p.scroller_x - static_cast<float>(p.drift);
            a->y = p.scroller_y - static_cast<float>(p.drift);
        }
        profile_app_.set_drift(static_cast<float>(p.drift)); // her profile's grown top too
    }
}

void LocationScreen::press_menu(int i) {
    // An action menu button pressed: each goes to its screen.
    platform::log("menu: button %d pressed (action %d)", i, menu_.action[i]);
    if (sounds_) sounds_->play_sound(scene_.node_sound(menu_.button[i], formats::NodeSoundKind::ButtonClick));
    particles_.click(menu_.button[i], true, static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_));
    if (menu_.action[i] == 0) start_talk(); // the talk with her button
    if (menu_.action[i] == 1) ask_on_date(); // ask her out
    // An app, her profile, the Store: the phone opened on the app
    // (the PC sets the app, then opens it). The PC's buttons in their
    // order: the inventory, the Girl Finder (an app), her profile (in the
    // Girls app), the Store.
    const int action = menu_.action[i];
    if ((action == 3 || action == 4 || action == 5) && phone_.root >= 0 && phone_.state == Phone::State::Closed) {
        static constexpr int kButtonApp[Menu::kButtons] = {-1, -1, kInventoryApp, 0, 1, 4};
        if (kButtonApp[i] >= 0) {
            // Her profile button: her profile, its first tab.
            if (action == 4 && girl_def_) {
                profile_girl_ = girl_def_->id;
                profile_ = true;
                profile_app_.set_tab(ProfileApp::kPreferences);
            } else if (kButtonApp[i] == kGirlsApp) {
                profile_ = false;
            } else if (kButtonApp[i] == kStoreApp) {
                shop_.tab = 0; // (the menu's Store button: the Store on its gifts tab, as the PC's)
                refresh_store();
            }
            phone_app_ = kButtonApp[i];
            open_phone();
        }
    }
}

// ---- Talk With Her (the PC's talks, scenes and her lines) ---------------------

namespace {
constexpr float kLetterSeconds = 0.025f;  // a line without a voice, per character
constexpr float kVoiceLead = 0.5f;        // ...with one: the clip's length less this (0.25 s at least)
constexpr float kProceedSeconds = 0.5f;   // a read line's proceed timer
constexpr float kSpeechPop = 0.25f;       // the speech bubble's pop in / out
constexpr int kRecentQuizzes = 2;         // her recent quizzes kept
constexpr int kTalkHunie = 50;            // a talk's hunie
constexpr int kBestAnswerHunie = 200;     // the best answer's hunie
constexpr int kBestBranchHunie = 125;     // a branch's best case
constexpr int kTalkAppetite = 2;          // ...her appetite, at least
// The tap hint:
constexpr float kHintDelay = 2.0f;        // after the prompt has waited this long
constexpr float kHintFade = 0.25f;        // its fade in
constexpr float kHintCycle = 1.2f;        // a bounce: down, the tap, up, a pause
constexpr float kHintDown = 0.35f, kHintUp = 0.35f;
constexpr float kHintLift = 14.0f;        // px above the tap at the top
constexpr float kRippleTime = 0.25f;      // CursorRippleOut: 0.1 -> 1.6, alpha out, 0.25 s
constexpr float kRippleAlpha = 1.0f;      // the PC's 0.5 doubled (Nectar's own)
constexpr float kRippleBaked = 1.6f;      // the layout's scale (its texture's size)
constexpr int kRecentQuestions = 4;       // her recent questions kept

// UTF-8 of one code point (the spacer character).
std::string utf8(unsigned cp) {
    std::string s;
    if (cp < 0x80) {
        s += static_cast<char>(cp);
    } else if (cp < 0x800) {
        s += static_cast<char>(0xC0 | (cp >> 6));
        s += static_cast<char>(0x80 | (cp & 63));
    } else if (cp < 0x10000) {
        s += static_cast<char>(0xE0 | (cp >> 12));
        s += static_cast<char>(0x80 | ((cp >> 6) & 63));
        s += static_cast<char>(0x80 | (cp & 63));
    } else {
        s += static_cast<char>(0xF0 | (cp >> 18));
        s += static_cast<char>(0x80 | ((cp >> 12) & 63));
        s += static_cast<char>(0x80 | ((cp >> 6) & 63));
        s += static_cast<char>(0x80 | (cp & 63));
    }
    return s;
}

// The UTF-8 text's length in characters (C#'s string length for these lines).
int char_count(const std::string& s) {
    int n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80 ? 1 : 0;
    return n;
}
} // namespace

void LocationScreen::load_talk() {
    // Her scenes and her version of each reaction line (talk.txt is every
    // girl's; only hers is kept).
    talk_ = TalkData{};
    talk_state_ = Talk{};
    if (!girl_def_) return;
    std::vector<char> text;
    std::uint32_t got = 0;
    char path[96];
    std::snprintf(path, sizeof path, "%s/talk.txt", Scene::content_dir());
    std::string error;
    if (!read_text_file(path, &text, &got)) {
        platform::log("talk: can't read %s (convert again)", path);
        return;
    }
    if (!parse_talk(text.data(), got, girl_def_->id, &talk_, &error)) {
        platform::log("talk: %s", error.c_str());
        talk_ = TalkData{};
        return;
    }
    prompt_main_ = scene_.find_path("Girl/GirlSpeechBubbleNormalPrompt");
    talk_state_.prompt_node = prompt_main_; // (the alt girl's is hers while she reads)
    talk_state_.hint_stylus = scene_.find("TapHintStylus");
    talk_state_.hint_shadow = scene_.find("TapHintShadow");
    talk_state_.hint_ripple = scene_.find("TapHintRipple");
    platform::log("talk: %d scenes for %s", static_cast<int>(talk_.scenes.size()), girl_def_->name.c_str());
}

bool LocationScreen::talk_condition(const TalkCondition& c) const {
    // The PC's game conditions, for the current girl and location.
    bool met = true;
    switch (c.type) {
        case 1: met = girl_def_ && girl_def_->id == c.girl; break;
        case 2: met = location_ && location_->id == c.location; break;
        case 3: met = (talk_state_.details >> c.detail) & 1u; break;
        case 4: {
            save::SaveGame::GirlState her;
            met = store_->game().girl_state(slot_, girl_def_->id, &her) && her.relationship_level >= c.level;
            break;
        }
        case 5: {
            save::SaveGame::GirlState st;
            met = store_->game().girl_state(slot_, c.girl, &st) && st.met_status == c.met_status;
            break;
        }
        default: break; // NONE
    }
    return c.inverse ? !met : met;
}

bool LocationScreen::talk_branch(const TalkCase& c) const {
    // A scene branch's condition, as the PC.
    bool met = true;
    if (c.type == 1) {
        int n = 0;
        for (const GirlDef& g : girls_) {
            save::SaveGame::GirlState st;
            if (store_->game().girl_state(slot_, g.id, &st) && st.met_status == c.met_status) ++n;
        }
        met = n >= c.goal;
    } else if (c.type == 2) {
        met = (talk_state_.details >> c.detail) & 1u;
    }
    return c.type != 0 && c.invert ? !met : met;
}

const TalkLine* LocationScreen::reaction_line(int id, int set, int line) {
    // A line from her set: a random line of the set, not the one
    // used last for it (when there are others); or the one asked for
    // (an index given with the set).
    const TalkReaction* r = talk_.reaction(id);
    if (!r || r->sets.empty()) return nullptr;
    const int index = set < 0 ? 0 : set >= static_cast<int>(r->sets.size()) ? static_cast<int>(r->sets.size()) - 1 : set;
    const std::vector<TalkLine>& lines = r->sets[static_cast<std::size_t>(index)];
    if (lines.empty()) return nullptr;
    if (line >= 0 && line < static_cast<int>(lines.size())) return &lines[static_cast<std::size_t>(line)];
    const long long girl = girl_def_ ? girl_def_->id : 0;
    const long long key = (girl * 100000 + id) * 1000 + index;
    std::vector<int> pick;
    for (int i = 0; i < static_cast<int>(lines.size()); ++i) pick.push_back(i);
    const auto logged = reaction_log_.find(key);
    if (logged != reaction_log_.end() && pick.size() > 1) pick.erase(pick.begin() + logged->second);
    const int chosen = pick[static_cast<std::size_t>(random_.range(0, static_cast<int>(pick.size())))];
    reaction_log_[key] = chosen;
    return &lines[static_cast<std::size_t>(chosen)];
}

void LocationScreen::start_talk() {
    // The PC's talk with her: hungry (appetite under 2), her hungry line and
    // the menu stays; else 2 of her appetite, one of her scenes at random from
    // those whose conditions hold (queries: any of theirs, three times over;
    // quizzes and questions: all of theirs, not one of the last asked), and 50
    // hunie (times her unique gifts' and drinks' multiplier) at once.
    Talk& t = talk_state_;
    // (Over a line of hers on its own, her greeting say: the PC's menu has no
    // lock for her lines, its new one replaces hers; a scene hides the menu.)
    if (!girl_def_ || talk_.scenes.empty() || (t.active && !t.standalone) || travel_.state != Travel::State::None) return;
    cut_line();
    // Every talk counted, hungry or not (the PC's chat session count).
    {
        save::SaveGame& game = store_->game();
        game.set_slot_int(slot_, "chatSessionCount", game.slot_int(slot_, "chatSessionCount") + 1);
    }
    if (her_.appetite < kTalkAppetite) {
        const TalkReaction* hungry = talk_.reaction(talk_.hungry);
        const TalkLine* line = reaction_line(talk_.hungry, 0);
        platform::log("talk: she's hungry");
        if (!line) return;
        t.active = true;
        t.standalone = true;
        t.stack.clear();
        t.standalone_passive = !(hungry && hungry->skippable);
        read_line(*line);
        return;
    }
    if (!t.loaded) {
        save::SaveGame::GirlState her;
        if (store_->game().girl_state(slot_, girl_def_->id, &her)) {
            t.details = her.details;
            t.recent_quizzes = her.recent_quizzes;
            t.recent_questions = her.recent_questions;
        }
        t.loaded = true;
    }
    auto all = [&](const TalkScene& s) {
        for (const TalkCondition& c : s.conditions) {
            if (!talk_condition(c)) return false;
        }
        return true;
    };
    auto any = [&](const TalkScene& s) {
        if (s.conditions.empty()) return true;
        for (const TalkCondition& c : s.conditions) {
            if (talk_condition(c)) return true;
        }
        return false;
    };
    auto recent = [](const std::vector<int>& v, int i) {
        for (int x : v) {
            if (x == i) return true;
        }
        return false;
    };
    // The PC's list order: queries, then quizzes, then questions. A query
    // goes in three times, six once the ending's been shown and you have her
    // panties.
    int query_copies = 3;
    {
        save::SaveGame::GirlState her;
        save::SaveGame& game = store_->game();
        if (girl_def_ && game.girl_state(slot_, girl_def_->id, &her) && her.got_panties && game.slot_bool(slot_, "endingSceneShown")) {
            query_copies = 6;
        }
    }
    std::vector<const TalkScene*> list;
    for (TalkScene::Kind kind : {TalkScene::Kind::Query, TalkScene::Kind::Quiz, TalkScene::Kind::Question}) {
        for (const TalkScene& s : talk_.scenes) {
            if (s.kind != kind) continue;
            if (kind == TalkScene::Kind::Query) {
                if (any(s)) list.insert(list.end(), query_copies, &s);
            } else if (kind == TalkScene::Kind::Quiz) {
                if (all(s) && !recent(t.recent_quizzes, s.index)) list.push_back(&s);
            } else if (all(s) && !recent(t.recent_questions, s.index)) {
                list.push_back(&s);
            }
        }
    }
    if (list.empty()) {
        platform::log("talk: no scene to play");
        return;
    }
    const TalkScene& scene = *list[static_cast<std::size_t>(random_.range(0, static_cast<int>(list.size())))];
    auto remember = [](std::vector<int>* v, int i, int keep) {
        while (static_cast<int>(v->size()) >= keep) v->erase(v->begin());
        v->push_back(i);
    };
    if (scene.kind == TalkScene::Kind::Quiz) remember(&t.recent_quizzes, scene.index, kRecentQuizzes);
    if (scene.kind == TalkScene::Kind::Question) remember(&t.recent_questions, scene.index, kRecentQuestions);
    platform::log("talk: %s %d (of %d)", scene.kind == TalkScene::Kind::Quiz ? "quiz" : scene.kind == TalkScene::Kind::Question ? "question" : "query",
                  scene.index, static_cast<int>(list.size()));
    // The PC's scene playing: the menu goes, the bubble clears.
    her_.appetite -= kTalkAppetite;
    refresh_meters(true);
    t.active = true;
    t.standalone = false;
    t.stack.clear();
    t.stack.push_back({&scene.steps, -1});
    menu_.out_t = 0;
    talk_step();
    add_hunie(her_reward(kTalkHunie));
    // Left hungry by it (appetite under 2): Kyu's text about feeding her, once.
    if (her_.appetite < kTalkAppetite) add_message(kTipHungry);
}

void LocationScreen::talk_step() {
    // The PC's scene step: the next step, out of finished lists.
    Talk& t = talk_state_;
    if (!t.active) return;
    if (t.stack.empty()) {
        end_talk();
        return;
    }
    ++t.stack.back().index;
    while (t.stack.back().index >= static_cast<int>(t.stack.back().steps->size())) {
        t.stack.pop_back();
        if (t.stack.empty()) {
            end_talk();
            return;
        }
        ++t.stack.back().index;
    }
    const TalkStep& st = (*t.stack.back().steps)[static_cast<std::size_t>(t.stack.back().index)];
    switch (st.kind) {
        case TalkStep::Kind::Say: read_line(st.line, st.alt_girl && duo_.shown); break;
        // The girls' comings and goings (as the PC's scenes; two-girl scenes).
        case TalkStep::Kind::ShowAlt:
            if (duo_.shown && duo_.def && duo_.def->id == st.girl) talk_step(); // she's in already
            else if (duo_.shown) {                                             // another: the swap, out then in
                duo_.next_girl = st.girl;
                hide_alt_girl(false, st.styles, st.value != 0);
            } else {
                show_alt_girl(st.girl, true, st.styles, st.value != 0);
            }
            break;
        case TalkStep::Kind::HideAlt:
            if (duo_.shown) hide_alt_girl(true, std::string(), false);
            else talk_step();
            break;
        case TalkStep::Kind::ShowGirl:
            if (duo_.main_shown) {
                apply_styles(girl_, st.styles, !bonus_look() && settings_->nude == NudeCheat::Always);
                talk_step();
            } else {
                show_main_girl(st.styles, st.value != 0);
            }
            break;
        case TalkStep::Kind::HideGirl:
            if (duo_.main_shown) hide_main_girl();
            else talk_step();
            break;
        case TalkStep::Kind::Options: show_answers(st); break; // the talk window (its choice goes on)
        case TalkStep::Kind::Branch:
            for (std::size_t j = 0; j < st.cases.size(); ++j) {
                if (!talk_branch(st.cases[j]) || st.cases[j].steps.empty()) continue;
                if (st.has_best && j == 0) add_hunie(her_reward(kBestBranchHunie));
                t.stack.push_back({&st.cases[j].steps, -1});
                break;
            }
            talk_step();
            break;
        case TalkStep::Kind::Trigger: {
            // The reaction's line set as stored, less one (as the PC).
            const TalkLine* line = reaction_line(st.trigger, st.set - 1);
            if (line) read_line(*line);
            else talk_step();
            break;
        }
        case TalkStep::Kind::Detail:
            // A detail learned: new, the phone's you've-learned notice (her
            // name, the detail type's name titleized and lowered; a secret
            // girl's education is her homeworld).
            if (!((t.details >> st.value) & 1u) && girl_def_) {
                static const char* const kDetailNames[12] = {"last name", "age", "education", "height", "weight", "occupation",
                                                             "cup size", "birthday", "hobby", "fav color", "fav season", "fav hangout"};
                const char* what = st.value >= 0 && st.value < 12 ? kDetailNames[st.value] : "detail";
                if (st.value == 2 && girl_def_->secret) what = "homeworld";
                platform::log("talk: detail %d learned", st.value);
                notify(2, game_text(GameText::YouveLearned) + possessive(girl_def_->name) + " " + what + "!");
            }
            t.details |= 1u << st.value;
            talk_step();
            break;
        case TalkStep::Kind::Unsupported:
            platform::log("scene: step type %d isn't played yet", st.value);
            talk_step();
            break;
        // The scripted scenes' (as the PC's scene steps).
        case TalkStep::Kind::Insert:
            if (!st.steps.empty()) t.stack.push_back({&st.steps, -1});
            talk_step();
            break;
        case TalkStep::Kind::Wait:
            if (st.value > 0) script_.wait = static_cast<float>(st.value);
            else talk_step();
            break;
        case TalkStep::Kind::NextLocation:
            script_.next_location = st.value;
            script_.next_girl = st.girl;
            talk_step();
            break;
        case TalkStep::Kind::MetStatus: {
            save::SaveGame::GirlState her;
            if (store_->game().girl_state(slot_, st.girl, &her) && st.value > her.met_status) {
                store_->game().set_girl_int(slot_, st.girl, "metStatus", st.value);
                platform::log("scene: girl %d met status %d", st.girl, st.value);
                if (st.value == kMetStatusMet && girl_def_ && st.girl == girl_def_->id && tutorial_complete_) {
                    // Met, her (the PC: her stats shown, her panel up over
                    // 0.5 s out sine with its gift slots, her notice that she's
                    // in the HunieBee, the scene on after 1 s), so the panel
                    // and the slots don't stay down after an intro until the
                    // next arrival.
                    stats_up_ = true;
                    look_.met_status = kMetStatusMet;
                    refresh_meters(false);
                    refresh_phone_lock();
                    met_rise_t_ = 0;
                    script_.wait = 1.0f;
                    platform::log("scene: %s added to the HunieBee", girl_def_->name.c_str());
                    notify(2, girl_def_->name + game_text(GameText::AddedToHunieBee));
                    break;
                }
            }
            talk_step();
            break;
        }
        case TalkStep::Kind::StepBack:
            // Back that many steps, out of finished lists as needed.
            for (int i = 0; i < st.value; ++i) {
                while (t.stack.size() > 1 && t.stack.back().index <= 0) t.stack.pop_back();
                --t.stack.back().index;
            }
            talk_step();
            break;
        case TalkStep::Kind::AddItem: {
            // The PC's add item: a date gift to the date gifts, food, drinks and
            // gifts to the gifts, else the inventory (the first free slot).
            const ItemDef* def = item_def(st.item);
            bool placed = false;
            if (def && st.equip && def->type == 4) {
                for (int k = 0; k < Inv::kRow && !placed; ++k) {
                    if (date_gifts_[k] != 0) continue;
                    date_gifts_[k] = def->id;
                    if (column_) column_gifts_[k] = def->id; // (on a date: its slot as well)
                    placed = true;
                }
            } else if (def && st.equip && def->type <= 2) {
                for (int s = 0; s < Gifts::kSlots && !placed; ++s) {
                    if (gifts_.item[s] == 0) gifts_.item[s] = def->id, placed = true;
                }
            }
            for (ItemEntry& e : inventory_) {
                if (!placed && def && e.item == 0 && e.present == 0) e.item = def->id, e.present = 0, placed = true;
            }
            refresh_bottom_row();
            platform::log("scene: item %d added%s", st.item, placed ? "" : " (no room)");
            if (def && girl_def_ && !in_date()) notify(1, game_text(GameText::ReceivedQuote) + def->name + game_text(GameText::QuoteFrom) + girl_def_->name + "!");
            talk_step();
            break;
        }
        case TalkStep::Kind::RemoveItem:
            // A remove-item step: the item out of the inventory and the gift slots
            // (as the PC), the slots refreshed, the notice.
            remove_item(st.item);
            platform::log("scene: item %d removed", st.item);
            if (const ItemDef* def = item_def(st.item); def && girl_def_) notify(1, game_text(GameText::YouGaveThe) + def->name + game_text(GameText::QuoteTo) + girl_def_->name + "!");
            talk_step();
            break;
        case TalkStep::Kind::WaitPhoneClose:
            script_.waiting_phone = true; // (close_phone goes on)
            break;
        case TalkStep::Kind::WaitTokens:
            // A wait for a token match: the board unlocked for that match alone
            // (the tutorial unlock), on at the puzzle's Ready; no puzzle: on.
            if (PuzzleGame* g = puzzle_.game(); g && date_.tutorial) {
                g->tutorial_unlock(st.token, st.row, st.col, st.count);
                script_.waiting_ready = true;
                platform::log("tutorial: match %d of token %d at %d,%d", st.count, st.token, st.row, st.col);
            } else {
                talk_step();
            }
            break;
        case TalkStep::Kind::WaitDateGift:
            // A wait for a date gift: the board unlocked with no target
            // (the tutorial unlock: the gift slots usable, a token move refused),
            // on at the puzzle's Ready (the gift's tokens matched and
            // settled); no puzzle: on.
            if (PuzzleGame* g = puzzle_.game(); g && date_.tutorial) {
                g->tutorial_unlock(-1, -1, -1, -1);
                script_.waiting_ready = true;
                platform::log("tutorial: the date gift's wait");
            } else {
                talk_step();
            }
            break;
        case TalkStep::Kind::UnlockPhone:
            // The HunieBee handed over: the tab fades in (0.5 s), then on.
            // With no strip up yet (the opening: her panel down), the strip
            // slides up from below first.
            if (!phone_unlocked_ && !stats_up_) {
                strip_rise_ = 0;
                tab_fade_ = -1;
                script_.wait = kStripRise + 0.5f;
            } else {
                tab_fade_ = 0;
                script_.wait = 0.5f;
            }
            phone_unlocked_ = true;
            phone_app_ = kGirlFinderApp; // its initial app
            refresh_phone_lock();
            platform::log("scene: the HunieBee unlocked");
            notify(0, game_text(GameText::HunieBeeFromKyu));
            break;
        case TalkStep::Kind::Pauseable:
            pauseable_ = true;
            talk_step();
            break;
        case TalkStep::Kind::Particles: {
            // The PC's particle step: an emitter at a place on its screen, and
            // its sound. Its one use (the opening's date, Kyu's gift) bursts
            // where the date gift the next step adds lands: here, the
            // column's first free date gift slot.
            const char* emitter = effects_ ? effects_->emitter_name(st.value) : nullptr;
            int slot = -1;
            for (int k = 0; k < Inv::kRow && slot < 0; ++k) {
                if (date_gifts_[k] == 0) slot = k;
            }
            if (emitter && column_ && slot >= 0 && gifts_.slot[slot] >= 0) {
                float x = 0, y = 0;
                scene_.screen_position(gifts_.slot[slot], &x, &y);
                particles_.emit(gfx::Screen::Bottom, emitter, st.group.c_str(), x, y, 0, 0, kGridPx, 1);
            }
            if (sounds_ && !st.clip.empty()) sounds_->play_sound(st.clip.c_str());
            platform::log("scene: particles %s (emitter %d)%s", emitter ? emitter : "?", st.value,
                          column_ && slot >= 0 ? "" : " (no date gift slot: the sound only)");
            talk_step();
            break;
        }
        case TalkStep::Kind::Message:
            add_message(st.value);
            talk_step();
            break;
    }
}

void LocationScreen::read_line(const TalkLine& line, bool alt, bool voice_only) {
    // Her line read (not passive): the bubble cleared, her start expression,
    // the text laid out unseen, read over the voice's length (or 0.025 s a
    // character), the bubble popping in. The alt girl's line (two-girl
    // scenes): hers, in her bubble.
    Talk& t = talk_state_;
    t.line = &line;
    t.fresh = true;
    t.boop_t = 0;
    t.alt_speaker = alt && duo_.def;
    t.voice_only = voice_only;
    const GirlDef* who = t.alt_speaker ? duo_.def : girl_def_;
    Girl& g = speaker();
    t.bubble_node = t.alt_speaker ? duo_.bubble : bubble_;
    t.label_node = t.alt_speaker ? duo_.label : bubble_label_;
    for (int p : {prompt_main_, duo_.prompt}) {
        if (p >= 0) scene_.set_active(p, false);
    }
    t.prompt_node = t.alt_speaker ? duo_.prompt : prompt_main_;
    // Her voice (at her base voice volume, as the PC; the female
    // player's when the line has one).
    if (sounds_ && who) {
        const bool female_voice = game_gender_ == 1 && !line.clip2.empty();
        const std::string& clip = female_voice ? line.clip2 : line.clip;
        if (!clip.empty()) {
            // The pack is the clip's own girl (its name's first word: a cameo
            // in another girl's intro speaks from that girl's recordings,
            // "tiffany_introscene_8"), else the speaker's.
            std::string pack = clip.substr(0, clip.find('_'));
            const GirlDef* owner = nullptr;
            for (const GirlDef& g : girls_) {
                std::string n = g.name;
                for (char& ch : n) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (n == pack) owner = &g;
            }
            if (!owner) {
                owner = who;
                pack = who->name;
                for (char& ch : pack) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            // (The bonus round's sounds at her other base volume, as the PC.)
            const auto& volumes = voice_only ? sounds_->table().sex_volume : sounds_->table().voice_volume;
            const auto vol = volumes.find(owner->id);
            sounds_->play_voice(pack.c_str(), clip.c_str(), vol != volumes.end() ? vol->second : 1.0f);
        } else {
            sounds_->stop_voice("a line with no voice");
        }
    }
    const bool female = game_gender_ == 1; // (the live gender: Settings changes it at once)
    t.text = female && !line.text2.empty() ? line.text2 : line.text;
    const float voice = female && !line.text2.empty() ? line.voice2 : line.voice;
    // *...* parts show as the spacer character, as many as the part is long.
    t.speech.clear();
    const std::string spacer = utf8(talk_.spacer);
    for (std::size_t i = 0; i < t.text.size(); ++i) {
        const std::size_t close = t.text[i] == '*' ? t.text.find('*', i + 1) : std::string::npos;
        if (close == std::string::npos) {
            t.speech += t.text[i];
            continue;
        }
        for (std::size_t k = i; k <= close; ++k) t.speech += spacer;
        i = close;
    }
    t.seconds = voice > 0 ? (voice - kVoiceLead > 0.25f ? voice - kVoiceLead : 0.25f)
                          : static_cast<float>(char_count(t.text)) * kLetterSeconds;
    t.t = 0;
    t.expression = -1;
    t.prompt = false;
    t.proceed = -1;
    g.change_expression(line.start.type, true, true, true);
    if (line.start.close_eyes) g.close_eyes();
    g.begin_reading(t.text.c_str());
    scene_.set_text(t.label_node, t.speech.c_str());
    scene_.set_text_reveal(t.label_node, 0);
    // The cleared bubble (alpha 0, scale 0.8), then its pop in; none for a
    // voice-only line (the bubble hidden: the bonus round's sounds).
    if (NodeAnim* a = scene_.anim(t.bubble_node)) {
        a->group_alpha = 0;
        a->sx = a->sy = 0.8f;
    }
    t.bubble_t = voice_only ? -1 : 0;
    t.bubble_in = !voice_only;
}

void LocationScreen::line_read(bool proceed_timer, bool auto_proceed) {
    // Her line read out: the line's end expression (or its last), her face
    // reset to it, the whole text; then the proceed timer, on, or the prompt.
    Talk& t = talk_state_;
    if (!t.line) return;
    const TalkLine& line = *t.line;
    const TalkExpression* last = line.has_finish ? &line.finish : !line.expressions.empty() ? &line.expressions.back() : nullptr;
    Girl& g = speaker();
    g.end_reading();
    if (last) g.change_expression(last->type, true, last->eyes, last->mouth);
    g.reset_face(0);
    if (NodeAnim* a = t.voice_only ? nullptr : scene_.anim(t.bubble_node)) {
        a->group_alpha = 1;
        a->sx = a->sy = 1;
    }
    t.bubble_t = -1;
    scene_.set_text_reveal(t.label_node, -1);
    t.line = nullptr;
    if (t.standalone && t.standalone_passive && proceed_timer) proceed_timer = false; // a passive line
    if (proceed_timer) {
        t.proceed = kProceedSeconds;
    } else if (auto_proceed) {
        line_proceed();
    } else {
        t.prompt = true;
        t.prompt_t = 0;
        // The PC's prompt (the mouse at the bubble's foot) isn't shown: the
        // tap hint on the bottom screen is the 3DS's (Nectar's own).
    }
}

void LocationScreen::cut_line() {
    // A line of hers read on its own, cut short by an action menu press
    // (the PC's action menu takes clicks while she talks, and
    // a new line or a scene's start clears hers):
    // her voice stops, the prompt and the tap hint go, nothing follows it.
    Talk& t = talk_state_;
    if (!t.active || !t.standalone) return;
    if (sounds_) sounds_->stop_voice("cut");
    t.line = nullptr;
    t.prompt = false;
    t.proceed = -1;
    if (t.prompt_node >= 0) scene_.set_active(t.prompt_node, false);
    update_tap_hint(0, false);
    t.standalone = false;
    t.active = false;
    platform::log("talk: her line cut by the menu");
}

void LocationScreen::line_proceed() {
    // Her line proceeded: the prompt off, the scene's next step. A line
    // read on its own ends here, its bubble left up (as the PC).
    Talk& t = talk_state_;
    t.prompt = false;
    t.proceed = -1;
    if (t.prompt_node >= 0) scene_.set_active(t.prompt_node, false);
    // The tap hint off with the prompt (else a tap while it shows leaves
    // it frozen through the next line, whose update returns before it).
    update_tap_hint(0, false);
    if (t.standalone) {
        t.standalone = false;
        t.active = false;
        update_tap_hint(0, false);
        if (travel_.state == Travel::State::Goodbye) depart(); // her line read: the departure
        else if (date_.state == Date::State::Greeting) date_grid_in(); // ...: the grid in
        else if (date_.state == Date::State::Valediction) {          // ...: the grid away
            date_.state = Date::State::Hiding;
            date_.bubble_out = 1.0f;
            puzzle_.begin_hide();
        } else if (date_.state == Date::State::Playing && !t.voice_only) {
            date_.bubble_out = 1.0f; // her line over the board (a match, a gift): the bubble goes a second after
        }
        return;
    }
    talk_step();
}

// ---- The phone's notices ----------------------------------------------------

void LocationScreen::setup_notices() {
    Notices& n = notices_;
    n = Notices{};
    n.root = scene_.find("CellNotifications");
    n.background = scene_.find_path("CellNotifications/CellNotificationsBackground");
    n.label = scene_.find_path("CellNotifications/CellNotificationsLabel");
    float x = 0, y = 0, s = 1;
    if (scene_.place(n.root, &x, &y, &s)) n.scale = s;
    scene_.set_hidden(n.root, true);
    // The note box's places as laid out, before any app raises them.
    const int error = scene_.find_path("CellPhone/CellAppWindow/CellAppError");
    if (const NodeAnim* a = scene_.anim(scene_.find_child(error, "CellAppErrorLabel"))) error_label_y_ = a->y;
    if (const NodeAnim* a = scene_.anim(scene_.find_child(error, "CellAppErrorBackground"))) error_background_y_ = a->y;
}

std::string LocationScreen::possessive(const std::string& name) {
    return name + (!name.empty() && name.back() == 's' ? "'" : "'s");
}

void LocationScreen::notify(int type, const std::string& text) {
    // The phone's notice: shown now (the place settled, no date; none
    // up, or one of the same type), else queued.
    Notices& n = notices_;
    if (n.root < 0) return;
    const bool now = settled_ && !in_date() && travel_.state == Travel::State::None && (n.type < 0 || n.type == type);
    platform::log("notice: %s%s", text.c_str(), now ? "" : " (queued)");
    if (now) show_notice({type, text});
    else n.queue.push_back({type, text});
}

void LocationScreen::clear_notices(int type) {
    // The PC's notices cleared: of a kind (-1: all), queued ones dropped,
    // the one up going away.
    Notices& n = notices_;
    for (std::size_t i = 0; i < n.queue.size();) {
        if (type < 0 || n.queue[i].type == type) n.queue.erase(n.queue.begin() + static_cast<long>(i));
        else ++i;
    }
    if (n.type >= 0 && (type < 0 || n.type == type) && !n.hiding) {
        n.hiding = true;
        n.t = 0;
    }
}

void LocationScreen::show_notice(const Notices::Item& item) {
    // A notice shown: the panel sized to the text (74 + 11 units a
    // character, at most 542 here with the text wrapped; 74 tall, 25 more a
    // line, lifted so it keeps its foot), from 0.25 at alpha 0; the sound.
    Notices& n = notices_;
    n.type = item.type;
    n.t = 0;
    n.hiding = false;
    n.hold = 2.0f + 0.025f * static_cast<float>(item.text.size());
    scene_.set_text(n.label, item.text.c_str());
    constexpr float kMaxWidth = 542.0f; // 300 px at the tab's scale
    const float want = 74.0f + 11.0f * static_cast<float>(item.text.size());
    const float width = want < kMaxWidth ? want : kMaxWidth;
    scene_.set_wrap(n.label, width - 74.0f);
    const int lines = std::max(scene_.text_lines(n.label), 1);
    const float height = 74.0f + 25.0f * static_cast<float>(lines - 1);
    scene_.set_dimensions(n.background, width, height);
    if (NodeAnim* a = scene_.anim(n.root)) {
        a->oy = -(height - 74.0f) / 2 * n.scale * 0.266667f; // (px: units x the layout's scale x the view's)
        a->group_alpha = 0;
        a->sx = a->sy = 0.25f;
    }
    scene_.set_hidden(n.root, false);
    if (sounds_) sounds_->play_ui("UICellPhone.notificationSound");
}

void LocationScreen::update_notices(float dt) {
    Notices& n = notices_;
    if (n.type < 0) {
        // The notice queue: the next, once the place is settled.
        if (!n.queue.empty() && settled_ && !in_date() && travel_.state == Travel::State::None) {
            const Notices::Item item = n.queue.front();
            n.queue.erase(n.queue.begin());
            show_notice(item);
        }
        return;
    }
    n.t += dt;
    NodeAnim* a = scene_.anim(n.root);
    if (!a) return;
    constexpr float kIn = 0.25f, kOut = 0.25f;
    if (!n.hiding) {
        const float k = n.t < kIn ? n.t : kIn;
        a->group_alpha = ease(Ease::OutSine, k, kIn);
        a->sx = a->sy = 0.25f + 0.75f * ease(Ease::OutBack, k, kIn);
        if (n.t >= kIn + n.hold) {
            n.hiding = true;
            n.t = 0;
        }
    } else {
        const float k = n.t < kOut ? n.t : kOut;
        a->group_alpha = 1 - ease(Ease::InSine, k, kOut);
        if (a->group_alpha < 0) a->group_alpha = 0;
        a->sx = a->sy = 1 - 0.75f * ease(Ease::InBack, k, kOut);
        if (n.t >= kOut) {
            scene_.set_hidden(n.root, true);
            n.type = -1;
            n.t = -1;
        }
    }
}

void LocationScreen::say_alone(int reaction, int set) {
    // A line set triggered with no scene running: a line of the set read
    // on its own (passive unless the reaction is skippable). On a date her
    // bubble goes a second after it (as the PC).
    const TalkReaction* r = talk_.reaction(reaction);
    const TalkLine* line = reaction_line(reaction, set);
    if (!line) return;
    Talk& t = talk_state_;
    t.active = true;
    t.standalone = true;
    t.stack.clear();
    t.standalone_passive = !(r && r->skippable);
    if (in_date()) date_.bubble_out = -1;
    read_line(*line);
}

void LocationScreen::end_talk() {
    // The scene over (as the PC): the bubble pops out (scale 0.8, alpha 0,
    // in back, 0.25 s), the action menu comes back. A scripted scene that set
    // where to go next goes there at once (the PC's travel: in the
    // tutorial no goodbye).
    Talk& t = talk_state_;
    if (script_.active) {
        const Script sc = script_;
        script_ = Script{};
        if (sc.next_location >= 0 && location_def(sc.next_location)) {
            travel_ = Travel{};
            travel_.girl = sc.next_girl;
            travel_.location = sc.next_location;
            travel_.with_top = true;
            if (location_def(sc.next_location)->type != 0) {
                // The opening's date (the PC's travel to a date): back here after.
                date_ = Date{};
                date_.state = Date::State::Travelling;
                date_.return_location = location_ ? location_->id : -1;
            }
            platform::log("travel: to %s (the scene)", location_def(sc.next_location)->name.c_str());
            depart();
            return;
        }
    }
    t.active = false;
    t.line = nullptr;
    t.prompt = false;
    t.proceed = -1;
    update_tap_hint(0, false);
    if (t.prompt_node >= 0) scene_.set_active(t.prompt_node, false);
    t.bubble_t = 0;
    t.bubble_in = false;
    // The tutorial's scene over with its puzzle up: the board free (the
    // PC's tutorial finish at the scene's end in the date state).
    if (PuzzleGame* g = puzzle_.game(); g && date_.tutorial) g->tutorial_finished();
    // The other girl's bubble, if up (two-girl scenes).
    const int other = t.alt_speaker ? bubble_ : duo_.bubble;
    if (const NodeAnim* a = scene_.anim(other); a && a->group_alpha > 0) fade_bubble(other);
    if (!in_date()) { // (a date's scene, the tutorial's lesson: no menu over the board)
        menu_.out_t = -1;
        menu_.t = -1; // shown again (refreshed) by update_menu
    }
}

// ---- Two-girl scenes (the PC's second girl) --------------------------------

namespace {
constexpr float kDuoSlide = 1.0f;      // her pieces -600 / 600 <-> 0 (out / in cubic)
constexpr float kDuoOff = 600.0f;
constexpr float kDuoStats = 0.75f;     // her stats panel down (in cubic) / up (out cubic)
constexpr float kDuoStatsLead = 0.5f;  // the alt girl's slide waits this long for it
constexpr float kDuoFade = 0.25f;      // the other girl's bubble out (in back)
} // namespace

void LocationScreen::setup_duo() {
    Duo& d = duo_;
    d = Duo{};
    d.root = scene_.find("AltGirl");
    d.container = scene_.find_path("AltGirl/GirlContainer/GirlPieceContainers");
    if (const NodeAnim* a = scene_.anim(d.container)) d.container_x = a->x;
    d.body = scene_.find("AltGirlBodyArt");
    d.bubble = scene_.find_path("AltGirl/GirlSpeechBubbleNormal");
    d.label = scene_.find_path("AltGirl/GirlSpeechBubbleNormal/GirlSpeechBubbleLabel");
    d.prompt = scene_.find_path("AltGirl/GirlSpeechBubbleNormalPrompt");
    if (NodeAnim* a = scene_.anim(d.bubble)) a->group_alpha = 0;
    if (d.prompt >= 0) scene_.set_active(d.prompt, false);
    scene_.set_hidden(d.root, true); // until a scene brings her
    scene_.place(bubble_, &d.bubble_place[0], &d.bubble_place[1], &d.bubble_place[2]);
    scene_.place(scene_.find_path("Girl/GirlSpeechBubbleNormalPrompt"), &d.prompt_place[0], &d.prompt_place[1], &d.prompt_place[2]);
    if (d.root < 0 || d.body < 0) platform::log("duo: no alt girl in this scene (convert again)");
}

GirlLookChoice LocationScreen::look_for(const GirlDef& g) {
    // The PC's girl shown for a girl other than the place's: her saved look.
    save::SaveGame::GirlLook look;
    store_->game().girl_look(slot_, g.id, &look);
    GirlLookChoice c;
    c.met_status = look.met_status;
    c.hairstyle = look.hairstyle;
    c.outfit = look.outfit;
    c.unlocked_hairstyles = look.hairstyles;
    c.unlocked_outfits = look.outfits;
    c.location_type = 0;
    c.location_id = location_ ? location_->id : 0;
    c.outfit_override = location_ ? location_->outfit_override : 0;
    c.tutorial_complete = store_->game().slot(slot_).tutorial_complete;
    c.nude = settings_->nude == NudeCheat::Always; // the Nude Cheats apply to her too
    return c;
}

void LocationScreen::apply_styles(Girl& g, const std::string& styles, bool nude) {
    // A scene's styles for her: her style pieces, comma-separated (each
    // applied). Nude (the cheat's Always): her hair's, not an outfit or
    // footwear (else the intro's styles dress Kyu and
    // Aiko over the cheat).
    std::size_t at = 0;
    while (at < styles.size()) {
        const std::size_t comma = styles.find(',', at);
        const std::string one = styles.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
        if (!one.empty()) {
            const int piece = std::atoi(one.c_str());
            const GirlDef* d = g.def();
            const int type = d && piece >= 0 && piece < static_cast<int>(d->pieces.size()) ? d->pieces[static_cast<std::size_t>(piece)].type : -1;
            if (!(nude && (type == 2 || type == 3))) g.set_style(piece);
        }
        if (comma == std::string::npos) break;
        at = comma + 1;
    }
}

bool LocationScreen::load_alt_girl(int girl_id) {
    Duo& d = duo_;
    const GirlDef* def = girl_by_id(girl_id);
    if (!def || d.body < 0) return false;
    if (d.def == def) return true;
    unload_alt_girl();
    char error[160] = "";
    const bool mod_art = settings_->mod == ModChoice::On && content_mod().state == ContentMod::State::Both;
    Scene::set_mod(mod_art ? content_mod().id : "");
    const bool loaded = scene_.load_chosen(d.body, def->collection.c_str(), error, sizeof error);
    Scene::set_mod("");
    if (!loaded || !d.girl.bind(&scene_, def, error, sizeof error, "Alt")) {
        platform::log("duo: %s", error);
        return false;
    }
    d.def = def;
    d.girl.set_flip(true);
    d.girl.show(look_for(*def), &random_);
    set_girl_depth(1, def);
    platform::log("duo: %s in (%s)", def->name.c_str(), def->collection.c_str());
    return true;
}

void LocationScreen::set_girl_depth(int slot, const GirlDef* def) {
    const char* root = slot == 0 ? "Girl/GirlContainer/GirlPieceContainers" : "AltGirl/GirlContainer/GirlPieceContainers";
    girl_depth_def_[slot] = def;
    if (!def || settings_->layers_3d) {
        // (Layers: her pieces flat at their depths; her depth file read when
        // Curved comes back.)
        scene_.set_composite(slot, -1, nullptr, false);
        return;
    }
    std::string name = def->name;
    for (char& ch : name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (girl_depth_name_[slot] != name) {
        // Read once a girl (kept while she's in this slot).
        scene_.set_composite(slot, -1, nullptr, false);
        girl_depth_[slot] = GirlDepth{};
        girl_depth_name_[slot] = name;
        char path[96];
        std::snprintf(path, sizeof path, "layouts/girl-depth/%s.txt", name.c_str());
        std::vector<char> text;
        std::uint32_t got = 0;
        if (!read_text_file(path, &text, &got) || !parse_girl_depth(text.data(), got, &girl_depth_[slot])) {
            platform::log("girl 3D: no depth for %s (%s): her pieces as before", def->name.c_str(), path);
            girl_depth_[slot] = GirlDepth{};
        }
    }
    if (girl_depth_[slot].patches.empty()) {
        scene_.set_composite(slot, -1, nullptr, false);
        return;
    }
    scene_.set_composite(slot, scene_.find_path(root), &girl_depth_[slot], slot == 1);
}

void LocationScreen::unload_alt_girl() {
    Duo& d = duo_;
    if (d.def) {
        scene_.unload_lazy(d.body); // her sheet (the girl cleared)
        platform::log("duo: %s out", d.def->name.c_str());
    }
    d.def = nullptr;
    set_girl_depth(1, nullptr);
    d.shown = false;
    d.move = Duo::Move::None;
    d.t = -1;
    if (NodeAnim* a = scene_.anim(d.bubble)) a->group_alpha = 0;
    scene_.set_hidden(d.root, true);
    place_main_bubble(false);
}

void LocationScreen::place_main_bubble(bool duo) {
    // Her bubble along the bottom of the top screen beside the alt girl's
    // (the two evenly spaced), its prompt at its lower
    // right as laid out; back to its own place after.
    Duo& d = duo_;
    if (duo == d.bubble_moved) return;
    d.bubble_moved = duo;
    // (the boxes 186 px wide at 1.2, their bottoms 38 px below pos: 9.33 px
    // gaps at the sides, between and below, as the alt girl's in the layout)
    constexpr float kDuoMainBubble[3] = {297.7f, 192.7f, 1.2f};
    constexpr float kDuoPrompt[3] = {385.1f, 221.4f, 1.2f};
    const int prompt = scene_.find_path("Girl/GirlSpeechBubbleNormalPrompt");
    if (duo) {
        scene_.set_place(bubble_, kDuoMainBubble[0], kDuoMainBubble[1], kDuoMainBubble[2]);
        scene_.set_place(prompt, kDuoPrompt[0], kDuoPrompt[1], kDuoPrompt[2]);
    } else {
        scene_.set_place(bubble_, d.bubble_place[0], d.bubble_place[1], d.bubble_place[2]);
        scene_.set_place(prompt, d.prompt_place[0], d.prompt_place[1], d.prompt_place[2]);
    }
}

void LocationScreen::fade_bubble(int node) {
    Duo& d = duo_;
    if (node < 0) return;
    d.fading = node;
    d.fade_t = 0;
}

void LocationScreen::show_alt_girl(int girl_id, bool full, const std::string& styles, bool hide_opposite) {
    // The second girl in: her pieces at -600, her look and styles, the slide in (1 s,
    // out cubic) after her panel drops (a met girl once the tutorial is done:
    // 0.75 s, the slide 0.5 s in), the other bubble out with it.
    Duo& d = duo_;
    if (!load_alt_girl(girl_id)) {
        talk_step();
        return;
    }
    apply_styles(d.girl, styles, settings_->nude == NudeCheat::Always);
    scene_.set_hidden(d.root, false);
    place_main_bubble(true);
    if (NodeAnim* a = scene_.anim(d.container)) a->x = d.container_x - kDuoOff;
    d.full = full;
    d.styles = styles;
    d.hide_opposite = hide_opposite;
    d.opposite_faded = false;
    d.stats_move = full && tutorial_complete_ && look_.met_status == kMetStatusMet;
    d.move = Duo::Move::AltIn;
    d.t = 0;
}

void LocationScreen::hide_alt_girl(bool full, const std::string& styles, bool hide_opposite) {
    // The second girl out: her bubble out, the slide out (1 s, in cubic), her panel
    // back up from 0.75 s; then (full) on, or the next girl in (a swap).
    Duo& d = duo_;
    d.shown = false;
    d.full = full;
    d.styles = styles;
    d.hide_opposite = hide_opposite;
    fade_bubble(d.bubble);
    d.move = Duo::Move::AltOut;
    d.t = 0;
}

void LocationScreen::show_main_girl(const std::string& styles, bool hide_opposite) {
    // The place's girl in: her styles, the slide back from 600 (1 s, out cubic); the
    // alt girl's bubble out from 0.5 s.
    Duo& d = duo_;
    apply_styles(girl_, styles, !bonus_look() && settings_->nude == NudeCheat::Always);
    d.hide_opposite = hide_opposite;
    d.opposite_faded = false;
    d.move = Duo::Move::MainIn;
    d.t = 0;
}

void LocationScreen::hide_main_girl() {
    // The place's girl out: her bubble out, the slide out to 600 (1 s, in cubic).
    Duo& d = duo_;
    d.main_shown = false;
    fade_bubble(bubble_);
    d.move = Duo::Move::MainOut;
    d.t = 0;
}

void LocationScreen::update_duo(float dt) {
    Duo& d = duo_;
    if (d.fade_t >= 0) {
        d.fade_t += dt;
        const float k = d.fade_t < kDuoFade ? d.fade_t / kDuoFade : 1;
        if (NodeAnim* a = scene_.anim(d.fading)) {
            const float e = ease(Ease::InBack, k, 1);
            a->group_alpha = 1 - e < 0 ? 0 : 1 - e;
            a->sx = a->sy = 1 - 0.2f * e;
        }
        if (k >= 1) d.fade_t = -1;
    }
    if (d.move == Duo::Move::None) return;
    d.t += dt;
    const float t = d.t;
    const bool stats = d.stats_move && d.full;
    switch (d.move) {
        case Duo::Move::AltIn: {
            const float lead = stats ? kDuoStatsLead : 0;
            if (stats) {
                if (NodeAnim* n = scene_.anim(card_.stats)) n->oy = kStatsFrom * progress(t, 0, kDuoStats, Ease::InCubic);
            }
            if (NodeAnim* a = scene_.anim(d.container)) a->x = d.container_x - kDuoOff * (1 - progress(t, lead, kDuoSlide, Ease::OutCubic));
            if (d.hide_opposite && d.main_shown && !d.opposite_faded && t >= lead) {
                d.opposite_faded = true; // (with no lead the moment is missed and her bubble stays)
                fade_bubble(bubble_);
            }
            if (t >= lead + kDuoSlide) {
                d.move = Duo::Move::None;
                d.shown = true;
                talk_step();
            }
            break;
        }
        case Duo::Move::AltOut: {
            if (NodeAnim* a = scene_.anim(d.container)) a->x = d.container_x - kDuoOff * progress(t, 0, kDuoSlide, Ease::InCubic);
            if (stats) {
                if (NodeAnim* n = scene_.anim(card_.stats)) n->oy = kStatsFrom * (1 - progress(t, kDuoStats, kDuoStats, Ease::OutCubic));
            }
            if (t >= (stats ? 2 * kDuoStats : kDuoSlide)) {
                d.move = Duo::Move::None;
                const bool full = d.full;
                const int next = d.next_girl;
                const std::string styles = d.styles;
                const bool hide_opposite = d.hide_opposite;
                unload_alt_girl();
                if (full) talk_step();
                else show_alt_girl(next, false, styles, hide_opposite);
            }
            break;
        }
        case Duo::Move::MainIn: {
            if (NodeAnim* n = scene_.anim(card_.girl)) n->x = card_.girl_x + kDuoOff * (1 - progress(t, 0, kDuoSlide, Ease::OutCubic));
            if (d.hide_opposite && d.shown && !d.opposite_faded && t >= 0.5f) {
                d.opposite_faded = true;
                fade_bubble(d.bubble);
            }
            if (t >= kDuoSlide) {
                d.move = Duo::Move::None;
                d.main_shown = true;
                talk_step();
            }
            break;
        }
        case Duo::Move::MainOut: {
            if (NodeAnim* n = scene_.anim(card_.girl)) n->x = card_.girl_x + kDuoOff * progress(t, 0, kDuoSlide, Ease::InCubic);
            if (t >= kDuoSlide) {
                d.move = Duo::Move::None;
                talk_step();
            }
            break;
        }
        case Duo::Move::None: break;
    }
}

void LocationScreen::update_tap_hint(float dt, bool wanted) {
    // The stylus: down to the tap (in quad), the PC's click ripple where its
    // tip lands, up again (out quad), a pause; its shadow lower and fainter as
    // it rises.
    Talk& t = talk_state_;
    if (!wanted) {
        if (t.hint_t >= 0) {
            for (int n : {t.hint_stylus, t.hint_shadow, t.hint_ripple}) scene_.set_hidden(n, true);
        }
        t.hint_t = -1;
        return;
    }
    if (t.hint_t < 0) {
        t.hint_t = 0;
        for (int n : {t.hint_stylus, t.hint_shadow, t.hint_ripple}) scene_.set_hidden(n, false);
    }
    t.hint_t += dt;
    const float fade = t.hint_t < kHintFade ? t.hint_t / kHintFade : 1;
    const float c = std::fmod(t.hint_t, kHintCycle);
    float lift = kHintLift;
    if (c < kHintDown) lift = kHintLift * (1 - ease(Ease::InQuad, c, kHintDown));
    else if (c < kHintDown + kHintUp) lift = kHintLift * ease(Ease::OutQuad, c - kHintDown, kHintUp);
    if (NodeAnim* a = scene_.anim(t.hint_stylus)) {
        a->oy = -lift;
        a->alpha = fade;
    }
    if (NodeAnim* a = scene_.anim(t.hint_shadow)) {
        const float off = 3 + lift * 0.5f;
        a->ox = off;
        a->oy = -lift + off / 2 + 1;
        a->alpha = fade * 0.28f * (1 - lift / 40);
    }
    if (NodeAnim* a = scene_.anim(t.hint_ripple)) {
        const float age = c - kHintDown;
        if (age >= 0 && age < kRippleTime) {
            const float k = age / kRippleTime;
            a->sx = a->sy = (0.1f + 1.5f * k) / kRippleBaked;
            a->alpha = fade * kRippleAlpha * (1 - k);
        } else {
            a->alpha = 0;
        }
    }
}

void LocationScreen::update_talk(float dt, const input::State& in) {
    Talk& t = talk_state_;
    // The bubble's pop in / out.
    if (t.bubble_t >= 0) {
        t.bubble_t += dt;
        const float k = t.bubble_t < kSpeechPop ? t.bubble_t / kSpeechPop : 1;
        if (NodeAnim* a = scene_.anim(t.bubble_node >= 0 ? t.bubble_node : bubble_)) {
            const float e = ease(t.bubble_in ? Ease::OutBack : Ease::InBack, k, 1);
            a->group_alpha = t.bubble_in ? e : 1 - e;
            a->sx = a->sy = t.bubble_in ? 0.8f + 0.2f * e : 1 - 0.2f * e;
            if (a->group_alpha < 0) a->group_alpha = 0;
            if (a->group_alpha > 1) a->group_alpha = 1;
        }
        if (k >= 1) t.bubble_t = -1;
    }
    if (!t.active) return;
    // A tap (letting go anywhere on the bottom screen, the PC's mouse up) or A:
    // the rest of the line at once, then on.
    // (A touch that picked up a gift isn't a tap on her line.)
    const bool tap = !t.fresh && ((!in.touch.down && was_touching_ && !gift_touch_) || (in.pressed & input::kA));
    t.fresh = false;
    // A passive line (her greeting, a reaction on its own: her line read
    // with passive true, only a leaving girl's made skippable) doesn't listen
    // for a skip: it reads on (else a tap in her greeting ends it and
    // the tap hint follows, over the menu).
    const bool passive = passive_line();
    if (t.line) {
        update_tap_hint(0, false); // (no hint while a line reads)
        const int len = char_count(t.text);
        t.t += dt;
        const float read = t.seconds > 0 ? (t.t < t.seconds ? t.t / t.seconds : 1) : 1;
        // Her line each frame: the read position, the expressions it has reached, the mouth.
        int at = static_cast<int>(std::lround(static_cast<float>(len) * read));
        at = at < 0 ? 0 : at > len - 1 ? (len > 0 ? len - 1 : 0) : at;
        scene_.set_text_reveal(t.label_node, at);
        const auto& ex = t.line->expressions;
        Girl& g = speaker();
        if (t.expression + 1 < static_cast<int>(ex.size()) && at >= ex[static_cast<std::size_t>(t.expression + 1)].at) {
            const TalkExpression& e = ex[static_cast<std::size_t>(t.expression + 1)];
            g.change_expression(e.type, true, e.eyes, e.mouth);
            if (e.close_eyes) g.close_eyes();
            ++t.expression;
        }
        g.set_read_index(at);
        // Boops (the voice set to boops): one at most every 0.064 s, on a
        // letter or digit at the read position.
        t.boop_t += dt;
        if (t.boop_t >= 0.064f) {
            t.boop_t = 0;
            if (sounds_ && settings_->voice == VoiceMode::Boops) {
                const char* p = t.text.c_str();
                for (int k = 0; k < at && *p; ++k) {
                    ++p;
                    while ((*p & 0xC0) == 0x80) ++p; // the rest of a UTF-8 character
                }
                if (std::isalnum(static_cast<unsigned char>(*p))) sounds_->play_boop();
            }
        }
        if (tap && !passive) {
            // Her line skipped: her voice stops with the skip; the prompt
            // then waits for a tap, as the PC's does (a question's answers
            // included).
            if (sounds_) sounds_->stop_voice("skipped");
            line_read(false, false);
        }
        else if (read >= 1) line_read(true, true);
        return;
    }
    update_tap_hint(dt, t.prompt && t.prompt_t >= kHintDelay);
    if (t.prompt) {
        // Waiting for a tap (the PC's prompt; the tap hint shows after kHintDelay).
        t.prompt_t += dt;
        if (tap) line_proceed();
        return;
    }
    if (t.proceed >= 0) {
        t.proceed -= dt;
        if (tap || t.proceed <= 0) line_proceed();
    }
}

// ---- Talk With Her's answers (as the PC's) -----------------------------------------

namespace {
constexpr float kAnswerStagger = 0.125f;  // the answers shown / hidden: one every 0.125 s
constexpr float kAnswerTime = 0.25f;      // alpha (linear) and 32 units (out / in cubic)
constexpr float kAnswerFrom = 32.0f;
// More than three answers (the opening's five places): the stack at 1.18x
// from y 24 px, its text at 1.6 (the three-answer layout's 1.15 otherwise).
constexpr float kFiveY = 24.0f, kFiveScale = 1.18f, kFiveLabel = 1.6f / 1.15f;
// The reward (GiveItemGiftEnergyTrail; GirlEnergySurgeGiveItem, TokenEnergySplash):
constexpr float kGiftZoneX = 948, kGiftZoneY = 480;  // Unity global (1200 x 900, y up)
constexpr float kTintIn = 0.2f, kTintOut = 0.5f;     // her energy surge, 0.5 s: 0.4 of it in, all of it out
constexpr float kTint[3] = {1.0f, 0x52 * 2 / 255.0f, 1.0f}; // #F65298 x 2, clamped
constexpr float kPopRise = 64, kPopTime = 1.25f;     // the pop label
} // namespace

void LocationScreen::setup_answers() {
    Answers& a = answers_;
    a = Answers{};
    a.window = scene_.find_path("UIWindows/TalkWindow");
    a.container = scene_.find_path("UIWindows/TalkWindow/TalkOptionsContainer");
    scene_.place(a.container, &a.place_x, &a.place_y, &a.place_scale);
    for (int i = 0; i < Answers::kMax; ++i) {
        char p[96];
        std::snprintf(p, sizeof p, "UIWindows/TalkWindow/TalkOptionsContainer/TalkOption%d", i);
        a.option[i] = scene_.find_path(p);
        a.label[i] = scene_.find_child(a.option[i], "TalkOptionLabel");
        if (NodeAnim* n = scene_.anim(a.option[i])) a.base_y[i] = n->y;
        if (NodeAnim* n = scene_.anim(a.label[i])) a.label_sx[i] = n->sx, a.label_sy[i] = n->sy;
    }
    scene_.set_hidden(a.window, true);
}

void LocationScreen::show_answers(const TalkStep& step) {
    // The talk window: the step's options, shuffled unless it keeps their
    // order, each with its text (the female player's when it has one).
    Answers& a = answers_;
    a.step = &step;
    const int n = static_cast<int>(step.options.size()) < Answers::kMax ? static_cast<int>(step.options.size()) : Answers::kMax;
    a.count = n;
    for (int i = 0; i < Answers::kMax; ++i) a.order[i] = i;
    // The five layout for more than three (the layout's for three).
    const bool five = n > 3;
    scene_.set_place(a.container, a.place_x, five ? kFiveY : a.place_y, five ? kFiveScale : a.place_scale);
    if (!step.keep_order) {
        // The PC's shuffle: from the end, each with one at or before it.
        for (int i = n - 1; i > 0; --i) {
            const int j = random_.range(0, i + 1);
            const int k = a.order[i];
            a.order[i] = a.order[j];
            a.order[j] = k;
        }
    }
    const bool female = game_gender_ == 1; // (the live gender: Settings changes it at once)
    for (int i = 0; i < Answers::kMax; ++i) {
        scene_.set_hidden(a.option[i], i >= n);
        if (NodeAnim* l = scene_.anim(a.label[i])) {
            l->sx = a.label_sx[i] * (five ? kFiveLabel : 1);
            l->sy = a.label_sy[i] * (five ? kFiveLabel : 1);
        }
        if (i >= n) continue;
        const TalkOption& o = step.options[static_cast<std::size_t>(a.order[i])];
        scene_.set_text(a.label[i], female && !o.text2.empty() ? o.text2.c_str() : o.text.c_str());
        looks_.apply(a.option[i], ButtonState::Normal);
    }
    for (int i = 0; i < Answers::kMax; ++i) {
        if (NodeAnim* n = scene_.anim(a.option[i])) {
            n->group_alpha = 0;
            n->y = a.base_y[i] + kAnswerFrom;
        }
    }
    scene_.set_hidden(a.window, false);
    a.t = 0;
    a.out_t = -1;
    a.pressed = -1;
}

void LocationScreen::choose_answer(int slot) {
    // An answer picked: the window goes; the best one pays, another plays
    // the bad choice's sound; its steps go on.
    Answers& a = answers_;
    if (!a.step) return;
    const TalkStep& step = *a.step;
    const int chosen = a.order[slot];
    if (sounds_) sounds_->play_sound(scene_.node_sound(a.option[slot], formats::NodeSoundKind::ButtonClick));
    particles_.click(a.option[slot], true, static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_));
    a.t = -1;
    a.out_t = 0;
    a.step = nullptr;
    if (date_choice_.shown && &step == &date_choice_.step) {
        // A date place picked: that place.
        date_choice_.shown = false;
        if (chosen < static_cast<int>(date_choice_.places.size())) go_on_date(date_choice_.places[static_cast<std::size_t>(chosen)]);
        return;
    }
    if (step.has_best) {
        if (chosen == 0) add_hunie(her_reward(kBestAnswerHunie));
        else {
            platform::log("talk: not the best answer");
            if (sounds_) sounds_->play_ui("UIGirl.talkBadChoiceSound");
        }
    }
    talk_state_.stack.push_back({&step.options[static_cast<std::size_t>(chosen)].steps, -1});
    talk_step();
}

void LocationScreen::update_answers(float dt, const input::State& in) {
    Answers& a = answers_;
    if (date_choice_.pending) {
        // Her places, once the action menu has finished hiding.
        constexpr float kMenuGone = (Menu::kButtons - 1) * kMenuStagger + kMenuDrop;
        if (travel_.state != Travel::State::None) {
            date_choice_.pending = date_choice_.shown = false; // (left meanwhile)
        } else if (menu_.out_t < 0 || menu_.out_t >= kMenuGone) {
            date_choice_.pending = false;
            show_answers(date_choice_.step);
        }
    }
    if (date_choice_.shown && a.t >= 0 && travel_.state != Travel::State::None) {
        // Left for somewhere else (the Girl Finder) with the places up: they go.
        date_choice_.shown = false;
        a.t = -1;
        a.out_t = 0;
        a.step = nullptr;
        a.pressed = -1;
    }
    if (a.t >= 0) {
        // Shown: each option in turn, up 32 units into place.
        a.t += dt;
        for (int i = 0; i < a.count; ++i) {
            NodeAnim* n = scene_.anim(a.option[i]);
            if (!n) continue;
            const float ti = a.t - i * kAnswerStagger;
            n->group_alpha = progress(ti, 0, kAnswerTime, Ease::Linear);
            n->y = a.base_y[i] + kAnswerFrom * (1 - progress(ti, 0, kAnswerTime, Ease::OutCubic));
        }
        // A press: the PC's hover look while the finger is down, chosen on
        // letting go over the same option.
        const float tx = static_cast<float>(in.touch.x), ty = static_cast<float>(in.touch.y);
        auto which = [&](int node) {
            for (int i = 0; i < a.count; ++i) {
                if (node >= 0 && node == a.option[i]) return i;
            }
            return -1;
        };
        const bool shown = a.t >= (a.count - 1) * kAnswerStagger + kAnswerTime;
        if (in.touch.down && !was_touching_ && shown && a.pressed < 0) {
            const int i = which(scene_.hit_test(gfx::Screen::Bottom, tx, ty));
            if (i >= 0) {
                a.pressed = i;
                looks_.apply(a.option[i], ButtonState::Over);
            }
        } else if (!in.touch.down && was_touching_ && a.pressed >= 0) {
            const int i = a.pressed;
            a.pressed = -1;
            looks_.apply(a.option[i], ButtonState::Normal);
            if (which(scene_.hit_test(gfx::Screen::Bottom, static_cast<float>(last_touch_x_), static_cast<float>(last_touch_y_))) == i) {
                choose_answer(i);
            }
        }
    } else if (a.out_t >= 0) {
        // Hidden: each option in turn, up 32 units and out.
        a.out_t += dt;
        bool done = true;
        for (int i = 0; i < a.count; ++i) {
            NodeAnim* n = scene_.anim(a.option[i]);
            if (!n) continue;
            const float ti = a.out_t - i * kAnswerStagger;
            n->group_alpha = 1 - progress(ti, 0, kAnswerTime, Ease::Linear);
            n->y = a.base_y[i] - kAnswerFrom * progress(ti, 0, kAnswerTime, Ease::InCubic);
            if (ti < kAnswerTime) done = false;
        }
        if (done) {
            a.out_t = -1;
            scene_.set_hidden(a.window, true);
        }
    }
}

// ---- Her stats, the hunie, the reward -------------------------------------------------

int LocationScreen::her_reward(float base) const {
    return unity_round_to_int(base * (1.0f + static_cast<float>(her_.unique_gifts) * 0.5f) *
                              (1.0f + static_cast<float>(her_.inebriation) * 0.1f));
}

void LocationScreen::add_hunie(int amount) {
    // The player's hunie (0 .. 99,999): the label counts to it; the reward
    // shows at her with the amount.
    const int before = her_.hunie;
    her_.hunie = her_.hunie + amount > 99999 ? 99999 : her_.hunie + amount;
    her_.from = her_.shown;
    her_.count_t = 0;
    const float units = static_cast<float>(her_.hunie - before);
    her_.count_seconds = units * 0.05f < 2.5f ? units * 0.05f : 2.5f;
    play_reward(amount);
    platform::log("talk: +%d hunie (%d)", amount, her_.hunie);
    if (sounds_) sounds_->play_ui("UIGirl.extraResourceFlourishSound");
}

void LocationScreen::set_money(int money) {
    // The player's money: 0 .. 99,999; the label counts to it
    // (0.05 s a unit, 2.5 s at most, as the PC's counting labels).
    const int to = money < 0 ? 0 : money > 99999 ? 99999 : money;
    const float units = static_cast<float>(to > her_.money ? to - her_.money : her_.money - to);
    her_.money = to;
    her_.money_from = her_.money_shown;
    her_.money_t = 0;
    her_.money_seconds = units * 0.05f < 2.5f ? units * 0.05f : 2.5f;
}

void LocationScreen::update_money_label(float dt) {
    if (her_.money_t < 0) return;
    her_.money_t += dt;
    const float k = her_.money_seconds > 0 ? (her_.money_t < her_.money_seconds ? her_.money_t / her_.money_seconds : 1) : 1;
    const float v = her_.money_from + (static_cast<float>(her_.money) - her_.money_from) * k;
    const int label = scene_.find("MoneyLabel");
    if (static_cast<int>(v) != static_cast<int>(her_.money_shown) || k >= 1) {
        scene_.set_text(label, currency(static_cast<int>(k >= 1 ? her_.money : v)).c_str());
    }
    her_.money_shown = v;
    // The PC's counting label: a tick each time it has counted 2 more.
    const int now = static_cast<int>(k >= 1 ? her_.money : v);
    if (std::abs(now - her_.money_ticked) >= 2) {
        her_.money_ticked = now;
        if (sounds_) sounds_->play_sound(scene_.node_sound(label, formats::NodeSoundKind::LabelTick));
    }
    if (k >= 1) her_.money_t = -1;
}

void LocationScreen::update_hunie_label(float dt) {
    if (her_.count_t < 0) return;
    her_.count_t += dt;
    const float k = her_.count_seconds > 0 ? (her_.count_t < her_.count_seconds ? her_.count_t / her_.count_seconds : 1) : 1;
    const float v = her_.from + (static_cast<float>(her_.hunie) - her_.from) * k;
    if (static_cast<int>(v) != static_cast<int>(her_.shown) || k >= 1) {
        scene_.set_text(scene_.find("HunieLabel"), currency(static_cast<int>(k >= 1 ? her_.hunie : v)).c_str());
    }
    her_.shown = v;
    // The PC's counting label: a tick each time it has counted 2 more.
    const int now = static_cast<int>(k >= 1 ? her_.hunie : v);
    if (std::abs(now - her_.ticked) >= 2) {
        her_.ticked = now;
        if (sounds_) sounds_->play_sound(scene_.node_sound(scene_.find("HunieLabel"), formats::NodeSoundKind::LabelTick));
    }
    if (k >= 1) her_.count_t = -1;
}

void LocationScreen::setup_meters() {
    static const char* const kPaths[3] = {
        "GirlUI/GirlStatsUI/GirlLiveStats/GirlLiveStatsRelationship/GirlLiveStatsRelationshipMeter/GirlLiveStatsRelationshipMeter%d",
        "GirlUI/GirlStatsUI/GirlLiveStats/GirlLiveStatsAppetite/GirlLiveStatsAppetiteContainer/GirlLiveStatsAppetiteMeter%d",
        "GirlUI/GirlStatsUI/GirlLiveStats/GirlLiveStatsInebriation/GirlLiveStatsInebriationContainer/GirlLiveStatsInebriationMeter%d"};
    for (int m = 0; m < 3; ++m) {
        meter_on_[m] = -1;
        for (int k = 0; k < meter_count_[m]; ++k) {
            char p[160];
            std::snprintf(p, sizeof p, kPaths[m], k);
            meters_[m][k] = scene_.find_path(p);
            const NodeAnim* a = scene_.anim(meters_[m][k]);
            meter_scale_[m][k] = a ? a->sx : 1;
        }
    }
}

void LocationScreen::refresh_meters(bool animate) {
    // Her stats panel: a meter on for each heart, food or drink she has.
    // A change: from the last, each 0.1 s apart, alpha and scale (to half
    // size, in back; or back, out back) over 0.2 s; at once otherwise.
    const int value[3] = {her_.relationship, her_.appetite, her_.inebriation};
    for (int m = 0; m < 3; ++m) {
        const int on = value[m];
        const int was = meter_on_[m];
        meter_on_[m] = on;
        int step = 0;
        auto set = [&](int k, bool lit) {
            NodeAnim* a = scene_.anim(meters_[m][k]);
            if (!a) return;
            const float base = meter_scale_[m][k];
            // (A change while the last still runs: the last stops where it is.)
            for (Tweens::Handle& h : meter_tween_[m][k]) {
                if (h && tweens_.alive(h)) tweens_.kill(h);
                h = 0;
            }
            if (!animate || was < 0) {
                a->alpha = lit ? 1.0f : 0.0f;
                a->sx = a->sy = base;
                return;
            }
            TweenParams p;
            p.duration = 0.2f;
            p.delay = static_cast<float>(step) * 0.1f;
            p.ease = lit ? Ease::OutSine : Ease::InSine;
            const float alpha = lit ? 1.0f : 0.0f;
            meter_tween_[m][k][0] = tweens_.to(&a->alpha, 1, &alpha, p);
            p.ease = lit ? Ease::OutBack : Ease::InBack;
            const float sc[2] = {lit ? base : base * 0.5f, lit ? base : base * 0.5f};
            meter_tween_[m][k][1] = tweens_.to(&a->sx, 2, sc, p);
            ++step;
        };
        if (!animate || was < 0) {
            for (int k = 0; k < meter_count_[m]; ++k) set(k, k < on);
        } else if (on > was) {
            for (int k = was; k < on && k < meter_count_[m]; ++k) set(k, true);
        } else {
            for (int k = (was < meter_count_[m] ? was : meter_count_[m]) - 1; k >= on && k >= 0; --k) set(k, false);
        }
    }
}

void LocationScreen::setup_reward() {
    Reward& r = reward_;
    r.t = -1;
    r.parts.clear();
    for (int i = 0; i < 50; ++i) {
        char n[24];
        std::snprintf(n, sizeof n, "RewardSurge%d", i);
        r.surge[i] = scene_.find(n);
        scene_.set_hidden(r.surge[i], true);
    }
    for (int i = 0; i < 12; ++i) {
        char n[24];
        std::snprintf(n, sizeof n, "RewardSplash%d", i);
        r.splash[i] = scene_.find(n);
        scene_.set_hidden(r.splash[i], true);
    }
    r.pop = scene_.find("RewardPop");
    scene_.set_hidden(r.pop, true);
    r.container = scene_.find_path("Girl/GirlContainer");
}

void LocationScreen::play_reward(int hunie) {
    // An energy trail's end: at her gift zone, the splash and the surge's hearts,
    // her flash, the pop label. Placed and sized with her container (Girl Scale).
    Reward& r = reward_;
    if (r.container < 0) return;
    float ox = 0, oy = 0;
    scene_.screen_position(r.container, &ox, &oy);
    r.girl_scale = settings_->girl_full_hair ? 1.08f : 1.2f;
    r.px = 0.266667f * r.girl_scale;
    r.cx = ox + kGiftZoneX * r.px;
    r.cy = oy + (900 - kGiftZoneY) * r.px;
    r.t = 0;
    r.emit_t = 0;
    r.parts.clear();
    // TokenEnergySplash: 12 at once, a circle of 20, every way, (40 +-9) x 10
    // units/s, drag 2, 400 units/s2 down, alpha 0.75 +-0.1 -> 0, scale 0.4 +-0.075
    // -> 0.2 +-0.075, 0.64 s.
    for (int i = 0; i < 12; ++i) {
        Reward::Particle p;
        p.node = r.splash[i];
        p.splash = true;
        const float a = random_.range(0.0f, 6.2831853f), rad = random_.range(1.0f, 20.0f);
        const float dir = random_.range(0.0f, 6.2831853f), v = random_.range(31.0f, 49.0f) * 10;
        p.x = std::cos(a) * rad;
        p.y = std::sin(a) * rad;
        p.vx = std::cos(dir) * v;
        p.vy = std::sin(dir) * v;
        p.life = 0.64f;
        p.a0 = random_.range(0.65f, 0.85f);
        p.s0 = random_.range(0.325f, 0.475f);
        p.s1 = random_.range(0.125f, 0.275f);
        r.parts.push_back(p);
    }
    char text[32];
    std::snprintf(text, sizeof text, "+%d Hunie", hunie);
    scene_.set_text(r.pop, text);
}

void LocationScreen::update_reward(float dt) {
    Reward& r = reward_;
    if (r.t < 0) return;
    r.t += dt;
    // GirlEnergySurgeGiveItem: 2 every 0.02 s for 0.72 s, in a box of +-150 x
    // +-300 units, up 90 +-10 degrees, (12 +-5) x 10 units/s, alpha 0.5 +-0.1 -> 0,
    // scale 0.75 +-0.125 -> 1 +-0.125, 0.75 +-0.125 s; a node from the pool.
    while (r.emit_t <= r.t && r.emit_t <= 0.72f) {
        for (int k = 0; k < 2; ++k) {
            int node = -1;
            for (int tries = 0; tries < 50 && node < 0; ++tries) {
                const int i = random_.range(0, 50);
                bool used = false;
                for (const Reward::Particle& p : r.parts) used = used || p.node == r.surge[i];
                if (!used) node = r.surge[i];
            }
            if (node < 0) break; // all 50 alive
            Reward::Particle p;
            p.node = node;
            p.born = r.emit_t;
            p.x = random_.range(-150.0f, 150.0f);
            p.y = random_.range(-300.0f, 300.0f);
            const float dir = random_.range(80.0f, 100.0f) * 0.0174533f, v = random_.range(7.0f, 17.0f) * 10;
            p.vx = std::cos(dir) * v;
            p.vy = std::sin(dir) * v;
            p.life = random_.range(0.625f, 0.875f);
            p.a0 = random_.range(0.4f, 0.6f);
            p.s0 = random_.range(0.625f, 0.875f);
            p.s1 = random_.range(0.875f, 1.125f);
            r.parts.push_back(p);
        }
        r.emit_t += 0.02f;
    }
    // Every particle: up (y up in the PC's units), its alpha and scale by its age.
    for (std::size_t i = 0; i < r.parts.size();) {
        Reward::Particle& p = r.parts[i];
        const float age = r.t - p.born;
        if (age >= p.life) {
            scene_.set_hidden(p.node, true);
            r.parts.erase(r.parts.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        float x = p.x + p.vx * age, y = p.y + p.vy * age;
        if (p.splash) {
            const float d = (1 - std::exp(-2 * age)) / 2; // drag 2
            x = p.x + p.vx * d;
            y = p.y + p.vy * d - 0.5f * 400 * age * age;
        }
        const float f = age / p.life;
        scene_.set_hidden(p.node, false);
        scene_.set_place(p.node, r.cx + x * r.px, r.cy - y * r.px, (p.s0 + (p.s1 - p.s0) * f) * r.girl_scale);
        if (NodeAnim* a = scene_.anim(p.node)) a->alpha = p.a0 * (1 - f);
        ++i;
    }
    // Her flash: to the tint in 0.2 s (in-out sine), back over 0.5 s.
    if (NodeAnim* g = scene_.anim(r.container)) {
        float k = 0;
        if (r.t < kTintIn) k = ease(Ease::InOutSine, r.t, kTintIn);
        else if (r.t < kTintIn + kTintOut) k = 1 - ease(Ease::InOutSine, r.t - kTintIn, kTintOut);
        for (int c = 0; c < 3; ++c) g->tint[c] = 1 + (kTint[c] - 1) * k;
    }
    // The pop label: from (0.25, 0.8) to 1 in 0.25 s (out back), alpha to 0.9
    // (out sine) and out from 1.0 s, up 64 units over 1.25 s (out cubic).
    if (r.t < kPopTime) {
        const float g = ease(Ease::OutBack, r.t < 0.25f ? r.t : 0.25f, 0.25f);
        float alpha = 0.9f * ease(Ease::OutSine, r.t < 0.25f ? r.t : 0.25f, 0.25f);
        if (r.t > 1.0f) alpha *= 1 - ease(Ease::InSine, r.t - 1.0f, 0.25f);
        const float rise = kPopRise * ease(Ease::OutCubic, r.t, kPopTime);
        scene_.set_hidden(r.pop, false);
        scene_.set_place(r.pop, r.cx, r.cy - rise * r.px, r.girl_scale);
        if (NodeAnim* a = scene_.anim(r.pop)) {
            a->sx = 0.25f + 0.75f * g;
            a->sy = 0.8f + 0.2f * g;
            a->alpha = alpha;
        }
    } else {
        scene_.set_hidden(r.pop, true);
    }
    if (r.t >= kPopTime && r.parts.empty() && r.emit_t > 0.72f) {
        r.t = -1;
        if (NodeAnim* g = scene_.anim(r.container)) g->tint[0] = g->tint[1] = g->tint[2] = 1;
    }
}

} // namespace nectar::core
