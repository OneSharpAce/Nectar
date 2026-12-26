// The date's puzzle, the PC's logic (puzzle.h). The PC's order of calls,
// checks and random draws is kept, as are its quirks (noted where they are).

#include "nectar/core/puzzle.h"
#include "nectar/core/game_text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nectar::core {

namespace {

// The PC's puzzle tables are content/tables.txt's (game_table_int/_float).
// The four directions a match is checked in, in the PC's order.
constexpr PuzzleDir kCheck[4] = {PuzzleDir::Left, PuzzleDir::Right, PuzzleDir::Up, PuzzleDir::Down};

void offsets(PuzzleDir d, int* dr, int* dc) {
    *dr = d == PuzzleDir::Up ? -1 : d == PuzzleDir::Down ? 1 : 0;
    *dc = d == PuzzleDir::Left ? -1 : d == PuzzleDir::Right ? 1 : 0;
}

// Mathf.RoundToInt: to the nearest, halves to even.
int round_to_int(float v) { return static_cast<int>(std::nearbyint(v)); }
int ceil_to_int(float v) { return static_cast<int>(std::ceil(v)); }
int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

enum SetType { kInstant = 0, kFall = 1, kSlide = 2 };

template <typename T> bool contains(const std::vector<T>& v, const T& x) { return std::find(v.begin(), v.end(), x) != v.end(); }
template <typename T> void erase_value(std::vector<T>& v, const T& x) {
    auto it = std::find(v.begin(), v.end(), x);
    if (it != v.end()) v.erase(it);
}

} // namespace

namespace {

// "trail <x> <y> <w> <h> <group> <burst> <font> <surge> <emitter> <group>
// <tint> <expression> <knockback> <duration>" ("-" none).
bool parse_trail_line(const std::string& line, PuzzleTokenDef::Trail* t) {
    char group[96], burst[96], font[96], emitter[96], sgroup[96], tint[16];
    int surge = 0;
    if (std::sscanf(line.c_str(), "trail %f %f %f %f %95s %95s %95s %d %95s %95s %15s %d %f %f", &t->dest_x, &t->dest_y, &t->dest_w,
                    &t->dest_h, group, burst, font, &surge, emitter, sgroup, tint, &t->expression, &t->knockback, &t->duration) != 14) {
        return false;
    }
    auto dash = [](const char* s) { return std::string(std::strcmp(s, "-") == 0 ? "" : s); };
    t->group = dash(group);
    t->burst = dash(burst);
    t->font = dash(font);
    t->surge = surge != 0;
    t->surge_emitter = dash(emitter);
    t->surge_group = dash(sgroup);
    unsigned rgb = 0xFFFFFF;
    std::sscanf(tint, "%6x", &rgb);
    t->tint[0] = static_cast<std::uint8_t>(rgb >> 16);
    t->tint[1] = static_cast<std::uint8_t>(rgb >> 8);
    t->tint[2] = static_cast<std::uint8_t>(rgb);
    return true;
}

// "contact <clip>...": the trail's contact sounds.
void parse_contact_line(const std::string& line, std::vector<std::string>* c) {
    std::size_t at = 8;
    while (at < line.size()) {
        const std::size_t end = line.find(' ', at);
        const std::string clip = line.substr(at, end == std::string::npos ? std::string::npos : end - at);
        if (!clip.empty() && clip != "-") c->push_back(clip);
        if (end == std::string::npos) break;
        at = end + 1;
    }
}

} // namespace

bool parse_puzzle_extras(const char* text, std::size_t size, PuzzleExtras* out) {
    // The lines after the tokens: "jackpot <font>" with its trail's lines,
    // "notifier <emitter> <group>".
    *out = PuzzleExtras{};
    bool jackpot = false, any = false;
    std::size_t i = 0;
    while (i < size) {
        std::size_t end = i;
        while (end < size && text[end] != '\n') ++end;
        std::string line(text + i, end - i);
        i = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (line.rfind("jackpot ", 0) == 0) {
            const std::string font = line.substr(8);
            out->jackpot_font = font == "-" ? "" : font;
            jackpot = true;
            any = true;
        } else if (line.rfind("notifier ", 0) == 0) {
            char emitter[96], group[96];
            if (std::sscanf(line.c_str(), "notifier %95s %95s", emitter, group) == 2) {
                out->notifier_emitter = std::strcmp(emitter, "-") == 0 ? "" : emitter;
                out->notifier_group = std::strcmp(group, "-") == 0 ? "" : group;
            }
            jackpot = false;
            any = true;
        } else if (line.rfind("token ", 0) == 0) {
            jackpot = false;
        } else if (jackpot && line.rfind("trail ", 0) == 0) {
            if (!parse_trail_line(line, &out->jackpot_trail)) return false;
        } else if (jackpot && line.rfind("contact ", 0) == 0) {
            parse_contact_line(line, &out->jackpot_trail.contact);
        }
    }
    return any;
}

bool parse_puzzle_tokens(const char* text, std::size_t size, std::vector<PuzzleTokenDef>* out, std::string* error) {
    out->clear();
    std::size_t i = 0;
    int line_no = 0;
    bool extras = false; // the end's lines (parse_puzzle_extras has them)
    while (i < size) {
        std::size_t end = i;
        while (end < size && text[end] != '\n') ++end;
        std::string line(text + i, end - i);
        i = end + 1;
        ++line_no;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        auto fail = [&](const char* why) {
            if (error) *error = "puzzle.txt line " + std::to_string(line_no) + ": " + why;
            return false;
        };
        if (line.rfind("token ", 0) == 0) {
            PuzzleTokenDef d;
            int bonus = 0, type = 0, res = 0, negate = 0, used = 0;
            if (std::sscanf(line.c_str(), "token %d %d %d %d %d %d %d %n", &d.id, &d.weight, &bonus, &type, &d.trait, &res, &negate, &used) < 7) {
                return fail("expected 'token <id> <weight> <bonus> <type> <trait> <resource> <negate> <name>'");
            }
            if (type < 0 || type > 4 || res < 0 || res > 3) return fail("bad type or resource");
            d.bonus_round = bonus != 0;
            d.type = static_cast<TokenType>(type);
            d.resource = static_cast<PuzzleResource>(res);
            d.negate = negate != 0;
            d.name = line.substr(static_cast<std::size_t>(used));
            out->push_back(std::move(d));
            extras = false;
        } else if (line.rfind("jackpot ", 0) == 0 || line.rfind("notifier ", 0) == 0) {
            extras = true;
        } else if (line.rfind("trail ", 0) == 0) {
            if (extras) continue;
            if (out->empty()) return fail("a trail before any token");
            if (!parse_trail_line(line, &out->back().trail)) {
                return fail("expected 'trail <x> <y> <w> <h> <group> <burst> <font> <surge> <emitter> <group> <tint> <expression> <knockback> <duration>'");
            }
        } else if (line.rfind("contact ", 0) == 0) {
            if (extras) continue;
            if (out->empty()) return fail("a contact before any token");
            parse_contact_line(line, &out->back().trail.contact);
        } else if (line.rfind("sound ", 0) == 0) {
            if (out->empty()) return fail("a sound before any token");
            char a[96], b[96];
            if (std::sscanf(line.c_str(), "sound %95s %95s", a, b) != 2) return fail("expected 'sound <clip> <bonus clip>'");
            out->back().match_sound = std::strcmp(a, "-") == 0 ? "" : a;
            out->back().bonus_match_sound = std::strcmp(b, "-") == 0 ? "" : b;
        } else if (line.rfind("level ", 0) == 0) {
            if (out->empty()) return fail("a level before any token");
            char a[96], b[96], c[96], e[96];
            if (std::sscanf(line.c_str(), "level %95s %95s %95s %95s", a, b, c, e) != 4) return fail("expected 'level <sprite> <over> <bonus> <bonus over>'");
            auto dash = [](const char* s) { return std::string(std::strcmp(s, "-") == 0 ? "" : s); };
            out->back().levels.push_back({dash(a), dash(b), dash(c), dash(e)});
        } else {
            return fail("unknown line");
        }
    }
    std::stable_sort(out->begin(), out->end(), [](const PuzzleTokenDef& x, const PuzzleTokenDef& y) { return x.id < y.id; });
    return true;
}

namespace {
// abilities.txt's words (space-separated; "-" an empty string).
struct Words {
    std::vector<std::string> w;
    std::size_t at = 0;
    explicit Words(const std::string& line) {
        std::size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && line[i] == ' ') ++i;
            std::size_t j = i;
            while (j < line.size() && line[j] != ' ') ++j;
            if (j > i) w.push_back(line.substr(i, j - i));
            i = j;
        }
    }
    bool more() const { return at < w.size(); }
    std::string next() { return at < w.size() ? w[at++] : std::string(); }
    std::string opt() {
        const std::string s = next();
        return s == "-" ? std::string() : s;
    }
    int num() { return std::atoi(next().c_str()); }
    float real() { return static_cast<float>(std::atof(next().c_str())); }
    std::string rest() {
        std::string s;
        while (at < w.size()) s += (s.empty() ? "" : " ") + w[at++];
        return s;
    }
};

std::vector<std::string> split_list(const std::string& s) {
    std::vector<std::string> out;
    if (s.empty()) return out;
    std::size_t at = 0;
    while (at <= s.size()) {
        const std::size_t comma = s.find(',', at);
        out.push_back(s.substr(at, comma == std::string::npos ? std::string::npos : comma - at));
        if (comma == std::string::npos) break;
        at = comma + 1;
    }
    return out;
}

// A condition set: <expand> <expansion> <by> <inclusive> <conditioned> <n> (<type> <token id> <comparison> <val> <inverse>) x n <m> (...) x m
bool read_condition_set(Words& w, PuzzleConditionSet* set) {
    set->expand = w.num() != 0;
    set->expansion = w.num();
    set->expand_by = w.num();
    set->inclusive = w.num() != 0;
    set->conditioned = w.num() != 0;
    for (int pass = 0; pass < 2; ++pass) {
        const int n = w.num();
        if (n < 0 || n > 64) return false;
        std::vector<PuzzleCondition>& list = pass == 0 ? set->conditions : set->expansion_conditions;
        for (int i = 0; i < n; ++i) {
            PuzzleCondition c;
            c.type = w.num();
            c.token_id = w.num();
            c.comparison = w.num();
            c.val = w.opt();
            c.inverse = w.num() != 0;
            list.push_back(std::move(c));
        }
    }
    return true;
}
} // namespace

