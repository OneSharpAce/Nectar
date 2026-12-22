#pragma once
// A girl on the location scene: the PC's girl (showing her, adding her
// pieces, changing her expression, the blink and the talking mouth) on the
// converted stage. Her pieces come from content/girls.txt; each of the PC's
// 14 layer containers holds one sprite node (layouts/location.txt:
// Girl<Layer>Art), which shows the piece's art at its place.

#include "nectar/core/scene.h"
#include "nectar/core/unity_random.h"

#include <cstddef>
#include <string>
#include <vector>

namespace nectar::core {

// content/girls.txt and locations.txt.
struct GirlArt {
    std::string sprite; // empty: none
    int x = 0, y = 0;   // top-left in stage units, y down
};
struct GirlPieceDef {
    int type = 0;       // the piece's kind: 0 expression, 1 hairstyle, 2 outfit, 3 footwear, 4 phoneme, 5 extra
    int layer = 0;      // GirlLayer
    int expression = 0; // her expression kind (3: excited)
    float show_chance = 0;
    bool hide_on_dates = false, underwear = false;
    std::string limit_to_outfits; // comma-separated piece indexes, or empty
    std::vector<GirlArt> arts;
    std::string name; // a phoneme's letters, "a,e,i,l"
};
struct GirlDef {
    int id = 0;
    std::string collection, name;
    GirlArt head, body, bra, panties, blink_half, blink_full;
    int default_expression = 0, default_hairstyle = 0, default_outfit = 0, default_footwear = 0;
    int bonus_expression = 0, bonus_hairstyle = 0;
    // What she takes (as the PC checks a given item): -1 unknown (an older conversion).
    int loves_gift = -1, likes_gift1 = -1, likes_gift2 = -1, unique_gift = -1, loves_food = -1, likes_food = -1;
    std::vector<int> hairstyles, outfits; // piece indexes
    std::vector<std::string> hairstyle_names, outfit_names;
    std::vector<GirlPieceDef> pieces;
    // Her outfit on each date (her date places): an index into `outfits`.
    struct DateOutfit {
        int location = 0, daytime = 0, outfit = 0;
    };
    std::vector<DateOutfit> dates;
    // Where she is (her schedule): a location id by weekday
    // (0 Monday) and daytime, -1 nowhere.
    int schedule[7][4] = {{-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1},
                          {-1, -1, -1, -1}, {-1, -1, -1, -1}, {-1, -1, -1, -1}};
    // Where and when she's met, whether she's ever out of town (the Girl
    // Finder notes her out of town, else asleep), a secret girl (Kyu,
    // Venus).
    int intro_location = -1, intro_daytime = 0;
    bool leaves_town = false, secret = false;
    std::vector<int> unique_gift_list; // her unique gifts: item ids in order
    int panties_item = -1;             // her panties: the bonus round's reward (-1 none)
    int fav_drink_item = -1;           // her favorite drink: its item (-1 none); a scene give's hunie
    bool drinks_anytime = false;       // she takes a drink away from a drinking place too
    // Her profile (the phone's profile app): her alcohol tolerance (0 low ..
    // 3 insanely high, -1 unknown: an older conversion), the desired traits'
    // and favorite drink's names as defined ("" unknown), her details (the
    // PC's detail order) and collection (item ids, -1 none).
    int alcohol_tolerance = -1;
    std::string most_trait, least_trait, drink;
    std::string details[12];
    std::vector<int> collection_items;
};
struct LocationDef {
    int id = 0, type = 0; // the place's kind: 0 normal
    std::string collection, name;
    int outfit_override = 0;
    bool bonus_round = false;
    float background_y_offset = 0;
    std::string backgrounds[4]; // by daytime: morning, afternoon, evening, night
    bool drinking = false, post_bonus_round = false; // a drinking place, the morning-after place
    bool outdoor = false;                            // outdoors (Momo's reveal)
    std::string first_background; // listed first: the one for a daytime it has none for
    // Its puzzle grid's art by daytime (a date's: the grid's background and
    // border with each of the place's backgrounds), the first listed for
    // a daytime without.
    std::string grid_background[4], grid_border[4], first_grid_background, first_grid_border;
    // As the PC picks a place's background: that daytime's, else the first.
    const std::string& background(int daytime) const {
        return daytime >= 0 && daytime < 4 && !backgrounds[daytime].empty() ? backgrounds[daytime] : first_background;
    }
};
bool parse_girls(const char* text, std::size_t size, std::vector<GirlDef>* out);

// The secret girls' facts (girls.txt "secrets ..."; the ones the PC's girl
// panel names: Kyu, Venus, Celeste, Momo, Celeste's place, the Weird Thing,
// the bag of fish, the love potion, the magazine, the tissue box, Kyu's
// plushie). -1 where the content hasn't it.
struct SecretDefs {
    int fairy = -1, goddess = -1, alien = -1, cat = -1; // girl ids: Kyu, Venus, Celeste, Momo
    int alien_location = -1;                            // Celeste's place
    int weird_thing = -1, bag_of_fish = -1, love_potion = -1, magazine = -1, tissue_box = -1, plushie = -1; // item ids
};
bool parse_secrets(const char* text, std::size_t size, SecretDefs* out);

// The PC's check for a secret girl coming, as a departure from a normal
// place to another reads it: the facts it needs, and the girl due (0 none,
// 1 Kyu, 2 Venus, 3 Celeste, 4 Momo), *ending set when it's the ending
// (Kyu comes, the ending scene plays).
struct SecretCheck {
    bool at_post_bonus = false, at_alien_place = false, outdoor = false; // the place
    bool night = false, morning = false;                                 // the clock
    bool kyu_locked = false, venus_locked = false, celeste_locked = false, momo_locked = false;
    int girls_with_panties = 0;      // girls met with their panties got, any
    int main_girls_with_panties = 0; // the same among the non-secret girls and Kyu
    int plain_girls_with_panties = 0; // the same among the non-secret girls alone
    bool with_venus = false, venus_panties = false, ending_shown = false;
    bool has_weird_thing = false, tossed_fish = false;
    bool january = false; // the January 23 build's rules: no ending; Venus at eight (Kyu not counted)
};
int secret_girl_due(const SecretCheck& c, bool* ending);
bool parse_locations(const char* text, std::size_t size, std::vector<LocationDef>* out);

enum GirlLayer {
    kLayerBackhair,
    kLayerBody,
    kLayerBra,
    kLayerPanties,
    kLayerFootwear,
    kLayerOutfit,
    kLayerHead,
    kLayerFace,
    kLayerMouth,
    kLayerEyes,
    kLayerFronthair,
    kLayerEyebrows,
    kLayerExtraOne,
    kLayerExtraTwo,
    kLayerCount
};

// What the PC picks for her when she shows (a normal location).
struct GirlLookChoice {
    int met_status = 0;     // her met status: 3 met
    int hairstyle = 0;      // index into her hairstyles (>= count: a random unlocked one)
    int outfit = 0;         // index into her outfits
    std::vector<int> unlocked_hairstyles, unlocked_outfits;
    int location_type = 0;   // the place's kind: 0 normal, 1 date
    int location_id = 0;     // a date's: her outfit for it (GirlDef::dates)
    int outfit_override = 0; // the location's (a met girl wears it there)
    bool tutorial_complete = true; // dates' outfits only once the tutorial is done
    // The bonus round's look (a date's bonus round location): her bonus
    // expression and hairstyle, bra and panties in place of the outfit and
    // footwear, only extras that are underwear. The mods' art shows here.
    bool bonus_round = false;
    // The Nude Cheats. underwear_off: the bonus round starts with it off
    // (Sex Start, Always). nude: a normal scene without clothes (Always): her
    // outfit and footwear go (and extras tied to an outfit); her hair, eyes
    // and other extras stay; nude with a mod's art, topless in her panties
    // without.
    bool underwear_off = false;
    bool nude = false;
    // Kyu at the bar (as the PC shows her: the fairy before the tutorial's
    // first arrival): no hair, outfit piece 16 and extras 30 and 29 (her
    // brown wig and plain clothes).
    bool disguise = false;
    // Tools (tools/girl-depth): her first two extras whatever their chance
    // and outfit, so each one's art shows somewhere.
    bool all_extras = false;
};

class Girl {
public:
    // Finds the layer nodes in the scene (Girl<Layer>Art). False if any is missing.
    // prefix: the alt girl's nodes ("Alt": AltGirlBodyArt...; two-girl scenes).
    bool bind(Scene* scene, const GirlDef* def, char* error, std::size_t error_size, const char* prefix = "");
    // Mirrored, as the PC flips the alt girl: her pieces at 1200 - x.
    void set_flip(bool flip) { flip_ = flip; }
    bool flip() const { return flip_; }
    // Shows her as the PC does: head, body, her default expression,
    // hairstyle, outfit, footwear, extras (by their show chance).
    void show(const GirlLookChoice& look, UnityRandom* random);
    // An expression piece whole (eyes, eyebrows, mouth, and its face art, as
    // the PC adds it when she shows) / a style piece, as the PC changes it.
    void set_expression(int piece);
    void set_style(int piece);
    int expression() const { return expression_; }
    // The PC's expression change (Talk With Her): the piece of
    // that expression kind (her default if she has none); its eyes (if
    // `eyes`), eyebrows, and mouth (if `mouth`, and not while she reads a
    // line); `permanent` keeps them as hers (reset_face goes back to them);
    // `temp_seconds` > 0 resets the face after that long. The face art stays.
    void change_expression(int type, bool permanent, bool eyes, bool mouth, float temp_seconds = 0);
    // Her full-blink eyes until the next expression change (a line's close eyes).
    void close_eyes();
    // The PC's face reset: back to her eyes, eyebrows and mouth after `seconds` (0: now).
    void reset_face(float seconds);
    // Reading a dialog line (the PC's mouth while she reads): while reading,
    // the mouth takes the shape of the letter at the read position (every
    // 0.064 s) and expression changes leave it alone; end_reading goes back
    // to her expression's mouth.
    void begin_reading(const char* text);
    void set_read_index(int index);
    void end_reading();
    bool reading() const { return reading_; }
    int hairstyle_piece() const { return hairstyle_; }
    int outfit_piece() const { return outfit_; }
    // Reads a line aloud: the mouth takes each letter's shape (0.064 s a
    // letter, as the PC) while the text is read over `seconds`.
    void say(const char* text, float seconds);
    bool talking() const { return talking_; }
    // The PC's bra reveal: the bra fades out over 0.5 s (the bonus round,
    // past half affection). show() brings it back. With a texture mod's art,
    // the game's own bra over it is what fades, showing the mod's.
    void hide_bra();
    bool bra_hidden() const { return bra_.started; }
    // Nectar's second mark (with a texture mod only: the game has no art
    // under the panties): the game's panties fade the same way at 3/4 of the
    // goal, showing the mod's. False if there's nothing to take off.
    bool hide_panties();
    bool panties_hidden() const { return panties_.started; }
    // Whether the game's panties are over the mod's (the reveal can go on).
    bool has_game_underwear() const { return game_panties_ >= 0 && scene_ && !scene_->hidden(game_panties_); }
    // Whether her art is a texture mod's with the game's own underwear in it
    // (the two-step reveal; without it, only the bra comes off).
    bool mod_underwear() const { return mod_underwear_; }
    // Blinks (0.1 s, every 0.5 to 4 s) and moves the mouth.
    void update(float dt, UnityRandom* random);
    const GirlDef* def() const { return def_; }
    // The art each layer shows (empty: none) and its node's name (Girl<Layer>Art,
    // before the prefix); for tools (tools/girl-depth).
    const std::string& art_sprite(int layer) const { return art_sprites_[layer]; }
    static const char* layer_node(int layer);

private:
    void put(int layer, const GirlArt* art); // the art at its place, or nothing
    // An extra in slot one or two, at its own layer's depth (as the PC shows
    // her: the extra's container takes its layer container's child index, so
    // it draws just behind that layer: Kyu's wings behind her back hair).
    void put_extra(int slot_layer, const GirlPieceDef& piece);
    void mouth_letter(char letter);          // a letter's mouth shape (0: the expression's mouth)

