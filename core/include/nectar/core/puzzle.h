#pragma once
// The date's puzzle: the PC's puzzle game, its grid
// squares, token groups, matches and tokens, ported as logic only: no
// drawing. The PC's game runs on its tokens' motion (a match is checked when
// a token lands or slides into place), so the tokens move here too, in the
// PC's units (82 a square, y up: a square's local y is -82 x row), at the
// PC's speeds, frame by frame.
//
// What the screen shows comes out as events (sounds, energy trails, labels,
// her lines, the phone's lock): the location screen draws them. The PC's
// quirks are kept: the bell bug (a move is free when the squares it matched
// held a bell before the slide), the reward split's integer divisions.
//
// Date gifts: their abilities (abilities.txt), the
// Item / Targeting / Ability states (a gift lifted, dropped on her bubble, a
// token picked for it) and the lasting puzzle effects (read as a match is
// processed and as a group of tokens is consumed).
//
// Unknowns (parity): the PC's token list is in FindObjectsOfTypeAll's order
// (not defined; here the definitions' order, by id) and Unity updates its
// tokens in an undefined order (here: the order they were made). Both only
// matter for matching the PC's boards exactly.

#include "nectar/core/unity_random.h"

#include <cstdint>
#include <string>
#include <vector>

namespace nectar::core {

enum class TokenType : std::uint8_t { Affection, Passion, Broken, Joy, Sentiment };
enum class PuzzleResource : std::uint8_t { Affection, Passion, Moves, Sentiment };
enum class PuzzleState : std::uint8_t {
    Inited, Waiting, Moving, Stopping, Cancelling, Ability, Targeting, Item, CancellingItem, Finished, Complete
};
enum class TokenState : std::uint8_t { Inited, Prefall, Falling, Sliding, Ready };
enum class PuzzleDir : std::uint8_t { None, Right, Up, Left, Down };
// The PC's player traits, in its order, for the trait levels.
enum PuzzleTrait { kTalent, kFlirtation, kRomance, kSexuality, kPassionTrait, kSensitivity, kCharisma, kLuck, kTraitCount };

// A token's definition (puzzle.txt).
struct PuzzleTokenDef {
    int id = 0;
    std::string name;
    int weight = 0;
    bool bonus_round = false;
    TokenType type = TokenType::Affection;
    int trait = -1;                    // the trait it's linked to (PuzzleTrait; -1 none)
    PuzzleResource resource = PuzzleResource::Affection;
    bool negate = false;               // takes its resource away (the broken heart)
    struct Level {
        std::string sprite, over, bonus, bonus_over;
    };
    std::vector<Level> levels;         // 1 (passion, joy...) or 2 (a power token)
    std::string match_sound, bonus_match_sound;  // its match sound, and the bonus round's (clips)
    // Its energy trail: where it flies to (the PC's stage units, y up), its
    // particles' sprite groups and pop font, and the surge on her when it
    // lands.
    struct Trail {
        float dest_x = 0, dest_y = 0, dest_w = 0, dest_h = 0;
        std::string group, burst, font;
        bool surge = false;
        std::string surge_emitter, surge_group;
        std::uint8_t tint[3] = {255, 255, 255};
        int expression = -1;           // her expression in the surge (the PC's order; -1: none)
        float knockback = 0, duration = 0;
        std::vector<std::string> contact;  // its contact sounds (clips; one at random)
    } trail;
};

// puzzle.txt (the converter writes it): the definitions,
// ordered by id. False (and why in error) on a malformed line.
bool parse_puzzle_tokens(const char* text, std::size_t size, std::vector<PuzzleTokenDef>* out, std::string* error);

// A date gift's ability (abilities.txt). The
// PC's data as it is: a target condition set (which tokens the gift can
// work on; selectable: the player picks one of them and the set's expansion
// grows the pick into a row, column, square or type), and behaviors run in
// order (groups and values by handle, the effects on the board).
struct PuzzleCondition {
    int type = 0;          // what's compared: 0 token type, 1 level, 2 row, 3 col
    int token_id = -1;     // the token definition compared (type 0)
    int comparison = 0;    // how: 0 ==, 1 <, 2 <=, 3 >, 4 >=
    std::string val;       // a number or a value handle
    bool inverse = false;
};
struct PuzzleConditionSet {
    std::vector<PuzzleCondition> conditions;
    bool expand = false;
    int expansion = 0;     // grows into: 0 row, 1 col, 2 cross, 3 adjacent, 4 type
    int expand_by = 0;
    bool inclusive = true;
    bool conditioned = false;
    std::vector<PuzzleCondition> expansion_conditions;
};
struct PuzzleBehavior {
    int type = 1;          // what it does: 0 set group, 1 set value, 2 visual, 3 add resource, 4 consume,
                           // 5 destroy, 6 upgrade, 7 spawn, 8 passion level, 9 puzzle effect, 10 sound
    std::string handle, group, value;
    int resource = 0;      // as PuzzleResource (the PC's order)
    int token_id = -1;     // a token definition's id (-1 none)
    bool negative = false;
    PuzzleConditionSet set;  // a set group's conditions
    std::string limit;
    int visual = 0;        // the visual: 0 a trail's surge on her, 1 a ping on the group
    int trail = -1;        // its trail: index into PuzzleAbilities::trails (-1 none)
    int value_type = 0;    // the value's kind: 0 hard, 1 random range, 2 combine, 3 resource, 4 group count, 5 clamp, 6 passion level
    int hard = 1;
    std::string min, max;
    std::vector<std::string> combine;
    int op = 0;            // combined by: 0 +, 1 -, 2 x, 3 /
    bool resource_max = false;
    float percent = 1;
    bool animate = true;
    int token_type = 0;    // a token type (as TokenType, the PC's order)
    bool level_set = false;
    std::vector<int> token_ids;  // the token definitions' ids (spawn)
    bool weighted = false;
    int effect = 0;        // the lasting effect: 0 weight up, 1 move lock, 2 no gift consume,
                           // 3 switch the next type's match, 4 a resource on 4-matches, 5 on a type's matches
    int item = -1;         // the gift's item id (its icon in the effects)
    std::string sound;     // the sound's clip
};
struct PuzzleAbility {
    int id = 0;
    std::string name;
    bool selectable = false, rehighlight = false;
    int trail = -1;        // the pick's trail (its end on her as the pick begins)
    int min_count = 1;     // the fewest targets: fewer and the gift is refused
    PuzzleConditionSet target;
    std::vector<PuzzleBehavior> behaviors;
};
struct PuzzleAbilities {
    std::vector<PuzzleAbility> defs;
    std::vector<PuzzleTokenDef::Trail> trails;  // the trails the abilities name (atrail <n>)
    int give_trail = -1;   // the PC's item-give trail: its surge on her stands in for a gift's trails'
    // A scene give's trails (an item given to her off a date): their end on her.
    int food_trail = -1, drink_trail = -1, gift_trail = -1, unique_trail = -1;
};
// abilities.txt (the converter writes it). False (and why in error) on a malformed line.
bool parse_puzzle_abilities(const char* text, std::size_t size, PuzzleAbilities* out, std::string* error);

// The PC's difficulty setting.
enum class PuzzleDifficulty : std::uint8_t { Easy, Normal, Hard };

// Everything the PC's puzzle reads from the player and her.
struct PuzzleSetup {
    std::vector<PuzzleTokenDef> defs;  // every token definition (puzzle.txt)
    bool tutorial = false;             // the tutorial not done yet
    bool bonus_round = false;          // the location is the bonus round's
    int trait_levels[kTraitCount] = {};
    int appetite = 0, inebriation = 0; // her (her save data)
    bool love_potion = false;          // her love potion used
    int most_desired = -1, least_desired = -1;  // her desired traits (PuzzleTrait)
    int goal = 100;                    // puzzle_affection_goal() (the tutorial's 100, the bonus round's own)
    PuzzleDifficulty difficulty = PuzzleDifficulty::Normal;
    int trail_limit = 12;              // the trail limit by Particle Limit: 12, 6 or 0
    // The bonus round's undressing (Nectar's, 2026-12-25): with her panties
    // able to come off (the nude mod's art under them, on), the bra past 30%
    // of the goal and the panties past 60%; else the bra past 50% (the PC's).
    bool panties_come_off = false;
    // Nectar's Puzzle Cheats (Nectar's own Settings frame, not the PC's):
    // the moves never go down, the sentiment stays at its top, the passion
    // at its top level from the start.
    bool cheat_unlimited_moves = false, cheat_max_sentiment = false, cheat_instant_passion = false;
    // Bonus Round Cheats: the bonus round bar's drain, as a share of the
    // PC's speed (1 Normal Drain, 0.5 Half Drain, 0 No Drain).
    float bonus_drain_speed = 1;
    PuzzleAbilities abilities;         // the date gifts' (abilities.txt)
};

// The date's end (puzzle.txt's lines after the tokens): the money
// label's font and its trail to her, the notifier's sparkle (its emitter and
// sprite group; "" none).
struct PuzzleExtras {
    std::string jackpot_font;
    PuzzleTokenDef::Trail jackpot_trail;
    std::string notifier_emitter, notifier_group;
};
bool parse_puzzle_extras(const char* text, std::size_t size, PuzzleExtras* out);

// The affection goal for a date (not the tutorial or bonus round): the PC's
// table by the met girls' levels, alpha mode's by its wins.
struct PuzzleGoalGirl {
    bool met = false;
    int level = 1;
};
int puzzle_affection_goal(const std::vector<PuzzleGoalGirl>& girls, int her_level, PuzzleDifficulty difficulty,
                          bool alpha_mode = false, int alpha_wins = 0);
int puzzle_bonus_goal(int panties_won); // 500 + 25 x the girls whose panties you've won
// The bonus round's sounds (as a counted trail lands on her): the set
// by the meter's quarter of the goal (0..3), one up or down at random
// (`offset` -1..1: Random.Range(n - 1, n + 2)), clamped to 0..3.
int bonus_sound_set(int affection, int goal, int offset);
// The tutorial's starting board: each column's token ids, top of the list first in.
const std::vector<std::vector<int>>& puzzle_tutorial_grid();
// The passion a level needs (6, 14, 24, ...).
int puzzle_passion_level_cost(int level);

class PuzzleGame {
public:
    static constexpr int kRows = 7, kCols = 8, kSquares = kRows * kCols;
    static constexpr float kSquare = 82.0f;