bool parse_puzzle_abilities(const char* text, std::size_t size, PuzzleAbilities* out, std::string* error) {
    *out = PuzzleAbilities{};
    std::size_t i = 0;
    int line_no = 0;
    int trail = -1; // the atrail the trail/contact lines fill
    while (i < size) {
        std::size_t end = i;
        while (end < size && text[end] != '\n') ++end;
        std::string line(text + i, end - i);
        i = end + 1;
        ++line_no;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        auto fail = [&](const char* why) {
            if (error) *error = "abilities.txt line " + std::to_string(line_no) + ": " + why;
            return false;
        };
        Words w(line);
        const std::string kind = w.next();
        if (kind == "atrail") {
            trail = w.num();
            if (trail < 0 || trail > 255) return fail("bad atrail index");
            if (static_cast<int>(out->trails.size()) <= trail) out->trails.resize(static_cast<std::size_t>(trail) + 1);
        } else if (kind == "trail") {
            if (trail < 0) return fail("a trail before any atrail");
            if (!parse_trail_line(line, &out->trails[static_cast<std::size_t>(trail)])) return fail("bad trail line");
        } else if (kind == "contact") {
            if (trail < 0) return fail("a contact before any atrail");
            parse_contact_line(line, &out->trails[static_cast<std::size_t>(trail)].contact);
        } else if (kind == "givetrail") {
            out->give_trail = w.num();
        } else if (kind == "foodtrail") {
            out->food_trail = w.num();
        } else if (kind == "drinktrail") {
            out->drink_trail = w.num();
        } else if (kind == "gifttrail") {
            out->gift_trail = w.num();
        } else if (kind == "uniquetrail") {
            out->unique_trail = w.num();
        } else if (kind == "ability") {
            PuzzleAbility a;
            a.id = w.num();
            a.selectable = w.num() != 0;
            a.rehighlight = w.num() != 0;
            a.trail = w.num();
            a.min_count = w.num();
            a.name = w.rest();
            out->defs.push_back(std::move(a));
        } else if (kind == "target") {
            if (out->defs.empty()) return fail("a target before any ability");
            if (!read_condition_set(w, &out->defs.back().target)) return fail("bad target set");
        } else if (kind == "behavior") {
            if (out->defs.empty()) return fail("a behavior before any ability");
            PuzzleBehavior b;
            b.type = w.num();
            b.handle = w.opt();
            b.group = w.opt();
            b.value = w.opt();
            b.resource = w.num();
            b.token_id = w.num();
            b.negative = w.num() != 0;
            b.limit = w.opt();
            b.visual = w.num();
            b.trail = w.num();
            b.value_type = w.num();
            b.hard = w.num();
            b.min = w.opt();
            b.max = w.opt();
            b.combine = split_list(w.opt());
            b.op = w.num();
            b.resource_max = w.num() != 0;
            b.percent = w.real();
            b.animate = w.num() != 0;
            b.token_type = w.num();
            b.level_set = w.num() != 0;
            for (const std::string& id : split_list(w.opt())) b.token_ids.push_back(std::atoi(id.c_str()));
            b.weighted = w.num() != 0;
            b.effect = w.num();
            b.item = w.num();
            b.sound = w.opt();
            if (b.type < 0 || b.type > 10 || b.resource < 0 || b.resource > 3) return fail("bad behavior type or resource");
            out->defs.back().behaviors.push_back(std::move(b));
        } else if (kind == "set") {
            if (out->defs.empty() || out->defs.back().behaviors.empty()) return fail("a set before any behavior");
            if (!read_condition_set(w, &out->defs.back().behaviors.back().set)) return fail("bad group set");
        } else {
            return fail("unknown line");
        }
    }
    return true;
}

int puzzle_passion_level_cost(int level) {
    int cost = 0;
    for (int i = 0; i < level; ++i) cost += 6 + 2 * i;
    return cost;
}

int puzzle_affection_goal(const std::vector<PuzzleGoalGirl>& girls, int her_level, PuzzleDifficulty difficulty, bool alpha_mode,
                          int alpha_wins) {
    if (alpha_mode) return game_table_int(GameTable::AlphaAffectionGoals, clampi(alpha_wins, 0, 99));
    int sum = 0;
    for (const PuzzleGoalGirl& g : girls) {
        if (g.met) sum += clampi(g.level - 1, 0, 4);
    }
    if (her_level >= 5) --sum;
    int goal = game_table_int(GameTable::DateAffectionGoals, clampi(sum, 0, 47));
    if (difficulty == PuzzleDifficulty::Easy) goal = round_to_int(static_cast<float>(goal) * 0.66f);
    else if (difficulty == PuzzleDifficulty::Hard) goal = round_to_int(static_cast<float>(goal) * 1.33f);
    return goal;
}

int puzzle_bonus_goal(int panties_won) { return 500 + 25 * panties_won; }

int bonus_sound_set(int affection, int goal, int offset) {
    const int quarter = goal > 0 && affection > 0 ? clampi(affection * 4 / goal, 0, 3) : 0;
    return clampi(quarter + offset, 0, 3);
}

const std::vector<std::vector<int>>& puzzle_tutorial_grid() {
    // The tutorial's starting board, from content/tables.txt (read once).
    static std::vector<std::vector<int>> grid;
    if (grid.empty()) {
        constexpr int kFirst = static_cast<int>(GameTable::TutorialColumn1);
        for (int c = 0; c < 8; ++c) {
            const formats::GameTableEntry& e = formats::kGameTables[kFirst + c];
            std::vector<int> column;
            for (int i = 0; i < e.count; ++i) column.push_back(game_table_int(static_cast<GameTable>(kFirst + c), i));
            grid.push_back(std::move(column));
        }
    }
    return grid;
}

// ---- The game's constructor -------------------------------------------------------

PuzzleGame::PuzzleGame(const PuzzleSetup& setup, UnityRandom* random) : setup_(setup), random_(random) {
    tutorial_ = setup_.tutorial;
    bonus_round_ = setup_.bonus_round;
    auto def_index = [&](int id) {
        for (std::size_t i = 0; i < setup_.defs.size(); ++i) {
            if (setup_.defs[i].id == id) return static_cast<int>(i);
        }
        return -1;
    };
    if (tutorial_) {
        for (const auto& column : puzzle_tutorial_grid()) {
            tutorial_grid_.emplace_back();
            for (int id : column) tutorial_grid_.back().push_back(def_index(id));
        }
        tutorial_locked_ = true;
    }
    bonus_drain_delay_ = setup_.difficulty == PuzzleDifficulty::Easy   ? 0.065f
                         : setup_.difficulty == PuzzleDifficulty::Hard ? 0.035f
                                                                        : 0.05f;
    bonus_bra_on_ = bonus_round_;
    bonus_panties_on_ = bonus_round_;
    passion_level_ = 0;
    goal_ = tutorial_ ? 100 : setup_.goal;
    max_passion_ = puzzle_passion_level_cost(game_table_int(GameTable::MaxPassionLevels, clampi(setup_.trait_levels[kPassionTrait], 0, 6)));
    max_moves_ = 30;
    max_sentiment_ = 999;
    set_resource(PuzzleResource::Affection, 0);
    set_resource(PuzzleResource::Passion, 0);
    if (!bonus_round_) {
        int extra = std::max(setup_.appetite - 6, 0) / 2;
        if (setup_.appetite == 12) extra = 4;
        set_resource(PuzzleResource::Moves, 20 + extra);
    } else {
        set_resource(PuzzleResource::Moves, 0);
    }
    set_resource(PuzzleResource::Sentiment, setup_.inebriation / 2);
    if (setup_.cheat_instant_passion) set_resource(PuzzleResource::Passion, max_passion_); // (Nectar's cheat)
    // The tokens this game draws (the bonus round's only, there) and their weights.
    weights_.assign(setup_.defs.size(), 0);
    for (std::size_t i = 0; i < setup_.defs.size(); ++i) {
        if (bonus_round_ && !setup_.defs[i].bonus_round) continue;
        token_defs_.push_back(static_cast<int>(i));
        weights_[i] = bonus_round_ ? 24 : setup_.defs[i].weight;
    }
    // The squares in the PC's order: rows 6..0, columns 7..0.
    for (int r = kRows - 1; r >= 0; --r) {
        for (int c = kCols - 1; c >= 0; --c) square_order_.push_back(key(r, c));
    }
    state_ = PuzzleState::Inited;
}

// ---- The grid's squares ---------------------------------------------------------------

bool PuzzleGame::is_edge(int p, PuzzleDir d, int o) {
    const int r = row_of(p), c = col_of(p);
    switch (d) {
    case PuzzleDir::Right: return c >= 7 - o;
    case PuzzleDir::Up: return r <= o;
    case PuzzleDir::Left: return c <= o;
    case PuzzleDir::Down: return r >= 6 - o;
    default: return r <= o || r >= 6 - o || c <= o || c >= 6 - o;
    }
}

bool PuzzleGame::point_past(int p, float x, float y, PuzzleDir d, bool include_size) {
    const float size = include_size ? kSquare : 0.0f;
    switch (d) {
    case PuzzleDir::Right: return x > local_x(p);
    case PuzzleDir::Up: return y > local_y(p) - size;
    case PuzzleDir::Left: return x < local_x(p) + size;
    case PuzzleDir::Down: return y < local_y(p);
    default: return false;
    }
}

void PuzzleGame::set_token(int p, int t, bool temp, int set_type, float set_value) {
    if (!temp) squares_[p].token = t;
    squares_[p].temp = t;
    if (t < 0) return;
    if (set_type == kFall) fall_to(t, p, set_value);
    else if (set_type == kSlide) slide_to(t, p);
    else snap_to(t, p);
}

void PuzzleGame::remove_token(int p) {
    if (squares_[p].token < 0) return;
    squares_[p].token = -1;
    squares_[p].temp = -1;
    on_grid_position_empty(p);
}

void PuzzleGame::give_token_to(int from, int to) {
    const int t = squares_[from].token;
    if (t < 0) return;
    set_token(to, t, false, kFall, 0);
    remove_token(from);
}

bool PuzzleGame::match_ready(int p, bool fall_is_ready) const {
    const int t = squares_[p].token;
    if (t < 0) return false;
    const TokenState s = tokens_[static_cast<std::size_t>(t)].state;
    if (fall_is_ready) return s == TokenState::Ready || s == TokenState::Prefall || s == TokenState::Falling;
    return s == TokenState::Ready;
}

int PuzzleGame::token_at(int row, int col, bool temp) const {
    const Square& s = squares_[key(row, col)];
    return temp ? s.temp : s.token;
}

int PuzzleGame::moving_token() const { return move_from_ >= 0 ? squares_[move_from_].token : -1; }

// ---- The tokens -----------------------------------------------------------------------

int PuzzleGame::new_token(int def, int level, bool weighted) {
    Token t;
    t.def = def;
    t.level = level;
    t.weighted = weighted;
    t.alive = true;
    tokens_.push_back(t);
    const int id = static_cast<int>(tokens_.size()) - 1;
    update_order_.push_back(id);
    // Made: Inited, then unready.
    on_unready(id);
    return id;
}

