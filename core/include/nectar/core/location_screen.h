#pragma once
// The game's scene: Continue on a started slot opens the slot's location at
// its time of day with its current girl, on the PC's converted Stage
// (layouts/location.txt); the clock and money are labels from the save.
// The bottom screen holds the game's own UI: the action menu, Talk With
// Her's answers, the gift row, the HunieBee phone and the date's grid.

#include "nectar/core/gift_column.h"
#include "nectar/core/item_bubble.h"
#include "nectar/core/gallery_screen.h"
#include "nectar/core/girl_finder_app.h"
#include "nectar/core/messages_app.h"
#include "nectar/core/profile_app.h"
#include "nectar/core/traits_app.h"
#include "nectar/core/puzzle_view.h"
#include "nectar/core/swipe.h"
#include "nectar/core/particles.h"
#include "nectar/core/settings_app.h"
#include "nectar/core/button_looks.h"
#include "nectar/core/girl.h"
#include "nectar/core/save_store.h"
#include "nectar/core/scene.h"
#include "nectar/core/settings.h"
#include "nectar/core/talk.h"
#include "nectar/core/tween.h"
#include "nectar/core/unity_random.h"
#include "nectar/platform/gfx.h"
#include "nectar/platform/input.h"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace nectar::core {

class Sounds;
class EffectTable;

class LocationScreen {
public:
    LocationScreen(Settings* settings, SaveStore* store) : settings_(settings), store_(store) {}
    void set_sounds(Sounds* sounds) { sounds_ = sounds; }
    void set_effects(const EffectTable* effects) { effects_ = effects; }
    LocationScreen(const LocationScreen&) = delete;
    LocationScreen& operator=(const LocationScreen&) = delete;

    // Continue: the slot's girl at its location and time, in her look
    // from the save, behind the black; then the PC's travel card and arrival.
    // Call after gfx::begin_frame. The slot must be started.
    bool open_game(int slot, char* error, std::size_t error_size);
    bool in_game() const { return active_ && mode_ == Mode::Game; }
    void close();
    bool active() const { return active_; }

    void update(float dt, const input::State& in);
    void between_frames(); // after gfx::begin_frame: the background's loads
    void draw(gfx::Screen screen);
    Scene& scene() { return scene_; }
    // True once when a girl's art failed to load (the game can't go on):
    // the app closes it and shows the title.
    bool take_close_request();
    // True once when Screen View was changed in the phone's Settings (saved):
    // the app sets the screen mode before gfx::begin_frame; between_frames
    // then loads the top screen's art for it, the game as it was.
    bool take_screen_mode_request();
    // START's menu: it opens once arrived (not through a travel or
    // its card); while it's up the game stands still and her voice waits.
    bool menu_allowed() const;
    void set_menu_paused(bool paused);
    int bottom_background() const { return bottom_background_node_; }

private:
    struct Button {
        float x, y, w, h;
        const char* label;
    };
    enum class Mode { Game }; // (the only mode)
    // The scene, data, girl and location (both ways in); false with `error`.
    bool load(int girl_id, int location_id, char* error, std::size_t error_size);
    // Its two parts: the scene and the location (what the card needs), and the
    // girl (girls.txt, her art).
    bool load_location(int location_id, char* error, std::size_t error_size);
    bool load_girl(int girl_id, char* error, std::size_t error_size);
    void finish_game_load();  // Continue: the girl and background behind the card
    void load_background();   // the wanted background, if not loaded
    void set_girl_picture();
    void show_daytime(int daytime);
    // The travel card and the arrival (Continue's form), on the PC's timings.
    struct Card {
        bool active = false;
        float t = 0;
        int overlay = -1, mid_bar = -1, day = -1, time = -1, location = -1;
        int girl = -1, stats = -1, backgrounds = -1;
        float day_y = 0, time_y = 0, location_y = 0, girl_x = 0;
        bool ready = false;   // the girl has loaded
        bool music = false;   // the place's music has started (the PC starts it from the card)
        float ready_at = 0;   // when (card time)
        // Travel's card (the PC's travel transition): the old day, time and place
        // first, each that changes swapped for the new; all still at `full`.
        bool travel = false;
        float full = 0;
        int day_label = -1, time_label = -1, saved_note = -1;
        std::string to_day, to_time, to_place;
        bool day_changes = false, time_changes = false, place_changes = false;
        bool day_swapped = false, time_swapped = false, place_swapped = false;
        bool saved = false;
        // A date's title bar (which date it is and her name): in at 1.5 s, up
        // 16 (0.25 s, out sine).
        int title = -1, title_label = -1;
        float title_y = 0;
        bool titled = false;
    };
    void start_card(int minutes);
    void update_card(float dt);
    void set_labels(int minutes, int money, int hunie);

    // The game's bottom screen: the bottom row (the gift
    // slots and the HunieBee tab) and giving an item (as the PC's girl panel
    // does it): hold an item from a slot and the gift bubble slides down
    // from the top; drop it there to give it.
    struct Gifts {
        static constexpr int kSlots = 6;
        int root = -1;            // GirlUIItems
        int slot[kSlots] = {-1, -1, -1, -1, -1, -1};
        int icon[kSlots] = {-1, -1, -1, -1, -1, -1};
        int item[kSlots] = {};    // item ids (the save's gift slots), 0 empty
        int bee = -1, bee_overlay = -1;
        int strip = -1;           // the checkered strip behind the bottom row
        bool shown = false;       // the bottom row in (show_gifts); the strip and tab only then
        int held = -1;            // the item under the finger
        int bubble = -1, body = -1, label = -1;
        int holding = -1;         // the slot held, or -1
        int returning = -1;       // the slot an item flies back to, or -1
        float x = 0, y = 0;       // the finger (bottom px)
        float from_x = 0, from_y = 0, back_t = 0; // the flight back
        float given_t = -1;       // the given item's fade (seconds), or -1
        float bubble_t = 0;       // 0 (up) .. kBubbleSlide (down)
        float pop_t = 0;          // 0 .. kBubblePop: the finger over it
        float overlay = 0;        // the HunieBee tab's dimming (the phone locked)
        float reveal = 0;         // 0 .. 1: the bottom screen after the arrival
        // The item bubble (the PC's item tooltip) over the bottom row
        // while an item is held: its pieces, labels and state.
        float info_t = 0;         // the show (0.25 s) / hide (0.125 s) tween's time
        bool info_shown = false;  // showing (or tweening in); false: hidden or tweening out
    };
    // An item of items.txt.
    struct ItemDef {
        int id = 0, type = 0, subtype = 0, value = 0;
        std::string icon, name, desc;
        int cost = 0;           // the store price (items.txt store)
        std::string short_name; // its short name, if it has one
        int ability = -1;       // a date gift's ability (abilities.txt; items.txt ability)
    };
    const ItemDef* item_def(int id) const;

