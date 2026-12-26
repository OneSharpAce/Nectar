// The puzzle's logic (core/puzzle.h) against the PC's rules: the board's
// start, a slide that matches, one that doesn't, the move's cost with the
// PC's bell bug, rewards, the tutorial, puzzle.txt and abilities.txt, the
// cheats and the date gifts. The puzzle tables are the tests' own.

#include "test.h"

#include "nectar/core/game_text.h"
#include "nectar/core/puzzle.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace nectar::core;

namespace {

// The tests' own puzzle tables, made up (the game's come from the player's
// copy at conversion, content/tables.txt): goals 100, 110, 120, ...; trait
// level n multiplies by n + 1; each tutorial column the diagonal pattern
// below, with no three in a line.
std::string test_tables() {
    std::string t;
    auto line = [&](const char* name, int count, auto value) {
        t += name;
        for (int i = 0; i < count; ++i) {
            char num[32];
            std::snprintf(num, sizeof num, " %g", static_cast<double>(value(i)));
            t += num;
        }
        t += "\n";
    };
    line("DateAffectionGoals", 48, [](int i) { return 100 + 10 * i; });
    line("AlphaAffectionGoals", 100, [](int i) { return 1000 + 100 * i; });
    line("TraitLevelMultipliers", 7, [](int i) { return i + 1; });
    line("PassionLevelMultipliers", 7, [](int i) { return i + 1; });
    line("MaxPassionLevels", 7, [](int i) { return 3 + 2 * i; });
    line("SensitivityMultipliers", 7, [](int i) { return 0.2 - 0.02 * i; });
    line("PowerTokenMultipliers", 7, [](int i) { return 1 + 0.5 * i; });
    line("PowerChanceThree", 7, [](int) { return 0; });
    line("PowerChanceFour", 7, [](int) { return 0.5; });
    line("PowerChanceFive", 7, [](int) { return 1; });
    const int lengths[8] = {16, 7, 11, 7, 11, 11, 8, 8};
    for (int c = 0; c < 8; ++c) {
        const std::string name = "TutorialColumn" + std::to_string(c + 1);
        line(name.c_str(), lengths[c], [c](int i) { return 2 + (6 - i + 2 * c) % 4; });
    }
    return t;
}
const bool kTablesSet = (set_game_tables(test_tables().c_str()), true);

// The PC's eight tokens (gamedata/puzzletokens), by id.
std::vector<PuzzleTokenDef> pc_tokens() {
    auto def = [](int id, const char* name, int weight, bool bonus, TokenType type, int trait, PuzzleResource res, bool negate, int levels) {
        PuzzleTokenDef d;
        d.id = id;
        d.name = name;
        d.weight = weight;
        d.bonus_round = bonus;
        d.type = type;
        d.trait = trait;
        d.resource = res;
        d.negate = negate;
        d.levels.resize(static_cast<std::size_t>(levels));
        return d;
    };
    return {
        def(1, "Passion Token", 12, true, TokenType::Passion, kPassionTrait, PuzzleResource::Passion, false, 1),
        def(2, "Talent Token", 12, true, TokenType::Affection, kTalent, PuzzleResource::Affection, false, 2),
        def(3, "Flirtation Token", 12, true, TokenType::Affection, kFlirtation, PuzzleResource::Affection, false, 2),
        def(4, "Romance Token", 12, true, TokenType::Affection, kRomance, PuzzleResource::Affection, false, 2),
        def(5, "Sexuality Token", 12, true, TokenType::Affection, kSexuality, PuzzleResource::Affection, false, 2),
        def(6, "Joy Token", 8, false, TokenType::Joy, -1, PuzzleResource::Moves, false, 1),
        def(7, "Broken Heart Token", 8, false, TokenType::Broken, kSensitivity, PuzzleResource::Affection, true, 1),
        def(8, "Sentiment Token", 10, true, TokenType::Sentiment, -1, PuzzleResource::Sentiment, false, 1),
    };
}

PuzzleSetup setup() {
    PuzzleSetup s;
    s.defs = pc_tokens();
    s.goal = 120;
    return s;
}

constexpr int T = 2, F = 3, R = 4, S = 5, J = 6;

// A board with no three in a line: the four colours in a diagonal pattern.
std::vector<int> pattern() {
    const int c4[4] = {T, F, R, S};
    std::vector<int> b(56);
    for (int r = 0; r < 7; ++r) {
        for (int c = 0; c < 8; ++c) b[static_cast<std::size_t>(r * 8 + c)] = c4[(r + 2 * c) % 4];
    }
    return b;
}

void settle(PuzzleGame& g, int max_frames = 1200) {
    for (int i = 0; i < max_frames; ++i) {
        g.update(1.0f / 60.0f);
        if (g.state() == PuzzleState::Waiting && g.interactive()) {
            // Two calm frames in a row: settled.
            g.update(1.0f / 60.0f);
            if (g.interactive()) return;
        }
    }
}

bool board_full_and_ready(const PuzzleGame& g) {
    for (int r = 0; r < 7; ++r) {
        for (int c = 0; c < 8; ++c) {
            const int t = g.token_at(r, c);
            if (t < 0 || g.token(t).state != TokenState::Ready) return false;
        }
    }
    return true;
}

bool any_three(const PuzzleGame& g) {
    auto id = [&](int r, int c) { return g.def(g.token(g.token_at(r, c)).def).id; };
    for (int r = 0; r < 7; ++r) {
        for (int c = 0; c < 8; ++c) {
            if (c <= 5 && id(r, c) == id(r, c + 1) && id(r, c) == id(r, c + 2)) return true;
            if (r <= 4 && id(r, c) == id(r + 1, c) && id(r, c) == id(r + 2, c)) return true;
        }
    }
    return false;
}

// Drag the token at row, col to x, y (token-container units, y up) and let go.
void drag(PuzzleGame& g, int row, int col, float x, float y) {
    g.pointer_down(col * 82.0f + 41, -row * 82.0f - 41);
    g.pointer_move(x, y);
    for (int i = 0; i < 30; ++i) g.update(1.0f / 60.0f);
    g.pointer_up();
}

} // namespace

