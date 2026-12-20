#pragma once
// The date's puzzle on screen: the puzzle's logic
// (core/puzzle.h) drawn through the location's scene (layouts/location.txt's
// puzzle and board sections): its tokens in a pool of 56 sprites in the
// PC's token container, the held token under the stylus, the slide guides,
// the date's grid art (loaded for the date only), the status on the top
// screen (the meter, passion level, moves, sentiment, counting as the PC's
// labels do), and its sounds. The stylus is the PC's cursor.
//
// Date gifts: a gift's trails end on her with the
// item-give surge, the pick's guides (PuzzleGridTargetGuide, layout
// PuzzleGuide<n>: 0.75 over the squares the held finger's pick would take),
// a lasting effect's pop label where the finger is.

#include "nectar/core/puzzle.h"
#include "nectar/core/scene.h"

#include "nectar/platform/input.h"

#include <memory>
#include <string>
#include <vector>

namespace nectar::core {

class Sounds;
class Particles;
class Girl;
struct LocationDef;

class PuzzleView {
public:
    // The scene's nodes (after the location's load); false if the layout
    // lacks them (convert again).
    bool bind(Scene* scene, Sounds* sounds, Particles* particles);
    // Her (for the surge's expression) and her container (Girl/GirlContainer:
    // its knockback and flash; and where the trails' ends, labels and surge
    // go, read from it as drawn each time, so her Girl Scale is followed).
    void set_girl(Girl* girl, int container);

    // The date's end pieces (puzzle.txt's): the money label's
    // font and trail, the notifier's sparkle.
    void set_extras(const PuzzleExtras& extras) { extras_ = extras; }
    // A date's arrival: the status panel shown (the grid not), so it can
    // rise with the arrival as the PC's status panel does; its node, for
    // that rise and the leave's drop (-1 none).
    void prepare();
    int status_node() const { return status_; }
    // The column's nodes besides the checker (the slots, the phone slot): off
    // the screen's right until the grid drops, sliding in with it, out again
    // as it goes (Nectar's own).
    void set_column(const std::vector<int>& nodes) { column_ = nodes; }
    // Gift Column (Nectar's setting): the column (its checker
    // here; the slots and phone slot placed by the location) on the board's
    // left, the board the column's width right, the slide in from the left.
    void set_column_left(bool left);
    // A date at this location and daytime: its grid art loaded (between
    // frames), the puzzle made and its status shown; the grid waits for
    // reveal().
    bool start(const PuzzleSetup& setup, UnityRandom* random, const LocationDef& location, int daytime, char* error,
               std::size_t error_size);
    // Once her greeting is read: the grid revealed (from 0.9, its art fading
    // in, 0.75 s), then the board drops in. start() makes the game and shows
    // its status (the PC starts its game at the arrival; with no game yet the
    // meter would show full through the greeting); the grid waits for this.
    void reveal();
    void stop();  // hidden, its grid art freed (between frames)
    bool active() const { return game_ != nullptr; }
    bool begun() const { return begun_; } // the board dropped in: the game under way
    // A scene give's end on her: the splash, her surge, the
    // trail's label and, with one, a second label under it (the favourite
    // drink's hunie); works without a game (set_girl bound).
    void give_end(const PuzzleTokenDef::Trail& d, const std::string& label, const std::string& extra = std::string());
    PuzzleGame* game() { return game_.get(); }
    const PuzzleGame* game() const { return game_.get(); }
    // The end (the PC's steps once the game is over): the notifier in
    // with its sounds and sparkle (then NotifierShown); told to, the money
    // label rolling up as the meter and counts roll down (JackpotRolled when
    // the money is yours, JackpotDone when it's gone); told to, the grid away
    // (GridHidden: stop() next).
    void begin_end(bool victory);
    void begin_jackpot(int money, bool victory, float seconds);
    void begin_hide();
    bool ending() const { return end_ != End::None; }
    // The HunieBee open on a date: the game and its sequences
    // stand still (the PC's puzzle pause); nothing is held meanwhile (the PC's
    // phone locks while a token is).
    void set_paused(bool paused) { paused_ = paused; }
    bool paused() const { return paused_; }

