// The date's puzzle on screen (puzzle_view.h).

#include "nectar/core/puzzle_view.h"

#include "nectar/core/ease.h"
#include "nectar/core/girl.h"
#include "nectar/core/particles.h"
#include "nectar/core/sound.h"
#include "nectar/platform/platform.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace nectar::core {

namespace {

constexpr float kGuideFade = 0.2f;      // the PC's slide guides: 0.2 s, to 0.5
constexpr float kViewScale = 0.266667f;  // the location's views: a PC unit at scale 1, in px
constexpr float kCountPerUnit = 0.1f;   // the PC's label count: seconds a unit
constexpr float kCountMax = 1.5f;       // and its longest

// The PC's money format (no sign): commas every three digits.
std::string with_commas(int v) {
    std::string digits = std::to_string(v < 0 ? -v : v), out;
    int n = 0;
    for (int i = static_cast<int>(digits.size()) - 1; i >= 0; --i) {
        out.insert(out.begin(), digits[static_cast<std::size_t>(i)]);
        if (++n % 3 == 0 && i > 0) out.insert(out.begin(), ',');
    }
    return v < 0 ? "-" + out : out;
}

} // namespace

bool PuzzleView::bind(Scene* scene, Sounds* sounds, Particles* particles) {
    scene_ = scene;
    sounds_ = sounds;
    particles_ = particles;
    trail_random_.init_state(static_cast<std::uint32_t>(platform::now_us()));
    burst_pools_.clear();
    pop_pools_.clear();
    labels_.clear();
    // The labels' pools: unseen until used (the layout shows them).
    for (int n = 0; n < scene->node_count(); ++n) {
        const char* name = scene->node_name(n);
        if (name && (std::strncmp(name, "BurstLabel_", 11) == 0 || std::strncmp(name, "PopLabel_", 9) == 0)) scene->set_hidden(n, true);
    }
    const char* g = "PuzzleUI/PuzzleGrid";
    char path[160];
    ui_ = scene->find_path("PuzzleUI");
    grid_ = scene->find_path(g);
    std::snprintf(path, sizeof path, "%s/PuzzleTokenContainer", g);
    container_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleTokHeld", g);
    held_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleGridSlideGuideHorizontal", g);
    guide_h_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleGridSlideGuideVertical", g);
    guide_v_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleGridArt", g);
    grid_art_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleGridFrame", g);
    grid_frame_ = scene->find_path(path);
    checker_ = scene->find_path("SideChecker");
    if (checker_ >= 0) scene->place(checker_, &checker_x_, &checker_y_, &checker_scale_);
    for (int k = 0; k < PuzzleGame::kSquares; ++k) {
        std::snprintf(path, sizeof path, "%s/PuzzleTokenContainer/PuzzleTok%d", g, k);
        pool_[k] = scene->find_path(path);
        if (pool_[k] < 0) return false;
    }
    const char* s = "PuzzleUI/PuzzleStatus";
    std::snprintf(path, sizeof path, "%s/PuzzleStatusAffectionMeter/PuzzleStatusAffectionMeterBarContainer", s);
    meter_bar_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleStatusAffectionMeter/PuzzleStatusAffectionMeterBarContainer/PuzzleStatusAffectionMeterBar", s);
    meter_strip_ = scene->find_path(path);
    if (meter_strip_ >= 0) meter_strip_x_ = scene->anim(meter_strip_)->x;
    std::snprintf(path, sizeof path, "%s/PuzzleStatusAffectionMeter/PuzzleStatusAffectionMeterLabel", s);
    meter_label_ = scene->find_path(path);
    const char* r = "PuzzleUI/PuzzleStatus/PuzzleStatusResources";
    std::snprintf(path, sizeof path, "%s/PuzzleStatusResourcePassion/PuzzleStatusResourcePassionLabel", r);
    passion_label_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleStatusResourceMoves/PuzzleStatusResourceMovesLabel", r);
    moves_label_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleStatusResourceSentiment/PuzzleStatusResourceSentimentLabel", r);
    sentiment_label_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleStatusResourcePassion/PuzzleStatusResourcePassionMax", r);
    max_passion_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleStatusResourceMoves/PuzzleStatusResourceMovesMax", r);
    max_moves_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleStatusResourceSentiment/PuzzleStatusResourceSentimentMax", r);
    max_sentiment_ = scene->find_path(path);
    if (ui_ < 0 || container_ < 0 || held_ < 0 || grid_art_ < 0 || grid_frame_ < 0 || meter_bar_ < 0 || meter_label_ < 0 ||
        passion_label_ < 0 || moves_label_ < 0 || sentiment_label_ < 0) {
        return false;
    }
    // The slide guides' places (the PC grid's base x / y; ours y down).
    if (guide_h_ >= 0) guide_h_y_ = scene->anim(guide_h_)->y;
    if (guide_v_ >= 0) guide_v_x_ = scene->anim(guide_v_)->x;
    for (int k = 0; k < PuzzleGame::kSquares; ++k) scene->set_hidden(pool_[k], true);
    scene->set_hidden(held_, true);
    // The end's notifier (its success or failure art, its burst): unseen
    // until the date ends (the PC's grid starts it at alpha 0; step 4 shows
    // it).
    std::snprintf(path, sizeof path, "%s/PuzzleGridNotifiers", g);
    notifiers_ = scene->find_path(path);
    if (notifiers_ >= 0) scene->set_hidden(notifiers_, true);
    std::snprintf(path, sizeof path, "%s/PuzzleGridNotifiers/PuzzleGridNotifier", g);
    notifier_ = scene->find_path(path);
    std::snprintf(path, sizeof path, "%s/PuzzleGridNotifiers/PuzzleGridNotifierBurst", g);
    burst_ = scene->find_path(path);
    status_ = scene->find_path("PuzzleUI/PuzzleStatus");
    gift_zone_ = scene->find_path("PuzzleUI/PuzzleStatus/PuzzleStatusGiftZone");
    // The pick's guides (layout PuzzleGuide<n>, one a square at most).
    guides_.clear();
    for (int k = 0; k < PuzzleGame::kSquares; ++k) {
        std::snprintf(path, sizeof path, "PuzzleGuide%d", k);
        const int n = scene->find(path);
        if (n < 0) break;
        scene->set_hidden(n, true);
        guides_.push_back(n);
    }
    // The target prompt (layout TargetPromptBanner, TargetOutlineA-D):
    // unseen until a gift waits for its pick.
    prompt_.clear();
    for (const char* name : {"TargetPromptBanner", "TargetOutlineA", "TargetOutlineB", "TargetOutlineC", "TargetOutlineD"}) {
        const int n = scene->find(name);
        if (n < 0) continue;
        scene->set_hidden(n, true);
        prompt_.push_back(n);
    }
    // The money label (layout JackpotLabel, the PC's jackpot font): unseen
    // until the end.
    jackpot_label_ = scene->find("JackpotLabel");
    if (jackpot_label_ >= 0) scene->set_hidden(jackpot_label_, true);
    return true;
}