TEST(puzzle_passion_costs_and_goals) {
    CHECK_EQ(puzzle_passion_level_cost(0), 0);
    CHECK_EQ(puzzle_passion_level_cost(1), 6);
    CHECK_EQ(puzzle_passion_level_cost(2), 14);
    CHECK_EQ(puzzle_passion_level_cost(4), 36);
    // No girls met yet: the first goal; Easy rounds 110 x 0.66 = 72.6 to 73
    // (the tests' tables).
    CHECK(kTablesSet);
    CHECK_EQ(puzzle_affection_goal({}, 1, PuzzleDifficulty::Normal), 100);
    CHECK_EQ(puzzle_affection_goal({{true, 2}}, 1, PuzzleDifficulty::Easy), 73);
    CHECK_EQ(puzzle_affection_goal({{true, 3}, {true, 2}, {false, 5}}, 3, PuzzleDifficulty::Normal), 130);  // 2 + 1 levels
    CHECK_EQ(puzzle_bonus_goal(2), 550);
    CHECK_EQ(puzzle_tutorial_grid().size(), 8u);
    CHECK_EQ(puzzle_tutorial_grid()[0].size(), 16u);
    CHECK_EQ(puzzle_tutorial_grid()[0][0], 2 + 6 % 4);
}

TEST(puzzle_start_fills_the_board_without_matches) {
    UnityRandom random(1234);
    PuzzleGame g(setup(), &random);
    CHECK_EQ(g.moves(), 20);
    g.begin();
    settle(g);
    CHECK(board_full_and_ready(g));
    CHECK(g.state() == PuzzleState::Waiting);
    // The start never drops a match in (the PC's first fill avoids them); a
    // reshuffle (no move left) is the only thing that could have changed the
    // board since.
    CHECK(!any_three(g));
    CHECK_EQ(g.affection(), 0);
}

TEST(puzzle_slide_matches_and_costs_a_move) {
    UnityRandom random(7);
    PuzzleGame g(setup(), &random);
    std::vector<int> b = pattern();
    // Row 0: T T R T R T R T. The R at column 2 pulled right one square: the
    // T from column 3 slides into column 2, three Ts.
    const int row0[8] = {T, T, R, T, R, T, R, T};
    for (int c = 0; c < 8; ++c) b[static_cast<std::size_t>(c)] = row0[c];
    g.set_board(b);
    CHECK(!any_three(g));
    drag(g, 0, 2, 260, -41);
    settle(g);
    CHECK_EQ(g.moves(), 19);
    CHECK(g.affection() >= 3);  // 3 talent at level 0: 3 x 1 (then whatever cascades)
    CHECK(board_full_and_ready(g));
}

TEST(puzzle_bell_bug_kept) {
    // Row 0: T T J T R T R T. The T at column 3 pulled left: the bell slides
    // out of column 2 and the T in, three Ts. No bell is matched, but column
    // 2's real token was the bell before the slide: the PC's move is free.
    UnityRandom random(7);
    PuzzleGame g(setup(), &random);
    std::vector<int> b = pattern();
    const int row0[8] = {T, T, J, T, R, T, R, T};
    for (int c = 0; c < 8; ++c) b[static_cast<std::size_t>(c)] = row0[c];
    g.set_board(b);
    CHECK(!any_three(g));
    drag(g, 0, 3, 230, -41);
    settle(g);
    CHECK_EQ(g.moves(), 20);
    CHECK(g.affection() >= 3);
}