    Scene* scene_ = nullptr;
    const GirlDef* def_ = nullptr;
    int nodes_[kLayerCount] = {};
    std::string art_sprites_[kLayerCount];
    float container_z_[kLayerCount] = {}; // each layer container's depth (local, siblings)
    int expression_ = 0, hairstyle_ = 0, outfit_ = 0;
    // The eyes', eyebrows' and mouth's pieces reset_face goes back to; her
    // eyes held closed; a passing expression showing.
    int eyes_piece_ = 0, brows_piece_ = 0, mouth_piece_ = 0;
    bool eyes_closed_ = false, temp_active_ = false;
    bool reset_face_ = false;
    float reset_left_ = 0;
    int piece_of_type(int type) const; // her piece of an expression kind
    void put_face_part(int k, int piece); // 0 eyes, 1 eyebrows, 2 mouth
    // Reading a line: its text and the read position.
    bool reading_ = false;
    std::string reading_text_;
    int read_index_ = 0;
    float read_mouth_time_ = 0;
    // Blinks: stage 0 eyes open, 3 closed (the PC's blink stages).
    int blink_stage_ = 0;
    float blink_time_ = 0, blink_delay_ = 0;
    // The game's underwear over a mod's (layout Girl<Bra|Panties>GameArt;
    // -1 if the layout has none).
    int game_bra_ = -1, game_panties_ = -1;
    bool mod_underwear_ = false; // put_underwear found the game's own in her sheet
    bool flip_ = false;          // the alt girl: mirrored
    // A piece fading out (the bra reveal): which node, and whether it started.
    struct Fade {
        int node = -1;
        bool started = false, fading = false;
    };
    Fade bra_, panties_;
    void start_fade(Fade* f, int node);
    // Her bra and panties, with the game's own over a mod's when its sheet
    // has them (<sprite>@game).
    void put_underwear();
    // Takes it off at once: the game's own over a mod's (nude), else the bra
    // (topless).
    void strip_now();
    // Talking.
    bool talking_ = false;
    std::string line_;
    float line_time_ = 0, line_seconds_ = 0, mouth_time_ = 0;
};

} // namespace nectar::core