    struct Token {
        int def = -1;            // index into the setup's defs
        int level = 1;
        bool weighted = true;
        TokenState state = TokenState::Inited;
        int pos = -1;            // its grid position (row * 8 + col)
        int below = -1;          // the token under it
        float x = 0, y = 0;      // local, in the token container (82 a square, y up)
        float fall_timestamp = 0, fall_y = 0, fall_delay = 0;
        PuzzleDir slide = PuzzleDir::None;
        bool highlighted = false;
        bool alive = false;
        float alpha = 1;         // its alpha (the held token's square: 0; targeting: 0.32)
        float alpha_from = 1, alpha_to = 1, alpha_t = 0, alpha_dur = 0;  // its alpha's tween (set_alpha's duration)
    };

    // What the screen shows (consumed with take_events each frame).
    struct Event {
        enum class Kind : std::uint8_t {
            SoundPickup,      // the token pickup sound
            SoundBadMove,     // the bad move sound
            SoundMatch,       // a token's match sound (or its bonus round one); def
            SoundTokenMatch,  // the match sounds' [index] (the combo count)
            SoundPowerMatch,  // the power match sounds' [index] (count - 4)
            Trail,            // an energy trail: def, x, y (the token's middle), text; id >= 0: counted
            Ping,             // the reshuffle's start-only trail: def, x, y (trail >= 0: an ability's look instead)
            TrailEnd,         // a trail's end on her alone (an end-only trail; a gift's): def or trail, text, give_surge
            Burst,            // a burst label at the token: def, x, y, text (no units)
            Pop,              // a pop label where the finger is (a lasting effect's reward): def, x, y, text
            SoundClip,        // a behavior's sound (text: the clip)
            AbilityDone,      // the gift's work done, the board free again
            EffectsChanged,   // the lasting effects' list changed (active_effects)
            Dialog,           // her match line: index 0 a match's, 1 a broken heart's
            PhoneLock,
            PhoneUnlock,
            OpeningScene,     // the tutorial: play the current step's opening scene
            Ready,            // ready (the tutorial's move made, all settled)
            HideBra,          // the bonus round past half
            HidePanties,      // Nectar's own: the bonus round past 3/4, a mod's art under them (the PC has no such step)
            Complete,         // the game over, won or lost
            // The view's, for the date's end (the PC's steps after the game):
            NotifierShown,    // the notifier in, its sounds and sparkle played
            JackpotRolled,    // the money label rolled up: the money is yours
            JackpotDone,      // the label gone
            GridHidden,       // the grid away: stop() next
            TrailLanded,      // a counted trail's end on her: the bonus round's sounds
        } kind;
        int def = -1;
        int index = 0;
        int id = -1;
        float x = 0, y = 0;
        std::string text;
        int trail = -1;          // an ability's trail (PuzzleAbilities::trails) in place of the def's
        bool give_surge = false; // her surge from the item-give trail's (a gift's trails)
    };

