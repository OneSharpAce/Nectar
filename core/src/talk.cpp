#include "nectar/core/talk.h"

#include <cstdlib>
#include <cstring>

namespace nectar::core {
namespace {

// talk.txt's lines, one at a time: a keyword and the rest.
class Lines {
public:
    Lines(const char* text, std::size_t size) : p_(text), end_(text + size) {}
    // The next line that isn't blank or a comment; false at the end.
    bool next() {
        while (p_ < end_) {
            const char* nl = static_cast<const char*>(std::memchr(p_, '\n', static_cast<std::size_t>(end_ - p_)));
            const char* e = nl ? nl : end_;
            const char* s = p_;
            p_ = nl ? nl + 1 : end_;
            ++line_;
            while (e > s && e[-1] == '\r') --e;
            if (e == s || *s == '#') continue;
            const char* sp = static_cast<const char*>(std::memchr(s, ' ', static_cast<std::size_t>(e - s)));
            key_.assign(s, sp ? sp : e);
            rest_.assign(sp ? sp + 1 : e, e);
            return true;
        }
        return false;
    }
    const std::string& key() const { return key_; }
    const std::string& rest() const { return rest_; }
    // The rest's k-th space-separated field as a number.
    int number(int k) const { return static_cast<int>(std::strtol(field(k), nullptr, 10)); }
    float real(int k) const { return std::strtof(field(k), nullptr); }
    std::string word(int k) const {
        const char* s = field(k);
        const char* e = s;
        while (*e && *e != ' ') ++e;
        return std::string(s, e);
    }
    int line() const { return line_; }

private:
    const char* field(int k) const {
        const char* s = rest_.c_str();
        for (int i = 0; i < k; ++i) {
            while (*s && *s != ' ') ++s;
            while (*s == ' ') ++s;
        }
        return s;
    }
    const char* p_;
    const char* end_;
    std::string key_, rest_;
    int line_ = 0;
};

// The two characters \n back to a line break.
std::string unescape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == 'n') {
            out += '\n';
            ++i;
        } else {
            out += s[i];
        }
    }
    return out;
}

TalkExpression expression_of(const Lines& l, bool with_at) {
    TalkExpression e;
    e.type = l.number(0);
    e.eyes = l.number(1) != 0;
    e.mouth = l.number(2) != 0;
    e.close_eyes = l.number(3) != 0;
    if (with_at) e.at = l.number(4);
    return e;
}

class Parser {
public:
    Parser(Lines& l, std::string* error) : l_(l), error_(error) {}

    bool fail(const char* what) {
        *error_ = std::string(what) + " (talk.txt line " + std::to_string(l_.line()) + ")";
        return false;
    }

    // A line record, after its opening keyword, through "endline".
    bool line(TalkLine* out) {
        while (l_.next()) {
            const std::string& k = l_.key();
            if (k == "endline") return true;
            if (k == "start") {
                out->start = expression_of(l_, false);
            } else if (k == "expr") {
                out->expressions.push_back(expression_of(l_, true));
            } else if (k == "finish") {
                out->has_finish = true;
                out->finish = expression_of(l_, false);
            } else if (k == "voice") {
                out->voice = l_.real(0);
                out->clip = l_.word(1);
            } else if (k == "voice2") {
                out->voice2 = l_.real(0);
                out->clip2 = l_.word(1);
            } else if (k == "text") {
                out->text = unescape(l_.rest());
            } else if (k == "text2") {
                out->text2 = unescape(l_.rest());
            } else {
                return fail("unknown key in a line");
            }
        }
        return fail("a line without endline");
    }

