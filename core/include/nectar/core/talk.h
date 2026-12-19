#pragma once
// Talk With Her's data: content/talk.txt, one girl's talk scenes and
// reaction lines, as the PC's dialog player plays them (scenes, their steps,
// their lines).

#include <cstddef>
#include <string>
#include <vector>

namespace nectar::core {

// An expression on a line: her expression kind and what it changes.
struct TalkExpression {
    int type = 0;
    bool eyes = true, mouth = true, close_eyes = false;
    int at = 0; // the character it starts at (the line's expressions)
};

// A line: her expressions while she reads it, its text and voice length.
struct TalkLine {
    TalkExpression start;
    std::vector<TalkExpression> expressions; // in order, by character
    bool has_finish = false;
    TalkExpression finish;
    std::string text, text2; // text2: the female player's (empty: none)
    float voice = 0, voice2 = 0; // the voice clip's seconds (0: none)
    std::string clip, clip2;     // its name in sounds/voices/<girl>.snd (voice2: the female player's)
};

struct TalkStep;
// A scene's response option.
struct TalkOption {
    std::string text, text2;
    std::vector<TalkStep> steps;
};
// A scene's branch on a condition.
struct TalkCase {
    int type = 0; // 0 else, 1 girls with that met status >= goal, 2 detail known
    bool invert = false;
    int goal = 0, met_status = 0, detail = 0;
    std::vector<TalkStep> steps;
};
// A scene step: Talk With Her's types, and the scripted scenes'
// (scenes.txt): Insert (its steps in place), Wait (value: seconds),
// NextLocation (value: location id, girl), MetStatus (girl, value),
// StepBack (value), AddItem (item, equip, wrapped) / RemoveItem (item),
// WaitPhoneClose, WaitTokens (token, row, col, count), WaitDateGift,
// UnlockPhone, Pauseable, Particles (value: emitter id, group, x, y, clip),
// Message (value: its id). Unsupported: kept visible (value: the type).
// Two-girl scenes: ShowAlt (girl; value: hide the other's bubble; styles),
// HideAlt, ShowGirl (value; styles), HideGirl.
struct TalkStep {
    enum class Kind {
        Say, Options, Branch, Trigger, Detail, Unsupported,
        Insert, Wait, NextLocation, MetStatus, StepBack, AddItem, RemoveItem, WaitPhoneClose,
        WaitTokens, WaitDateGift, UnlockPhone, Pauseable, Particles, Message,
        ShowAlt, HideAlt, ShowGirl, HideGirl
    };
    Kind kind = Kind::Unsupported;
    bool alt_girl = false;          // Say
    TalkLine line;                  // Say
    bool keep_order = false;        // Options: not shuffled
    bool has_best = false;          // Options (the first) / Branch (the first)
    std::vector<TalkOption> options;
    std::vector<TalkCase> cases;
    int trigger = -1, set = 0;      // Trigger: a reaction and its line set as stored (1-based, clamped)
    int value = 0;                  // Detail: the detail kind; Unsupported: the step type; and above
    int girl = -1, item = -1;       // NextLocation / MetStatus; AddItem / RemoveItem
    bool equip = false, wrapped = false; // AddItem
    int token = -1, row = -1, col = -1, count = 0; // WaitTokens
    float x = 0, y = 0;             // Particles: where (the PC's stage units)
    std::string group, clip;        // Particles: its sprite group, its sound
    std::string styles;             // ShowAlt / ShowGirl: her style pieces to put on, comma-separated ("" none)
    std::vector<TalkStep> steps;    // Insert
};
// A condition for a scene.
struct TalkCondition {
    int type = 0; // 0 none, 1 with girl, 2 at location, 3 detail known, 4 relationship level, 5 met status
    bool inverse = false;
    int girl = -1, location = -1, detail = 0, level = 0, met_status = 0;
};
struct TalkScene {
    enum class Kind { Query, Quiz, Question };
    Kind kind = Kind::Query;
    int index = 0; // its place in its list (the save's recent quizzes / questions)
    std::vector<TalkCondition> conditions;
    std::vector<TalkStep> steps;
};
// A reaction: per line set, this girl's lines.
struct TalkReaction {
    int id = -1;
    bool skippable = false; // the PC's skippable flag (read as a scene line)
    std::vector<std::vector<TalkLine>> sets;
};

struct TalkData {
    std::vector<TalkScene> scenes;
    std::vector<TalkReaction> reactions;
    int hungry = -1; // the girl panel's hungry reaction's id
    // The girl panel's greeting and goodbye reactions (travel): a line set
    // per daytime.
    int greeting = -1, valediction = -1;
    // The date's: inventory full, asked on a date (one set), date greeting
    // (a set per date location in her list, the 13th the bonus round's) and
    // date goodbye (sets: won, lost, on to the bonus round; the tutorial's is
    // the won set's 5th line).
    int inventory_full = -1, ask_on_date = -1, date_greeting = -1, date_valediction = -1;
    int given_date_gift = -1; // a date gift given (sets: taken, refused)
    int match_token = -1;     // a token matched (sets: a good match, a broken-heart match)
    int sexual_sounds = -1;   // the bonus round's sounds (sets 0..3 by the bonus round's meter, 4 at its end; voice only)
    // Giving items (as the PC gives one): food (full, loved, liked, other),
    // a drink (drunk, hungry, not here, taken), a gift (loved, liked 1,
    // liked 2, the unique gift, refused).
    int given_food = -1, given_drink = -1, given_gift = -1;
    int kyu_special = -1;     // Kyu's special lines: the panties turned in (sets 0..11 a girl, 12 Alpha Mode), 13 her plushie
    unsigned spacer = ' '; // the PC's spacer character: a line's *...* parts show as it
    const TalkReaction* reaction(int id) const;
};

// Reads talk.txt for one girl (her scenes, her version of each reaction
// line). False with `error` set on a malformed file.
bool parse_talk(const char* text, std::size_t size, int girl_id, TalkData* out, std::string* error);

// scenes.txt: the scripted scenes outside Talk With Her, by name
// ("opening 0".."opening 3", "ending").
struct ScriptedScene {
    std::string name;
    std::vector<TalkStep> steps;
};
bool parse_scenes(const char* text, std::size_t size, std::vector<ScriptedScene>* out, std::string* error);

} // namespace nectar::core