    PuzzleGame(const PuzzleSetup& setup, UnityRandom* random);

    void begin();                       // the board drops in
    void update(float dt);              // a frame: the tokens, then the game

    // The stylus, in the token container's units (x right, y up, the top
    // left square's corner 0,0). down on a token starts a move; up ends it;
    // move: where it is (the PC reads the cursor).
    void pointer_down(float x, float y);
    void pointer_move(float x, float y);
    void pointer_up();

    // An energy trail done (the counted ones: Finished waits for them).
    void trail_done(int id);

    // The tutorial's scene steps: a token's move unlocked, locked, finished.
    void tutorial_unlock(int token_id, int row, int col, int count);
    void tutorial_lock();
    void tutorial_finished();

    // Date gifts. A gift lifted from its slot (once
    // gift_slot_enabled says so): Item, nothing else moves, the phone
    // locked; false if not now. Let go off her bubble: CancellingItem while
    // the icon flies back, then item_landed. Dropped on her bubble:
    // item_give with the gift's ability and sentiment cost, at the stylus
    // (the PC's mouse position: where the gift's trails start); false when
    // the board has too few of its targets (the PC's refusal: her line, the
    // icon back - item_cancel then), true when the sentiment is paid and the
    // ability runs at once or waits for the player's pick (Targeting: the
    // other tokens dim, a lit token tapped; while held, target_guides are
    // the squares it would take).
    bool item_begin();
    void item_cancel();
    void item_landed();
    bool item_give(int ability_id, int sentiment_cost, float x, float y);
    bool targeting() const { return state_ == PuzzleState::Targeting; }
    const std::vector<int>& target_guides() const { return guides_; }
    // The lasting effects (puzzle effects) in place: their gifts' item ids.
    const std::vector<int>& active_effects() const { return effect_items_; }
    const PuzzleTokenDef::Trail* ability_trail(int i) const {
        return i >= 0 && i < static_cast<int>(setup_.abilities.trails.size()) ? &setup_.abilities.trails[static_cast<std::size_t>(i)] : nullptr;
    }
    const PuzzleTokenDef::Trail* give_trail() const { return ability_trail(setup_.abilities.give_trail); }

