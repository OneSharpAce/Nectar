#include "nectar/core/girl.h"

#include "nectar/platform/platform.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace nectar::core {
namespace {

constexpr float kBlinkDuration = 0.1f;   // the PC's blink length
constexpr float kBlinkDelayMin = 0.5f;   // the PC's shortest wait between blinks
constexpr float kBlinkDelayMax = 4.0f;   // the PC's longest wait between blinks
constexpr float kMouthDelay = 0.064f;    // the PC's mouth shape time while reading
constexpr float kBraFadeSeconds = 0.5f;  // the PC's bra fade
constexpr int kDefaultFootwear = 18;     // the PC's default footwear piece
constexpr int kExcited = 3;              // the excited expression: no blinking
constexpr const char* kLayerNodes[kLayerCount] = {"GirlBackhairArt", "GirlBodyArt",      "GirlBraArt",      "GirlPantiesArt",
                                                  "GirlFootwearArt", "GirlOutfitArt",    "GirlHeadArt",     "GirlFaceArt",
                                                  "GirlMouthArt",    "GirlEyesArt",      "GirlFronthairArt", "GirlEyebrowsArt",
                                                  "GirlExtraOneArt", "GirlExtraTwoArt"};

// A line's space-separated fields, read in place (no streams: girls.txt is
// parsed each time a girl loads, on the console's CPU).
class Fields {
public:
    Fields(const char* begin, const char* end) : p_(begin), end_(end) {}
    bool is(const char* word) {
        skip();
        const std::size_t n = std::strlen(word);
        if (static_cast<std::size_t>(end_ - p_) < n || std::memcmp(p_, word, n) != 0) return false;
        if (p_ + n < end_ && !space(p_[n])) return false;
        p_ += n;
        return true;
    }
    std::string word() {
        skip();
        const char* s = p_;
        while (p_ < end_ && !space(*p_)) ++p_;
        return std::string(s, p_);
    }
    int integer() { return static_cast<int>(real()); }
    float real() {
        skip();
        bool neg = false;
        if (p_ < end_ && (*p_ == '-' || *p_ == '+')) neg = *p_++ == '-';
        double v = 0;
        while (p_ < end_ && *p_ >= '0' && *p_ <= '9') v = v * 10 + (*p_++ - '0');
        if (p_ < end_ && *p_ == '.') {
            ++p_;
            double scale = 0.1;
            while (p_ < end_ && *p_ >= '0' && *p_ <= '9') {
                v += (*p_++ - '0') * scale;
                scale *= 0.1;
            }
        }
        if (p_ < end_ && (*p_ == 'e' || *p_ == 'E')) {
            ++p_;
            const bool eneg = p_ < end_ && *p_ == '-';
            if (p_ < end_ && (*p_ == '-' || *p_ == '+')) ++p_;
            int e = 0;
            while (p_ < end_ && *p_ >= '0' && *p_ <= '9') e = e * 10 + (*p_++ - '0');
            for (int k = 0; k < e; ++k) v = eneg ? v / 10 : v * 10;
        }
        while (p_ < end_ && !space(*p_)) ++p_; // anything else in the field
        return static_cast<float>(neg ? -v : v);
    }
    // The rest of the line, trimmed (a name with spaces).
    std::string rest() {
        skip();
        const char* e = end_;
        while (e > p_ && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t')) --e;
        const std::string r(p_, e);
        p_ = end_;
        return r;
    }

private:
    static bool space(char c) { return c == ' ' || c == '\t' || c == '\r'; }
    void skip() {
        while (p_ < end_ && space(*p_)) ++p_;
    }
    const char* p_;
    const char* end_;
};

// Calls `line` with each line's fields (blank lines and # comments skipped).
template <typename F>
void for_each_line(const char* text, std::size_t size, F line) {
    const char* p = text;
    const char* end = text + size;
    while (p < end) {
        const char* nl = static_cast<const char*>(std::memchr(p, '\n', static_cast<std::size_t>(end - p)));
        const char* e = nl ? nl : end;
        if (e > p && *p != '#' && !(e - p == 1 && *p == '\r')) {
            Fields f(p, e);
            line(f);
        }
        p = nl ? nl + 1 : end;
    }
}

GirlArt read_art(Fields& f) {
    GirlArt a;
    a.sprite = f.word();
    a.x = f.integer();
    a.y = f.integer();
    if (a.sprite == "-") a.sprite.clear();
    return a;
}

} // namespace

bool parse_girls(const char* text, std::size_t size, std::vector<GirlDef>* out) {
    out->clear();
    for_each_line(text, size, [&](Fields& f) {
        if (f.is("girl")) {
            GirlDef g;
            g.id = f.integer();
            g.collection = f.word();
            g.name = f.rest();
            out->push_back(std::move(g));
            return;
        }
        if (out->empty()) return;
        GirlDef& g = out->back();
        if (f.is("art")) {
            const std::string role = f.word();
            const GirlArt a = read_art(f);
            if (role == "headPiece") g.head = a;
            else if (role == "bodyPiece") g.body = a;
            else if (role == "braPiece") g.bra = a;
            else if (role == "pantiesPiece") g.panties = a;
            else if (role == "blinkHalfPiece") g.blink_half = a;
            else if (role == "blinkFullPiece") g.blink_full = a;
        } else if (f.is("defaults")) {
            g.default_expression = f.integer();
            g.default_hairstyle = f.integer();
            g.default_outfit = f.integer();
            g.default_footwear = f.integer();
            g.bonus_expression = f.integer();
            g.bonus_hairstyle = f.integer();
        } else if (f.is("likes")) {
            g.loves_gift = f.integer();
            g.likes_gift1 = f.integer();
            g.likes_gift2 = f.integer();
            g.unique_gift = f.integer();
            g.loves_food = f.integer();
            g.likes_food = f.integer();
        } else if (f.is("date")) {
            GirlDef::DateOutfit d;
            d.location = f.integer();
            d.daytime = f.integer();
            d.outfit = f.integer();
            g.dates.push_back(d);
        } else if (f.is("profile")) {
            g.alcohol_tolerance = f.integer();
            g.most_trait = f.word();
            g.least_trait = f.word();
            g.drink = f.rest();
            for (std::string* s : {&g.most_trait, &g.least_trait, &g.drink}) {
                if (*s == "-") s->clear();
            }
        } else if (f.is("detail")) {
            const int k = f.integer();
            if (k >= 0 && k < 12) g.details[k] = f.rest();
        } else if (f.is("collection")) {
            for (std::string w = f.word(); !w.empty(); w = f.word()) g.collection_items.push_back(std::atoi(w.c_str()));
        } else if (f.is("uniquegifts")) {
            for (std::string w = f.word(); !w.empty(); w = f.word()) g.unique_gift_list.push_back(std::atoi(w.c_str()));
        } else if (f.is("intro")) {
            g.intro_location = f.integer();
            g.intro_daytime = f.integer();
            g.leaves_town = f.integer() != 0;
            g.secret = f.integer() != 0;
        } else if (f.is("panties")) {
            g.panties_item = f.integer();
        } else if (f.is("drink")) {
            g.fav_drink_item = f.integer();
            g.drinks_anytime = f.integer() != 0;
        } else if (f.is("schedule")) {
            const int w = f.integer(), t = f.integer(), loc = f.integer();
            if (w >= 0 && w < 7 && t >= 0 && t < 4) g.schedule[w][t] = loc;
        } else if (f.is("hairstyle")) {
            g.hairstyles.push_back(f.integer());
            g.hairstyle_names.push_back(f.rest());
        } else if (f.is("outfit")) {
            g.outfits.push_back(f.integer());
            g.outfit_names.push_back(f.rest());
        } else if (f.is("piece")) {
            GirlPieceDef p;
            const int index = f.integer();
            p.type = f.integer();
            p.layer = f.integer();
            p.expression = f.integer();
            p.show_chance = f.real();
            p.hide_on_dates = f.integer() != 0;
            p.underwear = f.integer() != 0;
            p.limit_to_outfits = f.word();
            const int count = f.integer();
            if (p.limit_to_outfits == "-") p.limit_to_outfits.clear();
            for (int k = 0; k < count; ++k) p.arts.push_back(read_art(f));
            p.name = f.rest();
            if (index == static_cast<int>(g.pieces.size())) g.pieces.push_back(std::move(p));
        }
    });
    // In id order, as the PC's list of girls (its loops over every girl:
    // photo texts, the Store's unique gifts before their shuffle, secret
    // girls).
    std::stable_sort(out->begin(), out->end(), [](const GirlDef& a, const GirlDef& b) { return a.id < b.id; });
    return !out->empty();
}

bool parse_locations(const char* text, std::size_t size, std::vector<LocationDef>* out) {
    out->clear();
    for_each_line(text, size, [&](Fields& f) {
        if (f.is("location")) {
            LocationDef l;
            l.id = f.integer();
            l.type = f.integer();
            l.collection = f.word();
            l.outfit_override = f.integer();
            l.bonus_round = f.integer() != 0;
            l.background_y_offset = f.real();
            if (l.collection == "-") l.collection.clear();
            l.name = f.rest();
            out->push_back(std::move(l));
        } else if (f.is("flags") && !out->empty()) {
            out->back().drinking = f.integer() != 0;
            out->back().post_bonus_round = f.integer() != 0;
            out->back().outdoor = f.integer() != 0; // (older content: 0)
        } else if (f.is("background") && !out->empty()) {
            const int daytime = f.integer();
            const std::string sprite = f.word();
            if (sprite == "-") return;
            LocationDef& l = out->back();
            if (l.first_background.empty()) l.first_background = sprite;
            if (daytime >= 0 && daytime < 4 && l.backgrounds[daytime].empty()) l.backgrounds[daytime] = sprite;
        } else if (f.is("grid") && !out->empty()) {
            const int daytime = f.integer();
            const std::string bg = f.word();
            const std::string border = f.word();
            LocationDef& l = out->back();
            if (l.first_grid_background.empty()) {
                l.first_grid_background = bg;
                l.first_grid_border = border == "-" ? std::string() : border;
            }
            if (daytime >= 0 && daytime < 4 && l.grid_background[daytime].empty()) {
                l.grid_background[daytime] = bg;
                l.grid_border[daytime] = border == "-" ? std::string() : border;
            }
        }
    });
    return !out->empty();
}

// ---- The girl ---------------------------------------------------------------------

bool Girl::bind(Scene* scene, const GirlDef* def, char* error, std::size_t error_size, const char* prefix) {
    scene_ = scene;
    def_ = def;
    for (int l = 0; l < kLayerCount; ++l) {
        const std::string name = std::string(prefix) + kLayerNodes[l];
        nodes_[l] = scene->find(name.c_str());
        if (nodes_[l] < 0) {
            std::snprintf(error, error_size, "location: no %s (convert again)", name.c_str());
            return false;
        }
        scene->set_hidden(nodes_[l], true);
        const int container = scene->parent(nodes_[l]);
        container_z_[l] = container >= 0 ? scene->anim(container)->z : 0;
    }
    game_bra_ = scene->find((std::string(prefix) + "GirlBraGameArt").c_str());
    game_panties_ = scene->find((std::string(prefix) + "GirlPantiesGameArt").c_str());
    if (game_bra_ >= 0) scene->set_hidden(game_bra_, true);
    if (game_panties_ >= 0) scene->set_hidden(game_panties_, true);
    return true;
}

const char* Girl::layer_node(int layer) { return layer >= 0 && layer < kLayerCount ? kLayerNodes[layer] : ""; }

void Girl::put(int layer, const GirlArt* art) {
    const int node = nodes_[layer];
    art_sprites_[layer] = art ? art->sprite : std::string();
    if (!art || art->sprite.empty()) {
        scene_->set_hidden(node, true);
        return;
    }
    if (!scene_->set_sprite(node, art->sprite.c_str())) {
        platform::log("girl: no sprite %s in her sheet", art->sprite.c_str());
        art_sprites_[layer].clear();
        scene_->set_hidden(node, true);
        return;
    }
    // The PC puts a piece's art at (x, -y) in its container; our y runs
    // down, so (x, y). Flipped (the alt girl): the sprite flipped and at
    // 1200 - x, her art mirrored to the stage's left half.
    NodeAnim* a = scene_->anim(node);
    a->x = static_cast<float>(flip_ ? 1200 - art->x : art->x);
    a->y = static_cast<float>(art->y);
    a->sx = flip_ ? -1.0f : 1.0f;
    a->z = 0;
    a->alpha = 1; // new art is opaque (the PC makes a new sprite; the bra reveal faded the old)
    scene_->set_hidden(node, false);
}

void Girl::put_extra(int slot_layer, const GirlPieceDef& piece) {
    if (piece.arts.empty()) return;
    put(slot_layer, &piece.arts[0]);
    if (piece.layer < 0 || piece.layer >= kLayerCount) return;
    // Larger z draws first (farther): just behind the layer's own art.
    scene_->anim(nodes_[slot_layer])->z = container_z_[piece.layer] - container_z_[slot_layer] + 0.01f;
}

void Girl::show(const GirlLookChoice& look, UnityRandom* random) {
    const GirlDef& d = *def_;
    for (int l = 0; l < kLayerCount; ++l) put(l, nullptr);
    if (game_bra_ >= 0) scene_->set_hidden(game_bra_, true);
    if (game_panties_ >= 0) scene_->set_hidden(game_panties_, true);
    bra_ = Fade{};
    panties_ = Fade{};
    put(kLayerHead, &d.head);
    put(kLayerBody, &d.body);
    blink_stage_ = 0;
    // Hairstyle and outfit: her chosen ones, or a random unlocked one when
    // the choice is out of range (as the PC picks from her unlocked ones).
    auto pick = [&](int chosen, const std::vector<int>& styles, const std::vector<int>& unlocked) {
        if (chosen >= 0 && chosen < static_cast<int>(styles.size())) return styles[static_cast<std::size_t>(chosen)];
        const int i = unlocked.empty() ? 0 : unlocked[static_cast<std::size_t>(random->range(0, static_cast<int>(unlocked.size())))];
        return i < static_cast<int>(styles.size()) ? styles[static_cast<std::size_t>(i)] : 0;
    };
    if (look.bonus_round) {
        // As the PC shows her on a bonus round location: her bonus
        // expression, bra and panties, only the extras that are underwear
        // (Nikki's glasses come off). Her hair stays her chosen style
        // (Nectar's own change from the PC: the PC switches to her
        // bonus-round hairstyle).
        set_expression(d.bonus_expression);
        set_style(pick(look.hairstyle, d.hairstyles, look.unlocked_hairstyles));
        outfit_ = -1;
        put_underwear();
        if (look.underwear_off) strip_now();
        int extra = 0;
        for (std::size_t i = 0; i < d.pieces.size() && extra <= 1; ++i) {
            const GirlPieceDef& p = d.pieces[i];
            if (p.type != 5) continue;
            const int slot = extra++;
            if (p.underwear) put_extra(slot == 0 ? kLayerExtraOne : kLayerExtraTwo, p);
        }
        blink_time_ = 0;
        blink_delay_ = random->range(kBlinkDelayMin, kBlinkDelayMax);
        talking_ = false;
        return;
    }
    set_expression(d.default_expression);
    set_style(pick(look.hairstyle, d.hairstyles, look.unlocked_hairstyles));
    int outfit = pick(look.outfit, d.outfits, look.unlocked_outfits);
    if (look.location_type == 0) {
        if (look.met_status == 3 && look.outfit_override > 0) outfit = look.outfit_override;
    } else if (look.tutorial_complete) {
        // A date: the outfit she wears there (the first entry for it).
        for (const GirlDef::DateOutfit& date : d.dates) {
            if (date.location != look.location_id) continue;
            if (date.outfit >= 0 && date.outfit < static_cast<int>(d.outfits.size())) outfit = d.outfits[static_cast<std::size_t>(date.outfit)];
            break;
        }
    }
    if (look.nude) {
        // Always (Nude Cheats): no outfit or footwear; her underwear, off.
        outfit = -1;
        outfit_ = -1;
        put_underwear();
        strip_now();
    } else {
        set_style(outfit);
        if (kDefaultFootwear < static_cast<int>(d.pieces.size())) set_style(kDefaultFootwear);
    }
    // Extras (the first two): each by its show chance, some only with
    // certain outfits.
    int extra = 0;
    for (std::size_t i = 0; i < d.pieces.size() && extra <= 1; ++i) {
        const GirlPieceDef& p = d.pieces[i];
        if (p.type != 5) continue;
        const int slot = extra++;
        if (look.all_extras) {
            put_extra(slot == 0 ? kLayerExtraOne : kLayerExtraTwo, p);
            continue;
        }
        if (random->range(0.0f, 1.0f) > p.show_chance) continue;
        if (!p.limit_to_outfits.empty()) {
            if (look.nude) continue; // tied to an outfit she isn't wearing
            bool listed = false;
            std::istringstream ls(p.limit_to_outfits);
            std::string item;
            while (std::getline(ls, item, ',')) listed = listed || std::atoi(item.c_str()) == outfit;
            if (!listed) continue;
        }
        if (look.location_type != 0 && p.hide_on_dates) continue; // (not a bonus round: that's above)
        put_extra(slot == 0 ? kLayerExtraOne : kLayerExtraTwo, p);
    }
    if (look.disguise && d.pieces.size() > 30) {
        // (Always nude keeps her wig and loses the plain clothes, or Kyu
        // stays dressed at the bar with the cheat on.)
        put(kLayerBackhair, nullptr);
        put(kLayerFronthair, nullptr);
        if (!look.nude && !d.pieces[16].arts.empty()) put(kLayerOutfit, &d.pieces[16].arts[0]);
        put_extra(kLayerExtraOne, d.pieces[30]);
        put_extra(kLayerExtraTwo, d.pieces[29]);
    }
    blink_time_ = 0;
    blink_delay_ = random->range(kBlinkDelayMin, kBlinkDelayMax);
    talking_ = false;
}

void Girl::set_expression(int piece) {
    if (piece < 0 || piece >= static_cast<int>(def_->pieces.size()) || def_->pieces[static_cast<std::size_t>(piece)].type != 0) return;
    expression_ = piece;
    eyes_piece_ = brows_piece_ = mouth_piece_ = piece;
    eyes_closed_ = temp_active_ = reset_face_ = false;
    const std::vector<GirlArt>& arts = def_->pieces[static_cast<std::size_t>(piece)].arts;
    // An expression's art in the PC's order: eyes, eyebrows, mouth, face.
    static const int kLayers[4] = {kLayerEyes, kLayerEyebrows, kLayerMouth, kLayerFace};
    for (int k = 0; k < 4; ++k) {
        if (k == 0 && blink_stage_ != 0) continue; // eyes stay closed until the blink ends
        put(kLayers[k], k < static_cast<int>(arts.size()) ? &arts[static_cast<std::size_t>(k)] : nullptr);
    }
}

int Girl::piece_of_type(int type) const {
    for (std::size_t i = 0; i < def_->pieces.size(); ++i) {
        if (def_->pieces[i].type == 0 && def_->pieces[i].expression == type) return static_cast<int>(i);
    }
    return def_->default_expression;
}

void Girl::put_face_part(int k, int piece) {
    // An expression piece's art: primary the eyes, secondary the eyebrows,
    // tertiary the mouth.
    static const int kLayers[3] = {kLayerEyes, kLayerEyebrows, kLayerMouth};
    if (piece < 0 || piece >= static_cast<int>(def_->pieces.size())) return;
    const std::vector<GirlArt>& arts = def_->pieces[static_cast<std::size_t>(piece)].arts;
    put(kLayers[k], k < static_cast<int>(arts.size()) ? &arts[static_cast<std::size_t>(k)] : nullptr);
}

void Girl::change_expression(int type, bool permanent, bool eyes, bool mouth, float temp_seconds) {
    if (!def_) return;
    temp_active_ = !permanent;
    eyes_closed_ = false;
    reset_face_ = false;
    const int p = piece_of_type(type);
    if (eyes) {
        if (blink_stage_ == 0) put_face_part(0, p);
        if (permanent) eyes_piece_ = p;
    } else if (blink_stage_ == 0) {
        put_face_part(0, eyes_piece_);
    }
    put_face_part(1, p);
    if (permanent) brows_piece_ = p;
    if (mouth) {
        if (!reading_) put_face_part(2, p);
        if (permanent) mouth_piece_ = p;
    }
    if (permanent) expression_ = p;
    if (temp_seconds > 0) reset_face(temp_seconds);
}

void Girl::close_eyes() {
    if (!def_) return;
    put(kLayerEyes, &def_->blink_full);
    eyes_closed_ = true;
}

void Girl::reset_face(float seconds) {
    reset_face_ = true;
    reset_left_ = seconds;
}

void Girl::begin_reading(const char* text) {
    reading_ = true;
    reading_text_ = text ? text : "";
    read_index_ = 0;
    read_mouth_time_ = 0; // a shape now
}

void Girl::set_read_index(int index) { read_index_ = index; }

void Girl::end_reading() {
    reading_ = false;
    mouth_letter(0);
}

void Girl::set_style(int piece) {
    if (piece < 0 || piece >= static_cast<int>(def_->pieces.size())) return;
    const GirlPieceDef& p = def_->pieces[static_cast<std::size_t>(piece)];
    const GirlArt* first = p.arts.empty() ? nullptr : &p.arts[0];
    switch (p.type) {
        case 1: // hairstyle: front hair, back hair
            hairstyle_ = piece;
            put(kLayerFronthair, first);
            put(kLayerBackhair, p.arts.size() > 1 ? &p.arts[1] : nullptr);
            break;
        case 2:
            outfit_ = piece;
            put(kLayerOutfit, first);
            break;
        case 3: put(kLayerFootwear, first); break;
        default: break;
    }
}

void Girl::mouth_letter(char letter) {
    // As the PC: a letter's mouth shape (the phoneme pieces name their
    // letters), "b"'s for letters none names; 0: the expression's mouth.
    const GirlArt* art = nullptr;
    if (letter == 0) {
        const auto& arts = def_->pieces[static_cast<std::size_t>(mouth_piece_)].arts;
        art = arts.size() > 2 ? &arts[2] : nullptr;
    } else {
        const char want = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
        const GirlArt* b = nullptr;
        for (const GirlPieceDef& p : def_->pieces) {
            if (p.type != 4 || p.arts.empty()) continue;
            std::istringstream ls(p.name);
            std::string item;
            while (std::getline(ls, item, ',')) {
                if (item.size() == 1 && item[0] == want) art = &p.arts[0];
                if (item == "b") b = &p.arts[0];
            }
        }
        if (!art) art = b;
    }
    put(kLayerMouth, art);
}

void Girl::say(const char* text, float seconds) {
    line_ = text ? text : "";
    line_time_ = 0;
    line_seconds_ = seconds > 0 ? seconds : 1;
    mouth_time_ = -1; // the first letter now
    talking_ = !line_.empty();
}

void Girl::put_underwear() {
    const GirlDef& d = *def_;
    put(kLayerBra, &d.bra);
    put(kLayerPanties, &d.panties);
    // With a texture mod's art: the game's own bra and panties
    // (<sprite>@game, only in the mod's sheets) over the mod's, to take off
    // one at a time. Without a mod they aren't in the sheet.
    mod_underwear_ = false;
    auto game_copy = [&](int node, const GirlArt& art) {
        if (node < 0 || art.sprite.empty()) return;
        const std::string name = art.sprite + "@game";
        if (!scene_->set_sprite(node, name.c_str())) return;
        mod_underwear_ = true;
        NodeAnim* a = scene_->anim(node);
        a->x = static_cast<float>(flip_ ? 1200 - art.x : art.x);
        a->y = static_cast<float>(art.y);
        a->sx = flip_ ? -1.0f : 1.0f;
        a->alpha = 1;
        scene_->set_hidden(node, false);
    };
    game_copy(game_bra_, d.bra);
    game_copy(game_panties_, d.panties);
}

void Girl::strip_now() {
    if (has_game_underwear()) {
        scene_->set_hidden(game_bra_, true);
        scene_->set_hidden(game_panties_, true);
        panties_.started = true;
    } else {
        scene_->set_hidden(nodes_[kLayerBra], true);
    }
    bra_.started = true;
}

void Girl::start_fade(Fade* f, int node) {
    f->node = node;
    f->started = f->fading = true;
}

void Girl::hide_bra() {
    // The PC's bra reveal: only if she has a bra on (the bonus round's look).
    // The game's own over a mod's, if it's there.
    if (bra_.started || scene_->hidden(nodes_[kLayerBra])) return;
    start_fade(&bra_, game_bra_ >= 0 && !scene_->hidden(game_bra_) ? game_bra_ : nodes_[kLayerBra]);
}

bool Girl::hide_panties() {
    // Only the game's panties over a mod's: the game has no art under them.
    if (panties_.started || !has_game_underwear()) return false;
    start_fade(&panties_, game_panties_);
    return true;
}

void Girl::update(float dt, UnityRandom* random) {
    if (!def_) return;
    // The bra reveal's fade: alpha 1 -> 0 over 0.5 s, linear (the panties too).
    for (Fade* f : {&bra_, &panties_}) {
        if (!f->fading) continue;
        NodeAnim* a = scene_->anim(f->node);
        a->alpha -= dt / kBraFadeSeconds;
        if (a->alpha <= 0) {
            a->alpha = 0;
            f->fading = false;
        }
    }
    // The PC's blink: closed for 0.1 s, then open for 0.5 to 4 s.
    blink_time_ += dt;
    if (!def_->blink_full.sprite.empty() && blink_time_ >= blink_delay_) {
        blink_time_ = 0;
        if (blink_stage_ < 3) {
            blink_stage_ = 3;
            blink_delay_ = kBlinkDuration;
            if (def_->pieces[static_cast<std::size_t>(eyes_piece_)].expression != kExcited && !eyes_closed_ && !temp_active_) {
                put(kLayerEyes, &def_->blink_full);
            }
        } else {
            blink_stage_ = 0;
            blink_delay_ = random->range(kBlinkDelayMin, kBlinkDelayMax);
            if (!eyes_closed_ && !temp_active_) put_face_part(0, eyes_piece_);
        }
    }
    // The face reset's timer, then her own expression back.
    if (reset_face_) {
        reset_left_ -= dt;
        if (reset_left_ <= 0) {
            reset_face_ = temp_active_ = eyes_closed_ = false;
            if (blink_stage_ == 0) put_face_part(0, eyes_piece_);
            put_face_part(1, brows_piece_);
            put_face_part(2, mouth_piece_);
        }
    }
    // Reading a line: the letter at the read position, a new shape every 0.064 s.
    if (reading_) {
        read_mouth_time_ -= dt;
        if (read_mouth_time_ <= 0) {
            read_mouth_time_ = kMouthDelay;
            const std::size_t at = static_cast<std::size_t>(read_index_ < 0 ? 0 : read_index_);
            mouth_letter(at < reading_text_.size() ? reading_text_[at] : 0);
        }
    }
    // Talking: the letter at the read position, a new shape every 0.064 s.
    if (talking_) {
        line_time_ += dt;
        const float read = line_time_ / line_seconds_;
        if (read >= 1) {
            talking_ = false;
            mouth_letter(0);
            return;
        }
        mouth_time_ -= dt;
        if (mouth_time_ <= 0) {
            mouth_time_ = kMouthDelay;
            const std::size_t at = static_cast<std::size_t>(read * static_cast<float>(line_.size()));
            mouth_letter(at < line_.size() ? line_[at] : 0);
        }
    }
}

bool parse_secrets(const char* text, std::size_t size, SecretDefs* out) {
    const std::string s(text, size);
    std::size_t at = s.find("\nsecrets ");
    if (at != std::string::npos) at += 1;
    else if (s.rfind("secrets ", 0) == 0) at = 0;
    else return false;
    SecretDefs d;
    if (std::sscanf(s.c_str() + at, "secrets %d %d %d %d %d %d %d %d %d %d %d", &d.fairy, &d.goddess, &d.alien, &d.cat, &d.alien_location,
                    &d.weird_thing, &d.bag_of_fish, &d.love_potion, &d.magazine, &d.tissue_box, &d.plushie) != 11) {
        return false;
    }
    *out = d;
    return true;
}

int secret_girl_due(const SecretCheck& c, bool* ending) {
    // The PC's secret girl check, in its order: Kyu at the morning-after place
    // once any girl's panties are got; the ending with Venus there the
    // morning after hers (Kyu comes for it); Venus there at nine girls'
    // panties (the main girls and Kyu); Celeste at her place at night with
    // the Weird Thing held; Momo outdoors once the bag of fish is tossed.
    // The January 23 build's: no ending, and Venus at eight of the
    // non-secret girls' panties (Kyu's not counted).
    *ending = false;
    if (c.kyu_locked && c.at_post_bonus && c.girls_with_panties > 0) return 1;
    if (!c.january && c.with_venus && c.at_post_bonus && c.venus_panties && c.morning && !c.ending_shown) {
        *ending = true;
        return 1;
    }
    if (c.venus_locked && c.at_post_bonus && (c.january ? c.plain_girls_with_panties >= 8 : c.main_girls_with_panties >= 9)) return 2;
    if (c.celeste_locked && c.at_alien_place && c.night && c.has_weird_thing) return 3;
    if (c.momo_locked && c.outdoor && c.tossed_fish) return 4;
    return 0;
}

} // namespace nectar::core