TEST(puzzle_slide_without_a_match_goes_back) {
    UnityRandom random(7);
    PuzzleGame g(setup(), &random);
    const std::vector<int> b = pattern();
    g.set_board(b);
    // Row 3, column 3 pulled one square down: nothing lines up.
    drag(g, 3, 3, 3 * 82 + 41, -4 * 82 - 41);
    bool bad = false;
    for (const auto& e : g.take_events()) bad = bad || e.kind == PuzzleGame::Event::Kind::SoundBadMove;
    settle(g);
    CHECK(bad);
    CHECK_EQ(g.moves(), 20);
    CHECK_EQ(g.affection(), 0);
    for (int p = 0; p < 56; ++p) CHECK_EQ(g.def(g.token(g.token_at(p / 8, p % 8)).def).id, b[static_cast<std::size_t>(p)]);
}

TEST(puzzle_rewards_follow_traits_and_desire) {
    // Talent at trait level 2 (x3) and her most desired (x2): a 3-match gives
    // 3 x 3 x 2 = 18.
    UnityRandom random(7);
    PuzzleSetup s = setup();
    s.trait_levels[kTalent] = 2;
    s.most_desired = kTalent;
    PuzzleGame g(s, &random);
    std::vector<int> b = pattern();
    const int row0[8] = {T, T, R, T, R, T, R, T};
    for (int c = 0; c < 8; ++c) b[static_cast<std::size_t>(c)] = row0[c];
    g.set_board(b);
    drag(g, 0, 2, 260, -41);
    // Its rewards land with the match (before any cascade's): the first
    // Burst labels add up to 18.
    int total = 0;
    for (const auto& e : g.take_events()) {
        if (e.kind == PuzzleGame::Event::Kind::Burst && g.def(e.def).id == T) total += std::stoi(e.text);
    }
    CHECK_EQ(total, 18);
}

TEST(puzzle_tutorial_board_is_the_pcs) {
    // The tutorial's starting board (the tests' tables): each column's
    // tokens from the bottom up (row 6 first), the board locked until the
    // scene unlocks it, and once it settles its opening scene plays (the PC
    // starts it as a token is ready).
    UnityRandom random(99);
    PuzzleSetup s = setup();
    s.tutorial = true;
    PuzzleGame g(s, &random);
    CHECK_EQ(g.goal(), 100);
    g.begin();
    bool opening = false;
    for (int i = 0; i < 600; ++i) {
        g.update(1.0f / 60.0f);
        for (const auto& e : g.take_events()) opening = opening || e.kind == PuzzleGame::Event::Kind::OpeningScene;
    }
    CHECK(opening);
    CHECK(board_full_and_ready(g));
    const auto& grid = puzzle_tutorial_grid();
    for (int c = 0; c < 8; ++c) {
        for (int r = 6; r >= 0; --r) {
            CHECK_EQ(g.def(g.token(g.token_at(r, c)).def).id, grid[static_cast<std::size_t>(c)][static_cast<std::size_t>(6 - r)]);
        }
    }
    CHECK(g.tutorial_locked());
    g.pointer_down(41, -41);
    CHECK(g.state() == PuzzleState::Waiting);  // locked: no move starts
}

TEST(puzzle_txt_reads_tokens_in_id_order) {
    const char text[] =
        "# Each puzzle token\n"
        "token 7 8 0 2 5 0 1 Broken Heart Token\n"
        "level puzzle_token_broken puzzle_token_broken_over - -\n"
        "token 2 12 1 0 0 0 0 Talent Token\n"
        "level puzzle_token_talent puzzle_token_talent_over puzzle_token_affection_bonus -\n"
        "level puzzle_token_talent_triple puzzle_token_talent_triple_over - -\n";
    std::vector<PuzzleTokenDef> defs;
    std::string error;
    CHECK(parse_puzzle_tokens(text, sizeof text - 1, &defs, &error));
    CHECK_EQ(defs.size(), 2u);
    CHECK_EQ(defs[0].id, 2);
    CHECK(defs[0].name == "Talent Token");
    CHECK_EQ(defs[0].levels.size(), 2u);
    CHECK(defs[0].levels[0].bonus == "puzzle_token_affection_bonus");
    CHECK(defs[0].levels[0].bonus_over.empty());
    CHECK(defs[1].type == TokenType::Broken);
    CHECK(defs[1].negate);
    CHECK_EQ(defs[1].trait, kSensitivity);
    CHECK(!parse_puzzle_tokens("level a b c d\n", 14, &defs, &error));
}