    std::vector<Event> take_events();

    // State, for drawing and the status.
    PuzzleState state() const { return state_; }
    const Token& token(int i) const { return tokens_[static_cast<std::size_t>(i)]; }
    int token_count() const { return static_cast<int>(tokens_.size()); }
    int token_at(int row, int col, bool temp = false) const;
    int moving_token() const;           // the token being moved (-1 none)
    float cursor_x() const { return cursor_x_; }
    float cursor_y() const { return cursor_y_; }
    int affection() const { return affection_; }
    int goal() const { return goal_; }
    int passion() const { return passion_; }
    int passion_level() const { return passion_level_; }
    int max_passion() const { return max_passion_; }
    int moves() const { return moves_; }
    int max_moves() const { return max_moves_; }
    int sentiment() const { return sentiment_; }
    bool victorious() const { return bonus_round_ || victory_; }
    bool tutorial() const { return tutorial_; }
    bool bonus_round() const { return bonus_round_; }
    bool tutorial_locked() const { return tutorial_locked_; }
    int combo() const { return combo_; }
    // The date's money reward, from every girl's relationship levels past
    // the first, added up (the PC reads them as it pays: after the date's
    // level up).
    int money_reward(int total_relationship_levels) const;
    bool slide_guides() const { return state_ == PuzzleState::Moving; }
    int move_from() const { return move_from_; }
    bool interactive() const { return interactive_; }  // the board takes touches
    // A gift slot's button on or off, by its sentiment cost (-1: empty).
    bool gift_slot_enabled(int sentiment_cost) const;
    const PuzzleTokenDef& def(int i) const { return setup_.defs[static_cast<std::size_t>(i)]; }