void PuzzleGame::fall_to(int t, int p, float delay) {
    Token& k = tokens_[static_cast<std::size_t>(t)];
    k.pos = p;
    if (k.state == TokenState::Prefall || k.state == TokenState::Falling) {
        k.fall_y = local_y(p);
    } else {
        k.fall_timestamp = lifetime_;
        k.fall_y = local_y(p);
        k.fall_delay = delay;
        if (k.fall_delay > 0) {
            k.state = TokenState::Prefall;
        } else {
            k.state = TokenState::Falling;
            on_unqueue(t);
        }
    }
    on_unready(t);
}

void PuzzleGame::slide_to(int t, int p) {
    Token& k = tokens_[static_cast<std::size_t>(t)];
    if (k.pos == p) return;
    if (row_of(p) == row_of(k.pos)) k.slide = local_x(p) < local_x(k.pos) ? PuzzleDir::Left : PuzzleDir::Right;
    else k.slide = local_y(p) < local_y(k.pos) ? PuzzleDir::Down : PuzzleDir::Up;
    k.pos = p;
    k.state = TokenState::Sliding;
    on_unready(t);
}

void PuzzleGame::snap_to(int t, int p) {
    Token& k = tokens_[static_cast<std::size_t>(t)];
    if (k.pos == p) return;
    k.pos = p;
    k.x = local_x(p);
    k.y = local_y(p);
    k.state = TokenState::Ready;
    on_ready(t);
}

void PuzzleGame::set_level(int t, int level) {
    Token& k = tokens_[static_cast<std::size_t>(t)];
    k.level = clampi(level, 1, static_cast<int>(def(k.def).levels.size()));
}

float PuzzleGame::reward_multiplier(int t) const {
    if (tokens_[static_cast<std::size_t>(t)].level > 1) return game_table_float(GameTable::PowerTokenMultipliers, clampi(setup_.trait_levels[kCharisma], 0, 6));
    return 1.0f;
}

void PuzzleGame::set_alpha(int t, float alpha, float duration) {
    // The PC's alpha change: at once, or a linear tween over the duration.
    Token& k = tokens_[static_cast<std::size_t>(t)];
    k.alpha_from = k.alpha;
    k.alpha_to = alpha;
    k.alpha_t = 0;
    k.alpha_dur = duration;
    if (duration <= 0) k.alpha = alpha;
}

void PuzzleGame::token_update(int t, float dt) {
    Token& k = tokens_[static_cast<std::size_t>(t)];
    if (k.alpha_dur > 0) {
        k.alpha_t += dt;
        const float f = std::min(k.alpha_t / k.alpha_dur, 1.0f);
        k.alpha = k.alpha_from + (k.alpha_to - k.alpha_from) * f;
        if (f >= 1) k.alpha_dur = 0;
    }
    switch (k.state) {
    case TokenState::Prefall:
        if (lifetime_ - k.fall_timestamp >= k.fall_delay) {
            k.state = TokenState::Falling;
            on_unqueue(t);
        }
        break;
    case TokenState::Falling: {
        k.y -= (1.0f + 500.0f * ((lifetime_ - k.fall_timestamp - k.fall_delay) * 3.0f)) * dt;
        Token* below = k.below >= 0 && tokens_[static_cast<std::size_t>(k.below)].alive ? &tokens_[static_cast<std::size_t>(k.below)] : nullptr;
        if (k.y <= k.fall_y) {
            k.y = k.fall_y;
            k.state = TokenState::Ready;
            on_ready(t);
        } else if (below && k.y <= below->y + kSquare) {
            k.y = below->y + kSquare;
        }
        break;
    }
    case TokenState::Sliding: {
        int dr = 0, dc = 0;
        offsets(k.slide, &dr, &dc);
        k.x += static_cast<float>(dc) * 750.0f * dt;
        k.y -= static_cast<float>(dr) * 750.0f * dt;  // up is +y
        if (point_past(k.pos, k.x, k.y, k.slide, false)) {
            k.x = local_x(k.pos);
            k.y = local_y(k.pos);
            k.state = TokenState::Ready;
            on_ready(t);
        }
        break;
    }
    default: break;
    }
}

// ---- The game -------------------------------------------------------------------------

void PuzzleGame::begin() {
    state_ = PuzzleState::Waiting;
    for (int r = kRows - 1; r >= 0; --r) {
        std::vector<int> cols = {0, 1, 2, 3, 4, 5, 6, 7};
        while (!cols.empty()) {
            const int index = random_->range(0, static_cast<int>(cols.size()));
            create_token(cols[static_cast<std::size_t>(index)], true);
            cols.erase(cols.begin() + index);
        }
    }
}

void PuzzleGame::update(float dt) {
    lifetime_ += dt;
    // The tokens (each its own MonoBehaviour; one made this frame waits for
    // the next, as Unity's do).
    const std::vector<int> order = update_order_;
    for (int t : order) {
        if (tokens_[static_cast<std::size_t>(t)].alive) token_update(t, dt);
    }
    update_order_.erase(std::remove_if(update_order_.begin(), update_order_.end(),
                                       [&](int t) { return !tokens_[static_cast<std::size_t>(t)].alive; }),
                        update_order_.end());
    // The game's frame
    switch (state_) {
    case PuzzleState::Inited: return;
    case PuzzleState::Waiting:
        move_points_ = 0;
        if ((affection_ == goal_ || (moves_ == 0 && !bonus_round_)) && unready_.empty()) {
            if (affection_ == goal_) victory_ = true;
            state_ = PuzzleState::Finished;
        }
        break;
    case PuzzleState::Moving: {
        const float x = cursor_x_, y = cursor_y_;
        const float fx = local_x(move_from_), fy = local_y(move_from_);
        const bool in_row = y <= fy && y >= fy - kSquare && x >= 0 && x <= 656;
        const bool in_col = x >= fx && x <= fx + kSquare && y <= 0 && y >= -574;
        const PuzzleDir dir = in_row && !in_col   ? (x < fx + 41 ? PuzzleDir::Left : PuzzleDir::Right)
                              : !in_row && in_col ? (y > fy - 41 ? PuzzleDir::Up : PuzzleDir::Down)
                                                  : PuzzleDir::None;
        move_to_ = move_from_;
        // Every direction in the PC's order (right, up, left, down): the
        // held token's row and column; the one it's pulled along shifts.
        for (PuzzleDir d : {PuzzleDir::Right, PuzzleDir::Up, PuzzleDir::Left, PuzzleDir::Down}) {
            if (is_edge(move_from_, d)) continue;
            int dr = 0, dc = 0;
            offsets(d, &dr, &dc);
            int q = step(move_from_, dr, dc);
            bool last = false;
            do {
                last = is_edge(q, d);
                if (d == dir && point_past(q, x, y, d)) {
                    set_token(step(q, -dr, -dc), squares_[q].token, true, kSlide);
                    move_to_ = q;
                } else {
                    set_token(q, squares_[q].token, true, kSlide);
                }
                if (!last) q = step(q, dr, dc);
            } while (!last);
        }
        set_token(move_to_, squares_[move_from_].token, true, kInstant);
        break;
    }
    case PuzzleState::Stopping:
        if (unready_.empty()) end_token_move();
        break;
    case PuzzleState::Cancelling:
        if (cancel_tween_) {
            cancel_t_ += dt;
            if (cancel_t_ >= 0.15f) cancel_tween_ = false;
        }
        if (unready_.empty() && !cancel_tween_) token_move_complete(true);
        break;
    case PuzzleState::Finished:
        if (trails_.empty()) {
            state_ = PuzzleState::Complete;
            emit(ev(Event::Kind::Complete));
        }
        break;
    default: break;
    }
    // (Bonus Round Cheats: the PC's delay between points stretched by the
    // chosen speed: Half Drain twice the delay, No Drain none at all.)
    if (bonus_round_ && setup_.bonus_drain_speed > 0 &&
        lifetime_ - bonus_drain_timestamp_ >= bonus_drain_delay_ / setup_.bonus_drain_speed && affection_ < goal_ &&
        state_ != PuzzleState::Finished && state_ != PuzzleState::Complete) {
        bonus_drain_timestamp_ = lifetime_;
        add_resource(PuzzleResource::Affection, -1);
    }
    // The undressing: the PC's bra past half the goal; with the mod (her
    // panties can come off) the bar split in three, the bra past 30% and
    // the panties past 60% (Nectar's own).
    const int bra_at = setup_.panties_come_off ? goal_ * 3 / 10 : goal_ / 2;
    if (bonus_round_ && bonus_bra_on_ && affection_ > bra_at) {
        bonus_bra_on_ = false;
        emit(ev(Event::Kind::HideBra));
    }
    if (bonus_round_ && bonus_panties_on_ && setup_.panties_come_off && affection_ > goal_ * 6 / 10) {
        bonus_panties_on_ = false;
        emit(ev(Event::Kind::HidePanties)); // (Nectar's own; the PC has no such step)
    }
}

void PuzzleGame::create_token(int col, bool prevent_matches) {
    const int p = lowest_empty(col);
    int chosen = -1;
    std::vector<int> excluded;
    if (tutorial_ && !tutorial_finished_ && !tutorial_grid_[static_cast<std::size_t>(col)].empty()) {
        chosen = tutorial_grid_[static_cast<std::size_t>(col)].front();
        tutorial_grid_[static_cast<std::size_t>(col)].erase(tutorial_grid_[static_cast<std::size_t>(col)].begin());
    }
    while (chosen < 0) {
        int total = 0;
        for (int d : token_defs_) {
            if (!contains(excluded, d)) total += weights_[static_cast<std::size_t>(d)];
        }
        const int roll = random_->range(1, total + 1);
        int sum = 0;
        for (int d : token_defs_) {
            if (contains(excluded, d)) continue;
            sum += weights_[static_cast<std::size_t>(d)];
            if (roll > sum) continue;
            // A broken heart is never dropped into a match (nor, at the start,
            // any token).
            if (prevent_matches || def(d).type == TokenType::Broken) {
                Match m;
                if (get_match(p, &m, false, d)) excluded.push_back(d);
                else chosen = d;
            } else {
                chosen = d;
            }
            break;
        }
        if (total <= 0) break;  // (the PC would spin forever)
    }
    if (chosen < 0) chosen = token_defs_.front();
    const int t = generate_token(chosen);
    tokens_[static_cast<std::size_t>(t)].x = kSquare * static_cast<float>(col);
    tokens_[static_cast<std::size_t>(t)].y = 102.0f;
    token_queue_.push_back(t);
    set_token(p, t, false, kFall, static_cast<float>(token_queue_.size()) * 0.025f);
    tokens_[static_cast<std::size_t>(t)].below = highest_token_below(p);
}

int PuzzleGame::generate_token(int d, int level, bool weighted) {
    const int t = new_token(d, level, weighted);
    if (weighted) weights_[static_cast<std::size_t>(d)] = std::max(weights_[static_cast<std::size_t>(d)] - 1, 0);
    return t;
}