TEST(puzzle_txt_end_pieces_after_the_tokens) {
    // The jackpot's font and trail and the notifier's sparkle
    // follow the tokens: the token reader skips them, the extras reader
    // takes them, and the last token's own trail stays its own.
    const char text[] =
        "token 2 12 1 0 0 0 0 Talent Token\n"
        "trail 932 450 200 400 TokenEnergyTalent TokenBurstTalent font_t 1 GirlEnergySurgePuzzle TokenEnergyTalent 633193 2 8 0.5\n"
        "level puzzle_token_talent puzzle_token_talent_over - -\n"
        "jackpot font_exo_bold_54px_poptext_money\n"
        "trail 600 450 150 300 DateMoneyRewardEnergySurge DateMoneyRewardEnergyBurst - 1 GirlEnergySurgeMoneyReward DateMoneyRewardEnergySurge FFD700 3 10 0.8\n"
        "contact money_1 money_2\n"
        "notifier PuzzleNotifierGlimer QuickGlimer\n";
    std::vector<PuzzleTokenDef> defs;
    std::string error;
    CHECK(parse_puzzle_tokens(text, sizeof text - 1, &defs, &error));
    CHECK_EQ(defs.size(), 1u);
    CHECK(defs[0].trail.group == "TokenEnergyTalent");
    CHECK(defs[0].trail.contact.empty());
    PuzzleExtras extras;
    CHECK(parse_puzzle_extras(text, sizeof text - 1, &extras));
    CHECK(extras.jackpot_font == "font_exo_bold_54px_poptext_money");
    CHECK(extras.jackpot_trail.group == "DateMoneyRewardEnergySurge");
    CHECK(extras.jackpot_trail.font.empty());
    CHECK_EQ(extras.jackpot_trail.contact.size(), 2u);
    CHECK_EQ(extras.jackpot_trail.expression, 3);
    CHECK(extras.notifier_emitter == "PuzzleNotifierGlimer");
    CHECK(extras.notifier_group == "QuickGlimer");
    CHECK(!parse_puzzle_extras("token 2 12 1 0 0 0 0 T\n", 23, &extras));
}

TEST(puzzle_cheats_hold_the_resources) {
    // Nectar's Puzzle Cheats: the moves never go down, the sentiment stays at
    // 999, the passion at its top level from the start.
    PuzzleSetup s = setup();
    s.cheat_unlimited_moves = s.cheat_max_sentiment = s.cheat_instant_passion = true;
    UnityRandom random(7);
    PuzzleGame g(s, &random);
    g.begin();
    CHECK_EQ(g.moves(), 20);
    CHECK_EQ(g.sentiment(), 999);
    CHECK(g.passion_level() > 0);
    CHECK_EQ(g.passion(), g.max_passion());
    std::vector<int> b = pattern();
    const int row0[8] = {T, T, R, T, R, T, R, T};
    for (int c = 0; c < 8; ++c) b[static_cast<std::size_t>(c)] = row0[c];
    g.set_board(b);
    drag(g, 0, 2, 260, -41);
    settle(g);
    CHECK_EQ(g.moves(), 20);
    CHECK_EQ(g.sentiment(), 999);
    CHECK_EQ(g.passion(), g.max_passion());
}

TEST(puzzle_bonus_drain_cheat_slows_and_stops_the_drain) {
    // Bonus Round Cheats: the bar drains by itself as the PC's (a point every
    // 0.05 s on Normal), half as fast, or not at all. One match, then the
    // frames until the bar is empty (-1: it never is).
    auto empty_after = [](float speed) {
        PuzzleSetup s = setup();
        s.bonus_round = true;
        s.goal = 5000;
        s.bonus_drain_speed = speed;
        UnityRandom random(7);
        PuzzleGame g(s, &random);
        g.begin();
        std::vector<int> b = pattern();
        const int row0[8] = {T, T, R, T, R, T, R, T};
        for (int c = 0; c < 8; ++c) b[static_cast<std::size_t>(c)] = row0[c];
        g.set_board(b);
        drag(g, 0, 2, 260, -41);
        settle(g);
        const int before = g.affection();
        for (int i = 1; i <= 3000; ++i) {
            g.update(1.0f / 60.0f);
            if (g.affection() == 0) return std::make_pair(before, i);
        }
        return std::make_pair(before, -1);
    };
    const auto normal = empty_after(1), half = empty_after(0.5f), none = empty_after(0);
    CHECK(normal.first > 0); // (the match filled some of it)
    CHECK(normal.second > 0);
    // Half Drain: twice as long, give or take a frame per point.
    CHECK(half.second >= 2 * normal.second - normal.first && half.second <= 2 * normal.second + normal.first);
    CHECK_EQ(none.second, -1);
}