constexpr float kColumnWidth = 49.0f;   // the bottom's column (the checker, from the grid's edge to the screen's)

void PuzzleView::set_column_offset(float px) {
    column_px_ = px;
    const float ox = column_left_ ? -px : px; // (out past the screen's own edge)
    if (NodeAnim* a = scene_->anim(checker_)) a->ox = ox;
    for (int n : column_) {
        if (NodeAnim* a = scene_->anim(n)) a->ox = ox;
    }
}

void PuzzleView::set_column_left(bool left) {
    // The checker mirrored to the screen's left edge (it is the column's
    // width, kColumnWidth), the board moved right by it (its frame mirrored).
    column_left_ = left;
    if (!scene_) return;
    if (checker_ >= 0) scene_->set_place(checker_, left ? 0.0f : checker_x_, checker_y_, checker_scale_);
    if (NodeAnim* a = scene_->anim(grid_)) a->ox = left ? kColumnWidth : 0;
    set_column_offset(column_px_);
}

void PuzzleView::prepare() {
    if (!scene_) return;
    scene_->set_hidden(ui_, false);
    scene_->set_hidden(grid_, true);
    if (checker_ >= 0) scene_->set_hidden(checker_, false);
    set_column_offset(kColumnWidth); // off the screen until the grid drops
    for (int n : {max_passion_, max_moves_, max_sentiment_}) {
        if (n >= 0) scene_->set_hidden(n, true);
    }
}

void PuzzleView::set_grid_look(float scale, float art_alpha) {
    if (NodeAnim* a = scene_->anim(grid_)) a->sx = a->sy = scale;
    for (int n : {grid_art_, grid_frame_}) {
        if (NodeAnim* a = scene_->anim(n)) a->alpha = art_alpha;
    }
}

bool PuzzleView::start(const PuzzleSetup& setup, UnityRandom* random, const LocationDef& location, int daytime, char* error,
                       std::size_t error_size) {
    // The PC's grid as it's shown: its art by the location's background for
    // the daytime (none for that daytime: the first).
    const bool has = daytime >= 0 && daytime < 4 && !location.grid_background[daytime].empty();
    const std::string bg = has ? location.grid_background[daytime] : location.first_grid_background;
    const std::string border = has ? location.grid_border[daytime] : location.first_grid_border;
    if (bg.empty()) {
        std::snprintf(error, error_size, "puzzle: %s has no grid art (convert again)", location.name.c_str());
        return false;
    }
    // The place's sheet holds both (layout group=date_grid_:1: the key is
    // the name after date_grid_bg_), loaded once for the pair; two lazy
    // loads of one collection would replace each other.
    static constexpr char kBgPrefix[] = "date_grid_bg_";
    const std::string key = bg.rfind(kBgPrefix, 0) == 0 ? bg.substr(sizeof kBgPrefix - 1) : bg;
    if (!scene_->load_lazy(grid_art_, key.c_str(), error, error_size) || !scene_->set_sprite(grid_art_, bg.c_str())) return false;
    if (!border.empty() && !scene_->set_sprite(grid_frame_, border.c_str())) {
        std::snprintf(error, error_size, "puzzle: %s isn't in %s's grid sheet (convert again)", border.c_str(), location.name.c_str());
        return false;
    }
    scene_->set_hidden(grid_frame_, border.empty());
    game_ = std::make_unique<PuzzleGame>(setup, random);
    // The game at the arrival, as the PC starts it: the status shows
    // its goal, moves and sentiment through her greeting; the grid stays
    // away until reveal().
    scene_->set_hidden(grid_, true);
    intro_t_ = -1;
    begun_ = false;
    paused_ = false;
    end_ = End::None;
    roll_ = false;
    count_cap_ = kCountMax;
    if (notifiers_ >= 0) scene_->set_hidden(notifiers_, true);
    if (jackpot_label_ >= 0) scene_->set_hidden(jackpot_label_, true);
    // (No pick waiting: the prompt away.)
    prompt_t_ = 0;
    for (int n : prompt_) scene_->set_hidden(n, true);
    if (NodeAnim* a = scene_->anim(container_)) a->group_alpha = 1;
    // The tokens' sprites by id (token_sprite_id).
    token_level_count_ = 1;
    for (const PuzzleTokenDef& d : setup.defs) token_level_count_ = std::max(token_level_count_, static_cast<int>(d.levels.size()));
    token_ids_.assign(setup.defs.size() * static_cast<std::size_t>(token_level_count_) * 4, -1);
    token_named_.assign(token_ids_.size(), false);
    for (std::size_t di = 0; di < setup.defs.size(); ++di) {
        const PuzzleTokenDef& d = setup.defs[di];
        for (std::size_t li = 0; li < d.levels.size(); ++li) {
            const std::string* names[4] = {&d.levels[li].sprite, &d.levels[li].over, &d.levels[li].bonus, &d.levels[li].bonus_over};
            for (int v = 0; v < 4; ++v) {
                const std::size_t at = (di * static_cast<std::size_t>(token_level_count_) + li) * 4 + static_cast<std::size_t>(v);
                token_named_[at] = !names[v]->empty();
                token_ids_[at] = names[v]->empty() ? -1 : scene_->sprite_id(pool_[0], names[v]->c_str());
            }
        }
    }
    meter_label_shown_ = meter_goal_shown_ = -1;
    prepare();
    meter_to_ = -1;
    moves_shown_ = sent_shown_ = passion_shown_ = -1;
    guide_alpha_ = 0;
    touching_ = false;
    pending_.clear();
    hide_labels();
    end_surge();
    sync_status(0);
    sync_tokens();
    platform::log("puzzle: begun at %s (%s, %s), goal %d, %d moves", location.name.c_str(), bg.c_str(),
                  border.empty() ? "no border" : border.c_str(), game_->goal(), game_->moves());
    return true;
}