    // The action menu: the PC's action menu window on
    // the bottom screen, shown after the arrival as the PC shows it.
    struct Menu {
        static constexpr int kButtons = 6;
        int window = -1;
        int button[kButtons] = {-1, -1, -1, -1, -1, -1};
        int icon[kButtons] = {-1, -1, -1, -1, -1, -1};
        int label[kButtons] = {-1, -1, -1, -1, -1, -1};
        int sub[kButtons] = {-1, -1, -1, -1, -1, -1};
        float base_y[kButtons] = {};
        int action[kButtons] = {}, subtitle[kButtons] = {}; // each button's action and its sub-label's kind
        bool enabled[kButtons] = {true, true, true, true, true, true};
        float t = -1;     // the show's time (the PC's show tween); -1: not shown
        float out_t = -1; // the hide's time (the PC's hide tween); -1: not hiding
        int pressed = -1; // the button held down
    };
    void setup_menu();                  // after the scene's load
    void refresh_menu();                // the sub-labels, as the PC's buttons refresh them
    void update_menu(float dt, const input::State& in);

    // The HunieBee phone: the HunieBee tab slides it up from below at the bottom
    // screen's full width (the PC's phone opening: 0.5 s, out cubic; closing in
    // cubic), its top rising onto the top screen, its case taking the bottom
    // row's background; the top screen dimmed (to 0.5 in 0.25 s), the music
    // at a quarter, its sounds. While it's open the rest of the screen waits.
    struct Phone {
        enum class State { Closed, Opening, Open, Closing };
        State state = State::Closed;
        float t = 0;
        int root = -1, top_strip = -1, case_strip = -1, dim = -1;
        int scroller = -1, background = -1, tab = -1;
        float scroller_x = 0, scroller_y = 0;
        float drift_t = 0; // the PC's phone: a step every 0.03 s
        int drift = 0;     // 0..99 units
        bool tab_pressed = false;
        bool tab_on_letter = false; // pressed on the unread text's letter: Messages
        // The apps: the header's arrows go through the PC's seven (Nectar's own).
        int label = -1, icons = -1, color = -1, arrow[2] = {-1, -1};
        int arrow_pressed = -1; // 0 left, 1 right
        // The header: the bar at the bottom screen's
        // top, the title and symbols on it (each app's grey symbols), all in
        // the app's colour; on her profile the title's copy on the top screen
        // (its bar, title, symbols and the frame's rims beside it).
        int bar = -1, header = -1;
        int bar_top = -1, title_top = -1, icon_top = -1, sides[2] = {-1, -1};
        int app_icons[7] = {-1, -1, -1, -1, -1, -1, -1};
        int slots[6] = {-1, -1, -1, -1, -1, -1};
        int tab_overlay = -1;
        // The Settings app (SettingsApp; the title's carousel): its root,
        // the reload note (a root text, slid with the phone), a pressed button.
        int settings_root = -1, settings_note = -1, settings_pressed = -1;
        // The bottom row: 0 the Inventory's (the slots), 1 the others' (the
        // slots gone, the tab and case lower). `row` moves the tab and case,
        // `drop` the slots; each toward its target.
        float row = 0, drop = 0;
    };
    Phone phone_;
    // The app shown (an index into the PC's footer order), kept between
    // openings as the PC's phone keeps its active app; -1: not opened
    // yet this session (the PC's default, Girl Finder).
    int phone_app_ = -1;
    SettingsApp settings_app_;
    Swipe settings_swipe_; // its frames by swipes
    // The game's own settings (the save's difficulty and gender), from the
    // save; written back by commit_session.
    int game_difficulty_ = 1, game_gender_ = 0;
    bool screen_mode_request_ = false; // Screen View changed: the app sets the mode
    bool top_reload_ = false;          // between frames: the top's art for the new mode
    bool girl_art_reload_ = false;     // between frames: her art (the mod switched)
    bool girl_look_again_ = false; // with it, her look again (a Mods change: the strip on the new art)
    void update_settings_app(float dt, const input::State& in);
    void settings_action(SettingsApp::Action action);
    void reload_girl_art();
    // Girl Scale (Settings): her container at the layout's place (Default)
    // or Full Hair's; the layout's is kept at load.
    void apply_girl_scale();
    float girl_place_[3] = {0, 0, 1};
    bool girl_place_known_ = false;
    void show_app(int app);
    void place_row(float row, float drop);

    // The Inventory app (the PC's inventory app): the 30 slots in 2 pages of
    // 5 x 3 (Nectar's own),
    // the bottom row as its 6 equipment slots (gifts or date gifts, by its
    // header). Pressing an item picks it up (its icon left at 25%, the
    // slots that can't take it at half); let go over a slot that can, the
    // two swap (the PC's slot rule), else it flies back (0.2 s). Its
    // tooltip shows while the finger is over its own slot; held over a page
    // arrow 0.5 s, the page turns. A wrapped present opens when tapped. An
    // item the PC lets go (not misc or panties) can be tossed: the gift
    // bubble comes down as the toss box (Nectar's own).
    // Slot codes: 0..29 the inventory, 30..35 the bottom row.
    struct Inv {
        static constexpr int kSlots = 30, kPerPage = 15, kPages = 2, kRow = 6;
        int root = -1;
        int slot[kSlots] = {}, icon[kSlots] = {};
        int header = -1, tab_arrow[2] = {-1, -1}, page_arrow[2] = {-1, -1};
        int dot_on[kPages] = {}, dot_off[kPages] = {};
        int page = 0;
        int tab = 0; // 0 gifts, 1 date gifts (the PC's phone memory: kept while the game runs)
        // A press that acts on its release: 1 a page arrow, 2 a tab arrow, 3 a present.
        int down_kind = 0, down_index = -1;
        int from = -1;     // the slot picked up, or -1
        float x = 0, y = 0; // the finger (bottom px)
        int returning = -1; // the slot it flies back to, or -1
        float from_x = 0, from_y = 0, back_t = 0;
        float hover_t = 0;  // over a page arrow while holding
        int hover_side = 0;
        float info_t = 0;
        bool info_shown = false;
        // Tossable (not misc or panties): the toss box comes once the finger
        // leaves its slot. Its trash cans, the label's place for the box.
        bool toss = false;
        int toss_icon[2] = {-1, -1};
        float label_y = 0;
        // Pages by swipes (the page arrows only a faint hint at
        // an edge while an item is held there).
        Swipe swipe;
    };
    void place_pages(float offset); // the page shown moved by `offset` px, the other beside it
    void turn_page(int dir);        // a page on, sliding in from that side
    struct ItemEntry {
        int item = 0, present = 0;
    };
    Inv inv_;
    ItemEntry inventory_[Inv::kSlots];
    int date_gifts_[Inv::kRow] = {};
    // The date's column (the PC's date gift slots on its status bar, filled
    // from the date gifts as a date begins): a gift given
    // empties it here only; the date gifts are kept for the next date.
    int column_gifts_[Inv::kRow] = {};
    void setup_inventory();
    void fill_inventory();              // from the save (this session's after)
    void show_inventory(bool shown);
    void show_page(int page);
    void refresh_inventory();           // icons, the ghost, the slots that can't take it
    void refresh_bottom_row();          // the gifts, or the date gifts in the Inventory
    void update_inventory(float dt, const input::State& in);
    int inventory_slot_at(float x, float y) const;
    int& slot_item(int code);
    int slot_shown_item(int code);      // its present if wrapped
    int slot_node(int code) const;
    int slot_icon(int code) const;
    bool slot_accepts(int target, int from); // the PC's rule for what a slot takes
    void drop_effect(float x, float y);  // the drop's burst (QuickGlimerBurst)
    // The gift bubble's look: 0 the give line, 1 the toss
    // box, 2 the buy box ("Buy for <price>"), as dropped by the Inventory and
    // the Store.
    void box_look(int mode, int price);
    int box_mode_ = 0;
    std::string info_value_text_; // fill_item_bubble's value line ("" without one)
    int buy_icon_[2] = {-1, -1};
    bool over_toss(float x, float y) const;   // over the dropped box
    bool box_down(int mode) const;            // that box is down
    // A held item's tooltip and drop box (the Inventory's and the Store's):
    // the tooltip while the finger is over its own slot `src` (half-size
    // `half`), under it or over it as there's room; the box (`mode`) once
    // the finger has left the slot.
    void update_held_ui(float dt, bool holding, float x, float y, int src, float half, int mode, int price);
    bool inventory_busy() const {
        return inv_.from >= 0 || inv_.returning >= 0 || shop_.from >= 0 || shop_.returning >= 0 || trait_hold_.from >= 0 ||
               trait_hold_.returning >= 0;
    }