void PuzzleGame::destroy_token(int t) {
    erase_value(token_queue_, t);
    erase_value(unready_, t);
    Token& k = tokens_[static_cast<std::size_t>(t)];
    if (k.weighted) weights_[static_cast<std::size_t>(k.def)] = std::max(weights_[static_cast<std::size_t>(k.def)] + 1, 0);
    k.alive = false;
    if (hovered_ == t) hovered_ = -1;
}

void PuzzleGame::on_unready(int t) {
    if (!contains(unready_, t)) {
        unready_.push_back(t);
        interactive_ = false;
    }
}

void PuzzleGame::on_unqueue(int t) { erase_value(token_queue_, t); }

void PuzzleGame::on_ready(int t) {
    erase_value(unready_, t);
    if (state_ != PuzzleState::Waiting && state_ != PuzzleState::Moving && state_ != PuzzleState::Stopping &&
        state_ != PuzzleState::Ability) {
        return;
    }
    const int pos = tokens_[static_cast<std::size_t>(t)].pos;
    if (state_ == PuzzleState::Waiting) {
        Match m;
        if (get_match(pos, &m)) {
            process_match(m);
            ++combo_;
        }
    } else if (state_ == PuzzleState::Moving || state_ == PuzzleState::Stopping) {
        Match m;
        if (get_match(pos, &m, true)) {
            set_add(move_set_, std::move(m), true);
        } else {
            const int i = set_find(move_set_, pos);
            if (i >= 0) set_remove(move_set_, i);
        }
    }
    initial_dropped_ = true;
    if (!unready_.empty()) return;
    if (state_ == PuzzleState::Waiting && (moves_ > 0 || bonus_round_) && affection_ < goal_ && !is_there_an_available_move()) {
        // No move left: the first type on the board of these goes, all of it.
        Group g;
        for (TokenType type : {TokenType::Broken, TokenType::Passion, TokenType::Sentiment, TokenType::Joy, TokenType::Affection}) {
            if (group_of_type(type, &g)) break;
        }
        destroy_group(g, true);
    } else {
        if (tutorial_move_made_) {
            tutorial_move_made_ = false;
            emit(ev(Event::Kind::Ready));
        }
        refresh_gift_slots();
        if (state_ == PuzzleState::Waiting || state_ == PuzzleState::Ability) interactive_ = true;
        combo_ = 0;
        if (tutorial_ && !tutorial_started_) {
            tutorial_started_ = true;
            emit(ev(Event::Kind::OpeningScene));
        }
    }
}

void PuzzleGame::on_grid_position_empty(int p) {
    if (is_edge(p, PuzzleDir::Up)) return;
    give_token_to(step(p, -1, 0), p);
    const int t = squares_[p].token;
    if (t >= 0) tokens_[static_cast<std::size_t>(t)].below = highest_token_below(p);
}

bool PuzzleGame::is_there_an_available_move() const {
    int ids[kSquares];
    for (int p = 0; p < kSquares; ++p) ids[p] = squares_[p].token >= 0 ? def(tokens_[static_cast<std::size_t>(squares_[p].token)].def).id : -1;
    for (int p : square_order_) {
        if (squares_[p].token < 0 || def(tokens_[static_cast<std::size_t>(squares_[p].token)].def).type == TokenType::Broken) continue;
        for (PuzzleDir d : kCheck) {
            int dr = 0, dc = 0;
            offsets(d, &dr, &dc);
            if (is_edge(p, d)) continue;
            int b[kSquares];
            std::copy(ids, ids + kSquares, b);
            int q = p;
            while (!is_edge(q, d)) {
                const int n = step(q, dr, dc);
                std::swap(b[q], b[n]);
                q = n;
                const int v = b[q];
                if ((!is_edge(q, PuzzleDir::Left, 1) && b[q - 1] == v && b[q - 2] == v) ||
                    (!is_edge(q, PuzzleDir::Right, 1) && b[q + 1] == v && b[q + 2] == v) ||
                    (!is_edge(q, PuzzleDir::Up, 1) && b[q - kCols] == v && b[q - 2 * kCols] == v) ||
                    (!is_edge(q, PuzzleDir::Down, 1) && b[q + kCols] == v && b[q + 2 * kCols] == v) ||
                    (!is_edge(q, PuzzleDir::Left) && !is_edge(q, PuzzleDir::Right) && b[q - 1] == v && b[q + 1] == v) ||
                    (!is_edge(q, PuzzleDir::Up) && !is_edge(q, PuzzleDir::Down) && b[q - kCols] == v && b[q + kCols] == v)) {
                    return true;
                }
            }
        }
    }
    return false;
}

int PuzzleGame::square_under(float x, float y) const {
    if (x < 0 || x >= kCols * kSquare || y > 0 || y <= -kRows * kSquare) return -1;
    return key(static_cast<int>(-y / kSquare), static_cast<int>(x / kSquare));
}

void PuzzleGame::pointer_down(float x, float y) {
    cursor_x_ = x;
    cursor_y_ = y;
    cursor_held_ = true;
    if (state_ == PuzzleState::Targeting) {
        // A gift waiting for its target: the finger on a lit token shows what
        // it would take (the PC's guides on hover); let go there to pick it.
        target_press_ = true;
        set_target_hover(square_under(x, y));
        return;
    }
    // A press: the token under it (each drawn from its top left corner, 82 square).
    if (!interactive_) return;
    if (!(state_ == PuzzleState::Waiting && unready_.empty() && (moves_ > 0 || bonus_round_) && affection_ < goal_ && !tutorial_locked_)) return;
    if (x < 0 || x >= kCols * kSquare || y > 0 || y <= -kRows * kSquare) return;
    const int col = static_cast<int>(x / kSquare), row = static_cast<int>(-y / kSquare);
    const int t = squares_[key(row, col)].token;
    if (t >= 0) start_token_move(t);
}

void PuzzleGame::pointer_move(float x, float y) {
    cursor_x_ = x;
    cursor_y_ = y;
    if (state_ == PuzzleState::Targeting && target_press_) set_target_hover(square_under(x, y));
}

void PuzzleGame::pointer_up() {
    cursor_held_ = false;
    // The release
    if (state_ == PuzzleState::Moving) {
        if (!unready_.empty()) state_ = PuzzleState::Stopping;
        else end_token_move();
    } else if (state_ == PuzzleState::Targeting && target_press_) {
        // The token under the stylus, one of the targets: picked. Only a
        // press begun on the board while it waits: the finger that dropped
        // the gift on her bubble lets go over the board's top rows in the
        // same frame, and would pick whatever lay under it.
        target_press_ = false;
        const int p = square_under(cursor_x_, cursor_y_);
        set_target_hover(-1);
        if (p >= 0 && contains(target_group_.positions, p)) end_targeting(p);
    }
}

void PuzzleGame::start_token_move(int t) {
    state_ = PuzzleState::Moving;
    emit(ev(Event::Kind::PhoneLock));
    move_from_ = tokens_[static_cast<std::size_t>(t)].pos;
    move_to_ = move_from_;
    set_alpha(t, 0, 0);
    refresh_gift_slots();
    interactive_ = false;
    emit(ev(Event::Kind::SoundPickup));
}

void PuzzleGame::end_token_move() {
    const bool tutorial_ok =
        !tutorial_ || tutorial_finished_ ||
        (set_find(move_set_, tutorial_target_pos_) >= 0 &&
         std::any_of(move_set_.begin(), move_set_.end(), [&](const Match& m) { return match_contains_def(m, tutorial_target_def_, true); }) &&
         move_set_.size() <= 1 && static_cast<int>(move_set_[0].positions.size()) == tutorial_target_count_ && tutorial_target_pos_ >= 0 &&
         tutorial_target_def_ >= 0 && tutorial_target_count_ != -1);
    if (!move_set_.empty() && tutorial_ok) {
        token_move_complete();
        // The move's cost. The PC's bell bug, kept:
        // it reads the squares' real tokens, still the ones from before the
        // slide, so a match over a square that held a bell is free.
        const bool joy = std::any_of(move_set_.begin(), move_set_.end(), [&](const Match& m) { return match_contains_type(m, TokenType::Joy); });
        // Free while a move lock lasts, as the PC's (its match that ends the
        // lock too: the move is paid before the match is processed).
        if (!joy && effect_of(1) < 0 && !bonus_round_ && (!tutorial_ || moves_ != 1)) add_resource(PuzzleResource::Moves, -1);
        for (int p : square_order_) squares_[p].token = squares_[p].temp;  // each square takes its temporary token
        std::vector<Match> set = move_set_;
        for (Match& m : move_set_) m.highlighted.clear();  // (the copy owns them now)
        process_match_set(set, true);
        for (Match& m : set) match_unhighlight(m);
    } else {
        state_ = PuzzleState::Cancelling;
        bool moved = false;
        for (int p : square_order_) {
            if (p == move_from_) {
                set_token(p, squares_[p].token, false, kInstant);
                continue;
            }
            if (squares_[p].temp != squares_[p].token) moved = true;
            set_token(p, squares_[p].token, false, kSlide);
        }
        cancel_tween_ = true;  // the held token back to its square (0.15 s)
        cancel_t_ = 0;
        if (moved) emit(ev(Event::Kind::SoundBadMove));
    }
    set_clear(move_set_);
}

void PuzzleGame::token_move_complete(bool from_cancel) {
    state_ = PuzzleState::Waiting;
    emit(ev(Event::Kind::PhoneUnlock));
    const int t = squares_[move_from_].token;
    if (t >= 0) set_alpha(t, 1, 0);
    if (from_cancel) {
        refresh_gift_slots();
        interactive_ = true;
        if (t >= 0) highlight(t, false);
    }
    // (Left set, moving_token() would name a token after every move and the
    // date's phone slot would stay shut.)
    move_from_ = -1;
    move_to_ = -1;
}

bool PuzzleGame::get_match(int p, Match* out, bool match_temp, int def_override) const {
    int want;
    bool fall_is_ready;
    if (def_override >= 0) {
        want = def_override;
        fall_is_ready = true;
    } else {
        const int t = match_temp ? squares_[p].temp : squares_[p].token;
        if (t < 0) return false;
        want = tokens_[static_cast<std::size_t>(t)].def;
        fall_is_ready = false;
    }
    int axis = 0, lines = 0;
    std::vector<int> list = {p}, run;
    for (PuzzleDir d : kCheck) {
        int dr = 0, dc = 0;
        offsets(d, &dr, &dc);
        if (!is_edge(p, d)) {
            int q = step(p, dr, dc);
            while (match_ready(q, fall_is_ready)) {
                const int qt = match_temp ? squares_[q].temp : squares_[q].token;
                if (qt < 0 || tokens_[static_cast<std::size_t>(qt)].def != want) break;
                run.push_back(q);
                if (is_edge(q, d)) break;
                q = step(q, dr, dc);
            }
        }
        if (d == PuzzleDir::Right || d == PuzzleDir::Down) {
            if (run.size() >= 2) {
                list.insert(list.end(), run.begin(), run.end());
                axis = d == PuzzleDir::Right ? 0 : (lines == 0 ? 1 : 2);
                ++lines;
            }
            run.clear();
        }
    }
    if (lines == 0) return false;
    int base = p;
    if ((state_ == PuzzleState::Moving || state_ == PuzzleState::Stopping) && move_from_ >= 0) {
        const int held = squares_[move_from_].token;
        if (held >= 0 && contains(list, tokens_[static_cast<std::size_t>(held)].pos)) base = tokens_[static_cast<std::size_t>(held)].pos;
    }
    out->base = base;
    out->positions = std::move(list);
    out->axis = axis;
    out->highlighted.clear();
    return true;
}