void PuzzleView::stop() {
    if (!scene_) return;
    game_.reset();
    hide_labels();
    end_surge();
    scene_->set_hidden(ui_, true);
    if (checker_ >= 0) scene_->set_hidden(checker_, true);
    for (int k = 0; k < PuzzleGame::kSquares; ++k) scene_->set_hidden(pool_[k], true);
    for (int n : guides_) scene_->set_hidden(n, true);
    scene_->set_hidden(held_, true);
    scene_->unload_lazy(grid_art_); // (the frame's is the same sheet)
    // As the PC leaves them for the next date (as it travels from the date).
    set_grid_look(1, 1);
    if (NodeAnim* a = scene_->anim(container_)) a->group_alpha = 1;
    if (notifiers_ >= 0) scene_->set_hidden(notifiers_, true);
    if (jackpot_label_ >= 0) scene_->set_hidden(jackpot_label_, true);
    intro_t_ = -1;
    begun_ = false;
    paused_ = false;
    end_ = End::None;
    roll_ = false;
    count_cap_ = kCountMax;
}

void PuzzleView::reveal() {
    // The PC's grid reveal: the grid from 0.9 (out back) with its art
    // fading in, 0.75 s; the board dropping in once it's shown.
    if (!game_ || intro_t_ >= 0 || begun_) return;
    scene_->set_hidden(grid_, false);
    set_grid_look(0.9f, 0);
    intro_t_ = 0;
}

void PuzzleView::update_intro(float dt) {
    intro_t_ += dt;
    constexpr float kReveal = 0.75f;
    const float t = std::min(intro_t_, kReveal);
    set_grid_look(0.9f + 0.1f * ease(Ease::OutBack, t, kReveal), ease(Ease::OutCubic, t, kReveal));
    set_column_offset(kColumnWidth * (1 - ease(Ease::OutCubic, t, kReveal))); // the column in from the right with it
    if (intro_t_ < kReveal) return;
    set_grid_look(1, 1);
    set_column_offset(0);
    intro_t_ = -1;
    begun_ = true;
    game_->begin(); // the grid shown
}

void PuzzleView::begin_end(bool victory) {
    // The game over: the notifier's art (success / failure), both it
    // and its burst at twice their size and unseen; the slide guides go.
    if (!game_) return;
    end_ = End::Notifier;
    end_t_ = 0;
    end_victory_ = victory;
    end_sound_ = end_sparkle_ = false;
    const char* art = victory ? "ui_puzzlegrid_notifier_success" : "ui_puzzlegrid_notifier_failure";
    for (int n : {notifier_, burst_}) {
        if (n < 0) continue;
        scene_->set_sprite(n, art);
        if (NodeAnim* a = scene_->anim(n)) {
            a->sx = a->sy = 2;
            a->alpha = 0;
        }
    }
    if (notifiers_ >= 0) scene_->set_hidden(notifiers_, false);
}

void PuzzleView::begin_jackpot(int money, bool victory, float seconds) {
    // The money reward: the MAX badges off, the meter and counts to 0 over
    // `seconds` (won 4 s, lost 2.5), the passion level 0; the label 50 left
    // and 40 down of the PC's gift zone, which sits over her (the stage's
    // 956, 507: her chest), placed on her as drawn, its count from zero.
    end_ = End::Jackpot;
    end_t_ = 0;
    end_victory_ = victory;
    jackpot_money_ = money;
    jackpot_seconds_ = std::max(seconds, 1.0f);
    jackpot_rolled_at_ = -1;
    roll_ = true;
    roll_seconds_ = seconds;
    count_cap_ = seconds;
    meter_from_ = meter_shown_;
    meter_to_ = 0;
    meter_t_ = 0;
    meter_dur_ = seconds;
    if (girl_container_ >= 0) {
        girl_point(956 - 50, 507 - 40, &jackpot_x_, &jackpot_y_);
        jackpot_px_ = girl_px();
    } else {
        float gx = 0, gy = 0;
        const int at = gift_zone_ >= 0 ? gift_zone_ : status_;
        scene_->screen_position(at, &gx, &gy);
        jackpot_px_ = scene_->screen_scale(at);
        jackpot_x_ = gx - 50 * jackpot_px_;
        jackpot_y_ = gy + 40 * jackpot_px_;
    }
    if (jackpot_label_ >= 0) {
        scene_->set_text(jackpot_label_, "+0 Munie");
        scene_->set_place(jackpot_label_, jackpot_x_, jackpot_y_, jackpot_px_ / kViewScale);
        if (NodeAnim* a = scene_->anim(jackpot_label_)) {
            a->alpha = 0;
            a->sx = a->sy = 1;
        }
        scene_->set_hidden(jackpot_label_, false);
    }
    if (sounds_) sounds_->play_ui(victory ? "UIPuzzleGrid.successJackpotSound" : "UIPuzzleGrid.failureJackpotSound");
}

void PuzzleView::begin_hide() {
    end_ = End::Hide;
    end_t_ = 0;
}