    // The Store app: the PC's store app, its 12 items of the tab in 4 x 3 (the oval at
    // the bottom switching Gifts, Unique Gifts, Food, Drinks). Holding an item
    // shows its tooltip (the price in green, or why it can't be bought);
    // dragged off its slot, the buy box comes down; dropped there it's
    // bought (as the PC's store buys it): into the gifts, or the
    // inventory when they're full; the slot sold out (Nectar's own).
    struct Store {
        static constexpr int kItems = 12, kTabs = 4;
        int root = -1;
        int item[kItems] = {}, slot[kItems] = {}, icon[kItems] = {}, slot_bg[kItems] = {}, star[kItems] = {},
            soldout[kItems] = {}, info[kItems] = {};
        int header = -1, arrow[2] = {-1, -1};
        int tab = 0; // the PC's phone memory: kept while the game runs
        int down_arrow = -1;
        int from = -1;
        float x = 0, y = 0;
        int returning = -1;
        float from_x = 0, from_y = 0, back_t = 0;
    };
    Store shop_;
    save::SaveGame::StoreEntry store_lists_[Store::kTabs][Store::kItems];
    void setup_store();
    void fill_store();
    void show_store(bool shown);
    void refresh_store();
    void update_store(float dt, const input::State& in);
    bool store_buyable(int k);          // room and munie, not sold out
    bool girl_takes(const ItemDef& it) const; // she takes it (the PC's rule)
    bool girls_full() const;
    bool inventory_full() const;
    bool add_inventory_item(int item); // as the PC adds one: the first empty slot (false: none)
    // Giving items in a scene (as the PC gives one): a gift
    // dropped on her bubble, by its type: taken (true) with its effect, her
    // line and the trail's end on her, or refused (false) with her line.
    bool give_item(int slot);
    void load_puzzle_abilities();      // abilities.txt once (the date gifts' and the gives' trails)
    void add_to_collection(int item);  // into her collection (the PC's rule)
    void remove_item(int item);        // as the PC removes one: from the inventory and the gift slots (a scene step)
    bool holding_item(int item) const; // in the inventory or a gift slot (the PC looks in both)
    // The Traits app (core/traits_app.h): the player's trait
    // levels (from the save), an item held (its tooltip; dragged off
    // its slot, the upgrade box), the pages swiped.
    TraitsApp traits_;
    // The date's puzzle: its view and the token definitions (puzzle.txt),
    // started and stopped between frames (its grid art loads then).
    PuzzleView puzzle_;
    std::vector<PuzzleTokenDef> puzzle_defs_;
    std::int64_t puzzle_last_us_ = 0, puzzle_worst_us_ = 0, puzzle_start_us_ = 0;  // the date's worst frame (log)
    bool puzzle_bound_ = false, puzzle_start_ = false, puzzle_stop_ = false;
    void start_puzzle();                // between frames
    void update_puzzle(float dt, const input::State& in);
    PuzzleExtras puzzle_extras_;        // the end's money label and sparkle (puzzle.txt)
    PuzzleAbilities puzzle_abilities_;  // the date gifts' abilities (abilities.txt)
    // The column's date gifts on a date: lifted from
    // their slots when the game allows, given on her bubble (the bottom
    // row's, down from the top of the screen), or back.
    void update_date_gifts(float dt, const input::State& in);
    void update_held_gift(float dt);    // the item under the finger, its flight back or fade, the bubble, the tab's dimming
    void say_alone(int reaction, int set); // the PC's triggered line with no scene: a line of the set, read on its own
    void bonus_sounds(int set);            // the bonus round's sounds (her set for them): a voice-only line of the set
    // The date (the PC's puzzle and travel rules
    // for a DATE location): Ask on Date picks her date place for the daytime and
    // travels there (her answer first); settled, her date greeting, the grid
    // in, the game; over, the notifier, the money rolling up as the status
    // rolls down, her goodbye, the grid away, the travel back (no greeting
    // there). Her level, the counts, her outfit and the money go into the
    // loaded save; the return's departure writes it.
    struct Date {
        // BonusFade and BonusPhoto: the bonus round's end (the PC's fade out,
        // then her photo the first time).
        enum class State : std::uint8_t { None, Travelling, Greeting, Playing, Ending, Jackpot, Valediction, Hiding, Returning, BonusFade, BonusPhoto };
        State state = State::None;
        int return_location = -1;   // where the date returns to
        bool victory = false, tutorial = false, go_bonus = false;
        bool first_bonus = false;   // her first bonus round won: her photo after the fade
        float fade_t = 0, fade_seconds = 8; // the fade out's clock and length (8 s her first bonus round, 10 s after)
        int money = 0;
        float bubble_out = -1;      // her bubble shrinks away 1 s after a line (as the PC's date does); -1 none
    } date_;
    int date_log_[4] = {-1, -1, -1, -1}; // the PC's log of date places: the one used, per daytime (this run's)
    bool skip_greeting_ = false;         // no greeting at the next arrival (as the PC skips it)
    bool in_date() const { return date_.state != Date::State::None; }
    // The date's column: the bottom row's 6 slots at the Gift Column side,
    // 1.1, with the date gifts (the PC's date gift slots), under the phone
    // slot once the phone's unlocked (7 even), else the 6 spread; and back to
    // the bottom row after.
    bool column_ = false;
    float column_slot_x_[Gifts::kSlots] = {}, column_slot_y_[Gifts::kSlots] = {}, column_slot_scale_[Gifts::kSlots] = {};
    void show_date_column(bool on);
    void place_date_slots(bool column); // the 6 slots in the column, or back in the bottom row
    // Gift Column (Settings): the column's side, its x (the slots'
    // middle) and its edges; applied to the board, checker, slots and phone slot.
    bool column_left() const;
    float column_x() const { return gift_column::x(column_left()); }
    float column_x0() const { return column_left() ? 0.0f : 271.0f; }
    float column_x1() const { return column_left() ? 49.0f : 320.0f; }
    void apply_gift_column();
    // The lasting effects (Nectar's own change from the PC, whose effects
    // sit on its status bar over a white back): the
    // PC's six effect slots at the top screen's right edge (the layout),
    // each the effect's gift icon over the gift slot's art at 65%, in and
    // out as the PC shows and hides them (0.5 s); and a gift given from the
    // column leaves its ghost there while its effect lasts, its tooltip
    // saying it's already active in place of the sentiment it needs.
    struct EffectSlots {
        static constexpr int kSlots = 6;
        int slot[kSlots] = {-1, -1, -1, -1, -1, -1};
        int icon[kSlots] = {-1, -1, -1, -1, -1, -1};
        float scale[kSlots] = {};   // the layout's
        int item[kSlots] = {};      // the effect's gift (item id), 0 none
        bool showing[kSlots] = {};  // in (or coming in); false: out (or going)
        float t[kSlots] = {};       // the show / hide tween's time (seconds)
    } effect_slots_;
    int given_[Gifts::kSlots] = {};       // the date gift given from each column slot this date (item id), 0 none
    int given_order_[Gifts::kSlots] = {}; // when it was given (1, 2, ...): the newest ghosts kept first
    int given_count_ = 0;
    int ghost_[Gifts::kSlots] = {};       // the ghost in each slot (item id), 0 none
    int ghost_peek_ = -1;                 // the ghost slot held (its tooltip), or -1
    bool peek_greyed_ = false;            // ghost_peek_ is a greyed gift's, not a ghost's
    void setup_effect_slots();
    void reset_effects();                 // a date's start and end: no effects shown, no ghosts
    void refresh_effects();               // the slots and the ghosts from the game's active effects
    void update_effect_slots(float dt);
    // The HunieBee on a date: the phone slot
    // opens it; the phone rises from the bottom and the bottom row (its
    // strip, the 6 slots with the date gifts, the tab) rises with it from
    // below the screen; the tab (or B) closes it, both lowering together,
    // the slots back to the column. The game stands still meanwhile.
    bool date_row_ = false;   // the row up with the phone
    // The Inventory, Store and Traits on a date (their Init when the game's
    // state isn't SIM): every slot and arrow disabled under the phone's
    // error overlay, the NotOnDate note (the PC's app error, with its
    // overlay at half; the Girl Finder uses the same box for its own notes).
    bool date_app_locked() const;
    void show_date_app_error(bool shown);
    float error_label_y_ = 0, error_background_y_ = 0; // the note box's label and box as laid out (the apps and the date lock raise them from here)
    float date_drop_ = 0;     // the row this far below its place (px), with the phone's rise and fall
    bool phone_slot_pressed_ = false;
    void show_date_row(bool on);
    void update_date_phone(const input::State& in);
    void ask_on_date();                  // the action menu's Ask Her Out
    void start_date();                   // the PC's puzzle start, at the arrival
    void date_grid_in();                 // the grid shown (her date greeting read)
    void date_complete();                // the puzzle over
    void date_valediction();             // her goodbye after the date
    void date_return();                  // the travel back from the date
    // The bonus round's end: the PC's fade out, her photo the
    // first time (the gallery's single-photo mode), then the morning after.
    void begin_bonus_fade();
    void update_bonus_end(float dt, const input::State& in);
    void open_bonus_photo();
    int bonus_location() const;      // the date place flagged for the bonus round (-1 none)
    int post_bonus_location() const; // the place flagged for after it (-1 none)
    // The secret girls (the PC's unlock check and
    // reveal): leaving a normal place for another, the girl
    // due takes the place of the one leaving; the ending with her.
    SecretDefs secrets_;             // girls.txt secrets
    std::vector<int> tossed_items_;  // item ids tossed this daytime (Momo's bag of fish)
    // Each girl's last line of each reaction set, kept for the game session
    // (the PC's per-girl dialog log): (girl, reaction id, set) -> line.
    std::map<long long, int> reaction_log_;
    bool ending_pending_ = false;    // the ending scene due
    bool alpha_mode_ = false;        // Alpha Mode, from the save (the twelfth panties): Hard locked, the alpha goals, the card's title