TEST(puzzle_cheats_turned_on_mid_date) {
    // Turned on after the start (the HunieBee's Settings mid-date): the
    // meters fill at once and the moves hold from then; off, they go on.
    UnityRandom random(7);
    PuzzleGame g(setup(), &random);
    g.begin();
    CHECK(g.sentiment() < 999);
    CHECK(g.passion() < g.max_passion());
    g.set_cheats(true, true, true);
    CHECK_EQ(g.sentiment(), 999);
    CHECK_EQ(g.passion(), g.max_passion());
    std::vector<int> b = pattern();
    const int row0[8] = {T, T, R, T, R, T, R, T};
    for (int c = 0; c < 8; ++c) b[static_cast<std::size_t>(c)] = row0[c];
    g.set_board(b);
    drag(g, 0, 2, 260, -41);
    settle(g);
    CHECK_EQ(g.moves(), 20);
    // Off: a move costs one again.
    g.set_cheats(false, false, false);
    CHECK_EQ(g.sentiment(), 999); // (where it was)
    g.set_board(b);
    drag(g, 0, 2, 260, -41);
    settle(g);
    CHECK_EQ(g.moves(), 19);
}

TEST(puzzle_test_combo_board_clears_every_row) {
    // The test hook's board: single-type rows, all matched as they land.
    UnityRandom random(5);
    PuzzleGame g(setup(), &random);
    g.set_board(pattern());
    CHECK(g.test_drop_board({2, 3, 4, 5, 1, 8, 6}));
    int matched = 0;
    for (int i = 0; i < 600; ++i) {
        g.update(1.0f / 60.0f);
        for (const auto& e : g.take_events()) matched += e.kind == PuzzleGame::Event::Kind::Trail ? 1 : 0;
    }
    CHECK(matched >= 56);
    CHECK(board_full_and_ready(g));
    CHECK(g.affection() > 0);
}

// ---- Date gifts ------------------------------------------------------------------------

namespace {
constexpr int B = 7, P = 1;

PuzzleCondition token_is(int id, bool inverse = false) {
    PuzzleCondition c;
    c.type = 0;
    c.token_id = id;
    c.inverse = inverse;
    return c;
}

// The Stuffed Bear (ability 25): every broken heart becomes a passion token.
PuzzleAbility bear() {
    PuzzleAbility a;
    a.id = 25;
    a.name = "Stuffed Bear";
    a.min_count = 1;
    a.target.conditions.push_back(token_is(B));
    PuzzleBehavior group;
    group.type = 0;
    group.handle = "broken_heart_tokens";
    group.set.conditions.push_back(token_is(B));
    a.behaviors.push_back(group);
    PuzzleBehavior spawn;
    spawn.type = 7;
    spawn.group = "broken_heart_tokens";
    spawn.token_ids = {P};
    a.behaviors.push_back(spawn);
    PuzzleBehavior visual;
    visual.type = 2;
    visual.visual = 0;
    a.behaviors.push_back(visual);
    return a;
}

// The Hair Brush (ability 9): pick a token, its row goes (broken hearts kept).
PuzzleAbility brush() {
    PuzzleAbility a;
    a.id = 9;
    a.selectable = true;
    a.min_count = 1;
    a.target.conditions.push_back(token_is(B, true));
    a.target.expand = true;
    a.target.expansion = 0;
    a.target.expand_by = 10;
    a.target.conditioned = true;
    a.target.expansion_conditions.push_back(token_is(B, true));
    PuzzleBehavior consume;
    consume.type = 4;
    consume.group = "*";
    a.behaviors.push_back(consume);
    PuzzleBehavior destroy;
    destroy.type = 5;
    destroy.group = "*";
    a.behaviors.push_back(destroy);
    return a;
}

// A perfume (ability 31): talent tokens fall half again as often, for the date.
PuzzleAbility perfume() {
    PuzzleAbility a;
    a.id = 31;
    a.min_count = 0;
    PuzzleBehavior effect;
    effect.type = 9;
    effect.effect = 0;
    effect.token_id = T;
    effect.percent = 0.5f;
    effect.item = 151;
    a.behaviors.push_back(effect);
    return a;
}

PuzzleSetup gift_setup() {
    PuzzleSetup s = setup();
    s.abilities.defs = {bear(), brush(), perfume()};
    return s;
}

int count_kind(const std::vector<PuzzleGame::Event>& events, PuzzleGame::Event::Kind kind) {
    int n = 0;
    for (const auto& e : events) n += e.kind == kind ? 1 : 0;
    return n;
}
} // namespace