void PuzzleView::update_end(float dt) {
    if (end_ == End::None || end_ == End::Idle) return;
    end_t_ += dt;
    const float t = end_t_;
    auto done = [&](PuzzleGame::Event::Kind kind) {
        end_ = End::Idle;
        PuzzleGame::Event e;
        e.kind = kind;
        pending_.push_back(e);
    };
    if (end_ == End::Notifier) {
        // At 1 s: the notifier and its burst to their size and seen (0.25 s, in
        // cubic), the sounds; at 1.25 the burst stretches (1.25 x 2) and fades
        // (0.25 s, out cubic), the sparkle (won); done at 2.5 s (the bonus
        // round's 1.5).
        const float in = ease(Ease::InCubic, std::clamp(t - 1.0f, 0.0f, 0.25f), 0.25f);
        if (NodeAnim* a = scene_->anim(notifier_)) {
            a->sx = a->sy = 2 - in;
            a->alpha = in;
        }
        if (NodeAnim* a = scene_->anim(burst_)) {
            const float out = ease(Ease::OutCubic, std::clamp(t - 1.25f, 0.0f, 0.25f), 0.25f);
            a->sx = (2 - in) + (1.25f - 1) * out;
            a->sy = (2 - in) + (2 - 1) * out;
            a->alpha = in * (1 - out);
        }
        const bool bonus = game_ && game_->bonus_round();
        if (t >= 1.0f && !end_sound_) {
            end_sound_ = true;
            if (sounds_ && !bonus) sounds_->play_ui(end_victory_ ? "UIPuzzleGrid.successSound" : "UIPuzzleGrid.failureSound");
        }
        if (t >= 1.25f && !end_sparkle_) {
            end_sparkle_ = true;
            if (end_victory_ && particles_ && !extras_.notifier_emitter.empty() && !extras_.notifier_group.empty() && notifier_ >= 0) {
                float nx = 0, ny = 0;
                scene_->screen_position(notifier_, &nx, &ny);
                const float px = scene_->screen_scale(notifier_);
                particles_->emit(gfx::Screen::Bottom, extras_.notifier_emitter.c_str(), extras_.notifier_group.c_str(), nx, ny,
                                 128 * px, 38 * px, px, 1);
            }
        }
        if (t >= (bonus ? 1.5f : 2.5f)) done(PuzzleGame::Event::Kind::NotifierShown);
    } else if (end_ == End::Jackpot) {
        // The money label: up 32 units over 1 s (out cubic), seen over 0.5
        // (out cubic), the count to the money over `seconds` (out cubic);
        // rolled: the money's yours and (won) a pulse to 1.2 and back (0.25
        // s each) with her trail; 1 s after, gone over 0.25 s (in sine).
        const float rise = 32 * jackpot_px_ * ease(Ease::OutCubic, std::min(t, 1.0f), 1.0f);
        float alpha = ease(Ease::OutCubic, std::min(t, 0.5f), 0.5f);
        float scale = 1;
        if (jackpot_rolled_at_ < 0) {
            const float k = ease(Ease::OutCubic, std::min(t, jackpot_seconds_), jackpot_seconds_);
            char text[32];
            std::snprintf(text, sizeof text, "+%d Munie", static_cast<int>(std::lround(jackpot_money_ * k)));
            if (jackpot_label_ >= 0) scene_->set_text(jackpot_label_, text);
            if (t >= jackpot_seconds_) {
                jackpot_rolled_at_ = t;
                PuzzleGame::Event e;
                e.kind = PuzzleGame::Event::Kind::JackpotRolled;
                pending_.push_back(e);
                if (end_victory_) trail_end(extras_.jackpot_trail, std::string());
            }
        } else {
            const float since = t - jackpot_rolled_at_;
            if (end_victory_) {
                scale = since < 0.25f ? 1 + 0.2f * ease(Ease::OutCubic, since, 0.25f)
                                      : 1.2f - 0.2f * ease(Ease::InCubic, std::min(since - 0.25f, 0.25f), 0.25f);
            }
            if (since >= 1.0f) alpha *= 1 - ease(Ease::InSine, std::min(since - 1.0f, 0.25f), 0.25f);
            if (since >= 1.25f) {
                if (jackpot_label_ >= 0) scene_->set_hidden(jackpot_label_, true);
                done(PuzzleGame::Event::Kind::JackpotDone);
                return;
            }
        }
        if (jackpot_label_ >= 0) {
            scene_->set_place(jackpot_label_, jackpot_x_, jackpot_y_ - rise, jackpot_px_ / kViewScale);
            if (NodeAnim* a = scene_->anim(jackpot_label_)) {
                a->alpha = alpha;
                a->sx = a->sy = scale;
            }
        }
    } else if (end_ == End::Hide) {
        // The grid hidden: from 0.25 s the notifier back to twice its size and
        // gone (0.25 s, in sine) as the tokens fade (in cubic); from 0.5 s the
        // grid to 0.9 (in back) as its art fades (in cubic), 0.75 s.
        const float out = ease(Ease::InSine, std::clamp(t - 0.25f, 0.0f, 0.25f), 0.25f);
        for (int n : {notifier_, burst_}) {
            if (NodeAnim* a = scene_->anim(n)) {
                if (n == notifier_) a->sx = a->sy = 1 + out;
                a->alpha = (n == notifier_ ? 1 : 0) * (1 - out);
            }
        }
        if (NodeAnim* a = scene_->anim(container_)) a->group_alpha = 1 - ease(Ease::InCubic, std::clamp(t - 0.25f, 0.0f, 0.25f), 0.25f);
        const float k = std::clamp(t - 0.5f, 0.0f, 0.75f);
        set_grid_look(1 - 0.1f * ease(Ease::InBack, k, 0.75f), 1 - ease(Ease::InCubic, k, 0.75f));
        set_column_offset(kColumnWidth * ease(Ease::InCubic, k, 0.75f)); // the column out to the right with it
        if (t >= 1.25f) {
            if (notifiers_ >= 0) scene_->set_hidden(notifiers_, true);
            end_ = End::None;
            PuzzleGame::Event e;
            e.kind = PuzzleGame::Event::Kind::GridHidden;
            pending_.push_back(e);
        }
    }
}

void PuzzleView::update(float dt, const input::State& in) {
    if (!game_) {
        // No game: a scene give's labels and surge still run (give_end).
        update_labels(dt);
        update_surge(dt);
        return;
    }
    if (paused_) {
        // The PC's puzzle paused: nothing moves; the nodes stay as they are.
        touching_ = in.touch.down;
        return;
    }
    if (intro_t_ >= 0) update_intro(dt);
    // The stylus in the token container's units (the PC's: y up); none
    // before the board's in or once the date is over.
    float ox = 0, oy = 0;
    scene_->screen_position(container_, &ox, &oy);
    const float s = scene_->screen_scale(container_);
    if (s > 0 && begun_ && end_ == End::None) {
        const float x = (in.touch.x - ox) / s, y = -(in.touch.y - oy) / s;
        if (in.touch.down && !touching_) game_->pointer_down(x, y);
        else if (in.touch.down) game_->pointer_move(x, y);
        else if (touching_) game_->pointer_up();
    }
    touching_ = in.touch.down;
    if (begun_) game_->update(dt);
    for (PuzzleGame::Event& e : game_->take_events()) {
        handle(e);
    }
    update_end(dt);
    update_labels(dt);
    update_surge(dt);
    sync_tokens();
    sync_guides();
    sync_target_prompt(dt);
    sync_status(dt);
}