    // Button navigation: a pale frame (the gallery's, 2 px: layout
    // FocusEdge0..3) over the button or slot the D-pad is on, A pressing it
    // (a tap there, two frames); the stylus takes over as soon as it
    // touches. L / R the phone's tabs; ZL / ZR pages.
    struct Focus {
        int edge[4] = {-1, -1, -1, -1};
        int node = -1;    // what the frame is on (-1 none)
        bool shown = false;
        int tap = 0;      // a tap under way: 2 (the touch), 1 (its release)
        float tap_x = 0, tap_y = 0;
        // An edge roll under way: the row it left (its middle, px) and the way
        // it went; once the next page is up, the frame lands in that row at
        // the side it comes in from.
        int roll_dir = 0;
        float roll_y = 0, roll_wait = 0;
        // An item held by the buttons: the finger kept down at
        // `x, y` (its slot, then a place it can be let go), the place it's
        // on (-2 the drop zone, else a node), since when, a let-go asked.
        bool hold = false, release = false;
        // An info-only place looked at (A): the finger held on it (its
        // tooltip up) until A or B; then moved off it a frame, let go there.
        int peek = 0; // 0 none, 1 held on it, 2 moved off (let go next frame)
        // Nowhere to go a moment (an item flying back or settling): kept, not
        // reset, for this long; the last place's middle to find the nearest
        // if it's gone.
        float lost_t = 0, last_x = -1, last_y = -1;
        float peek_x = 0, peek_y = 0;
        int hold_home = -1, hold_at = -1;
        float hold_x = 0, hold_y = 0, home_x = 0, home_y = 0, at_t = 0;
    } focus_;
    // The board's cells as places for the frame: ids from kCellPlace (past
    // any node), kCellPlace + row * 8 + col.
    static constexpr int kCellPlace = 1 << 20;
    bool board_places() const;                          // the board takes the frame now (a date under way)
    bool item_place(int node);                          // a place whose item A picks up
    bool info_place(int node);                          // a place A only looks at (its tooltip kept until A / B)
    void hold_targets(std::vector<int>* out) const;     // where a held item can be let go (nodes; -2 the drop zone)
    bool hold_rect(int target, float* x0, float* y0, float* x1, float* y1) const;
    void setup_focus();
    bool menu_shown() const;                            // the action menu's buttons in and still
    void update_focus(float dt, input::State* in);      // before the screens' updates
    void focus_candidates(std::vector<int>* out) const; // what the D-pad can reach now
    bool focus_rect(int node, float* x0, float* y0, float* x1, float* y1) const;
    mutable std::map<int, int> focus_bg_; // a place's "...Background" child (its own box: not an icon over it), -1 none
    void place_focus_frame(float x0, float y0, float x1, float y1, float pad = 3.0f);
    int secret_girl_due_now();       // her id, or -1; sets ending_pending_
    void start_reveal();             // the girl leaving is off: her art next (between frames), then she slides in
    void finish_reveal_load();       // between frames: her definition and art, as a travel's load
    bool reveal_load_pending_ = false;
    Swipe traits_swipe_;
    int trait_levels_[TraitsApp::kTraits] = {};
    struct TraitHold {
        int from = -1;
        float x = 0, y = 0;
        int returning = -1;
        float from_x = 0, from_y = 0, back_t = 0;
        // Maxed: locked as the collection's slots,
        // only its tooltip while pressed, the icon left in its slot.
        bool locked = false;
    };
    TraitHold trait_hold_;
    // Scripted scenes (content/scenes.txt): the opening, one
    // an arrival while the tutorial runs (by its step), played by the talk
    // runner with the PC's other step types. The tutorial's state, and the
    // scene's own: where it sends you at its end (SET_NEXT_LOCATION), a wait,
    // the phone it waits to be closed.
    std::vector<ScriptedScene> scripted_;
    struct Script {
        bool active = false;
        int next_location = -1, next_girl = -1;
        float wait = -1;
        bool waiting_phone = false;
        bool waiting_ready = false; // WAIT_FOR_TOKEN_MATCH / WAIT_FOR_DATE_GIFT: on at the puzzle's Ready (the tutorial's move made)
    };
    Script script_;
    bool tutorial_complete_ = true, phone_unlocked_ = true, pauseable_ = true;
    int tutorial_step_ = 3;
    // Her panel (GirlStatsUI) up only for a met girl once the tutorial is
    // done (the PC raises and drops her panel on that rule).
    bool stats_up_ = true;
    float met_rise_t_ = -1; // her panel rising as a scene meets her (SET_MET_STATUS: 0.5 s out sine), -1 idle
    bool bonus_mod_undress_ = false; // this date's bonus round: the mod's art under her underwear (30% / 60%)
    float pan_t_ = 0;       // the background's drift (Nectar's own change: on its own here; the PC pans it with the mouse)
    float gyro_turn_ = 0;   // Motion Gyro: degrees turned to the left, easing back to 0
    float gyro_pan_ = 0;    // ...and the pan, -1..1 (the PC's localX / 30), stepped as the PC's
    float gyro_step_t_ = 0; // seconds since its last step
    // The phone's notices: one at a time, queued while the place isn't
    // settled or a date runs (the PC: not SIM); one of the same type replaces
    // the one up, as the PC's does. Above the HunieBee tab (Nectar's own).
    struct Notices {
        int root = -1, background = -1, label = -1;
        float scale = 1;     // the layout's (the extra lines' lift)
        struct Item {
            int type = 0;    // the notice's kind: 0 message, 1 inventory, 2 profile
            std::string text;
        };
        std::vector<Item> queue;
        int type = -1;       // the one up (-1 none)
        float t = -1;        // its time: 0.25 s in, held, 0.25 s out
        float hold = 0;      // 2 s + 0.025 s a character
        bool hiding = false;
    } notices_;
    void setup_notices();
    void clear_notices(int type); // a kind's notices dropped (-1: all), the one up hidden
    void notify(int type, const std::string& text); // a notice, queued or shown at once
    void show_notice(const Notices::Item& item);
    void update_notices(float dt);
    static std::string possessive(const std::string& name); // the PC's possessive: an apostrophe alone after an s
    float led_t_ = -1;      // the console's light: its flash at a text, the pulse 1.2 s on (-1 idle)
    int led_state_ = 0, led_applied_ = 0; // what the light should show (0 off, 1 flash, 2 pulse) and what it does; the Message Light setting gates it
    int led_color_applied_ = -1; // the LED Color the light was sent in (a change sends it again)
    float led_cycle_ = 0;   // the pulse's 3.2 s cycle (sent again at its end: the console holds a pattern's last frame)
    float tab_fade_ = -1; // the tab fading in as Kyu hands the phone over (UNLOCK_CELLPHONE, 0.5 s)
    float strip_rise_ = -1; // 0..1: the strip sliding up before that fade (the first unlock)
    void new_game();         // the PC's load of a slot not started
    void on_settled();       // the PC's arrival: the opening, or her greeting
    bool play_scene(const std::string& name);
    void refresh_phone_lock();
    int upgrade_icon_[2] = {-1, -1};
    const ItemDef* trait_item(int trait) const; // the item it shows (as the PC's traits app does)
    bool trait_upgradable(int trait) const;
    void show_traits(bool shown);
    void refresh_traits();
    void update_traits(float dt, const input::State& in);
    void spend_hunie(int amount); // the label counting down (the player's hunie)
    // The page dots touched (core/page_dots.h): a press on the
    // dots that nothing else took (`free`), and the finger kept on the row,
    // are the dots': the page to go to (-1 none), and whether this frame's
    // touch was theirs (the app then sees no touch).
    int dot_touch(const input::State& in, const int* on, const int* off, int count, bool free, bool* taken);
    bool dot_scrub_ = false;
    // The Messages app (core/messages_app.h): the save's
    // texts (the save's messages, newest first) with messages.txt's words.
    struct MessageDef {
        int id = -1, sender_id = -1, photo_index = 0;
        std::string sender, text, alt;
        bool photo = false;
    };
    // The photo viewer: a text's photo on the top screen in place of the
    // girl's art (memory), the phone live below; the same View Photo again,
    // B, or leaving Messages closes it, another View Photo switches to its
    // photo (Nectar's own). Loads and frees wait for between frames.
    struct PhotoView {
        int node = -1, back = -1; // the photo, the gallery's backdrop behind it
        std::string wanted, loaded; // "<collection>.<sprite>" ("" none)
        int message = -1;           // whose View Photo it is
        bool girl_freed = false;
        int pressed = -1;           // a View Photo pressed (the message), until let go
        float press_x = 0, press_y = 0;
        int profile = -1;           // or her profile's photo (its thumbnail, 0..4)
        int alt = 0;                // and its variant shown
        bool bonus = false;         // the bonus round's photo: in from the black, a tap to go on
        bool closing = false;       // its fade back to the black
        float fade_t = -1;          // its fade's clock (-1 none)
        float node_z = 0, back_z = 0; // their layout z (the bonus round's are put in front of its black)
    } photo_view_;
    std::vector<GalleryGirl> photo_girls_; // photos.txt (core/gallery_screen.h)
    std::vector<int> shown_messages_;      // the app's texts in order: indices in message_defs_
    void open_photo(int message);
    void close_photo();
    void load_photo(); // between frames
    std::vector<MessageDef> message_defs_;
    std::vector<save::SaveGame::MessageEntry> messages_; // this session's (read marks until saving)
    MessagesApp messages_app_;
    struct MessageScroll {
        bool dragging = false;
        float from_y = 0, from_scroll = 0;
    } message_scroll_;
    // The PC's message alert, here the HunieBee tab pulsing blue: in over
    // 1 s (out sine), then 1 to 0.25 and back, 1 s each (in-out sine), while
    // the newest text is unread; out over 1 s (Nectar's own).
    struct MessageAlert {
        int node = -1; // the tab's word in blue (HuniebeeAlert): faded and pulsed
        int icon = -1; // the PC's message bubble over the tab's phone icon (HuniebeeMessageIcon)
        bool active = false, pulsing = false;
        float alpha = 0, from = 0, to = 0, t = 0;
    } alert_;
    void setup_messages();
    void show_messages(bool shown);
    void update_messages(float dt, const input::State& in);
    void refresh_message_alert();
    void update_message_alert(float dt);
    bool message_alert_active() const { return alert_.active; }
    // Girl Finder and travel (core/girl_finder_app.h;
    // the PC's travel): an icon pressed shows where she'll be, let go
    // on it travels there: her goodbye, she leaves, a daytime on with its rolls
    // (the Store restocked on a new day, photos and Kyu's tips texted), the
    // travel card, the new place and girl loaded behind it, the arrival, her
    // greeting. The changes go into the loaded save (the PC saves at that
    // point; the save is written to the SD card at a departure for a normal
    // place).
    GirlFinderApp finder_app_;
    // The Girls app: the Girl Finder's grid (the PC's profiles app:
    // the girls you've met); a tap opens her profile.
    GirlFinderApp girls_app_;
    int girls_pressed_ = -1;
    void show_girls(bool shown);
    void update_girls(const input::State& in);
    // Her profile (core/profile_app.h): the Girls app's
    // second page (the PC's secondary cell app), from a tap in the Girls list
    // or Check Profile; B goes back to the list (the PC's back button). Tabs
    // by the label's arrows, pages by swipes or L / R; a collection item's
    // info while touched (ordered after the ending); a style switch changes
    // her at once (normal locations); a photo opens on the top screen as
    // Messages' do, its variants in a column beside the photos.
    ProfileApp profile_app_;
    bool profile_ = false;         // the Girls app on her profile
    int profile_girl_ = -1;        // the girl, as the PC's phone memory keeps her
    bool profile_load_ = false;    // her small photos to load (between frames)
    int profile_bubble_slot_ = -1; // the collection slot whose item bubble shows (or fades out)
    // The phone open (or another app in it): the pages it draws most moved
    // into the GPU's fast memory, between frames (Scene::move_hot_textures,
    // as the title does after its load; else the phone over the location
    // costs 12 to 14 ms of GPU time).
    bool hot_pending_ = false;
    Swipe profile_swipe_;
    struct ProfilePress {
        int kind = 0, index = -1; // 1 tab arrow, 2 collection slot, 3 style switch, 4 photo, 5 variant
    } profile_press_;
    // This session's style picks (her hairstyle and outfit), until saving.
    struct StylePick {
        int girl = 0, hairstyle = -1, outfit = -1;
    };
    std::vector<StylePick> style_picks_;
    void open_profile(int girl_id);
    void show_profile(bool shown);
    void fill_profile();
    void update_profile(float dt, const input::State& in);
    void profile_page(int dir);
    void profile_tab_step(int dir);
    void press_style(int kind, int index);
    void order_item(int slot);
    void open_profile_photo(int photo, int alt);
    const GalleryPhoto* profile_photo(int photo, std::string* collection) const;
    struct FinderPress {
        int icon = -1, shown_for = -1;
        bool dragged = false; // off her icon once: the Travel box and her portrait under the finger
    } finder_press_;
    int finder_held_ = -1;     // layout FinderHeld: her portrait under the finger (found and hidden at setup)
    void end_finder_drag(bool box_now); // her icon back to full, the portrait hidden; box_now: the Travel box put away at once (else it slides up)
    void put_box_away();       // the drop box hidden and reset at once (no slide up)
    std::string finder_places_[GirlFinderApp::kIcons];
    struct Travel {
        enum class State { None, Goodbye, Leaving, Card, Reveal }; // Reveal: a secret girl in place of the travel
        State state = State::None;
        float t = 0;
        int girl = -1, location = -1;
        bool saved = false;
        // The bottom screen (1 shown .. 0 black): to black while she says
        // goodbye (the slots leave with her stats unseen), back as the
        // black lifts at the arrival (they slide in with them): the PC's
        // black covers its UI as one screen.
        float bottom = 1, bottom_to = 1;
        float bottom_seconds = 0.5f; // its fade's length (the bonus round's end: 2.5 s, with the top's black)
        // The black a leave starts from: the PC's departure tweens the
        // overlay from where it is (after the bonus round's photo: already
        // black, so she leaves unseen), else from clear.
        float black_from = 0;
        // A leave after her goodbye: the bottom (its blurred place, the row)
        // held while she speaks and to black with the top's black, step for
        // step, until the departure (not as the menu is chosen, while she
        // still talks).
        bool with_top = false;
        int reveal_girl = -1;        // a secret girl due in place of the travel (the PC's reveal)
        bool black_drawn = false;    // the leaving's full black shown a frame (then the departure: its save stalls the screens)
    } travel_;
    void fade_bottom(float dt);
    void apply_bottom(float r); // the bottom screen at r (0 black .. 1 shown): its grey, row, tab and picture
    bool travel_load_pending_ = false;
    int game_minutes_ = 0;        // the save's minutes elapsed, this session's
    float background_base_y_ = 0; // the background's place before its location's offset
    int bottom_background_node_ = -1; // layout BottomBackground: the place's picture blurred (<collection>-blur6)
    int girl_place_at(const GirlDef& g, int met_status, int minutes) const; // where she is at that time (the PC's rule)
    const LocationDef* location_def(int id) const;
    const GirlDef* girl_by_id(int id) const;
    void setup_finder();
    void show_finder(bool shown);
    void update_finder(float dt, const input::State& in);
    void travel_to(int girl_id);
    void depart();
    void update_travel(float dt);
    void on_departure();
    void roll_new_daytime();
    void roll_new_day();
    void roll_store_list(int tab);
    bool add_message(int id);
    bool has_message(int id) const;
    void commit_session(); // the session into the loaded save (as the PC writes it)
    void convert_unique_gifts(); // a save's unique gifts as positions (older Nectars saved item ids)
    void start_travel_card(int from, int to, const std::string& from_place, const std::string& to_place, bool saved,
                           const std::string& title);
    void finish_travel_load();
    void arrive_girl();    // her look, stats and place behind the card (Continue and travel)
    void greet();          // her greeting on arriving
    void load_photo_girls();
    void setup_phone();
    // The 3D slider: with it up the chat boxes are drawn in front of both
    // girls (layouts/location.txt), each piece's own z set so its world z is
    // the target; down, the PC's. The HUD keeps the PC's order (over her).
    void setup_stereo_order();
    void update_stereo_order();
    struct StereoZ {
        int node = -1;
        float flat = 0, stereo = 0; // its own z: as converted, with the slider up
    };
    std::vector<StereoZ> stereo_z_;
    bool stereo_order_ = false;
    void update_phone(float dt, const input::State& in);
    void open_phone();
    void close_phone();
    void place_phone(float travel); // px below its open place (0: open)
    bool phone_busy() const { return phone_.state != Phone::State::Closed; }
    // A line read on its own that listens for nothing (the PC's passive
    // read: her greeting, her hungry line; the goodbye is read skippable).
    bool passive_line() const {
        return talk_state_.active && talk_state_.standalone && talk_state_.standalone_passive &&
               travel_.state != Travel::State::Goodbye;
    }
    void press_menu(int i);
    void cut_line(); // her line on its own ended by a menu press (the PC's replace)
    Menu menu_;
    Tweens tweens_;
    ButtonLooks looks_; // the buttons' PC transitions