TEST(abilities_txt_reads_an_ability) {
    const char text[] =
        "# Each date gift's ability\n"
        "atrail 0 TokenHeartEnergyTrail\n"
        "trail 932 450 200 400 TokenEnergyHeart TokenBurstHeart font_h 1 GirlEnergySurgePuzzle TokenEnergyHeart FF66AA 2 8 0.5\n"
        "contact clip_a clip_b\n"
        "givetrail 0\n"
        "ability 25 0 0 -1 1 145PlushiesStuffedBearAbility\n"
        "target 0 0 0 1 0 1 0 7 0 - 0 0\n"
        "behavior 0 broken_heart_tokens - - 0 -1 0 - 0 -1 0 1 - - - 0 0 1 1 0 0 - 0 0 -1 -\n"
        "set 0 0 0 1 0 1 0 7 0 - 0 0\n"
        "behavior 7 - broken_heart_tokens - 0 1 0 - 0 -1 0 1 - - - 0 0 1 1 0 0 1 0 0 -1 -\n"
        "set 0 0 0 1 0 0 0\n"
        "behavior 2 - - - 0 -1 0 - 0 0 0 1 - - - 0 0 1 1 0 0 - 0 0 -1 -\n"
        "set 0 0 0 1 0 0 0\n"
        "ability 10 1 0 0 1 130CosmeticsMakeupKitAbility\n"
        "target 1 3 1 1 1 1 0 7 0 - 1 1 0 7 0 - 1\n"
        "behavior 1 +moves broken_heart_tokens - 0 -1 0 - 0 -1 4 1 - - a,b 2 0 0.5 1 0 0 - 0 0 -1 -\n"
        "set 0 0 0 1 0 0 0\n";
    PuzzleAbilities ab;
    std::string error;
    CHECK(parse_puzzle_abilities(text, sizeof text - 1, &ab, &error));
    CHECK_EQ(ab.trails.size(), 1u);
    CHECK(ab.trails[0].group == "TokenEnergyHeart");
    CHECK_EQ(ab.trails[0].contact.size(), 2u);
    CHECK_EQ(ab.give_trail, 0);
    CHECK_EQ(ab.defs.size(), 2u);
    const PuzzleAbility& bear_def = ab.defs[0];
    CHECK_EQ(bear_def.id, 25);
    CHECK(bear_def.name == "145PlushiesStuffedBearAbility");
    CHECK(!bear_def.selectable);
    CHECK_EQ(bear_def.target.conditions.size(), 1u);
    CHECK_EQ(bear_def.target.conditions[0].token_id, 7);
    CHECK_EQ(bear_def.behaviors.size(), 3u);
    CHECK(bear_def.behaviors[0].handle == "broken_heart_tokens");
    CHECK_EQ(bear_def.behaviors[0].set.conditions.size(), 1u);
    CHECK_EQ(bear_def.behaviors[1].type, 7);
    CHECK_EQ(bear_def.behaviors[1].token_ids.size(), 1u);
    CHECK_EQ(bear_def.behaviors[1].token_ids[0], 1);
    CHECK_EQ(bear_def.behaviors[2].trail, 0);
    const PuzzleAbility& kit = ab.defs[1];
    CHECK(kit.selectable);
    CHECK_EQ(kit.trail, 0);
    CHECK(kit.target.expand);
    CHECK_EQ(kit.target.expansion, 3);
    CHECK(kit.target.conditioned);
    CHECK_EQ(kit.target.expansion_conditions.size(), 1u);
    CHECK(kit.target.expansion_conditions[0].inverse);
    CHECK_EQ(kit.behaviors[0].value_type, 4);
    CHECK_EQ(kit.behaviors[0].combine.size(), 2u);
    CHECK(kit.behaviors[0].percent > 0.49f && kit.behaviors[0].percent < 0.51f);
    CHECK(!parse_puzzle_abilities("trail 1 2\n", 10, &ab, &error));
}