void PuzzleGame::process_match_set(std::vector<Match>& set, bool organic) {
    if (set.empty()) return;
    bool broken = false;
    for (std::size_t i = 0; i < set.size(); ++i) {
        if (match_contains_type(set[i], TokenType::Broken)) {
            broken = true;
            Match m = set[i];
            set.erase(set.begin() + static_cast<long>(i));
            set.insert(set.begin(), std::move(m));
        }
    }
    for (std::size_t j = 0; j < set.size(); ++j) process_match(set[j]);
    if (!bonus_round_ && !tutorial_ && organic && !broken && set.size() > 1) emit(ev(Event::Kind::Dialog, -1, 0));
    ++combo_;
}

void PuzzleGame::process_match(Match& m) {
    Group g;
    g.positions = m.positions;
    sort_group(g);
    // A gift in effect that switches the next match of a type (the heels):
    // this match's tokens of its type count as its token (consume_group
    // drops the effect).
    const int sw = effect_of(3);
    consume_group(g, sw >= 0 ? &effects_[static_cast<std::size_t>(sw)] : nullptr);
    // Whether the base token levels up, then the luck roll (drawn for any
    // token with a power level, before the bonus round and tutorial are
    // checked, as the PC's &&).
    const int base_token = squares_[m.base].token;
    const bool upgrade = m.positions.size() > 2 && base_token >= 0 && def(tokens_[static_cast<std::size_t>(base_token)].def).levels.size() > 1;
    if (upgrade) {
        const int n = static_cast<int>(m.positions.size());
        const int luck = clampi(setup_.trait_levels[kLuck], 0, 6);
        const float chance = n <= 3   ? game_table_float(GameTable::PowerChanceThree, luck)
                             : n == 4 ? game_table_float(GameTable::PowerChanceFour, luck)
                             : n == 5 ? game_table_float(GameTable::PowerChanceFive, luck)
                                      : 1.0f;
        if (random_->range(0.0f, 1.0f) <= chance && !bonus_round_ && !tutorial_) {
            g.protected_positions.push_back(m.base);
            set_level(base_token, 2);
        }
    }
    const std::vector<int> defs = group_token_defs(g);
    const TokenType first = defs.empty() ? TokenType::Affection : def(defs[0]).type;
    // The lasting effects (puzzle effects) read here: a resource on a
    // 4-match of affection tokens, on a match of a type (their pop label
    // where the finger is), and the move lock's end at a match of another
    // type (while it lasts, matches cost no move: see end_token_move).
    auto reward_effect = [&](const PuzzleBehavior& e) {
        const int d = def_of_id(e.token_id);
        if (d < 0) return;
        add_resource(def(d).resource, e.hard);
        Event p = ev(Event::Kind::Pop, d);
        p.x = cursor_x_;
        p.y = cursor_y_;
        p.text = pop_text(d, e.hard, true);
        emit(std::move(p));
    };
    if (m.positions.size() > 3 && first == TokenType::Affection) {
        for (std::size_t i = 0; i < effects_.size(); ++i) {
            if (effects_[i].effect == 4) reward_effect(effects_[i]);
        }
    }
    for (std::size_t i = 0; i < effects_.size(); ++i) {
        if (effects_[i].effect == 5 && static_cast<int>(first) == effects_[i].token_type) reward_effect(effects_[i]);
    }
    if (const int lock = effect_of(1); lock >= 0 && (defs.empty() || defs[0] != move_lock_def_)) {
        move_lock_def_ = -1;
        remove_effect(lock);
    }
    if (!bonus_round_ && !tutorial_) {
        if (m.positions.size() > 3) {
            emit(ev(Event::Kind::SoundPowerMatch, -1, static_cast<int>(m.positions.size()) - 4));
            if (first != TokenType::Broken) dialog(0);
        }
        if (combo_ == 2 && first != TokenType::Broken) dialog(0);
        if (first == TokenType::Broken) dialog(1);
    }
    destroy_group(g);
}

void PuzzleGame::consume_group(Group& g, const PuzzleBehavior* switch_effect) {
    if (tutorial_ && !tutorial_finished_) tutorial_move_made_ = true;
    // (The switch effect is copied: it goes from the list as it's used,
    // that one effect once, as the PC removes it; another switch gift in
    // effect stays.)
    const PuzzleBehavior sw = switch_effect ? *switch_effect : PuzzleBehavior{};
    int sw_index = switch_effect ? static_cast<int>(switch_effect - effects_.data()) : -1;
    const int sw_def = switch_effect ? def_of_id(sw.token_id) : -1;
    std::vector<std::pair<int, std::pair<int, int>>> rewards;
    group_rewards(g, &rewards, sw_def >= 0 ? &sw : nullptr);
    for (int p : g.positions) {
        const int t = squares_[p].token;
        if (t < 0) continue;
        int d = tokens_[static_cast<std::size_t>(t)].def;
        if (sw_def >= 0 && static_cast<int>(def(d).type) == sw.token_type) {
            d = sw_def;
            if (sw_index >= 0) remove_effect(sw_index);
            sw_index = -1;
        }
        std::string text;
        for (const auto& r : rewards) {
            if (r.first != p) continue;
            add_resource(def(r.second.first).resource, r.second.second);
            text = pop_text(r.second.first, r.second.second, true);
            Event b = ev(Event::Kind::Burst, d);
            b.x = tokens_[static_cast<std::size_t>(t)].x + 41;
            b.y = tokens_[static_cast<std::size_t>(t)].y - 41;
            b.text = pop_text(r.second.first, r.second.second, false);
            emit(std::move(b));
            break;
        }
        Event e = ev(Event::Kind::Trail, d);
        if (static_cast<int>(trails_.size()) < setup_.trail_limit) {
            e.id = next_trail_++;
            trails_.push_back(e.id);
        }
        e.x = tokens_[static_cast<std::size_t>(t)].x + 41;
        e.y = tokens_[static_cast<std::size_t>(t)].y - 41;
        e.text = std::move(text);
        emit(std::move(e));
    }
    for (int d : group_token_defs(g)) emit(ev(Event::Kind::SoundMatch, d));
}

void PuzzleGame::destroy_group(Group& g, bool show_ping) {
    for (int p : g.positions) {
        if (contains(g.protected_positions, p)) continue;
        const int t = squares_[p].token;
        if (t < 0) continue;
        if (show_ping) {
            Event e = ev(Event::Kind::Ping, tokens_[static_cast<std::size_t>(t)].def);
            e.x = tokens_[static_cast<std::size_t>(t)].x + 41;
            e.y = tokens_[static_cast<std::size_t>(t)].y - 41;
            emit(std::move(e));
        }
        destroy_token(t);
        remove_token(p);
        create_token(col_of(p));
    }
    emit(ev(Event::Kind::SoundTokenMatch, -1, combo_));
}

void PuzzleGame::trail_done(int id) { erase_value(trails_, id); }

void PuzzleGame::refresh_gift_slots() {
    // The slots' buttons are read with gift_slot_enabled (the PC refreshes
    // them here; nothing to keep).
}

bool PuzzleGame::gift_slot_enabled(int sentiment_cost) const {
    return state_ == PuzzleState::Waiting && unready_.empty() && moves_ > 0 && !bonus_round_ && affection_ != goal_ &&
           !tutorial_locked_ && sentiment_cost >= 0 && sentiment_ >= sentiment_cost;
}

int PuzzleGame::lowest_empty(int col) const {
    int p = -1;
    for (int r = kRows - 1; r >= 0; --r) {
        p = key(r, col);
        if (squares_[p].token < 0) break;
    }
    return p;
}

int PuzzleGame::highest_token_below(int p) const {
    for (int r = row_of(p) + 1; r < kRows; ++r) {
        const int q = key(r, col_of(p));
        if (squares_[q].token >= 0) return squares_[q].token;
    }
    return -1;
}

bool PuzzleGame::group_of_type(TokenType type, Group* out) const {
    out->positions.clear();
    out->protected_positions.clear();
    for (int p : square_order_) {
        const int t = squares_[p].token;
        if (t >= 0 && def(tokens_[static_cast<std::size_t>(t)].def).type == type) out->positions.push_back(p);
    }
    if (out->positions.empty()) return false;
    sort_group(*out);
    return true;
}

void PuzzleGame::sort_group(Group& g) const {
    // OrderBy col, then row (stable).
    std::stable_sort(g.positions.begin(), g.positions.end(), [](int a, int b) {
        if (col_of(a) != col_of(b)) return col_of(a) < col_of(b);
        return row_of(a) < row_of(b);
    });
}

std::vector<int> PuzzleGame::group_token_defs(const Group& g) const {
    std::vector<int> out;
    for (int p : g.positions) {
        const int t = squares_[p].token;
        if (t >= 0 && !contains(out, tokens_[static_cast<std::size_t>(t)].def)) out.push_back(tokens_[static_cast<std::size_t>(t)].def);
    }
    return out;
}

void PuzzleGame::chained(const Group& g, int p, std::vector<int>* ignore, std::vector<int>* out) const {
    out->push_back(p);
    const int want = tokens_[static_cast<std::size_t>(squares_[p].token)].def;
    std::vector<int> next;
    for (int q : g.positions) {
        const int qt = squares_[q].token;
        if (qt < 0 || tokens_[static_cast<std::size_t>(qt)].def != want) continue;
        const bool adjacent = (std::abs(row_of(q) - row_of(p)) == 1 && col_of(q) == col_of(p)) ||
                              (std::abs(col_of(q) - col_of(p)) == 1 && row_of(q) == row_of(p));
        if (adjacent && !contains(*ignore, q)) next.push_back(q);
    }
    for (int q : next) ignore->push_back(q);
    for (int q : next) chained(g, q, ignore, out);
}