    // For tests: lay a board out directly (ids by row then col), every token ready.
    void set_board(const std::vector<int>& token_ids);
    // For tests: every token goes, a board of single-type rows (row r all
    // of row_ids[r]) is laid out settled, and every row is matched in the
    // same frame: 56 tokens, 56 trails at once, then the refill's cascades.
    // The worst case, for timing.
    // Only while waiting with nothing falling; false otherwise.
    bool test_drop_board(const std::vector<int>& row_ids);
    // The Puzzle Cheats changed mid-date: Max Sentiment and Instant Passion
    // fill their meters as they're turned on, Unlimited Moves holds the moves
    // from then; turned off, the meters go on from where they are.
    void set_cheats(bool unlimited_moves, bool max_sentiment, bool instant_passion);
    // Bonus Round Cheats changed mid-date: the drain's speed from then.
    void set_bonus_drain_speed(float speed) { setup_.bonus_drain_speed = speed; }
    float lifetime() const { return lifetime_; }
    // Her match lines (the PC's dialog trigger at a match): called at the
    // match, before its new tokens, with the line set's index (0 a good
    // match, 1 a broken-heart one), so the line's random draw comes where
    // the PC's does. Without a hook: Event::Kind::Dialog.
    void set_dialog_hook(void (*hook)(void* context, int index), void* context) {
        dialog_hook_ = hook;
        dialog_context_ = context;
    }

private:
    void dialog(int index) {
        if (dialog_hook_) dialog_hook_(dialog_context_, index);
        else emit(ev(Event::Kind::Dialog, -1, index));
    }
    void (*dialog_hook_)(void* context, int index) = nullptr;
    void* dialog_context_ = nullptr;
    struct Square {
        int token = -1, temp = -1;
    };
    struct Match {
        int base = -1;
        std::vector<int> positions;
        int axis = 0;  // 0 horizontal, 1 vertical, 2 cross
        std::vector<int> highlighted;
    };
    struct Group {
        std::vector<int> positions;
        std::vector<int> protected_positions;
    };