TEST(puzzle_date_gift_turns_broken_hearts_to_passion) {
    // The bear on a board with three lone broken hearts: lifted (Item, the
    // board stands still), dropped on her: the three become passion tokens,
    // pinged, the gift's trail ends on her, the game waits again.
    UnityRandom random(7);
    PuzzleGame g(gift_setup(), &random);
    std::vector<int> b = pattern();
    b[0 * 8 + 0] = B;
    b[2 * 8 + 3] = B;
    b[5 * 8 + 6] = B;
    g.set_board(b);
    CHECK(g.gift_slot_enabled(0));
    CHECK(!g.gift_slot_enabled(6)); // no sentiment yet
    CHECK(g.item_begin());
    CHECK(g.state() == PuzzleState::Item);
    g.pointer_down(3 * 82.0f + 41, -41); // (a touch on the board while carrying does nothing)
    CHECK(g.moving_token() < 0);
    g.pointer_up();
    g.take_events();
    CHECK(g.item_give(25, 6, 300, 20));
    CHECK(g.state() == PuzzleState::Waiting);
    const auto events = g.take_events();
    CHECK_EQ(count_kind(events, PuzzleGame::Event::Kind::Ping), 3);
    CHECK_EQ(count_kind(events, PuzzleGame::Event::Kind::TrailEnd), 1);
    CHECK_EQ(count_kind(events, PuzzleGame::Event::Kind::AbilityDone), 1);
    settle(g);
    auto id_at = [&](int r, int c) { return g.def(g.token(g.token_at(r, c)).def).id; };
    CHECK_EQ(id_at(0, 0), P);
    CHECK_EQ(id_at(2, 3), P);
    CHECK_EQ(id_at(5, 6), P);
    CHECK_EQ(g.moves(), 20);
    CHECK(board_full_and_ready(g));
}

TEST(puzzle_date_gift_refused_without_targets) {
    // No broken heart on the board: the bear is refused, the icon's flight
    // back ends the item state.
    UnityRandom random(7);
    PuzzleGame g(gift_setup(), &random);
    g.set_board(pattern());
    CHECK(g.item_begin());
    CHECK(!g.item_give(25, 6, 300, 20));
    CHECK(g.state() == PuzzleState::CancellingItem);
    g.item_landed();
    CHECK(g.state() == PuzzleState::Waiting);
    CHECK(g.item_begin());
    g.item_cancel(); // let go off the bubble
    CHECK(g.state() == PuzzleState::CancellingItem);
    g.item_landed();
    CHECK(g.state() == PuzzleState::Waiting);
}

TEST(puzzle_date_gift_pick_takes_a_row) {
    // The brush: dropped, the game waits for a pick (the others dim); the
    // finger on a token guides its row; let go there, the row is consumed
    // and refilled, no move spent.
    UnityRandom random(7);
    PuzzleGame g(gift_setup(), &random);
    std::vector<int> b = pattern();
    b[2 * 8 + 5] = B; // a broken heart in row 2: not taken
    g.set_board(b);
    CHECK(g.item_begin());
    CHECK(g.item_give(9, 4, 300, 20));
    CHECK(g.targeting());
    CHECK(g.target_guides().empty());
    for (int i = 0; i < 20; ++i) g.update(1.0f / 60.0f);
    CHECK(g.token(g.token_at(2, 5)).alpha < 0.5f); // the broken heart isn't a target: dimmed
    CHECK(g.token(g.token_at(2, 3)).alpha > 0.9f);
    g.pointer_down(3 * 82.0f + 41, -2 * 82.0f - 41);
    CHECK_EQ(g.target_guides().size(), 7u); // row 2 without the broken heart
    g.pointer_up();
    CHECK(!g.targeting());
    const auto events = g.take_events();
    CHECK_EQ(count_kind(events, PuzzleGame::Event::Kind::Trail), 7);
    CHECK_EQ(count_kind(events, PuzzleGame::Event::Kind::AbilityDone), 1);
    settle(g);
    CHECK_EQ(g.moves(), 20);
    CHECK(g.affection() > 0);
    CHECK(board_full_and_ready(g));
    CHECK_EQ(g.def(g.token(g.token_at(2, 5)).def).id, B); // (it stayed; nothing fell on its column)
}

TEST(puzzle_date_gift_drop_release_doesnt_pick) {
    // The drop on her bubble: the finger that carried the gift lets go over
    // the board (the bubble covers its top rows) in the frame the targeting
    // begins. That release isn't a pick; a new press on a lit token is.
    UnityRandom random(7);
    PuzzleGame g(gift_setup(), &random);
    g.set_board(pattern());
    g.pointer_down(-100, 10);                  // on the gift's slot, off the board
    CHECK(g.item_begin());
    g.pointer_move(3 * 82.0f + 41, -0 * 82.0f - 41); // carried over row 0
    CHECK(g.item_give(9, 4, 300, 20));
    CHECK(g.targeting());
    g.pointer_up();                             // the drop's own release
    CHECK(g.targeting());                       // still waiting for the pick
    CHECK(g.target_guides().empty());
    g.pointer_down(3 * 82.0f + 41, -2 * 82.0f - 41);
    CHECK(!g.target_guides().empty());
    g.pointer_up();
    CHECK(!g.targeting());
}