void PuzzleView::sync_target_prompt(float dt) {
    // The PC's target prompt shown / hidden: alpha 1 / 0 over 0.2 s. The
    // PC's sprite is the board's outline with the banner on its bottom edge;
    // here the banner is raised to be whole on the screen (Nectar's own
    // change from the PC: at its place the screen's bottom cut the banner
    // off).
    constexpr float kFade = 0.2f;
    prompt_t_ = game_->targeting() ? std::min(1.0f, prompt_t_ + dt / kFade) : std::max(0.0f, prompt_t_ - dt / kFade);
    for (int n : prompt_) {
        scene_->set_hidden(n, prompt_t_ <= 0);
        if (NodeAnim* a = scene_->anim(n)) a->alpha = prompt_t_;
    }
}

void PuzzleView::sync_guides() {
    // The PC's target guide: 0.75 over each square the pick
    // would take (0.05 s in), gone as the finger leaves or picks.
    const std::vector<int>& at = game_->target_guides();
    guide_t_ = at.empty() ? 0 : std::min(guide_t_ + 1.0f / 60.0f, 0.05f);
    for (std::size_t k = 0; k < guides_.size(); ++k) {
        const int n = guides_[k];
        if (k >= at.size()) {
            scene_->set_hidden(n, true);
            continue;
        }
        const int p = at[k];
        NodeAnim* a = scene_->anim(n);
        a->x = static_cast<float>(p % PuzzleGame::kCols) * PuzzleGame::kSquare + 41;
        a->y = static_cast<float>(p / PuzzleGame::kCols) * PuzzleGame::kSquare + 41;
        a->alpha = 0.75f * guide_t_ / 0.05f;
        scene_->set_hidden(n, false);
    }
}

std::vector<PuzzleGame::Event> PuzzleView::take_events() {
    std::vector<PuzzleGame::Event> out;
    out.swap(pending_);
    return out;
}

bool PuzzleView::cell_rect(int row, int col, float* x0, float* y0, float* x1, float* y1) const {
    if (!scene_ || container_ < 0 || !game_ || row < 0 || row >= PuzzleGame::kRows || col < 0 || col >= PuzzleGame::kCols) return false;
    float ox = 0, oy = 0;
    scene_->screen_position(container_, &ox, &oy);
    const float s = scene_->screen_scale(container_);
    if (s <= 0) return false;
    // (PuzzleGame::pointer_down: col = x / 82, row = -y / 82, y up.)
    *x0 = ox + static_cast<float>(col) * PuzzleGame::kSquare * s;
    *x1 = *x0 + PuzzleGame::kSquare * s;
    *y0 = oy + static_cast<float>(row) * PuzzleGame::kSquare * s;
    *y1 = *y0 + PuzzleGame::kSquare * s;
    return true;
}

bool PuzzleView::to_board(float sx, float sy, float* x, float* y) const {
    if (!scene_ || container_ < 0) return false;
    float ox = 0, oy = 0;
    scene_->screen_position(container_, &ox, &oy);
    const float s = scene_->screen_scale(container_);
    if (s <= 0) return false;
    *x = (sx - ox) / s;
    *y = -(sy - oy) / s;
    return true;
}

void PuzzleView::handle(const PuzzleGame::Event& e) {
    using K = PuzzleGame::Event::Kind;
    auto group = [&](const char* name, int index) {
        // A sound group by index, clamped to its clips (the PC's Mathf.Clamp).
        if (!sounds_) return;
        for (int i = std::max(index, 0); i >= 0; --i) {
            char key[96];
            std::snprintf(key, sizeof key, "UIPuzzleGrid.%s#%d", name, i);
            if (sounds_->has_ui(key)) {
                sounds_->play_ui(key);
                return;
            }
        }
    };
    switch (e.kind) {
    case K::SoundPickup:
        if (sounds_) sounds_->play_ui("UIPuzzleGrid.tokenPickupSound");
        break;
    case K::SoundBadMove:
        if (sounds_) sounds_->play_ui("UIPuzzleGrid.badMoveSound");
        break;
    case K::SoundMatch: {
        const PuzzleTokenDef& d = game_->def(e.def);
        const std::string& clip = game_->bonus_round() ? d.bonus_match_sound : d.match_sound;
        if (sounds_ && !clip.empty()) sounds_->play_sound(clip.c_str());
        break;
    }
    case K::SoundTokenMatch: group("tokenMatchSounds", e.index); break;
    case K::SoundPowerMatch: group("tokenPowerMatchSounds", e.index); break;
    case K::Trail: play_trail(e, e.id >= 0); break;  // counted: full; over the limit: start only
    case K::Ping: play_trail(e, false); break;        // the reshuffle's, a gift's ping: start only
    case K::TrailEnd:                                 // a gift's: its end on her alone
        if (e.def >= 0 || e.trail >= 0) trail_end(trail_of(e), e.text, e.give_surge);
        break;
    case K::Burst:                                    // a burst label at the token
    case K::Pop: {                                    // a pop label where the finger is (a lasting effect's)
        const std::string& font = game_->def(e.def).trail.font;
        if (font.empty() || e.text.empty()) break;
        float ox = 0, oy = 0;
        scene_->screen_position(container_, &ox, &oy);
        const float s = scene_->screen_scale(container_);
        show_label(false, font, e.text, ox + e.x * s, oy - e.y * s, s);
        break;
    }
    case K::SoundClip:
        if (sounds_ && !e.text.empty()) sounds_->play_sound(e.text.c_str());
        break;
    default: pending_.push_back(e); break;
    }
}

void PuzzleView::play_trail(const PuzzleGame::Event& e, bool full) {
    // A trail: the burst and the splash where the token was; then (full)
    // its end over her at once: the splash at a random point of her (its
    // destination box) and her surge, the token's colour.
    if (!particles_ || (e.def < 0 && e.trail < 0)) {
        if (e.id >= 0) game_->trail_done(e.id);
        return;
    }
    const PuzzleTokenDef::Trail& d = trail_of(e);
    float ox = 0, oy = 0;
    scene_->screen_position(container_, &ox, &oy);
    const float s = scene_->screen_scale(container_);
    const float bx = ox + e.x * s, by = oy - e.y * s;  // the token's middle, bottom px
    if (!d.burst.empty()) particles_->emit(gfx::Screen::Bottom, "TokenEnergyBurst", d.burst.c_str(), bx, by, 0, 0, s, 1);
    if (!d.group.empty()) particles_->emit(gfx::Screen::Bottom, "TokenEnergySplash", d.group.c_str(), bx, by, 0, 0, s, 1);
    if (full) {
        trail_end(d, e.text);
        PuzzleGame::Event landed; // the trail landed: the bonus round's sounds
        landed.kind = PuzzleGame::Event::Kind::TrailLanded;
        pending_.push_back(landed);
    }
    if (e.id >= 0) game_->trail_done(e.id);
}