    // The step whose keyword is the current line, nested parts and all.
    bool step(TalkStep* st) {
        const std::string k = l_.key();
        if (k == "say") {
            st->kind = TalkStep::Kind::Say;
            st->alt_girl = l_.number(0) != 0;
            return line(&st->line);
        }
        if (k == "options") {
            st->kind = TalkStep::Kind::Options;
            st->keep_order = l_.number(0) != 0;
            st->has_best = l_.number(1) != 0;
            for (;;) {
                if (!l_.next()) return fail("options without endoptions");
                if (l_.key() == "endoptions") return true;
                if (l_.key() != "option") return fail("expected option");
                TalkOption o;
                o.text = unescape(l_.rest());
                for (;;) {
                    if (!l_.next()) return fail("an option without end");
                    if (l_.key() == "end") break;
                    if (l_.key() == "option2") {
                        o.text2 = unescape(l_.rest());
                        continue;
                    }
                    TalkStep sub;
                    if (!step(&sub)) return false;
                    o.steps.push_back(std::move(sub));
                }
                st->options.push_back(std::move(o));
            }
        }
        if (k == "branch") {
            st->kind = TalkStep::Kind::Branch;
            st->has_best = l_.number(0) != 0;
            for (;;) {
                if (!l_.next()) return fail("branch without endbranch");
                if (l_.key() == "endbranch") return true;
                if (l_.key() != "case") return fail("expected case");
                TalkCase c;
                c.type = l_.number(0);
                c.invert = l_.number(1) != 0;
                c.goal = l_.number(2);
                c.met_status = l_.number(3);
                c.detail = l_.number(4);
                if (!steps(&c.steps, "end")) return false;
                st->cases.push_back(std::move(c));
            }
        }
        if (k == "trigger") {
            st->kind = TalkStep::Kind::Trigger;
            st->trigger = l_.number(0);
            st->set = l_.number(1);
            return true;
        }
        if (k == "detail") {
            st->kind = TalkStep::Kind::Detail;
            st->value = l_.number(0);
            return true;
        }
        if (k == "unsupported") {
            st->kind = TalkStep::Kind::Unsupported;
            st->value = l_.number(0);
            return true;
        }
        // The scripted scenes'.
        using K = TalkStep::Kind;
        if (k == "insert") {
            st->kind = K::Insert;
            return steps(&st->steps, "endinsert");
        }
        if (k == "wait") return st->kind = K::Wait, st->value = l_.number(0), true;
        if (k == "showalt") {
            st->kind = K::ShowAlt;
            st->girl = l_.number(0);
            st->value = l_.number(1);
            st->styles = l_.word(2) == "-" ? std::string() : l_.word(2);
            return true;
        }
        if (k == "hidealt") return st->kind = K::HideAlt, true;
        if (k == "showgirl") {
            st->kind = K::ShowGirl;
            st->value = l_.number(0);
            st->styles = l_.word(1) == "-" ? std::string() : l_.word(1);
            return true;
        }
        if (k == "hidegirl") return st->kind = K::HideGirl, true;
        if (k == "nextlocation") return st->kind = K::NextLocation, st->value = l_.number(0), st->girl = l_.number(1), true;
        if (k == "metstatus") return st->kind = K::MetStatus, st->girl = l_.number(0), st->value = l_.number(1), true;
        if (k == "stepback") return st->kind = K::StepBack, st->value = l_.number(0), true;
        if (k == "additem") {
            st->kind = K::AddItem;
            st->item = l_.number(0);
            st->equip = l_.number(1) != 0;
            st->wrapped = l_.number(2) != 0;
            return true;
        }
        if (k == "removeitem") return st->kind = K::RemoveItem, st->item = l_.number(0), true;
        if (k == "waitphoneclose") return st->kind = K::WaitPhoneClose, true;
        if (k == "waittokens") {
            st->kind = K::WaitTokens;
            st->token = l_.number(0);
            const std::string key = l_.word(1); // "row,col" or "-"
            const std::size_t comma = key.find(',');
            if (comma != std::string::npos) {
                st->row = std::atoi(key.c_str());
                st->col = std::atoi(key.c_str() + comma + 1);
            }
            st->count = l_.number(2);
            return true;
        }
        if (k == "waitdategift") return st->kind = K::WaitDateGift, true;
        if (k == "unlockphone") return st->kind = K::UnlockPhone, true;
        if (k == "pauseable") return st->kind = K::Pauseable, true;
        if (k == "particles") {
            st->kind = K::Particles;
            st->value = l_.number(0);
            st->group = l_.word(1);
            st->x = l_.real(2);
            st->y = l_.real(3);
            st->clip = l_.word(4);
            return true;
        }
        if (k == "message") return st->kind = K::Message, st->value = l_.number(0), true;
        return fail("unknown step");
    }

    // Steps through `until` (consumed).
    bool steps(std::vector<TalkStep>* out, const char* until) {
        while (l_.next()) {
            if (l_.key() == until) return true;
            TalkStep st;
            if (!step(&st)) return false;
            out->push_back(std::move(st));
        }
        return fail("steps without their end");
    }

private:
    Lines& l_;
    std::string* error_;
};

} // namespace