std::vector<std::vector<int>> PuzzleGame::position_chains(const Group& g) const {
    std::vector<std::vector<int>> chains;
    std::vector<int> seen;
    for (int p : g.positions) {
        if (contains(seen, p)) continue;
        std::vector<int> chain;
        if (def(tokens_[static_cast<std::size_t>(squares_[p].token)].def).type == TokenType::Joy) {
            for (int q : g.positions) {
                if (def(tokens_[static_cast<std::size_t>(squares_[q].token)].def).type == TokenType::Joy) chain.push_back(q);
            }
        } else {
            std::vector<int> ignore = {p};
            chained(g, p, &ignore, &chain);
        }
        seen.insert(seen.end(), chain.begin(), chain.end());
        chains.push_back(std::move(chain));
    }
    return chains;
}

void PuzzleGame::group_rewards(Group& g, std::vector<std::pair<int, std::pair<int, int>>>* rewards,
                               const PuzzleBehavior* switch_effect) {
    // A group's rewards (switch_effect: a chain of its type is
    // rewarded as its token).
    const int sw_def = switch_effect ? def_of_id(switch_effect->token_id) : -1;
    std::vector<std::vector<int>> chains = position_chains(g);
    float power = 0;
    for (const auto& chain : chains) {
        if (def(tokens_[static_cast<std::size_t>(squares_[chain[0]].token)].def).type != TokenType::Affection) continue;
        for (int p : chain) {
            const float m = reward_multiplier(squares_[p].token);
            if (m > 1) power += m;
        }
    }
    for (auto& chain : chains) {
        int d = tokens_[static_cast<std::size_t>(squares_[chain[0]].token)].def;
        if (sw_def >= 0 && static_cast<int>(def(d).type) == switch_effect->token_type) d = sw_def;
        const PuzzleTokenDef& td = def(d);
        const int size = static_cast<int>(chain.size());
        int n = size;
        if (!bonus_round_) {
            switch (td.type) {
            case TokenType::Affection:
                n *= std::max(size - 2, 1);
                n = ceil_to_int(static_cast<float>(n) * game_table_float(GameTable::TraitLevelMultipliers, clampi(td.trait >= 0 ? setup_.trait_levels[td.trait] : 0, 0, 6)));
                n = ceil_to_int(static_cast<float>(n) * (1.0f + static_cast<float>(passion_level_) * 0.25f));
                n = ceil_to_int(static_cast<float>(n) * std::max(power, 1.0f));
                if (td.trait >= 0 && td.trait == setup_.most_desired) n = n * 2;
                else if (td.trait >= 0 && td.trait == setup_.least_desired) n = round_to_int(static_cast<float>(n) * 0.5f);
                break;
            case TokenType::Passion:
                n *= std::max(size - 2, 1);
                n = ceil_to_int(static_cast<float>(n) * game_table_float(GameTable::PassionLevelMultipliers, clampi(setup_.trait_levels[kPassionTrait], 0, 6)));
                break;
            case TokenType::Broken:
                n = round_to_int(std::min(static_cast<float>(n) * game_table_float(GameTable::SensitivityMultipliers, clampi(setup_.trait_levels[kSensitivity], 0, 6)), 1.0f) *
                                 static_cast<float>(affection_));
                if (setup_.love_potion) n = 0;
                break;
            case TokenType::Joy: n = std::max(n - 2, 0); break;
            case TokenType::Sentiment: n *= std::max(size - 2, 1); break;
            }
            if (setup_.love_potion) n *= 2;
        } else {
            n *= 10;
        }
        // Middle first (the PC's OrderBy is never assigned, so the chain's own
        // order; its CeilToInt of an integer division).
        std::vector<int> rest = chain;
        chain.clear();
        while (!rest.empty()) {
            const std::size_t index = rest.size() / 2;
            chain.push_back(rest[index]);
            rest.erase(rest.begin() + static_cast<long>(index));
        }
        for (std::size_t i = 0; i < chain.size(); ++i) {
            if (n <= 0) break;
            int v = std::max(n / static_cast<int>(chain.size() - i), 1);  // (an integer division, then RoundToInt)
            n -= v;
            if (td.negate) v = -v;
            rewards->push_back({chain[i], {d, v}});
        }
    }
}

std::string PuzzleGame::pop_text(int d, int value, bool units, int type_override) const {
    // A reward's pop text (type_override: the token type it's shown as).
    std::string s = value < 0 ? "-" : "+";
    s += std::to_string(std::abs(value));
    if (!units) return s;
    if (bonus_round_) return s + game_text(GameText::Pleasure);
    switch (type_override >= 0 && type_override <= 4 ? static_cast<TokenType>(type_override) : def(d).type) {
    case TokenType::Affection:
    case TokenType::Broken: return s + game_text(GameText::Affection);
    case TokenType::Passion: return s + game_text(GameText::Passion);
    case TokenType::Joy: return s + (value == 1 ? " Move" : " Moves");
    case TokenType::Sentiment: return s + game_text(GameText::Sentiment);
    }
    return s;
}

int PuzzleGame::resource(PuzzleResource r) const {
    switch (r) {
    case PuzzleResource::Affection: return affection_;
    case PuzzleResource::Passion: return passion_;
    case PuzzleResource::Moves: return moves_;
    case PuzzleResource::Sentiment: return sentiment_;
    }
    return -1;
}

int PuzzleGame::resource_max(PuzzleResource r) const {
    switch (r) {
    case PuzzleResource::Affection: return goal_;
    case PuzzleResource::Passion: return max_passion_;
    case PuzzleResource::Moves: return max_moves_;
    case PuzzleResource::Sentiment: return sentiment_;  // (the PC's: its current value)
    }
    return -1;
}

void PuzzleGame::set_resource(PuzzleResource r, int value) {
    switch (r) {
    case PuzzleResource::Affection: affection_ = clampi(value, 0, goal_); break;
    case PuzzleResource::Passion: {
        if (setup_.cheat_instant_passion) value = max_passion_;
        passion_ = clampi(value, 0, max_passion_);
        const int top = game_table_int(GameTable::MaxPassionLevels, clampi(setup_.trait_levels[kPassionTrait], 0, 6));
        while (passion_ >= puzzle_passion_level_cost(passion_level_ + 1) && passion_level_ < top) ++passion_level_;
        while (passion_ < puzzle_passion_level_cost(passion_level_) && passion_level_ > 0) --passion_level_;
        break;
    }
    case PuzzleResource::Moves:
        if (setup_.cheat_unlimited_moves && value < moves_) break; // (Nectar's cheat: never down)
        moves_ = clampi(value, 0, max_moves_);
        break;
    case PuzzleResource::Sentiment:
        if (setup_.cheat_max_sentiment) value = max_sentiment_; // (Nectar's cheat)
        sentiment_ = clampi(value, 0, max_sentiment_);
        refresh_gift_slots();
        break;
    }
}

void PuzzleGame::add_resource(PuzzleResource r, int value) {
    if (bonus_round_) r = PuzzleResource::Affection;
    else if (r == PuzzleResource::Affection && value > 0) move_points_ += value;
    set_resource(r, resource(r) + value);
}

int PuzzleGame::money_reward(int levels) const {
    if (tutorial_) return 1000;
    const float t = static_cast<float>(levels / 48);  // (the PC's integer division)
    if (victorious()) {
        return round_to_int((static_cast<float>(1000 + 64 * levels) + static_cast<float>(moves_) * (20.0f + 60.0f * t) +
                             static_cast<float>(sentiment_) * (3.0f + 9.0f * t)) *
                            (1.0f + static_cast<float>(passion_level_) * 0.01f));
    }
    return std::max(round_to_int(static_cast<float>(1000 + 64 * levels) * 0.75f * (static_cast<float>(affection_) / static_cast<float>(goal_))), 100);
}

// ---- Matches and match sets ------------------------------------------------------

bool PuzzleGame::match_contains_type(const Match& m, TokenType type, bool temp) const {
    for (int p : m.positions) {
        const int t = temp ? squares_[p].temp : squares_[p].token;
        if (t >= 0 && def(tokens_[static_cast<std::size_t>(t)].def).type == type) return true;
    }
    return false;
}

bool PuzzleGame::match_contains_def(const Match& m, int d, bool temp) const {
    for (int p : m.positions) {
        const int t = temp ? squares_[p].temp : squares_[p].token;
        if (t >= 0 && tokens_[static_cast<std::size_t>(t)].def == d) return true;
    }
    return false;
}

void PuzzleGame::highlight(int t, bool on) { tokens_[static_cast<std::size_t>(t)].highlighted = on; }

void PuzzleGame::match_highlight(Match& m) {
    if (!m.highlighted.empty()) match_unhighlight(m);
    const int held = moving_token();
    for (int p : m.positions) {
        const int t = squares_[p].temp;
        if (t >= 0 && t != held) {
            highlight(t, true);
            m.highlighted.push_back(t);
        }
    }
}

void PuzzleGame::match_unhighlight(Match& m) {
    for (int t : m.highlighted) {
        if (tokens_[static_cast<std::size_t>(t)].alive) highlight(t, false);
    }
    m.highlighted.clear();
}

int PuzzleGame::set_find(const std::vector<Match>& set, int p) const {
    for (std::size_t i = 0; i < set.size(); ++i) {
        if (contains(set[i].positions, p)) return static_cast<int>(i);
    }
    return -1;
}

void PuzzleGame::set_add(std::vector<Match>& set, Match m, bool highlight_it) {
    // A match in the set sharing a square with the new one is replaced.
    for (int p : m.positions) {
        const int i = set_find(set, p);
        if (i >= 0) {
            set_remove(set, i);
            break;
        }
    }
    if (highlight_it) match_highlight(m);
    set.push_back(std::move(m));
    std::stable_sort(set.begin(), set.end(), [](const Match& a, const Match& b) {
        if (col_of(a.positions[0]) != col_of(b.positions[0])) return col_of(a.positions[0]) < col_of(b.positions[0]);
        return row_of(a.positions[0]) < row_of(b.positions[0]);
    });
}

void PuzzleGame::set_remove(std::vector<Match>& set, int index) {
    match_unhighlight(set[static_cast<std::size_t>(index)]);
    set.erase(set.begin() + index);
}

void PuzzleGame::set_clear(std::vector<Match>& set) {
    while (!set.empty()) set_remove(set, static_cast<int>(set.size()) - 1);
}

// ---- The tutorial ----------------------------------------------------------------------

void PuzzleGame::tutorial_unlock(int token_id, int row, int col, int count) {
    if (!tutorial_ || !tutorial_locked_) return;
    if (token_id >= 0) {
        for (std::size_t i = 0; i < setup_.defs.size(); ++i) {
            if (setup_.defs[i].id == token_id) tutorial_target_def_ = static_cast<int>(i);
        }
    }
    if (row >= 0 && col >= 0) tutorial_target_pos_ = key(row, col);
    tutorial_target_count_ = count;
    tutorial_locked_ = false;
    refresh_gift_slots();
}