const PuzzleTokenDef::Trail& PuzzleView::trail_of(const PuzzleGame::Event& e) const {
    if (const PuzzleTokenDef::Trail* t = e.trail >= 0 ? game_->ability_trail(e.trail) : nullptr) return *t;
    return game_->def(e.def >= 0 ? e.def : 0).trail;
}

void PuzzleView::trail_end(const PuzzleTokenDef::Trail& d, const std::string& label, bool give_surge) {
    // Its end (a full trail's, the jackpot's end-only one): at a random point of
    // her destination box, the splash; her surge; the pop label; a contact
    // sound.
    if (girl_container_ < 0) return;
    // The landing box 50 units lower on her than the PC's (Nectar's own
    // change): with no flight up from the grid (Nectar's own too: the trails land at once) the splash
    // alone read high on her.
    constexpr float kTrailDrop = 50.0f;
    const float px = trail_random_.range(d.dest_x - d.dest_w / 2, d.dest_x + d.dest_w / 2);
    const float py = trail_random_.range(d.dest_y - kTrailDrop - d.dest_h / 2, d.dest_y - kTrailDrop + d.dest_h / 2);
    float ex = 0, ey = 0;
    girl_point(px, py, &ex, &ey);
    const float gpx = girl_px();
    if (particles_ && !d.group.empty()) particles_->emit(gfx::Screen::Top, "TokenEnergySplash", d.group.c_str(), ex, ey, 0, 0, gpx, 1);
    if (d.surge) {
        const PuzzleTokenDef::Trail* give = give_surge ? game_->give_trail() : nullptr;
        show_surge(give ? *give : d);
    }
    if (!d.font.empty() && !label.empty()) show_label(true, d.font, label, ex, ey, gpx);
    if (sounds_ && !d.contact.empty()) {
        const int k = trail_random_.range(0, static_cast<int>(d.contact.size()));
        sounds_->play_sound(d.contact[static_cast<std::size_t>(k)].c_str());
    }
}

void PuzzleView::give_end(const PuzzleTokenDef::Trail& d, const std::string& label, const std::string& extra) {
    if (girl_container_ < 0 || !scene_) return;
    trail_end(d, label);
    if (extra.empty() || d.font.empty()) return;
    // The PC's second pop label (at the cursor, down): under the
    // trail's end on her here, 60 units lower.
    float ex = 0, ey = 0;
    girl_point(d.dest_x, d.dest_y - 110, &ex, &ey);
    show_label(true, d.font, extra, ex, ey, girl_px());
}

void PuzzleView::set_girl(Girl* girl, int container) {
    girl_ = girl;
    girl_container_ = container;
    if (const NodeAnim* a = scene_ ? scene_->anim(container) : nullptr) girl_base_x_ = a->x;
}

float PuzzleView::girl_px() const { return scene_->screen_scale(girl_container_); }

void PuzzleView::girl_point(float x, float y, float* sx, float* sy) const {
    // Her container's origin is the stage's top left (the PC's 0, 900).
    float gx = 0, gy = 0;
    scene_->screen_position(girl_container_, &gx, &gy);
    const float px = girl_px();
    *sx = gx + x * px;
    *sy = gy + (900 - y) * px;
}

namespace {
constexpr int kLabelPool = 16;            // nodes per font in a pool (the layout's)
}  // namespace

std::vector<int>* PuzzleView::label_pool(bool pop, const std::string& font) {
    auto& pools = pop ? pop_pools_ : burst_pools_;
    for (auto& p : pools) {
        if (p.first == font) return &p.second;
    }
    std::vector<int> nodes;
    char name[128];
    for (int n = 0; n < kLabelPool; ++n) {
        std::snprintf(name, sizeof name, "%s_%s_%d", pop ? "PopLabel" : "BurstLabel", font.c_str(), n);
        const int node = scene_->find(name);
        if (node < 0) break;
        scene_->set_hidden(node, true);
        nodes.push_back(node);
    }
    if (nodes.empty()) platform::log("puzzle: no %s labels for %s (convert again)", pop ? "pop" : "burst", font.c_str());
    pools.emplace_back(font, std::move(nodes));
    return &pools.back().second;
}