    // Talk With Her: as on the PC, one of her talk scenes
    // is picked, its steps played, each line read into the speech bubble
    // (content/talk.txt).
    TalkData talk_;
    struct Talk {
        bool active = false;
        // The step lists being played, innermost last.
        struct Level {
            const std::vector<TalkStep>* steps = nullptr;
            int index = -1;
        };
        std::vector<Level> stack;
        // The line being read, its text with *...*
        // as spaces, its read time and how far, the last expression applied.
        const TalkLine* line = nullptr;
        std::string text, speech;
        float seconds = 0, t = 0;
        int expression = -1;
        bool prompt = false; // waiting for a tap (the prompt pulsing)
        float prompt_t = 0;
        float proceed = -1;  // the PC's wait to go on: seconds left, -1 none
        // The bubble's pop: in (alpha 0 -> 1, scale 0.8 -> 1, out back) or out
        // (in back), over 0.25 s.
        float bubble_t = -1;
        bool bubble_in = false;
        int prompt_node = -1;
        // The tap hint: a stylus bouncing on the bottom screen
        // while a line waits for a tap (layout TapHint*); its time since it
        // showed, -1 hidden.
        int hint_stylus = -1, hint_shadow = -1, hint_ripple = -1;
        float hint_t = -1;
        // This session's: the details known, recent quizzes / questions (from
        // the save at the arrival), the reaction lines last used.
        bool loaded = false;
        // A line read on its own (a triggered line: her hungry line):
        // the menu stays, the bubble stays after it.
        bool standalone = false;
        bool standalone_passive = false; // not skippable: on at once after it's read
        bool voice_only = false;         // the bonus round's sounds: no bubble, her sex volume
        // The line began this frame: the release that pressed its button (the
        // menu's, an answer's) isn't a skip of it (the PC starts
        // listening for the next mouse up only).
        bool fresh = false;
        float boop_t = 0; // Boops: one at most every 0.064 s (as the PC)
        // The line's speaker (two-girl scenes): the alt girl's
        // line, read in her bubble; the nodes popped and revealed are hers.
        bool alt_speaker = false;
        int bubble_node = -1, label_node = -1;
        unsigned details = 0;
        std::vector<int> recent_quizzes, recent_questions;
    };
    Talk talk_state_;
    void load_talk();                            // talk.txt for her (at her load)
    void start_talk();                           // one of her talk scenes begun
    void talk_step();                            // the scene's next step
    void read_line(const TalkLine& line, bool alt = false, bool voice_only = false); // a line read into the bubble (alt: the alt girl reads it; voice_only: no bubble, her sex volume)
    Girl& speaker() { return talk_state_.alt_speaker ? duo_.girl : girl_; }
    void line_read(bool proceed_timer, bool auto_proceed); // the line fully shown
    void line_proceed();                         // on past the line
    void end_talk();                             // the scene over: the menu back
    void update_talk(float dt, const input::State& in);
    void update_tap_hint(float dt, bool wanted);
    bool talk_condition(const TalkCondition& c) const;   // the PC's game conditions
    bool talk_branch(const TalkCase& c) const;           // the PC's branch conditions
    const TalkLine* reaction_line(int id, int set, int line = -1); // a reaction's line as the PC picks it (line >= 0: that one)