    // A frame: the stylus (bottom screen px), the puzzle, the nodes.
    void update(float dt, const input::State& in);
    // A point of the bottom screen (px) in the token container's units (the
    // PC's: y up); false before the board is placed.
    bool to_board(float sx, float sy, float* x, float* y) const;
    // A board cell's square on the bottom screen (px; row 0 the top, col 0
    // the left): to_board's inverse (button navigation).
    bool cell_rect(int row, int col, float* x0, float* y0, float* x1, float* y1) const;
    // The events the view doesn't handle itself (her lines, the end...),
    // taken by the location each frame.
    std::vector<PuzzleGame::Event> take_events();

private:
    void sync_tokens();
    void sync_status(float dt);
    void handle(const PuzzleGame::Event& e);
    void set_count(int node, int* shown, int* from, int* to, float* t, float* dur, int value, int digits);
    // A token's sprite in the pool's sheet: its definition's level sprite
    // (over / bonus-round variants), looked up once at start (not 56 names
    // built and searched every frame). -1: not in the sheet.
    int token_sprite_id(const PuzzleGame::Token& t) const;
    std::vector<int> token_ids_;    // [def][level][variant]: the sheet's id, -1 none
    std::vector<bool> token_named_; // [def][level][variant]: the definition names one
    int token_level_count_ = 1;
    int meter_label_shown_ = -1, meter_goal_shown_ = -1;
    // An energy trail, landed over her at once (Nectar's own change from the PC, whose trails fly from the board to
    // her over 0.5 to 1 s): its start at the token (burst, splash), its end
    // on her (splash, pop label, contact sound, her surge) in the same frame;
    // the PC's flight between them isn't drawn.
    void play_trail(const PuzzleGame::Event& e, bool full);
    // A trail's end on her (a full trail's or an end-only one): the splash
    // at a random point of its destination box, her surge (a gift's: the
    // item-give trail's in its place), the pop label (with `label`),
    // a contact sound.
    void trail_end(const PuzzleTokenDef::Trail& d, const std::string& label, bool give_surge = false);
    const PuzzleTokenDef::Trail& trail_of(const PuzzleGame::Event& e) const;  // the def's, or an ability's (e.trail)
    void sync_guides();
    std::vector<int> guides_;  // PuzzleGuide<n> (the layout's; none: no guides)
    float guide_t_ = 0;        // their alpha's rise (0.05 s)
    // The target prompt while a gift waits for its pick (Nectar's own
    // change from the PC, whose banner sits under
    // the board, where the screen cut it off): the PC's banner flush with
    // the bottom screen's foot over the board (layout TargetPromptBanner),
    // its board outline (TargetOutline A-D), both in over 0.2 s as the PC's
    // prompt.
    void sync_target_prompt(float dt);
    std::vector<int> prompt_;  // the banner and the outline's pieces
    float prompt_t_ = 0;       // 0 away .. 1 shown
    // The grid's look: its scale (the layout's times this) and its art's alpha.
    void set_grid_look(float scale, float art_alpha);
    void set_column_offset(float px); // the column's nodes this far out (right; left with the column left) of their places
    bool column_left_ = false;
    float column_px_ = 0;                         // the last offset
    float checker_x_ = 0, checker_y_ = 0, checker_scale_ = 1; // the checker's layout place (the right)
    std::vector<int> column_;
    void update_intro(float dt);
    void update_end(float dt);
    // Where a point of the PC's stage (y up) is on her screen, by her
    // container as drawn; its px per unit.
    void girl_point(float x, float y, float* sx, float* sy) const;
    float girl_px() const;
    // The labels (a burst label at the token, a pop label on her), from
    // per-font pools of the layout's text nodes (BurstLabel_<font>_<n> on the
    // bottom, PopLabel_<font>_<n> on the top).
    struct Label {
        int node = -1;
        bool pop = false;
        float t = 0, x = 0, y = 0, s = 1;
        const std::vector<int>* pool = nullptr;
    };
    void show_label(bool pop, const std::string& font, const std::string& text, float x, float y, float s);
    void update_labels(float dt);
    void hide_labels();
    std::vector<int>* label_pool(bool pop, const std::string& font);
    std::vector<std::pair<std::string, std::vector<int>>> burst_pools_, pop_pools_;
    std::vector<Label> labels_;
    // Her energy surge: her expression for its duration (eyes), her
    // knockback (to +knockback, at most 80, in 0.4 of it, out cubic; back in
    // the rest, in cubic), her flash (to the tint x 2 in 0.4 of it, back over
    // all of it, in-out sine), its particles.
    void show_surge(const PuzzleTokenDef::Trail& d);
    void update_surge(float dt);
    void end_surge();
    struct Surge {
        float t = -1, duration = 0;
        bool knock = false;
        float from_x = 0, to_x = 0;
        float from_tint[3] = {1, 1, 1}, to_tint[3] = {1, 1, 1};
    } surge_;
    Particles* particles_ = nullptr;
    Girl* girl_ = nullptr;
    int girl_container_ = -1;
    float girl_base_x_ = 0;
    UnityRandom trail_random_;