    static int key(int row, int col) { return row * kCols + col; }
    static int row_of(int p) { return p / kCols; }
    static int col_of(int p) { return p % kCols; }
    static bool is_edge(int p, PuzzleDir d, int offset = 0);
    static float local_x(int p) { return static_cast<float>(col_of(p)) * kSquare; }
    static float local_y(int p) { return -static_cast<float>(row_of(p)) * kSquare; }
    static bool point_past(int p, float x, float y, PuzzleDir d, bool include_size = true);
    static int step(int p, int drow, int dcol) { return key(row_of(p) + drow, col_of(p) + dcol); }

    // The grid's squares
    void set_token(int p, int t, bool temp, int set_type, float set_value = 0);  // set_type 0 instant, 1 fall, 2 slide
    void remove_token(int p);
    void give_token_to(int from, int to);
    bool match_ready(int p, bool fall_is_ready) const;

    // The tokens
    int new_token(int def, int level, bool weighted);
    void token_update(int t, float dt);
    void fall_to(int t, int p, float delay);
    void slide_to(int t, int p);
    void snap_to(int t, int p);
    void set_level(int t, int level);
    float reward_multiplier(int t) const;

    // The game
    void create_token(int col, bool prevent_matches = false);
    int generate_token(int def, int level = 1, bool weighted = true);
    void destroy_token(int t);
    void on_unready(int t);
    void on_ready(int t);
    void on_unqueue(int t);
    void on_grid_position_empty(int p);
    bool is_there_an_available_move() const;
    void start_token_move(int t);
    void end_token_move();
    void token_move_complete(bool from_cancel = false);
    bool get_match(int p, Match* out, bool match_temp = false, int def_override = -1) const;
    void process_match_set(std::vector<Match>& set, bool organic = false);
    void process_match(Match& m);
    void consume_group(Group& g, const PuzzleBehavior* switch_effect = nullptr);
    void destroy_group(Group& g, bool show_ping = false);
    void set_alpha(int t, float alpha, float duration);
    // The abilities (a gift's ability, the game's item and targeting states).
    struct Ability {
        const PuzzleAbility* def = nullptr;
        std::vector<std::pair<std::string, int>> values;
        std::vector<std::pair<std::string, Group>> groups;
    };
    bool perform_ability(const PuzzleAbility& def);
    void start_targeting();
    void end_targeting(int pos);
    void use_ability();
    void ability_complete();
    void item_give_complete(bool from_cancel);
    void set_target_hover(int pos);
    int square_under(float x, float y) const;  // the square at the stylus (-1 none)
    int def_of_id(int token_id) const;         // a token definition's index by id (-1 none)
    bool meets(int p, const PuzzleCondition& c) const;
    Group condition_group(const PuzzleConditionSet& set) const;
    void expand_group(Group& g, const PuzzleConditionSet& set) const;
    Group expanded_from(int p, const PuzzleConditionSet& set) const;
    void enforce_limit(Group& g, int limit);
    int parse_value(const std::string& s) const;
    int behavior_value(const PuzzleBehavior& b) const;
    const Group* group_ref(const std::string& handle) const;
    void ping_group(const Group& g, int def_override, int trail_override);
    void switch_group_tokens(Group& g, const std::vector<int>& defs, int level, bool weighted);
    void apply_effect(const PuzzleBehavior& b);
    void remove_effect(int index);
    int effect_of(int type) const;             // the first lasting effect of that type (-1 none)
    void effects_changed();
    void refresh_gift_slots();
    int lowest_empty(int col) const;
    int highest_token_below(int p) const;
    bool group_of_type(TokenType type, Group* out) const;
    void set_resource(PuzzleResource r, int value);
    void add_resource(PuzzleResource r, int value);
    int resource(PuzzleResource r) const;
    int resource_max(PuzzleResource r) const;
    std::vector<int> group_token_defs(const Group& g) const;
    void sort_group(Group& g) const;
    void group_rewards(Group& g, std::vector<std::pair<int, std::pair<int, int>>>* rewards,
                       const PuzzleBehavior* switch_effect = nullptr);  // pos -> (def, value)
    std::vector<std::vector<int>> position_chains(const Group& g) const;
    void chained(const Group& g, int p, std::vector<int>* ignore, std::vector<int>* out) const;
    bool match_contains_type(const Match& m, TokenType type, bool temp = false) const;
    bool match_contains_def(const Match& m, int def, bool temp) const;
    void match_highlight(Match& m);
    void match_unhighlight(Match& m);
    void set_add(std::vector<Match>& set, Match m, bool highlight);
    void set_remove(std::vector<Match>& set, int index);
    int set_find(const std::vector<Match>& set, int p) const;
    void set_clear(std::vector<Match>& set);
    void highlight(int t, bool on);
    void emit(Event e) { events_.push_back(std::move(e)); }
    static Event ev(Event::Kind kind, int def = -1, int index = 0) {
        Event e{};
        e.kind = kind;
        e.def = def;
        e.index = index;
        return e;
    }
    std::string pop_text(int def, int value, bool units, int type_override = -1) const;