void PuzzleGame::tutorial_lock() {
    if (!tutorial_ || tutorial_locked_) return;
    tutorial_target_def_ = -1;
    tutorial_target_pos_ = -1;
    tutorial_target_count_ = -1;
    tutorial_locked_ = true;
}

void PuzzleGame::tutorial_finished() {
    if (!tutorial_ || tutorial_finished_) return;
    tutorial_grid_.clear();
    tutorial_target_def_ = -1;
    tutorial_target_pos_ = -1;
    tutorial_target_count_ = -1;
    tutorial_locked_ = false;
    tutorial_finished_ = true;
    refresh_gift_slots();
}

// ---- Date gifts: the game's item states, the abilities ----

bool PuzzleGame::item_begin() {
    // A gift slot pressed, the gift lifted: the game stands still (Item),
    // the phone locked, while the gift is carried.
    if (!(state_ == PuzzleState::Waiting && unready_.empty() && moves_ > 0 && !bonus_round_ && affection_ != goal_ && !tutorial_locked_)) return false;
    state_ = PuzzleState::Item;
    emit(ev(Event::Kind::PhoneLock));
    refresh_gift_slots();
    return true;
}

void PuzzleGame::item_cancel() {
    if (state_ == PuzzleState::Item) state_ = PuzzleState::CancellingItem;
}

void PuzzleGame::item_landed() {
    // CancellingItem, the icon's flight back done: the give ends, cancelled.
    if (state_ == PuzzleState::CancellingItem) item_give_complete(true);
}

void PuzzleGame::item_give_complete(bool from_cancel) {
    if (from_cancel) {
        state_ = PuzzleState::Waiting;
        emit(ev(Event::Kind::PhoneUnlock));
    }
    refresh_gift_slots();
}

bool PuzzleGame::item_give(int ability_id, int sentiment_cost, float x, float y) {
    // The gift dropped over the gift zone: the ability, then its sentiment cost
    // (the PC's order: an ability that drains the sentiment goes first).
    if (state_ != PuzzleState::Item) return false;
    item_x_ = cursor_x_ = x;
    item_y_ = cursor_y_ = y;
    const PuzzleAbility* def = nullptr;
    for (const PuzzleAbility& a : setup_.abilities.defs) {
        if (a.id == ability_id) def = &a;
    }
    if (!def || !perform_ability(*def)) {
        state_ = PuzzleState::CancellingItem;
        return false;
    }
    add_resource(PuzzleResource::Sentiment, -sentiment_cost);
    item_give_complete(false);
    return true;
}

int PuzzleGame::def_of_id(int token_id) const {
    for (std::size_t i = 0; i < setup_.defs.size(); ++i) {
        if (setup_.defs[i].id == token_id) return static_cast<int>(i);
    }
    return -1;
}

bool PuzzleGame::perform_ability(const PuzzleAbility& def) {
    // The ability's targets on the board; too few, refused.
    active_ = Ability{};
    active_.def = &def;
    target_group_ = condition_group(def.target);
    if (static_cast<int>(target_group_.positions.size()) < def.min_count) {
        target_group_ = Group{};
        active_ = Ability{};
        return false;
    }
    if (def.selectable) start_targeting();
    else use_ability();
    return true;
}

void PuzzleGame::start_targeting() {
    // Targeting begins: the tokens that aren't targets dim to 0.32 (0.2 s);
    // its selectable trail's end on her (the PC's follows the cursor until
    // the pick: here its end at once). The target prompt is the view's
    // (Nectar's own placing of it: PuzzleView::sync_target_prompt).
    state_ = PuzzleState::Targeting;
    target_press_ = false; // (a finger already down, the gift's drop, doesn't pick)
    for (int p : square_order_) {
        const int t = squares_[p].token;
        if (t >= 0 && !contains(target_group_.positions, p)) set_alpha(t, 0.32f, 0.2f);
    }
    if (active_.def->trail >= 0) {
        Event e = ev(Event::Kind::TrailEnd);
        e.trail = active_.def->trail;
        e.give_surge = true;
        e.x = item_x_;
        e.y = item_y_;
        emit(std::move(e));
    }
}

void PuzzleGame::set_target_hover(int pos) {
    // The finger over or off a token in Targeting: the token lit, the
    // squares its pick would take guided.
    if (pos >= 0 && !contains(target_group_.positions, pos)) pos = -1;
    if (pos == target_hover_) return;
    if (target_hover_ >= 0 && squares_[target_hover_].token >= 0) highlight(squares_[target_hover_].token, false);
    guides_.clear();
    target_hover_ = pos;
    if (pos < 0) return;
    if (squares_[pos].token >= 0) highlight(squares_[pos].token, true);
    guides_ = expanded_from(pos, active_.def->target).positions;
}

void PuzzleGame::end_targeting(int pos) {
    // Targeting ends: every token back to full, the pick expanded by the
    // target set (a row, a column, a square, a type) as the "*" group.
    for (int p : square_order_) {
        if (squares_[p].token >= 0) set_alpha(squares_[p].token, 1, 0.2f);
    }
    guides_.clear();
    target_hover_ = -1;
    active_.groups.emplace_back("*", expanded_from(pos, active_.def->target));
    use_ability();
}

const PuzzleGame::Group* PuzzleGame::group_ref(const std::string& handle) const {
    for (const auto& g : active_.groups) {
        if (g.first == handle) return &g.second;
    }
    return nullptr;
}

void PuzzleGame::use_ability() {
    // The ability used: the behaviors in order.
    state_ = PuzzleState::Ability;
    const PuzzleAbility& def = *active_.def;
    for (const PuzzleBehavior& b : def.behaviors) {
        int num = parse_value(b.value);
        switch (b.type) {
        case 0: { // set a token group
            Group g = condition_group(b.set);
            expand_group(g, b.set);
            const int limit = parse_value(b.limit);
            if (limit > 0) enforce_limit(g, limit);
            active_.groups.emplace_back(b.handle, std::move(g));
            break;
        }
        case 1: active_.values.emplace_back(b.handle, behavior_value(b)); break; // set a value
        case 2: // a visual effect
            if (b.visual == 0) {
                Event e = ev(Event::Kind::TrailEnd);
                e.trail = b.trail;
                e.give_surge = true;
                e.x = item_x_;
                e.y = item_y_;
                emit(std::move(e));
            } else if (const Group* g = group_ref(b.group)) {
                ping_group(*g, -1, b.trail);
            }
            break;
        case 3: { // add to a resource
            if (b.negative) num = -num;
            add_resource(static_cast<PuzzleResource>(b.resource), num);
            const int d = def_of_id(b.token_id);
            if (d >= 0) {
                Event e = ev(Event::Kind::TrailEnd, d);
                e.give_surge = true;
                e.x = item_x_;
                e.y = item_y_;
                e.text = pop_text(d, num, true, b.token_type);
                emit(std::move(e));
            }
            break;
        }
        case 4: // consume the tokens
            if (const Group* g = group_ref(b.group)) {
                Group c = *g;
                consume_group(c);
            }
            break;
        case 5: // destroy the tokens (not with a no-gift-consume gift in effect)
            if (effect_of(2) < 0) {
                if (const Group* g = group_ref(b.group)) {
                    Group c = *g;
                    destroy_group(c);
                }
            }
            break;
        case 6: // upgrade the tokens
            if (const Group* g = group_ref(b.group)) {
                ping_group(*g, -1, -1);
                for (int p : g->positions) {
                    const int t = squares_[p].token;
                    if (t >= 0) set_level(t, b.level_set ? num : tokens_[static_cast<std::size_t>(t)].level + num);
                }
            }
            break;
        case 7: // spawn tokens
            if (const Group* g = group_ref(b.group)) {
                std::vector<int> defs;
                for (int id : b.token_ids) {
                    if (def_of_id(id) >= 0) defs.push_back(def_of_id(id));
                }
                if (defs.empty()) break;
                const int first = g->positions.empty() ? -1 : squares_[g->positions[0]].token;
                if (b.token_ids.size() > 1 && first >= 0) ping_group(*g, tokens_[static_cast<std::size_t>(first)].def, -1);
                else ping_group(*g, defs[0], -1);
                Group c = *g;
                switch_group_tokens(c, defs, b.level_set ? num : -1, b.weighted);
            }
            break;
        case 8: // change the passion level
            if (b.negative) num = -num;
            set_resource(PuzzleResource::Passion, puzzle_passion_level_cost(passion_level_ + num));
            break;
        case 9: apply_effect(b); break; // a lasting puzzle effect
        case 10: // a sound effect
            if (!b.sound.empty()) {
                Event e = ev(Event::Kind::SoundClip);
                e.text = b.sound;
                emit(std::move(e));
            }
            break;
        default: break;
        }
    }
    ability_complete();
}

void PuzzleGame::ability_complete() {
    // The ability done: waiting again, the phone free, the slots refreshed.
    active_ = Ability{};
    target_group_ = Group{};
    target_hover_ = -1;
    guides_.clear();
    state_ = PuzzleState::Waiting;
    emit(ev(Event::Kind::PhoneUnlock));
    refresh_gift_slots();
    emit(ev(Event::Kind::AbilityDone));
}

bool PuzzleGame::meets(int p, const PuzzleCondition& c) const {
    // Whether a square's token meets a condition.
    const int t = squares_[p].token;
    if (t < 0) return false;
    const int num = parse_value(c.val);
    auto compare = [&](int a, int b) {
        switch (c.comparison) {
        case 0: return a == b;
        case 1: return a < b;
        case 2: return a <= b;
        case 3: return a > b;
        case 4: return a >= b;
        default: return false;
        }
    };
    bool flag = false;
    switch (c.type) {
    case 0: flag = def(tokens_[static_cast<std::size_t>(t)].def).id == c.token_id; break;
    case 1: flag = compare(tokens_[static_cast<std::size_t>(t)].level, num); break;
    case 2: flag = compare(row_of(p), num); break;
    case 3: flag = compare(col_of(p), num); break;
    default: break;
    }
    return c.inverse ? !flag : flag;
}

PuzzleGame::Group PuzzleGame::condition_group(const PuzzleConditionSet& set) const {
    // A condition set's group: every square whose token meets all the conditions
    // (the grid's order), sorted as a group is (col, then row).
    Group g;
    for (int p : square_order_) {
        if (squares_[p].token < 0) continue;
        bool ok = true;
        for (const PuzzleCondition& c : set.conditions) ok = ok && meets(p, c);
        if (ok) g.positions.push_back(p);
    }
    sort_group(g);
    return g;
}