TEST(puzzle_date_gift_effect_lasts) {
    // A perfume: its lasting effect listed by its gift, the talent weight up
    // by half its own.
    UnityRandom random(7);
    PuzzleGame g(gift_setup(), &random);
    g.set_board(pattern());
    CHECK(g.item_begin());
    CHECK(g.item_give(31, 6, 300, 20));
    CHECK_EQ(g.active_effects().size(), 1u);
    CHECK_EQ(g.active_effects()[0], 151);
    const auto events = g.take_events();
    CHECK_EQ(count_kind(events, PuzzleGame::Event::Kind::EffectsChanged), 1);
    CHECK(g.state() == PuzzleState::Waiting);
}

namespace {
// The tutorial's scripted match (its scene waits for it): every slide of every
// token tried until the board takes one (any other slide is refused and
// slides back). True once a move was made.
bool make_tutorial_match(PuzzleGame& g) {
    for (int row = 0; row < 7; ++row) {
        for (int col = 0; col < 8; ++col) {
            for (int to = 0; to < 8; ++to) {
                if (to == col) continue;
                const int moves = g.moves();
                drag(g, row, col, to * 82.0f + 41, -row * 82.0f - 41);
                settle(g);
                if (g.moves() != moves) return true;
                for (const auto& e : g.take_events()) {
                    if (e.kind == PuzzleGame::Event::Kind::Ready) return true;
                }
            }
            for (int to = 0; to < 7; ++to) {
                if (to == row) continue;
                const int moves = g.moves();
                drag(g, row, col, col * 82.0f + 41, -to * 82.0f - 41);
                settle(g);
                if (g.moves() != moves) return true;
                for (const auto& e : g.take_events()) {
                    if (e.kind == PuzzleGame::Event::Kind::Ready) return true;
                }
            }
        }
    }
    return false;
}
} // namespace

TEST(puzzle_tutorial_runs_through_the_bear) {
    // The opening's date on the tests' own board: locked until the scene
    // unlocks one match (here a Talent match of three on the top row), the
    // match made, locked again; then the Bear given with no target: its
    // passion tokens match, the board settles, Ready for the scene to go on.
    PuzzleSetup s = gift_setup();
    s.tutorial = true;
    s.goal = 100;
    s.cheat_max_sentiment = true; // (the Bear's sentiment, which the PC's board earns from its refills)
    UnityRandom random(3);
    PuzzleGame g(s, &random);
    g.begin();
    settle(g);
    CHECK(board_full_and_ready(g));
    CHECK(g.tutorial_locked());
    std::vector<int> b = pattern();
    const int row0[8] = {T, T, R, T, R, T, R, T};
    for (int c = 0; c < 8; ++c) b[static_cast<std::size_t>(c)] = row0[c];
    b[2 * 8 + 3] = B;
    b[5 * 8 + 6] = B;
    g.set_board(b);
    g.take_events();
    g.tutorial_unlock(T, 0, 0, 3);
    CHECK(!g.tutorial_locked());
    CHECK(make_tutorial_match(g));
    g.tutorial_lock();
    CHECK(g.moves() >= 18 && g.moves() <= 20); // the move paid, less any the bell bug or a cascade's joy spared
    g.tutorial_unlock(-1, -1, -1, -1);
    CHECK(g.gift_slot_enabled(6));
    CHECK(g.item_begin());
    CHECK(g.item_give(25, 6, 300, 20));
    settle(g);
    bool ready = false;
    for (const auto& e : g.take_events()) ready = ready || e.kind == PuzzleGame::Event::Kind::Ready;
    CHECK(ready);
    CHECK(board_full_and_ready(g));
}

TEST(puzzle_bonus_sound_sets_follow_the_meter) {
    // As a counted trail lands: the quarter of the goal, one up or down,
    // clamped to the four sets.
    CHECK_EQ(bonus_sound_set(0, 500, 0), 0);
    CHECK_EQ(bonus_sound_set(124, 500, 0), 0);
    CHECK_EQ(bonus_sound_set(125, 500, 0), 1);
    CHECK_EQ(bonus_sound_set(374, 500, 1), 3);
    CHECK_EQ(bonus_sound_set(375, 500, 1), 3);
    CHECK_EQ(bonus_sound_set(500, 500, -1), 2);
    CHECK_EQ(bonus_sound_set(0, 500, -1), 0);
}