void PuzzleView::show_label(bool pop, const std::string& font, const std::string& text, float x, float y, float s) {
    std::vector<int>* pool = label_pool(pop, font);
    if (pool->empty()) return;
    // A free node of the pool; all in use: the oldest's.
    int node = -1;
    for (int n : *pool) {
        bool used = false;
        for (const Label& l : labels_) used = used || l.node == n;
        if (!used) {
            node = n;
            break;
        }
    }
    if (node < 0) {
        for (std::size_t i = 0; i < labels_.size(); ++i) {
            if (labels_[i].pool == pool) {
                node = labels_[i].node;
                labels_.erase(labels_.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
    }
    if (node < 0) return;
    Label l;
    l.node = node;
    l.pop = pop;
    l.x = x;
    l.y = y;
    l.s = s;
    l.pool = pool;
    scene_->set_text(node, text.c_str());
    labels_.push_back(l);
    update_labels(0);
}

void PuzzleView::update_labels(float dt) {
    for (std::size_t i = 0; i < labels_.size();) {
        Label& l = labels_[i];
        l.t += dt;
        NodeAnim* a = scene_->anim(l.node);
        if (l.pop) {
            // A pop label: from (0.25, 0.8) to 1 in 0.25 s (out back), its
            // alpha to 0.9 (out sine) and out from 1.0 s (in sine), up 64 units
            // over 1.25 s (out cubic).
            if (l.t >= 1.25f) {
                scene_->set_hidden(l.node, true);
                labels_.erase(labels_.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            const float t = std::min(l.t, 0.25f);
            const float g = ease(Ease::OutBack, t, 0.25f);
            float alpha = 0.9f * ease(Ease::OutSine, t, 0.25f);
            if (l.t > 1.0f) alpha *= 1 - ease(Ease::InSine, l.t - 1.0f, 0.25f);
            scene_->set_hidden(l.node, false);
            scene_->set_place(l.node, l.x, l.y - 64 * ease(Ease::OutCubic, l.t, 1.25f) * l.s, l.s / kViewScale);
            if (a) {
                a->sx = 0.25f + 0.75f * g;
                a->sy = 0.8f + 0.2f * g;
                a->alpha = alpha;
            }
        } else {
            // A burst label: in a container at the token's middle, the label
            // 14 left and 4 down; the container to 1.8 over 0.55 s (out sine),
            // the alpha to 1 in 0.1 s (out sine) and out from 0.15 s over 0.4
            // (in sine).
            if (l.t >= 0.55f) {
                scene_->set_hidden(l.node, true);
                labels_.erase(labels_.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            const float k = 1 + 0.8f * ease(Ease::OutSine, l.t, 0.55f);
            float alpha = ease(Ease::OutSine, std::min(l.t, 0.1f), 0.1f);
            if (l.t > 0.15f) alpha = 1 - ease(Ease::InSine, l.t - 0.15f, 0.4f);
            scene_->set_hidden(l.node, false);
            scene_->set_place(l.node, l.x - 14 * k * l.s, l.y + 4 * k * l.s, k * l.s / kViewScale);
            if (a) a->alpha = alpha;
        }
        ++i;
    }
}

void PuzzleView::hide_labels() {
    for (const Label& l : labels_) scene_->set_hidden(l.node, true);
    labels_.clear();
}

void PuzzleView::show_surge(const PuzzleTokenDef::Trail& d) {
    NodeAnim* g = scene_->anim(girl_container_);
    if (!g) return;
    if (d.expression >= 0 && girl_ && !girl_->reading()) girl_->change_expression(d.expression, false, true, false, d.duration);
    // The sequence killed and made again from where she is.
    surge_.t = 0;
    surge_.duration = d.duration;
    surge_.knock = d.knockback > 0;
    surge_.from_x = g->x;
    surge_.to_x = std::min(g->x + d.knockback, girl_base_x_ + 80);
    for (int c = 0; c < 3; ++c) {
        surge_.from_tint[c] = g->tint[c];
        surge_.to_tint[c] = std::min(1.0f, d.tint[c] * 2 / 255.0f);
    }
    // Its particles, from her (948, 480).
    if (!d.surge_emitter.empty() && !d.surge_group.empty()) {
        float x = 0, y = 0;
        girl_point(948, 480, &x, &y);
        particles_->emit(gfx::Screen::Top, d.surge_emitter.c_str(), d.surge_group.c_str(), x, y, 0, 0, girl_px(), 1);
    }
}

void PuzzleView::update_surge(float dt) {
    if (surge_.t < 0) return;
    NodeAnim* g = scene_->anim(girl_container_);
    if (!g) return;
    surge_.t += dt;
    const float d = surge_.duration, in = 0.4f * d, t = surge_.t;
    if (surge_.knock) {
        if (t < in) g->x = surge_.from_x + (surge_.to_x - surge_.from_x) * ease(Ease::OutCubic, t, in);
        else if (t < d) g->x = surge_.to_x + (girl_base_x_ - surge_.to_x) * ease(Ease::InCubic, t - in, d - in);
        else g->x = girl_base_x_;
    }
    for (int c = 0; c < 3; ++c) {
        if (t < in) g->tint[c] = surge_.from_tint[c] + (surge_.to_tint[c] - surge_.from_tint[c]) * ease(Ease::InOutSine, t, in);
        else if (t < in + d) g->tint[c] = surge_.to_tint[c] + (1 - surge_.to_tint[c]) * ease(Ease::InOutSine, t - in, d);
        else g->tint[c] = 1;
    }
    if (t >= in + d && t >= d) surge_.t = -1;
}

void PuzzleView::end_surge() {
    if (surge_.t < 0) return;
    surge_.t = -1;
    if (NodeAnim* g = scene_ ? scene_->anim(girl_container_) : nullptr) {
        if (surge_.knock) g->x = girl_base_x_;
        g->tint[0] = g->tint[1] = g->tint[2] = 1;
    }
}

int PuzzleView::token_sprite_id(const PuzzleGame::Token& t) const {
    const PuzzleTokenDef& d = game_->def(t.def);
    if (d.levels.empty() || t.def < 0) return -1;
    const int li = std::clamp(t.level, 1, static_cast<int>(d.levels.size())) - 1;
    const std::size_t base = (static_cast<std::size_t>(t.def) * static_cast<std::size_t>(token_level_count_) + static_cast<std::size_t>(li)) * 4;
    if (base + 3 >= token_ids_.size()) return -1;
    // A token level's sprite, as the PC picks it: the bonus round's sprite
    // when it names one, its over variant when highlighted.
    int v;
    if (game_->bonus_round() && token_named_[base + 2]) v = t.highlighted && token_named_[base + 3] ? 3 : 2;
    else v = t.highlighted && token_named_[base + 1] ? 1 : 0;
    return token_ids_[base + static_cast<std::size_t>(v)];
}

void PuzzleView::sync_tokens() {
    // Every token alive, in the pool (the board never holds more than 56).
    int k = 0;
    for (int i = 0; i < game_->token_count() && k < PuzzleGame::kSquares; ++i) {
        const PuzzleGame::Token& t = game_->token(i);
        if (!t.alive) continue;
        const int node = pool_[k++];
        if (const int id = token_sprite_id(t); id >= 0) scene_->set_sprite_id(node, id);
        NodeAnim* a = scene_->anim(node);
        a->x = t.x;
        a->y = -t.y;
        a->alpha = t.alpha;
        scene_->set_hidden(node, false);
    }
    for (; k < PuzzleGame::kSquares; ++k) scene_->set_hidden(pool_[k], true);
    // The held token: under the stylus (the cursor's -41, 41: its middle), and
    // back to its square when the move is cancelled.
    const int held = game_->moving_token();
    const PuzzleState st = game_->state();
    if (held >= 0 && (st == PuzzleState::Moving || st == PuzzleState::Stopping)) {
        if (const int id = token_sprite_id(game_->token(held)); id >= 0) scene_->set_sprite_id(held_, id);
        NodeAnim* a = scene_->anim(held_);
        const NodeAnim* c = scene_->anim(container_);
        a->x = c->x + game_->cursor_x() - 41;
        a->y = c->y - (game_->cursor_y() + 41);
        a->alpha = 1;
        scene_->set_hidden(held_, false);
    } else {
        scene_->set_hidden(held_, true);
    }
    // The slide guides on the held token's row and column (0.5, 0.2 s).
    const bool guides = game_->slide_guides() && game_->move_from() >= 0;
    if (guides) {
        const int from = game_->move_from();
        if (guide_h_ >= 0) scene_->anim(guide_h_)->y = guide_h_y_ + static_cast<float>(from / PuzzleGame::kCols) * PuzzleGame::kSquare;
        if (guide_v_ >= 0) scene_->anim(guide_v_)->x = guide_v_x_ + static_cast<float>(from % PuzzleGame::kCols) * PuzzleGame::kSquare;
    }
    for (int n : {guide_h_, guide_v_}) {
        if (n >= 0) scene_->anim(n)->alpha = guide_alpha_;
    }
}

void PuzzleView::set_count(int node, int* shown, int* from, int* to, float* t, float* dur, int value, int digits) {
    // The PC's counting label (0.1 s a unit, at most 1.5): out cubic; a step of
    // one (or the first) at once.
    if (*shown < 0) {
        *shown = *from = *to = value;
        *dur = 0;
    } else if (value != *to) {
        *from = *shown;
        *to = value;
        *t = 0;
        const int n = std::abs(*to - *from);
        *dur = n <= 1 ? 0 : std::min(kCountPerUnit * static_cast<float>(n), count_cap_);
        if (*dur <= 0) *shown = value;
    }
    char text[16];
    std::snprintf(text, sizeof text, "%0*d", digits, *shown);
    scene_->set_text(node, text);
}

void PuzzleView::sync_status(float dt) {
    const PuzzleGame& g = *game_;
    // The meter's shown affection (out sine, 0.1 s a point, up to 1.5 s).
    if (meter_to_ < 0) {
        meter_shown_ = meter_from_ = static_cast<float>(g.affection());
        meter_to_ = g.affection();
        meter_dur_ = 0;
    } else if (!roll_ && g.affection() != meter_to_) {
        meter_from_ = meter_shown_;
        meter_to_ = g.affection();
        meter_t_ = 0;
        meter_dur_ = std::min(0.1f * std::fabs(static_cast<float>(meter_to_) - meter_shown_), 1.5f);
    }
    if (meter_dur_ > 0) {
        meter_t_ += dt;
        const float e = ease(Ease::OutSine, std::min(meter_t_, meter_dur_), meter_dur_);
        meter_shown_ = meter_from_ + (static_cast<float>(meter_to_) - meter_from_) * e;
        if (meter_t_ >= meter_dur_) meter_dur_ = 0;
    } else {
        meter_shown_ = static_cast<float>(meter_to_);
    }
    const int shown = static_cast<int>(meter_shown_);
    if (shown != meter_label_shown_ || g.goal() != meter_goal_shown_) {  // (not every frame)
        meter_label_shown_ = shown;
        meter_goal_shown_ = g.goal();
        const std::string label = with_commas(shown) + " / " + with_commas(g.goal());
        scene_->set_text(meter_label_, label.c_str());
    }
    // The bar shown from x 3 (the PC's left mask hides 0..3) to 3 + 452 x
    // shown / goal (its bar mask hides the rest up to 455), over the masks'
    // height, y -2..48: the whole bar (46 tall, from its top at 0).
    const float ratio = g.goal() > 0 ? static_cast<float>(shown) / static_cast<float>(g.goal()) : 0;
    scene_->set_clip(meter_bar_, 3, -2, 452.0f * ratio, 50);
    // The colour strip slides left (120 units a second), back to its start
    // after 529.
    if (meter_strip_ >= 0) {
        meter_slide_ += 120.0f * dt;
        while (meter_slide_ >= 529.0f) meter_slide_ -= 529.0f;
        if (NodeAnim* a = scene_->anim(meter_strip_)) a->x = meter_strip_x_ - meter_slide_;
    }
    // Passion: its level (as the PC's status sets it); the roll-down's 0.
    const int passion_level = roll_ ? 0 : g.passion_level();
    if (passion_level != passion_shown_) {
        passion_shown_ = passion_level;
        char text[64];
        std::snprintf(text, sizeof text, "Lvl %d^CFFFFFF80 (+%d%%)", passion_shown_, passion_shown_ * 25);
        scene_->set_text(passion_label_, text);
    }
    // Moves and sentiment (leading zeros: 2 digits, sentiment's flag 3).
    auto step = [&](int* shown_v, int from, int to, float* t, float* dur) {
        if (*dur <= 0) return;
        *t += dt;
        const float e = ease(Ease::OutCubic, std::min(*t, *dur), *dur);
        *shown_v = static_cast<int>(static_cast<float>(from) + static_cast<float>(to - from) * e);
        if (*t >= *dur) {
            *dur = 0;
            *shown_v = to;
        }
    };
    step(&moves_shown_, moves_from_, moves_to_, &moves_t_, &moves_dur_);
    step(&sent_shown_, sent_from_, sent_to_, &sent_t_, &sent_dur_);
    set_count(moves_label_, &moves_shown_, &moves_from_, &moves_to_, &moves_t_, &moves_dur_, roll_ ? 0 : g.moves(), 2);
    set_count(sentiment_label_, &sent_shown_, &sent_from_, &sent_to_, &sent_t_, &sent_dur_, roll_ ? 0 : g.sentiment(), 3);
    // The MAX badges at a resource's top (as the PC sets a resource); none
    // through the roll-down.
    if (max_passion_ >= 0) scene_->set_hidden(max_passion_, roll_ || g.passion() < g.max_passion());
    if (max_moves_ >= 0) scene_->set_hidden(max_moves_, roll_ || g.moves() < g.max_moves());
    if (max_sentiment_ >= 0) scene_->set_hidden(max_sentiment_, roll_ || g.sentiment() < 999);
    // The slide guides' fade.
    const float target = g.slide_guides() ? 0.5f : 0.0f;
    const float stepv = dt / kGuideFade * 0.5f;
    guide_alpha_ = guide_alpha_ < target ? std::min(target, guide_alpha_ + stepv) : std::max(target, guide_alpha_ - stepv);
}

} // namespace nectar::core