void PuzzleGame::expand_group(Group& g, const PuzzleConditionSet& set) const {
    // A group expanded: each square's row, column, cross, neighbours (within
    // expand_by) or every token of its type; the expansion's own conditions
    // when it has them; added to the group or in its place.
    if (!set.expand) return;
    std::vector<int> list;
    for (int p0 : g.positions) {
        for (int q : square_order_) {
            const int dr = row_of(q) - row_of(p0), dc = col_of(q) - col_of(p0);
            bool add = false;
            switch (set.expansion) {
            case 0: add = dr == 0 && dc != 0 && std::abs(dc) <= set.expand_by; break;
            case 1: add = dc == 0 && dr != 0 && std::abs(dr) <= set.expand_by; break;
            case 2: add = (dr == 0 && dc != 0 && std::abs(dc) <= set.expand_by) || (dc == 0 && dr != 0 && std::abs(dr) <= set.expand_by); break;
            case 3: add = std::abs(dr) <= set.expand_by && std::abs(dc) <= set.expand_by && q != p0; break;
            case 4: {
                const int a = squares_[q].token, b = squares_[p0].token;
                add = a >= 0 && b >= 0 && q != p0 && tokens_[static_cast<std::size_t>(a)].def == tokens_[static_cast<std::size_t>(b)].def;
                break;
            }
            default: break;
            }
            if (add) list.push_back(q);
        }
    }
    if (set.conditioned) {
        std::vector<int> kept;
        for (int q : list) {
            bool ok = true;
            for (const PuzzleCondition& c : set.expansion_conditions) ok = ok && meets(q, c);
            if (ok) kept.push_back(q);
        }
        list = std::move(kept);
    }
    std::vector<int> distinct;
    for (int q : list) {
        if (!contains(distinct, q)) distinct.push_back(q);
    }
    if (set.inclusive) {
        g.positions.insert(g.positions.end(), distinct.begin(), distinct.end());
    } else {
        g.positions = std::move(distinct);
        g.protected_positions.clear();
    }
    sort_group(g);
}

PuzzleGame::Group PuzzleGame::expanded_from(int p, const PuzzleConditionSet& set) const {
    Group g;
    g.positions.push_back(p);
    expand_group(g, set);
    return g;
}

void PuzzleGame::enforce_limit(Group& g, int limit) {
    // A group held to a limit: shuffled, the first ones over it dropped, sorted
    // again. (The PC shuffles with an unseeded System.Random: a random of
    // its own here too, the game's draws untouched.)
    if (static_cast<int>(g.positions.size()) <= limit) return;
    for (int n = static_cast<int>(g.positions.size()); n > 1;) {
        --n;
        const int index = shuffle_random_.range(0, n + 1);
        std::swap(g.positions[static_cast<std::size_t>(index)], g.positions[static_cast<std::size_t>(n)]);
    }
    g.positions.erase(g.positions.begin(), g.positions.begin() + static_cast<long>(g.positions.size() - static_cast<std::size_t>(limit)));
    sort_group(g);
}

int PuzzleGame::parse_value(const std::string& s) const {
    // A number, else a value set by handle, else 0.
    if (s.empty()) return 0;
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (end && *end == '\0') return static_cast<int>(v);
    for (const auto& kv : active_.values) {
        if (kv.first == s) return kv.second;
    }
    return 0;
}

int PuzzleGame::behavior_value(const PuzzleBehavior& b) const {
    // A behavior's value, by its kind.
    float num = 0;
    switch (b.value_type) {
    case 0: num = static_cast<float>(b.hard); break;
    case 1: num = static_cast<float>(random_->range(parse_value(b.min), parse_value(b.max) + 1)); break;
    case 2:
        if (!b.combine.empty()) {
            num = static_cast<float>(parse_value(b.combine[0]));
            for (std::size_t i = 1; i < b.combine.size(); ++i) {
                const int v = parse_value(b.combine[i]);
                switch (b.op) {
                case 0: num += static_cast<float>(v); break;
                case 1: num -= static_cast<float>(v); break;
                case 2: num *= static_cast<float>(v); break;
                case 3:
                    if (v != 0) num /= static_cast<float>(v);
                    break;
                default: break;
                }
            }
        }
        break;
    case 3: {
        const PuzzleResource r = static_cast<PuzzleResource>(b.resource);
        num = static_cast<float>(b.resource_max ? resource_max(r) : resource(r));
        break;
    }
    case 4:
        if (const Group* g = group_ref(b.group)) num = static_cast<float>(g->positions.size());
        break;
    case 5: num = static_cast<float>(clampi(parse_value(b.value), parse_value(b.min), parse_value(b.max))); break;
    case 6: num = static_cast<float>(passion_level_); break;
    default: break;
    }
    num = std::floor(num * b.percent);
    if (b.negative) num = -num;
    return static_cast<int>(num);
}

void PuzzleGame::ping_group(const Group& g, int def_override, int trail_override) {
    // A ping: a start-only trail at each token of the group, its
    // own look or the one given.
    for (int p : g.positions) {
        const int t = squares_[p].token;
        if (t < 0) continue;
        Event e = ev(Event::Kind::Ping, def_override >= 0 ? def_override : tokens_[static_cast<std::size_t>(t)].def);
        e.trail = trail_override;
        e.x = tokens_[static_cast<std::size_t>(t)].x + 41;
        e.y = tokens_[static_cast<std::size_t>(t)].y - 41;
        emit(std::move(e));
    }
}

void PuzzleGame::switch_group_tokens(Group& g, const std::vector<int>& defs, int level, bool weighted) {
    // Each token of the group for a new one of the kinds given (one at
    // random), at the level asked or the first's own (the PC keeps the first
    // token's level for the rest: kept), in place at once; then the matches
    // the new tokens make (the group shuffled, each square's match),
    // processed.
    for (int p : g.positions) {
        const int t = squares_[p].token;
        if (t < 0) continue;
        if (level <= 0) level = tokens_[static_cast<std::size_t>(t)].level;
        destroy_token(t);
        const int d = defs[static_cast<std::size_t>(random_->range(0, static_cast<int>(defs.size())))];
        const int n = generate_token(d, level, weighted);
        set_token(p, n, false, kInstant);
    }
    for (int n = static_cast<int>(g.positions.size()); n > 1;) {
        --n;
        const int index = shuffle_random_.range(0, n + 1);
        std::swap(g.positions[static_cast<std::size_t>(index)], g.positions[static_cast<std::size_t>(n)]);
    }
    std::vector<Match> set;
    for (int p : g.positions) {
        Match m;
        if (get_match(p, &m)) set_add(set, std::move(m), false);
    }
    process_match_set(set);
}

void PuzzleGame::apply_effect(const PuzzleBehavior& b) {
    // A lasting effect: kept for the date; a token's weight up by a share
    // of its own, or the move lock's type (the picked token's).
    effects_.push_back(b);
    switch (b.effect) {
    case 0: {
        const int d = def_of_id(b.token_id);
        if (d >= 0) weights_[static_cast<std::size_t>(d)] += round_to_int(static_cast<float>(def(d).weight) * b.percent);
        break;
    }
    case 1:
        if (const Group* g = group_ref(b.group)) {
            const std::vector<int> defs = group_token_defs(*g);
            if (!defs.empty()) move_lock_def_ = defs[0];
        }
        break;
    default: break;
    }
    effects_changed();
}

void PuzzleGame::remove_effect(int index) {
    if (index < 0 || index >= static_cast<int>(effects_.size())) return;
    effects_.erase(effects_.begin() + index);
    effects_changed();
}

int PuzzleGame::effect_of(int type) const {
    for (std::size_t i = 0; i < effects_.size(); ++i) {
        if (effects_[i].effect == type) return static_cast<int>(i);
    }
    return -1;
}

void PuzzleGame::effects_changed() {
    // The effects' gifts, in order (their icons).
    effect_items_.clear();
    for (const PuzzleBehavior& e : effects_) effect_items_.push_back(e.item);
    emit(ev(Event::Kind::EffectsChanged));
}

std::vector<PuzzleGame::Event> PuzzleGame::take_events() {
    std::vector<Event> out;
    out.swap(events_);
    return out;
}

void PuzzleGame::set_cheats(bool unlimited_moves, bool max_sentiment, bool instant_passion) {
    const bool sentiment_on = max_sentiment && !setup_.cheat_max_sentiment;
    const bool passion_on = instant_passion && !setup_.cheat_instant_passion;
    setup_.cheat_unlimited_moves = unlimited_moves;
    setup_.cheat_max_sentiment = max_sentiment;
    setup_.cheat_instant_passion = instant_passion;
    // (set_resource applies them: the meter to its top.)
    if (sentiment_on) set_resource(PuzzleResource::Sentiment, max_sentiment_);
    if (passion_on) set_resource(PuzzleResource::Passion, max_passion_);
}

bool PuzzleGame::test_drop_board(const std::vector<int>& row_ids) {
    if (state_ != PuzzleState::Waiting || !unready_.empty() || row_ids.size() < static_cast<std::size_t>(kRows)) return false;
    // Every token goes; a board of single-type rows, settled in place.
    for (Square& s : squares_) {
        if (s.token >= 0) destroy_token(s.token);
        s = Square{};
    }
    for (int r = 0; r < kRows; ++r) {
        int d = -1;
        for (std::size_t i = 0; i < setup_.defs.size(); ++i) {
            if (setup_.defs[i].id == row_ids[static_cast<std::size_t>(r)]) d = static_cast<int>(i);
        }
        if (d < 0) return false;
        for (int c = 0; c < kCols; ++c) {
            const int p = key(r, c);
            const int t = generate_token(d);
            Token& k = tokens_[static_cast<std::size_t>(t)];
            k.pos = p;
            k.x = local_x(p);
            k.y = local_y(p);
            k.state = TokenState::Ready;
            erase_value(unready_, t);
            squares_[p].token = squares_[p].temp = t;
        }
    }
    // Each row a match of 8 in the same frame, the top first (each row's
    // refill falls into the rows above, so the ones below are still whole).
    for (int r = 0; r < kRows; ++r) {
        Match m;
        if (get_match(key(r, 0), &m)) process_match(m);
    }
    return true;
}

void PuzzleGame::set_board(const std::vector<int>& ids) {
    for (Square& s : squares_) s = Square{};
    tokens_.clear();
    update_order_.clear();
    unready_.clear();
    token_queue_.clear();
    for (int p = 0; p < kSquares && p < static_cast<int>(ids.size()); ++p) {
        int d = -1;
        for (std::size_t i = 0; i < setup_.defs.size(); ++i) {
            if (setup_.defs[i].id == ids[static_cast<std::size_t>(p)]) d = static_cast<int>(i);
        }
        if (d < 0) continue;
        Token t;
        t.def = d;
        t.alive = true;
        t.pos = p;
        t.x = local_x(p);
        t.y = local_y(p);
        t.state = TokenState::Ready;
        tokens_.push_back(t);
        const int id = static_cast<int>(tokens_.size()) - 1;
        update_order_.push_back(id);
        squares_[p].token = squares_[p].temp = id;
    }
    state_ = PuzzleState::Waiting;
    interactive_ = true;
}

} // namespace nectar::core