bool parse_scenes(const char* text, std::size_t size, std::vector<ScriptedScene>* out, std::string* error) {
    out->clear();
    Lines l(text, size);
    Parser p(l, error);
    while (l.next()) {
        if (l.key() != "scene") return p.fail("expected scene");
        ScriptedScene sc;
        sc.name = l.rest();
        if (!p.steps(&sc.steps, "endscene")) return false;
        out->push_back(std::move(sc));
    }
    return true;
}

const TalkReaction* TalkData::reaction(int id) const {
    for (const TalkReaction& r : reactions) {
        if (r.id == id) return &r;
    }
    return nullptr;
}

bool parse_talk(const char* text, std::size_t size, int girl_id, TalkData* out, std::string* error) {
    *out = TalkData{};
    Lines l(text, size);
    Parser p(l, error);
    int girl = -1;
    TalkReaction* reaction = nullptr;
    int set = -1;
    while (l.next()) {
        const std::string k = l.key();
        if (k == "girl") {
            girl = l.number(0);
        } else if (k == "scene") {
            // Every girl's scenes are read (the file's structure), hers kept.
            TalkScene sc;
            const std::string& r = l.rest();
            sc.kind = r.rfind("quiz", 0) == 0       ? TalkScene::Kind::Quiz
                      : r.rfind("question", 0) == 0 ? TalkScene::Kind::Question
                                                    : TalkScene::Kind::Query;
            sc.index = l.number(1);
            for (;;) {
                if (!l.next()) return p.fail("a scene without endscene");
                if (l.key() == "endscene") break;
                if (l.key() == "cond") {
                    TalkCondition c;
                    c.type = l.number(0);
                    c.inverse = l.number(1) != 0;
                    c.girl = l.number(2);
                    c.location = l.number(3);
                    c.detail = l.number(4);
                    c.level = l.number(5);
                    c.met_status = l.number(6);
                    sc.conditions.push_back(c);
                    continue;
                }
                TalkStep st;
                if (!p.step(&st)) return false;
                sc.steps.push_back(std::move(st));
            }
            if (girl == girl_id) out->scenes.push_back(std::move(sc));
        } else if (k == "hungry") {
            out->hungry = l.number(0);
        } else if (k == "greeting") {
            out->greeting = l.number(0);
        } else if (k == "valediction") {
            out->valediction = l.number(0);
        } else if (k == "inventoryfull") {
            out->inventory_full = l.number(0);
        } else if (k == "askondate") {
            out->ask_on_date = l.number(0);
        } else if (k == "dategreeting") {
            out->date_greeting = l.number(0);
        } else if (k == "datevalediction") {
            out->date_valediction = l.number(0);
        } else if (k == "givendategift") {
            out->given_date_gift = l.number(0);
        } else if (k == "matchtoken") {
            out->match_token = l.number(0);
        } else if (k == "sexualsounds") {
            out->sexual_sounds = l.number(0);
        } else if (k == "givenfood") {
            out->given_food = l.number(0);
        } else if (k == "givendrink") {
            out->given_drink = l.number(0);
        } else if (k == "givengift") {
            out->given_gift = l.number(0);
        } else if (k == "kyuspecial") {
            out->kyu_special = l.number(0);
        } else if (k == "spacer") {
            out->spacer = static_cast<unsigned>(l.number(0));
        } else if (k == "reactions") {
            out->reactions.push_back(TalkReaction{});
            reaction = &out->reactions.back();
            reaction->id = l.number(0);
            reaction->skippable = l.number(1) != 0;
            set = -1;
        } else if (k == "set") {
            if (!reaction) return p.fail("set outside reactions");
            set = l.number(0);
            if (set < 0) return p.fail("a negative set");
            if (static_cast<int>(reaction->sets.size()) <= set) reaction->sets.resize(static_cast<std::size_t>(set) + 1);
        } else if (k == "rline") {
            if (!reaction || set < 0) return p.fail("rline outside a set");
            const bool hers = l.number(1) == girl_id;
            TalkLine line;
            if (!p.line(&line)) return false;
            if (hers) reaction->sets[static_cast<std::size_t>(set)].push_back(std::move(line));
        } else {
            return p.fail("unknown top-level key");
        }
    }
    return true;
}

} // namespace nectar::core