    // Talk With Her's answers: the PC's talk window in the
    // action menu's place (layouts/location.txt), its 3 options shuffled
    // unless the step keeps their order; the first in the step's order is
    // the best (as the PC scores them).
    struct Answers {
        static constexpr int kMax = 5; // the PC's talk window has five; the opening's place choice uses them all
        int window = -1, container = -1;
        int option[kMax] = {-1, -1, -1, -1, -1};
        int label[kMax] = {-1, -1, -1, -1, -1};
        float base_y[kMax] = {};
        float label_sx[kMax] = {}, label_sy[kMax] = {}; // the labels' own scale (the five layout multiplies it)
        float place_x = 0, place_y = 0, place_scale = 1;  // the container as the layout places it (three)
        int order[kMax] = {0, 1, 2, 3, 4}; // shown slot -> the step's option
        int count = 0;
        const TalkStep* step = nullptr;
        float t = -1;     // the show's time; -1: not shown
        float out_t = -1; // the hide's time; -1: not hiding
        int pressed = -1;
    };
    Answers answers_;
    // Ask Her Out's place choice (after the ending, with her panties): her
    // date places for the daytime as the answers.
    struct DateChoice {
        TalkStep step;
        std::vector<int> places; // the answers' places, in the step's order
        bool shown = false;
        bool pending = false; // waiting for the action menu to finish hiding
    };
    DateChoice date_choice_;
    void go_on_date(int place);
    void setup_answers();
    void show_answers(const TalkStep& step);
    void update_answers(float dt, const input::State& in);
    void choose_answer(int slot);