    PuzzleSetup setup_;
    UnityRandom* random_;
    // The groups' shuffles (a limit kept, new tokens' matches): the PC's own
    // random there, not Unity's, so the game's draws (the next tokens) go
    // on as the PC's.
    UnityRandom shuffle_random_{0x5EEDu};
    bool tutorial_ = false, bonus_round_ = false;
    std::vector<std::vector<int>> tutorial_grid_;  // def indexes per column
    bool tutorial_started_ = false, tutorial_finished_ = false, tutorial_locked_ = false, tutorial_move_made_ = false;
    int tutorial_target_def_ = -1, tutorial_target_pos_ = -1, tutorial_target_count_ = -1;
    float bonus_drain_timestamp_ = 0, bonus_drain_delay_ = 0.05f;
    bool bonus_bra_on_ = false;
    bool bonus_panties_on_ = false; // Nectar's own: the panties past 60% (a mod's art under them)
    std::vector<int> token_defs_;      // the tokens this game draws (indexes into setup_.defs)
    std::vector<int> weights_;         // their weights, by def index
    std::vector<int> token_queue_, unready_;
    Square squares_[kSquares];
    std::vector<int> square_order_;    // the PC's square order (rows 6..0, cols 7..0)
    std::vector<Token> tokens_;
    std::vector<int> update_order_;    // the tokens alive, oldest first
    PuzzleState state_ = PuzzleState::Inited;
    bool victory_ = false;
    int move_from_ = -1, move_to_ = -1;
    std::vector<Match> move_set_;
    float cursor_x_ = 0, cursor_y_ = 0;
    bool cursor_held_ = false;
    // A press begun while a gift waits for its target: only its release
    // picks (the drop on her bubble lets go over the board too).
    bool target_press_ = false;
    bool cancel_tween_ = false;        // the held token's slide back on a cancel (0.15 s)
    float cancel_t_ = 0;
    std::vector<int> trails_;          // the counted trails under way (ids)
    int next_trail_ = 0;
    int passion_level_ = 0, passion_ = 0, max_passion_ = 0;
    int affection_ = 0, goal_ = 0, moves_ = 0, max_moves_ = 30, sentiment_ = 0, max_sentiment_ = 999;
    bool initial_dropped_ = false;
    int combo_ = 0;
    int move_points_ = 0;
    bool interactive_ = false;
    int hovered_ = -1;
    float lifetime_ = 0;
    std::vector<Event> events_;
    // Date gifts: the ability under way, its targets, the held finger's pick
    // and its guides, where the gift was dropped (the PC's mouse position for
    // its trails), the lasting effects and the move lock's token.
    Ability active_;
    Group target_group_;
    int target_hover_ = -1;
    std::vector<int> guides_;
    float item_x_ = 0, item_y_ = 0;
    std::vector<PuzzleBehavior> effects_;
    std::vector<int> effect_items_;
    int move_lock_def_ = -1;
};

} // namespace nectar::core
