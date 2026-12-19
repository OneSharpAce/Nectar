#pragma once
// The photo gallery: the PC's gallery prefab on two screens, one girl per
// page.
//   Top: the chosen photo whole (4:3, fit to the screen's height).
//   Bottom: her name, her thumbnails (the PC's), the PC's back / forward
//   buttons to change girl, the PC's photo close button, the numbered alternates.
//
// The PC's rules (its gallery, big photo and thumbnails): from the title, a
// photo is unlocked if any started save slot earned it. A locked one shows
// the "none" thumbnail and can't be chosen. A photo with alternates shows
// its censored thumbnail when the save is censored, and its alternates
// (numbered buttons, opening on the last) only when uncensored; a female
// player has half of them.
//
// Controls: touch; D-pad left / right moves between her photos (past a
// row's end, to the girl before or after; up / down between the rows of
// thumbnails), L / R (or the back / forward buttons) change girl, Y steps
// through the alternates, B closes.

#include "nectar/core/button_looks.h"
#include "nectar/core/save_store.h"
#include "nectar/core/scene.h"
#include "nectar/core/settings.h"
#include "nectar/core/tween.h"
#include "nectar/platform/gfx.h"
#include "nectar/platform/input.h"

#include <cstddef>
#include <string>
#include <vector>

namespace nectar::core {

class Sounds;

// content/photos.txt, read by the gallery.
struct GalleryPhoto {
    bool has_alts = false;
    int alt_count = 0;
    int message = -1;                // the message that sends it, or -1
    bool send_at_daytime = false;    // only sent at send_daytime
    int send_daytime = 0;
    std::vector<std::string> full;   // the full pictures
    std::vector<std::string> thumbs; // the thumbnails (the second: censored)
    std::vector<std::string> small;  // the small ones, her profile's (the second: censored)
    // From content/bonus.txt (Audrey's 10th-anniversary photo): shown only
    // uncensored, unlocked when a save has all her own photos and her last
    // text.
    bool bonus = false;
    // A page of its own (the 10th-anniversary cover): shown in
    // both censor modes, always unlocked.
    bool cover = false;
};
struct GalleryGirl {
    int id = 0;             // -1: a page of its own (no girl, nothing in the save)
    std::string collection; // her photos' sprite collection
    std::string name;       // as shown: first name and surname
    std::vector<GalleryPhoto> photos;
};
// Parses photos.txt; girls in id order (the PC's order). False if
// nothing parsed.
bool parse_gallery_photos(const char* text, std::size_t size, std::vector<GalleryGirl>* out);
// content/bonus.txt: "bonus <girl id> <pictures> <full sprites,...> <thumbnail>"
// lines, each a photo added after that girl's own; "page <host girl id>
// <full sprite> <thumbnail> <title>" lines, each a page of its own after the
// girls (its picture kept in the host girl's photo collection).
void parse_gallery_bonus(const char* text, std::size_t size, std::vector<GalleryGirl>* girls);

// The PC's default big photo: the version a photo opens on (an index
// into its full sprites) wherever the PC shows one (the gallery, a text's
// photo, her profile, the bonus round's): the first censored or without
// alternates; uncensored, the last alternate (a female player's half:
// the third).
int photo_open_index(const GalleryPhoto& photo, bool censored, bool female);

class GalleryScreen {
public:
    GalleryScreen(Settings* settings, SaveStore* store) : settings_(settings), store_(store) {}
    void set_sounds(Sounds* sounds) { sounds_ = sounds; }
    GalleryScreen(const GalleryScreen&) = delete;
    GalleryScreen& operator=(const GalleryScreen&) = delete;

    // Loads layouts/gallery.txt, the gallery scene and photos.txt, works out
    // what's unlocked, and opens on the first girl with a photo. Call after
    // gfx::begin_frame (it loads her first photo).
    bool open(char* error, std::size_t error_size);
    void close(); // frees everything (after gfx::begin_frame)
    bool active() const { return active_; }

    void update(float dt, const input::State& in);
    // After gfx::begin_frame: loads the photo to show (and frees the last).
    void between_frames();
    void draw(gfx::Screen screen);
    Scene& scene() { return scene_; }
    // True once when it has faded out after Close: the app calls close().
    bool take_close_request();

private:
    struct Nodes {
        int thumbs[5];
        int back, forward, close;
        int alts[4];
        int name;
    };
    static constexpr int kMaxThumbs = 5;

    bool find_nodes(char* error, std::size_t error_size);
    bool photo_unlocked(int girl, int photo) const;
    int photo_count(int girl) const; // shown on her page (the bonus only uncensored)
    int alt_buttons(int girl, int photo) const; // the PC's num: alternates shown (0 or 2+)
    void show_page(int girl);
    void choose(int photo);  // -1: none
    void show_alt(int alt);
    void step_girl(int dir);
    void step_photo(int dir);
    // Up / down: the nearest unlocked photo in the row above or below.
    void step_row(int dir);
    void press(int button);
    void handle_touch(const input::State& in);
    int photo_node(int girl) const { return girl >= 0 && girl < static_cast<int>(photo_nodes_.size()) ? photo_nodes_[girl] : -1; }

    Settings* settings_;
    SaveStore* store_;
    Sounds* sounds_ = nullptr;
    Scene scene_;
    Tweens tweens_;
    ButtonLooks looks_;
    Nodes n_{};
    std::vector<GalleryGirl> girls_;
    std::vector<int> photo_nodes_;           // per girl: her photo node on top
    std::vector<std::vector<bool>> unlocked_; // per girl, per photo
    bool active_ = false;
    bool censored_ = true;
    bool female_ = false;
    int girl_ = 0;       // the page
    std::string wanted_;   // the photo (sprite) to show
    std::string loaded_;   // the photo loaded (its own sheet), on loaded_node_
    int loaded_node_ = -1;
    int photo_ = -1;     // the chosen photo on the page
    int alt_ = 0;        // the alternate shown
    float thumb_pos_[kMaxThumbs][2] = {}; // the layout's places (px)
    float thumb_at_[kMaxThumbs][2] = {};  // where this page puts them (px, centers)
    float alt_pos_[4][2] = {};
    int pressed_ = -1;
    bool was_touching_ = false;
    float fade_ = 0;
    bool closing_ = false;
    bool close_request_ = false;
    char layout_[32 * 1024]; // layouts/gallery.txt
};

} // namespace nectar::core