    // Her stats this session (her saved data; the player's hunie and munie):
    // from the save at the arrival, changed by talks, written back by
    // commit_session.
    struct HerStats {
        bool loaded = false;
        int appetite = 0, inebriation = 0, relationship = 1, unique_gifts = 0;
        int hunie = 0, money = 0;
        // The hunie label counting to it (the PC's counting label: 0.05 s a unit, 2.5 s at most).
        float shown = 0, from = 0, count_t = -1, count_seconds = 0;
        int ticked = 0; // the label's value at its last tick (the PC's tick sound, every 2)
        // The munie label the same way (the player's money: 0.05 s a unit,
        // 2.5 s at most).
        float money_shown = 0, money_from = 0, money_t = -1, money_seconds = 0;
        int money_ticked = 0;
    };
    HerStats her_;
    // A reward of hers: base x (1 + unique gifts x 0.5) x (1 + inebriation x
    // 0.1), multiplied in that order and rounded as the PC's (halves to even).
    int her_reward(float base) const;
    void add_hunie(int amount);      // the player's hunie, the label counting up, the reward at her
    void update_hunie_label(float dt);
    void set_money(int money); // the player's money: clamped, the label counting to it
    void update_money_label(float dt);
    // The girl panel's meters: 5 hearts, 12 food, 12 drink,
    // shown as the save has them; a change animates (as the PC's girl panel does).
    int meters_[3][12] = {};
    int meter_count_[3] = {5, 12, 12};
    int meter_on_[3] = {-1, -1, -1};
    float meter_scale_[3][12] = {};
    // Each tick's running fade and scale (killed before a new one: a quick
    // reversal, as Always Full putting back what a talk took, leaves the two
    // fighting and a tick empty).
    Tweens::Handle meter_tween_[3][12][2] = {};
    void setup_meters();
    void refresh_meters(bool animate);

