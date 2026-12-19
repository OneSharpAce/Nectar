#include "nectar/core/gallery_screen.h"

#include "nectar/core/sound.h"
#include "nectar/platform/fs.h"
#include "nectar/platform/platform.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace nectar::core {
namespace {

constexpr float kThumbSize = 2.1f;   // the layout's thumbnail scale (the four-photo size)
constexpr float kThumbFive = 1.78f;  // five photos: 3 + 2, smaller
constexpr float kThumbW = 160.0f, kThumbH = 116.0f; // the PC's thumbnails, game units
constexpr float kAltRight = 298.0f, kAltStep = 36.0f, kAltY = 216.0f;
constexpr float kFrame = 2.0f;       // the chosen thumbnail's frame, px
constexpr gfx::Color kFrameColor{0xff, 0xe6, 0xf7, 255};
// Four photos: 2 x 2 (px, centers).
constexpr float kFour[4][2] = {{112, 66}, {208, 66}, {112, 140}, {208, 140}};

TweenParams params(float duration, Ease ease) {
    TweenParams p;
    p.duration = duration;
    p.ease = ease;
    return p;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    if (s == "-") return out;
    std::size_t start = 0;
    while (start <= s.size()) {
        const std::size_t end = s.find(sep, start);
        out.push_back(s.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

} // namespace

int photo_open_index(const GalleryPhoto& photo, bool censored, bool female) {
    int num = photo.has_alts && !censored ? photo.alt_count : 0;
    if (female) num /= 2; // (Mathf.RoundToInt(num / 2): an integer division first)
    int index = 0;
    if (num > 0) {
        index = num - 1;
        if (female && index != 0) index = 2;
    }
    const int last = static_cast<int>(photo.full.size()) - 1;
    return index > last ? (last < 0 ? 0 : last) : index;
}

bool parse_gallery_photos(const char* text, std::size_t size, std::vector<GalleryGirl>* out) {
    out->clear();
    std::istringstream in(std::string(text, size));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ls(line);
        std::string kind;
        ls >> kind;
        if (kind == "girl") {
            GalleryGirl g;
            std::string first, last;
            ls >> g.id >> g.collection >> first;
            std::getline(ls, last);
            while (!last.empty() && last.front() == ' ') last.erase(last.begin());
            // No surname to show: Momo's is "-N/A-", Venus's repeats her name.
            g.name = last.empty() || last == "-N/A-" || last == first ? first : first + " " + last;
            out->push_back(std::move(g));
        } else if (kind == "photo" && !out->empty()) {
            GalleryPhoto p;
            int alts = 0;
            std::string full, thumbs, small;
            ls >> alts >> p.alt_count >> p.message >> full >> thumbs >> small;
            p.has_alts = alts != 0;
            p.full = split(full, ',');
            p.thumbs = split(thumbs, ',');
            if (!small.empty() && small != "-") p.small = split(small, ',');
            if (!p.full.empty()) out->back().photos.push_back(std::move(p));
        } else if (kind == "send" && !out->empty() && !out->back().photos.empty()) {
            // When the last photo is sent (travel).
            int at = 0, daytime = 0;
            ls >> at >> daytime;
            out->back().photos.back().send_at_daytime = at != 0;
            out->back().photos.back().send_daytime = daytime;
        }
    }
    std::sort(out->begin(), out->end(), [](const GalleryGirl& a, const GalleryGirl& b) { return a.id < b.id; });
    return !out->empty();
}

void parse_gallery_bonus(const char* text, std::size_t size, std::vector<GalleryGirl>* girls) {
    std::istringstream in(std::string(text, size));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream ls(line);
        std::string kind, full, thumbs;
        int id = -1, count = 0;
        if (!(ls >> kind)) continue;
        if (kind == "page" && (ls >> id >> full >> thumbs)) {
            std::string title;
            std::getline(ls, title);
            while (!title.empty() && title.front() == ' ') title.erase(title.begin());
            for (const GalleryGirl& host : *girls) {
                if (host.id != id) continue;
                GalleryGirl page;
                page.id = -1;
                page.collection = host.collection;
                page.name = title;
                GalleryPhoto p;
                p.cover = true;
                p.full.push_back(full);
                p.thumbs.push_back(thumbs);
                page.photos.push_back(std::move(p));
                girls->push_back(std::move(page));
                break;
            }
            continue;
        }
        if (kind != "bonus" || !(ls >> id >> count >> full >> thumbs)) continue;
        std::string small;
        ls >> small;
        for (GalleryGirl& g : *girls) {
            if (g.id != id) continue;
            GalleryPhoto p;
            p.bonus = true;
            p.full = split(full, ',');
            p.thumbs = split(thumbs, ',');
            if (!small.empty() && small != "-") p.small.push_back(small);
            p.has_alts = p.full.size() > 1;
            p.alt_count = static_cast<int>(p.full.size());
            if (!p.full.empty()) g.photos.push_back(std::move(p));
        }
    }
}

// ---- Opening and closing -------------------------------------------------------

bool GalleryScreen::find_nodes(char* error, std::size_t error_size) {
    const char* missing = nullptr;
    auto need = [&](int value, const char* what) {
        if (value < 0 && !missing) missing = what;
        return value;
    };
    char buf[48];
    for (int i = 0; i < kMaxThumbs; ++i) {
        std::snprintf(buf, sizeof buf, "PhotoGalleryThumbnail%d", i);
        n_.thumbs[i] = need(scene_.find(buf), "PhotoGalleryThumbnail");
    }
    n_.back = need(scene_.find("PhotoGalleryBackButton"), "PhotoGalleryBackButton");
    n_.forward = need(scene_.find("PhotoGalleryForwardButton"), "PhotoGalleryForwardButton");
    n_.close = need(scene_.find("PhotoGalleryCloseButton"), "PhotoGalleryCloseButton");
    for (int i = 0; i < 4; ++i) {
        std::snprintf(buf, sizeof buf, "PhotoGalleryAltButton%d", i);
        n_.alts[i] = need(scene_.find(buf), "PhotoGalleryAltButton");
    }
    n_.name = need(scene_.find("GirlName"), "GirlName");
    if (missing) {
        std::snprintf(error, error_size, "gallery: no %s (convert again)", missing);
        return false;
    }
    return true;
}

bool GalleryScreen::open(char* error, std::size_t error_size) {
    close();
    std::uint32_t size = 0;
    if (!fs::read_file("layouts/gallery.txt", layout_, sizeof layout_, &size)) {
        std::snprintf(error, error_size, "can't read %slayouts/gallery.txt", fs::root());
        return false;
    }
    if (!scene_.load("gallery", layout_, size, error, error_size)) return false;
    char path[96];
    std::snprintf(path, sizeof path, "%s/photos.txt", Scene::content_dir());
    std::vector<char> text(64 * 1024);
    std::uint32_t got = 0;
    if (!fs::read_file(path, text.data(), static_cast<std::uint32_t>(text.size()), &got) ||
        !parse_gallery_photos(text.data(), got, &girls_)) {
        std::snprintf(error, error_size, "can't read %s%s (convert again)", fs::root(), path);
        close();
        return false;
    }
    // Photos from outside the game (bonus.txt; none if it isn't there).
    std::snprintf(path, sizeof path, "%s/bonus.txt", Scene::content_dir());
    if (fs::read_file(path, text.data(), static_cast<std::uint32_t>(text.size()), &got)) {
        parse_gallery_bonus(text.data(), got, &girls_);
    }
    if (!find_nodes(error, error_size) || !looks_.init(&scene_, &tweens_)) {
        if (!error[0]) std::snprintf(error, error_size, "out of memory opening the gallery");
        close();
        return false;
    }
    // Each girl's photo node: "Photo<Name>" for "Photos<Name>SpriteCollection".
    photo_nodes_.clear();
    for (const GalleryGirl& g : girls_) {
        std::string node = g.collection;
        if (node.rfind("Photos", 0) == 0) node = "Photo" + node.substr(6);
        const std::size_t sc = node.find("SpriteCollection");
        if (sc != std::string::npos) node.erase(sc);
        const int i = scene_.find(node.c_str());
        if (i < 0) platform::log("gallery: no node %s (convert again)", node.c_str());
        photo_nodes_.push_back(i);
        scene_.set_hidden(i, true);
    }

    // What's unlocked: from the title, any started slot (the PC's all-saves mode).
    unlocked_.assign(girls_.size(), {});
    const save::SaveGame& game = store_->game();
    for (std::size_t g = 0; g < girls_.size(); ++g) {
        const std::vector<GalleryPhoto>& photos = girls_[g].photos;
        unlocked_[g].assign(photos.size(), false);
        // Her last text: the message of her last photo that has one
        // (PhotoMessageAudrey3, id 12, for Audrey).
        int last_message = -1;
        int own = 0;
        for (const GalleryPhoto& p : photos) {
            if (p.bonus) continue;
            ++own;
            if (p.message >= 0) last_message = p.message;
        }
        for (int s = 0; s < game.slot_count(); ++s) {
            if (!game.slot(s).started) continue;
            const std::vector<int> earned = game.photos_earned(s, girls_[g].id);
            for (int p : earned) {
                if (p >= 0 && p < own) unlocked_[g][static_cast<std::size_t>(p)] = true;
            }
            // A bonus photo: all her own photos in this save, and her last text.
            bool all = true;
            for (int p = 0; p < own && all; ++p) all = std::find(earned.begin(), earned.end(), p) != earned.end();
            const std::vector<int> messages = game.messages(s);
            const bool texted = last_message < 0 || std::find(messages.begin(), messages.end(), last_message) != messages.end();
            for (std::size_t p = 0; p < photos.size(); ++p) {
                if (photos[p].bonus && all && texted) unlocked_[g][p] = true;
            }
        }
    }
    censored_ = !store_->uncensored();
    // A page of its own: always unlocked.
    for (std::size_t g = 0; g < girls_.size(); ++g) {
        for (std::size_t p = 0; p < girls_[g].photos.size(); ++p) {
            if (girls_[g].photos[p].cover) unlocked_[g][p] = true;
        }
    }
    female_ = false; // the title has no player: the PC's default (male)

    // Where the layout put the thumbnails and alternate buttons.
    scene_.update();
    for (int i = 0; i < kMaxThumbs; ++i) scene_.screen_position(n_.thumbs[i], &thumb_pos_[i][0], &thumb_pos_[i][1]);
    for (int i = 0; i < 4; ++i) scene_.screen_position(n_.alts[i], &alt_pos_[i][0], &alt_pos_[i][1]);

    active_ = true;
    closing_ = close_request_ = false;
    pressed_ = -1;
    was_touching_ = true; // the touch that opened it doesn't press anything here
    loaded_node_ = -1;
    loaded_.clear();
    wanted_.clear();
    int first = 0;
    for (std::size_t g = 0; g < girls_.size(); ++g) {
        if (std::find(unlocked_[g].begin(), unlocked_[g].end(), true) != unlocked_[g].end()) {
            first = static_cast<int>(g);
            break;
        }
    }
    show_page(first);
    between_frames();
    // In from black, as the PC's gallery fades its cover.
    fade_ = 1;
    const float zero = 0;
    tweens_.to(&fade_, 1, &zero, params(0.25f, Ease::Linear));
    if (sounds_) sounds_->play_ui("UIPhotoGallery.openSound"); // as the PC's gallery opens
    platform::log("gallery: %d girls", static_cast<int>(girls_.size()));
    return true;
}

void GalleryScreen::close() {
    tweens_.kill_all();
    looks_.release();
    scene_.unload();
    girls_.clear();
    photo_nodes_.clear();
    unlocked_.clear();
    active_ = false;
    loaded_node_ = -1;
    loaded_.clear();
    wanted_.clear();
}

bool GalleryScreen::take_close_request() {
    const bool r = close_request_;
    close_request_ = false;
    return r;
}

// ---- Pages, photos, alternates --------------------------------------------------

int GalleryScreen::photo_count(int g) const {
    // The bonus photos come last; they show only uncensored.
    int n = 0;
    for (const GalleryPhoto& p : girls_[static_cast<std::size_t>(g)].photos) n += p.bonus && censored_ ? 0 : 1;
    return n > kMaxThumbs ? kMaxThumbs : n;
}

bool GalleryScreen::photo_unlocked(int g, int p) const {
    return g >= 0 && g < static_cast<int>(unlocked_.size()) && p >= 0 &&
           p < static_cast<int>(unlocked_[static_cast<std::size_t>(g)].size()) &&
           unlocked_[static_cast<std::size_t>(g)][static_cast<std::size_t>(p)];
}

int GalleryScreen::alt_buttons(int g, int p) const {
    // As the PC's gallery: alternates only uncensored; a female
    // player has half (Mathf.RoundToInt(num / 2), an integer division first).
    if (g < 0 || p < 0) return 0;
    const GalleryPhoto& ph = girls_[static_cast<std::size_t>(g)].photos[static_cast<std::size_t>(p)];
    if (!ph.has_alts || censored_) return 0;
    return female_ ? ph.alt_count / 2 : ph.alt_count;
}

void GalleryScreen::show_page(int g) {
    if (active_ && g != girl_) platform::log("gallery: %s", girls_[static_cast<std::size_t>(g)].name.c_str());
    girl_ = g;
    const GalleryGirl& girl = girls_[static_cast<std::size_t>(g)];
    scene_.set_text(n_.name, girl.name.c_str());
    const int count = photo_count(g);
    const float factor = count > 4 ? kThumbFive / kThumbSize : 1.0f;
    for (int k = 0; k < kMaxThumbs; ++k) {
        const int node = n_.thumbs[k];
        scene_.set_hidden(node, k >= count);
        if (k >= count) continue;
        // One photo (a page of its own): in the middle, at the four-photo size.
        const float tx = count == 1 ? 160.0f : count > 4 ? thumb_pos_[k][0] : kFour[k][0];
        const float ty = count == 1 ? 100.0f : count > 4 ? thumb_pos_[k][1] : kFour[k][1];
        NodeAnim* a = scene_.anim(node);
        thumb_at_[k][0] = tx;
        thumb_at_[k][1] = ty;
        a->ox = tx - thumb_pos_[k][0];
        a->oy = ty - thumb_pos_[k][1];
        a->sx = a->sy = factor;
        looks_.set_base_scale(node, factor, factor);
        const GalleryPhoto& ph = girl.photos[static_cast<std::size_t>(k)];
        const bool open = photo_unlocked(g, k);
        // As the PC's thumbnails: the censored thumbnail for a photo with
        // alternates in a censored save; locked: the "none" thumbnail, disabled.
        std::string thumb = "cg_photo_thumb_none";
        if (open && !ph.thumbs.empty()) {
            thumb = ph.has_alts && censored_ && ph.thumbs.size() > 1 ? ph.thumbs[1] : ph.thumbs[0];
        }
        if (!scene_.set_sprite(node, thumb.c_str())) platform::log("gallery: no thumbnail %s", thumb.c_str());
        looks_.set_enabled(node, open);
    }
    int first = -1;
    for (int k = 0; k < count && first < 0; ++k) {
        if (photo_unlocked(g, k)) first = k;
    }
    // Another girl's photos: hidden until hers load (between frames).
    for (int i : photo_nodes_) scene_.set_hidden(i, true);
    choose(first);
}

void GalleryScreen::choose(int p) {
    photo_ = p;
    const int num = alt_buttons(girl_, p);
    alt_ = num > 0 ? num - 1 : 0; // the PC opens on the last alternate
    show_alt(alt_);
}

void GalleryScreen::show_alt(int alt) {
    const int num = alt_buttons(girl_, photo_);
    int index = 0;
    if (num > 0) {
        index = alt < 0 ? 0 : (alt > num - 1 ? num - 1 : alt);
        if (female_ && index != 0) index = 2; // as the PC
    }
    alt_ = index;
    for (int i = 0; i < 4; ++i) {
        const int b = n_.alts[i];
        const bool shown = num > 1 && i < num;
        scene_.set_hidden(b, !shown);
        if (!shown) continue;
        NodeAnim* a = scene_.anim(b);
        a->ox = kAltRight - kAltStep * static_cast<float>(num - 1 - i) - alt_pos_[i][0];
        a->oy = kAltY - alt_pos_[i][1];
        looks_.set_enabled(b, i != index); // the PC disables the one showing
    }
    const int node = photo_node(girl_);
    if (photo_ < 0 || node < 0) {
        scene_.set_hidden(node, true);
        wanted_.clear();
        return;
    }
    const GalleryPhoto& ph = girls_[static_cast<std::size_t>(girl_)].photos[static_cast<std::size_t>(photo_)];
    wanted_ = ph.full[static_cast<std::size_t>(index) < ph.full.size() ? static_cast<std::size_t>(index) : 0];
    if (loaded_node_ != node || loaded_ != wanted_) {
        scene_.set_hidden(node, true); // until it loads, between frames
        return;
    }
    if (!scene_.set_sprite(node, wanted_.c_str())) platform::log("gallery: no photo %s", wanted_.c_str());
    scene_.set_hidden(node, false);
}

void GalleryScreen::step_girl(int dir) {
    if (sounds_) sounds_->play_ui("UIPhotoGallery.flipSound"); // as the PC's next / previous
    const int n = static_cast<int>(girls_.size());
    show_page((girl_ + dir + n) % n);
}

void GalleryScreen::step_row(int dir) {
    if (photo_ < 0) return;
    const int count = photo_count(girl_);
    const float x = thumb_at_[photo_][0], y = thumb_at_[photo_][1];
    int best = -1;
    float best_dy = 0, best_dx = 0;
    for (int k = 0; k < count; ++k) {
        if (k == photo_ || !photo_unlocked(girl_, k)) continue;
        const float dy = (thumb_at_[k][1] - y) * static_cast<float>(dir);
        if (dy < 1) continue; // not in that direction
        const float dx = thumb_at_[k][0] > x ? thumb_at_[k][0] - x : x - thumb_at_[k][0];
        if (best < 0 || dy < best_dy - 1 || (dy < best_dy + 1 && dx < best_dx)) {
            best = k;
            best_dy = dy;
            best_dx = dx;
        }
    }
    if (best >= 0) choose(best);
}

void GalleryScreen::step_photo(int dir) {
    // Left / right keep to the row; at its end, the girl before or after, the
    // photo in that row at the side it comes in from (as the phone's pages).
    const int count = photo_count(girl_);
    if (photo_ >= 0) {
        const float x = thumb_at_[photo_][0], y = thumb_at_[photo_][1];
        int best = -1;
        float best_dx = 0;
        for (int k = 0; k < count; ++k) {
            if (k == photo_ || !photo_unlocked(girl_, k)) continue;
            const float dx = (thumb_at_[k][0] - x) * static_cast<float>(dir);
            const float dy = thumb_at_[k][1] > y ? thumb_at_[k][1] - y : y - thumb_at_[k][1];
            if (dx < 1 || dy > 1) continue; // not in that direction, or another row
            if (best < 0 || dx < best_dx) best = k, best_dx = dx;
        }
        if (best >= 0) {
            choose(best);
            return;
        }
    }
    const float row_y = photo_ >= 0 ? thumb_at_[photo_][1] : 0;
    const bool had = photo_ >= 0;
    step_girl(dir);
    const int n = photo_count(girl_);
    int best = -1;
    float best_dy = 0, best_x = 0;
    for (int k = 0; k < n; ++k) {
        if (!photo_unlocked(girl_, k)) continue;
        const float dy = had ? (thumb_at_[k][1] > row_y ? thumb_at_[k][1] - row_y : row_y - thumb_at_[k][1]) : 0;
        const float x = thumb_at_[k][0];
        if (best < 0 || dy < best_dy - 1 || (dy < best_dy + 1 && (dir > 0 ? x < best_x : x > best_x))) {
            best = k, best_dy = dy, best_x = x;
        }
    }
    if (best >= 0) choose(best);
}

void GalleryScreen::between_frames() {
    // Only the photo on screen is in memory (about 1 MB on New 3DS).
    const int node = photo_node(girl_);
    if (!active_ || wanted_.empty() || (loaded_node_ == node && loaded_ == wanted_)) return;
    scene_.unload_lazy(loaded_node_);
    loaded_node_ = -1;
    loaded_.clear();
    char error[160] = "";
    if (!scene_.load_lazy(node, wanted_.c_str(), error, sizeof error)) {
        platform::log("gallery: %s", error);
        wanted_.clear(); // don't try again every frame
        return;
    }
    loaded_node_ = node;
    loaded_ = wanted_;
    if (settings_->layers_3d) scene_.free_depth_mesh(node); // (3D Style Layers: flat)
    else scene_.load_depth_mesh(node, wanted_.c_str()); // (3D: bent by its depth; none, flat)
    platform::log("gallery: photo %s", loaded_.c_str());
    show_alt(alt_);
}

// ---- Input ---------------------------------------------------------------------

void GalleryScreen::press(int b) {
    if (sounds_) sounds_->play_sound(scene_.node_sound(b, formats::NodeSoundKind::ButtonClick));
    for (int k = 0; k < kMaxThumbs; ++k) {
        if (b == n_.thumbs[k] && photo_unlocked(girl_, k)) choose(k);
    }
    for (int i = 0; i < 4; ++i) {
        if (b == n_.alts[i]) show_alt(i);
    }
    if (b == n_.back) step_girl(-1);
    if (b == n_.forward) step_girl(1);
    if (b == n_.close && !closing_) {
        closing_ = true;
        if (sounds_) sounds_->play_ui("UIPhotoGallery.closeSound");
        const float one = 1;
        tweens_.to(&fade_, 1, &one, params(0.25f, Ease::Linear));
    }
}

void GalleryScreen::handle_touch(const input::State& in) {
    static float last_x = 0, last_y = 0;
    const bool down = in.touch.down;
    if (down) {
        last_x = in.touch.x;
        last_y = in.touch.y;
    }
    if (down && !was_touching_) {
        const int b = scene_.hit_test(gfx::Screen::Bottom, last_x, last_y);
        if (b >= 0 && !looks_.disabled(b)) {
            pressed_ = b;
            looks_.apply(b, ButtonState::Down);
        }
    } else if (!down && was_touching_ && pressed_ >= 0) {
        const int b = pressed_;
        pressed_ = -1;
        looks_.apply(b, looks_.disabled(b) ? ButtonState::Disabled : ButtonState::Normal);
        // Counts when released over the same button (the PC's click).
        if (scene_.hit_test(gfx::Screen::Bottom, last_x, last_y) == b && !looks_.disabled(b)) press(b);
    }
    was_touching_ = down;
}

void GalleryScreen::update(float dt, const input::State& in) {
    if (!active_) return;
    // (Walked once a frame after the logic, run.cpp.)
    if (!closing_) {
        handle_touch(in);
        if (in.pressed & input::kB) press(n_.close);
        if (in.pressed & input::kL) step_girl(-1);
        if (in.pressed & input::kR) step_girl(1);
        if (in.pressed & input::kLeft) step_photo(-1);
        if (in.pressed & input::kRight) step_photo(1);
        if (in.pressed & input::kUp) step_row(-1);
        if (in.pressed & input::kDown) step_row(1);
        if (in.pressed & input::kY) {
            const int num = alt_buttons(girl_, photo_);
            if (num > 1) show_alt((alt_ + 1) % num);
        }
    }
    tweens_.update(dt);
    if (closing_ && fade_ >= 0.999f) close_request_ = true;
}

void GalleryScreen::draw(gfx::Screen screen) {
    if (!active_) return;
    scene_.draw(screen);
    if (screen == gfx::Screen::Bottom && photo_ >= 0 && photo_ < kMaxThumbs) {
        // The chosen thumbnail's pale frame, just outside its edges.
        const int node = n_.thumbs[photo_];
        float x = 0, y = 0;
        scene_.screen_position(node, &x, &y);
        const NodeAnim* a = scene_.anim(node);
        const float s = (gfx::kBottomWidth / 1200.0f) * kThumbSize * a->sx;
        const float hw = kThumbW * s / 2, hh = kThumbH * s / 2;
        gfx::fill_rect(x - hw - kFrame, y - hh - kFrame, 2 * hw + 2 * kFrame, kFrame, kFrameColor);
        gfx::fill_rect(x - hw - kFrame, y + hh, 2 * hw + 2 * kFrame, kFrame, kFrameColor);
        gfx::fill_rect(x - hw - kFrame, y - hh, kFrame, 2 * hh, kFrameColor);
        gfx::fill_rect(x + hw, y - hh, kFrame, 2 * hh, kFrameColor);
    }
    if (fade_ > 0.001f) {
        const float w = gfx::screen_width(screen);
        gfx::fill_rect(0, 0, w, gfx::kScreenHeight, {0, 0, 0, static_cast<std::uint8_t>(fade_ * 255 + 0.5f)});
    }
}

} // namespace nectar::core