    Scene* scene_ = nullptr;
    Sounds* sounds_ = nullptr;
    std::unique_ptr<PuzzleGame> game_;
    int ui_ = -1, grid_ = -1, container_ = -1, held_ = -1, guide_h_ = -1, guide_v_ = -1;
    int grid_art_ = -1, grid_frame_ = -1, checker_ = -1, notifiers_ = -1;
    int status_ = -1, notifier_ = -1, burst_ = -1, gift_zone_ = -1, jackpot_label_ = -1;
    PuzzleExtras extras_;
    // The reveal, then the board dropping in: its time, -1 done.
    float intro_t_ = -1;
    bool begun_ = false;
    bool paused_ = false;
    // The end: the notifier (1 s wait, 0.25 s in, its burst, 2.5 s in all;
    // the bonus round's 1.5), the money label (up 32 units over 1 s, in over
    // 0.5 s, the count up over `seconds`; won: a pulse and her trail; out 1 s
    // later over 0.25 s), the grid away (1.25 s). Idle between them, waiting
    // to be told.
    enum class End : std::uint8_t { None, Notifier, Idle, Jackpot, Hide };
    End end_ = End::None;
    float end_t_ = 0;
    bool end_victory_ = false, end_sound_ = false, end_sparkle_ = false;
    int jackpot_money_ = 0;
    float jackpot_seconds_ = 1, jackpot_x_ = 0, jackpot_y_ = 0, jackpot_px_ = 1, jackpot_rolled_at_ = -1;
    // The status rolling down with the money label: the meter and counts to
    // 0 over `seconds`, the passion level 0, no MAX.
    bool roll_ = false;
    float roll_seconds_ = 0;
    float count_cap_ = 1.5f;  // the counts' longest step (the PC label's 1.5 s; the roll-down's `seconds`)
    int pool_[PuzzleGame::kSquares] = {};
    int meter_bar_ = -1, meter_label_ = -1, passion_label_ = -1, moves_label_ = -1, sentiment_label_ = -1;
    int max_passion_ = -1, max_moves_ = -1, max_sentiment_ = -1;
    float guide_h_y_ = 0, guide_v_x_ = 0;   // their base positions (the PC grid's)
    float guide_alpha_ = 0;                 // the slide guides' (to 0.5 over 0.2 s, back)
    bool touching_ = false;
    // The affection meter's display (tweened, out sine, 0.1 s a point up to
    // 1.5 s) and the counts' (as the PC's counting labels: out cubic, 0.1 s
    // a unit up to 1.5 s).
    float meter_shown_ = 0, meter_from_ = 0, meter_t_ = 0, meter_dur_ = 0;
    int meter_to_ = -1;
    // The meter's colour strip, sliding left behind its mask (the PC's 2 px
    // a frame at 60 fps, back to its start after 529 units): its node, its
    // layout x, and how far it has slid (kept from one date to the next).
    int meter_strip_ = -1;
    float meter_strip_x_ = 0, meter_slide_ = 0;
    int moves_shown_ = -1, moves_from_ = 0, moves_to_ = 0;
    float moves_t_ = 0, moves_dur_ = 0;
    int sent_shown_ = -1, sent_from_ = 0, sent_to_ = 0;
    float sent_t_ = 0, sent_dur_ = 0;
    int passion_shown_ = -1;
    std::vector<PuzzleGame::Event> pending_;
};

} // namespace nectar::core