    // A reward at the girl (the PC's energy trail, END format, GiveItemGiftEnergyTrail):
    // the surge's hearts, the splash, the pop label "+N Hunie" and her pink
    // flash, placed and sized with her (Girl Scale).
    struct Reward {
        struct Particle {
            int node = -1;
            float born = 0, x = 0, y = 0, vx = 0, vy = 0, life = 0, a0 = 0, s0 = 0, s1 = 0;
            bool splash = false;
        };
        float t = -1;
        float cx = 0, cy = 0, px = 0.32f, girl_scale = 1.2f; // her gift zone (logical px), px per PC unit
        float emit_t = 0;                                       // the surge's next particle
        std::vector<Particle> parts;
        int surge[50] = {}, splash[12] = {};
        int pop = -1, container = -1;
    };
    Reward reward_;
    void setup_reward();
    void play_reward(int hunie);
    void update_reward(float dt);
    void fill_item_bubble(const ItemDef& it); // the item tooltip's labels
    // The item bubble (core/item_bubble.h): shown while `show`, pointing at
    // x0..x1, y0..y1 (a slot) with its tail at (ax, ay); in and out as
    // the PC's tooltip tween.
    ItemBubble item_bubble_;
    void run_item_bubble(float dt, bool show, float x0, float y0, float x1, float y1, float ax, float ay, bool left_only = false);
    void place_item_bubble(); // the tween's scale and alpha onto it
    void setup_gifts();                 // after the scene's load
    void show_gifts(bool shown);        // the bottom row (hidden through the card)
    void fill_gifts();                  // the slots from the save, the bubble's label
    void update_gifts(float dt, const input::State& in);
    bool over_bubble(float x, float y) const;
    Gifts gifts_;
    std::vector<ItemDef> items_; // items.txt

    Settings* settings_;
    SaveStore* store_;
    Sounds* sounds_ = nullptr;
    const EffectTable* effects_ = nullptr;
    Particles particles_; // the buttons' click bursts and the tap's ripple
    Scene scene_;
    Girl girl_;
    UnityRandom random_;
    std::vector<GirlDef> girls_;
    std::vector<LocationDef> locations_;
    const GirlDef* girl_def_ = nullptr;
    const LocationDef* location_ = nullptr;
    Mode mode_ = Mode::Game;
    int slot_ = -1;          // the game's save slot
    int game_girl_ = -1;     // her id, loaded behind the card
    bool girl_pending_ = false;
    Card card_;
    bool settled_ = false;   // the game: arrived
    int daytime_ = 0; // the daytime shown
    // Her profile's hair and outfit picks for the girl shown (piece indexes;
    // -1: her own), kept through every re-show until a girl is loaded.
    int hair_pick_ = -1, outfit_pick_ = -1;
    void show_look(); // her pieces shown for look_ and the clothes, then the picks
    GirlLookChoice look_;   // what show() was given
    bool bonus_look() const; // her bonus-round look: at the bonus round's place on a date
    int background_node_ = -1;
    std::string background_wanted_, background_loaded_;
    int bubble_ = -1, bubble_label_ = -1;
    int prompt_main_ = -1;  // her bubble's proceed prompt (the alt girl has her own)
    // Two-girl scenes (the PC's alt girl; meeting girls):
    // a second Girl on the PC's Stage/AltGirl, mirrored, her sheet loaded for
    // the scene and freed after (SHOW_ALT_GIRL / HIDE_ALT_GIRL: in from the
    // left over 1 s, out again); the main girl slid out to the right and back
    // (HIDE_GIRL / SHOW_GIRL). The step goes on when the move ends.
    struct Duo {
        Girl girl;
        const GirlDef* def = nullptr;
        int root = -1, container = -1, body = -1; // AltGirl; its GirlPieceContainers; AltGirlBodyArt (her sheet's)
        float container_x = 0;                    // the container as laid out (x: in)
        int bubble = -1, label = -1, prompt = -1;
        bool shown = false;      // the alt girl showing
        bool main_shown = true;  // the main girl showing
        bool opposite_faded = false; // the other girl's bubble sent out for this slide (once)
        enum class Move { None, AltIn, AltOut, MainIn, MainOut } move = Move::None;
        float t = -1;
        bool full = true;        // the hide proceeds after (else the swap: the next girl in)
        int next_girl = -1;
        std::string styles;
        bool hide_opposite = false;
        bool stats_move = false; // her panel down while the alt girl is in (a met girl, the tutorial done)
        float fade_t = -1;       // the other girl's bubble out (scale 0.8, alpha 0, in back, 0.25 s)
        int fading = -1;
        float bubble_place[3] = {0, 0, 1}, prompt_place[3] = {0, 0, 1}; // hers as laid out (back after the alt girl)
        bool bubble_moved = false;
    };
    Duo duo_;
    void setup_duo();
    bool load_alt_girl(int girl_id);
    void unload_alt_girl();
    // The girls in 3D as one picture each: slot 0 her, 1 the alt girl; her
    // depth (layouts/girl-depth/<girl>.txt) handed to the scene
    // (Scene::set_composite). No file: her pieces flat at their layers' depths.
    // 3D Style Layers (Settings::layers_3d): her pieces flat at their
    // layers' depths too; girl_depth_def_ who each slot
    // shows, to draw her again when the style changes.
    GirlDepth girl_depth_[2];
    std::string girl_depth_name_[2];
    const GirlDef* girl_depth_def_[2] = {nullptr, nullptr};
    void set_girl_depth(int slot, const GirlDef* def);
    GirlLookChoice look_for(const GirlDef& g);
    void apply_styles(Girl& g, const std::string& styles, bool nude); // (nude: her clothes' styles skipped)
    void show_alt_girl(int girl_id, bool full, const std::string& styles, bool hide_opposite);
    void hide_alt_girl(bool full, const std::string& styles, bool hide_opposite);
    void show_main_girl(const std::string& styles, bool hide_opposite);
    void hide_main_girl();
    void fade_bubble(int node);
    void update_duo(float dt);
    void place_main_bubble(bool duo); // hers at its two-girl spot (the bottom right) or its own
    float bubble_hide_ = 0; // seconds the bubble stays after a line
    float fade_ = 0;        // black over both screens: in from black when it opens
    bool active_ = false;
    bool close_request_ = false;
    bool was_touching_ = false;
    bool gift_touch_ = false; // this touch picked up a gift: its let-go isn't a tap on her line
    int last_touch_x_ = 0, last_touch_y_ = 0; // the touch's last place (a release has none)
    char status_[128] = "";
    // layouts/location.txt, read whole (read_text_file); kept while the
    // scene is loaded.
    std::vector<char> layout_;
};

} // namespace nectar::core
