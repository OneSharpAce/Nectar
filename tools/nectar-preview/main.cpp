// nectar-preview: renders a converted scene on both 3DS screens to PNG,
// through the same core code the console runs (preview backend).
//
//   nectar-preview [--root dir] [--scene title] [--layout file]
//                  [--console old|new|2ds] [--out file.png] [--hide name]...
//
// --root: the folder holding content/ (default work/t2, where
//         tools/convert-content.ps1 writes content/).
// --layout: default layouts/<scene>.txt (run from the repo). Changing
//         `pos`/`move`/`hide` needs no reconvert; `scale` and `view` do
//         (they change texture sizes).
// --console: old = Old 3DS 800px, new = New 3DS 800px, 2ds = original 2DS 400px.
// --hide: hide the first node with this name, or the node at this path
//         (with a '/'), and its children, to show one state of a screen
//         (e.g. the save picker without the prompt).
// --out: default work/preview/current/<scene>/<scene>-<console>.png. Also writes
//         -top.png and -bottom.png beside it (the name without .png, then
//         those), at the screens' own pixels.
// --content: the folder under --root the scene loads from (default content).
// --overlay scene: a second scene drawn over the first on both screens (the
//         PC adds some prefabs at runtime, like the phone's Settings app on
//         the title's settings panel). Its own --overlay-layout (default
//         layouts/<scene>.txt), --overlay-content (folder under --root,
//         default content-<scene>) and --overlay-hide name...
// --sprite path=name / --text path=string: what game code would set, to show
//         another state (the phone's other apps).
// --lazy path=key:sprite[:collection]: a lazy sprite's sheet loaded by its
//         key (in that collection) and the sprite set, as game code does (a
//         date's grid art, a place's background).
// --eye shift: the top screen drawn for one eye of the 3D slider (scene
//         depth=; +slider the left eye, -slider the right).
// --mod id: the girls' art from that texture mod's sheets (+<id>), as the game
//         loads it with Mods On (e.g. nude_during_sex_ea).
// --girl-look hairstyle,outfit[,flags]: the girls' look (b bonus round, u its
//         underwear off, n nude, d Kyu's disguise, x both extras).
// --layers-out prefix: the main girl's picture and each piece's coverage as
//         PNGs, and her art back to front, for tools/girl-depth (then exits).
// --girl-3d: the girls in 3D as one picture each, as the game draws them
//         (layouts/girl-depth/<girl>.txt; with --eye).
// --hud-ceiling: with --girl-3d, the HUD drawn over them as a depth ceiling
//         (core::set_hud_depth_ceiling, as the game sets it).
// --color path=RRGGBBAA: a colour override, as game code sets one.
// --menu Menu|Offer: START's box or the title's HuniePop3DS offer open
//         (core/quit_menu), with both screens' dim, as the game draws it.
// --backdrop-top / --backdrop-bottom file.tex: drawn first, behind the scene
//         (a console screenshot, for what the preview doesn't draw).
// --pos name, --z name, --hit x,y: where a node is drawn, its depth, the
//         button under a point (printed).
// --traits page[:offset]: the Traits app as the game lays it out
//         (core/traits_app.h), sample levels; offset: a swipe (px).
// --profile girl:tab:page[:offset[:flags]]: her profile page as the game
//         fills and lays it out (core/profile_app.h), from the content's
//         girls, items and photos and a sample save (3 hearts; details 4 and
//         9 unknown; every other collection item; hairstyles 0-2 and outfits
//         0-1 unlocked; photos 1, 2, 4 and her added one earned). tab:
//         preferences, details, collection, style, photos; offset: a swipe
//         (px); flags: c censored, h details hidden (a quiz), n nothing earned,
//         a photo's index and v: that photo open (its variant buttons).

#include "nectar/converter/png.h"
#include "nectar/core/gift_column.h"
#include "nectar/core/save_store.h"
#include "nectar/core/settings.h"
#include "nectar/core/settings_app.h"
#include "nectar/core/tween.h"
#include "nectar/core/item_bubble.h"
#include "nectar/core/messages_app.h"
#include "nectar/core/button_looks.h"
#include "nectar/core/gallery_screen.h"
#include "nectar/core/girl.h"
#include "nectar/core/profile_app.h"
#include "nectar/core/quit_menu.h"
#include "nectar/core/traits_app.h"
#include "nectar/core/tween.h"
#include "nectar/core/girl_finder_app.h"
#include "nectar/core/scene.h"
#include "nectar/platform/gfx.h"
#include "nectar/platform/platform.h"
#include "nectar/platform/preview.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

namespace gfx = nectar::gfx;

namespace {

bool read_text(const std::string& path, std::string* out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out->append(buf, n);
    std::fclose(f);
    return true;
}

// Nearest-neighbour copy of `src` into `dst` at (x, y), scaled sx x sy.
void place(const nectar::preview::Framebuffer& src, int sx, int sy, std::vector<std::uint8_t>* dst, int dst_w,
           int x0, int y0) {
    for (int y = 0; y < src.height * sy; ++y) {
        for (int x = 0; x < src.width * sx; ++x) {
            const std::uint8_t* s = src.rgba + (static_cast<std::size_t>(y / sy) * src.width + x / sx) * 4;
            std::uint8_t* d = dst->data() + (static_cast<std::size_t>(y0 + y) * dst_w + x0 + x) * 4;
            std::copy(s, s + 4, d);
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    std::string root = "work/t2/", scene = "title", layout, console = "old", out;
    std::vector<std::string> rects, hide, overlay_hide, zs, set_zs, hits, poss, sprites, texts, alphas, colors, flips, rots, shows, unhides;
    std::vector<std::string> hide_prefixes;
    std::vector<std::string> lazies; // path=key:sprite[:collection] (game code's load_lazy then set_sprite)
    float eye = 0;                    // --eye
    std::string layers_out;               // --layers-out prefix (tools/girl-depth)
    std::string girl_look;                // --girl-look hairstyle,outfit[,flags]
    std::string girl_mod;                 // --mod id: the girls' art from the mod's sheets
    bool hud_ceiling = false;             // --hud-ceiling
    bool girl_3d = false;                 // --girl-3d: the girls in 3D as one picture each (the game's code)
    std::string bubble; // x0,y0,x1,y1,ax,ay: the item bubble, laid out by the game's own code
    int messages = -1;  // the Messages app with the first N texts of messages.txt (the game's code)
    float scroll = 0;   // and scrolled this far (its units)
    std::string photo;  // <collection>.<sprite>: the Messages photo viewer's photo (the gallery's sheet)
    std::string finder_layout; // fit | scroll[:units] | labels[:units] | pages[:page]
    std::string profile; // girl:tab:page[:offset[:flags]] (the game's code)
    std::string traits;  // page[:offset] (the game's code, sample levels)
    std::string app_color;
    std::string gift_column; // phone|none[,left]: the date gifts' column placed by core/gift_column.h
    std::string menu_prefix; // Menu or Offer: that box open (core/quit_menu), as START or the title's offer opens it
    std::string settings_page; // frame[,code][,nomod]: the title's Settings on that frame's page (the game's SettingsApp)
    std::string backdrop_top, backdrop_bottom; // .tex files drawn first, behind the scene
    std::string finder; // the Girl Finder (the game's code): a letter per girl id 1..12, m met, c current,
                        // o out of town, a asleep, u heard of, - unknown; a leading ! for "not a good time"
    std::string overlay, overlay_layout, overlay_content, content;
    std::string girl_name, alt_girl_name; // --girl / --alt-girl <name>: drawn as the game draws them (core/girl)
    for (int i = 1; i + 1 < argc; i += 2) {
        std::string k = argv[i], v = argv[i + 1];
        if (k == "--root") root = v + "/";
        else if (k == "--scene") scene = v;
        else if (k == "--layout") layout = v;
        else if (k == "--console") console = v;
        else if (k == "--out") out = v;
        else if (k == "--hide") hide.push_back(v);
        else if (k == "--hide-prefix") hide_prefixes.push_back(v); // every node whose name starts so (the pools game code hides)
        else if (k == "--z") zs.push_back(v);
        else if (k == "--set-z") set_zs.push_back(v); // path=z: its own z (a->z, as game code sets it: the 3D draw order)
        else if (k == "--hit") hits.push_back(v);
        else if (k == "--pos") poss.push_back(v);
        else if (k == "--rect") rects.push_back(v); // a node's and its button's rectangle (px)
        else if (k == "--sprite") sprites.push_back(v); // path=sprite (game code's set_sprite)
        else if (k == "--lazy") lazies.push_back(v);    // path=key:sprite[:collection] (a lazy sheet loaded, then its sprite set)
        else if (k == "--layers-out") layers_out = v;
        else if (k == "--girl-look") girl_look = v;
        else if (k == "--girl-3d") { girl_3d = true; --i; }
        else if (k == "--hud-ceiling") { hud_ceiling = true; --i; }
        else if (k == "--eye") eye = std::strtof(v.c_str(), nullptr); // the 3D slider's eye (Scene::set_eye_shift)
        else if (k == "--text") texts.push_back(v);     // path=text
        else if (k == "--backdrop-top") backdrop_top = v;       // a .tex
        else if (k == "--backdrop-bottom") backdrop_bottom = v;
        else if (k == "--unhide") unhides.push_back(v); // path: a layout-hidden node shown, as game code shows it
        else if (k == "--alpha") alphas.push_back(v);   // path=0..1 (the node's alpha, as game code sets it)
        else if (k == "--show") shows.push_back(v);     // path: made active (a node the game turns on, e.g. her speech bubble)
        else if (k == "--color") colors.push_back(v);   // path=RRGGBBAA (a colour override, as game code sets it)
        else if (k == "--gift-column") gift_column = v; // phone|none[,left] (the game's core/gift_column.h)
        else if (k == "--menu") menu_prefix = v;
        else if (k == "--settings") settings_page = v;     // frame[,code][,nomod] (the game's SettingsApp, on the title)
        else if (k == "--app-color") app_color = v;     // #rrggbb: the phone app's colour (PhoneAppColor, as the game tints it)
        else if (k == "--flipy") flips.push_back(v);    // name: mirrored top to bottom (a->sy negated, as game code does)
        else if (k == "--rot") rots.push_back(v);       // name=degrees (a->rotation, as game code sets it)
        else if (k == "--bubble") bubble = v;
        else if (k == "--messages") messages = std::atoi(v.c_str());
        else if (k == "--scroll") scroll = std::strtof(v.c_str(), nullptr);
        else if (k == "--photo") photo = v;
        else if (k == "--girl") girl_name = v;         // her, in her met look (Stage/Girl)
        else if (k == "--mod") girl_mod = v;           // the texture mod's art for the girls (a mods id, e.g. nude_during_sex_ea; Scene::set_mod, as the game's Mods On)
        else if (k == "--alt-girl") alt_girl_name = v; // the alt girl, mirrored at the left (Stage/AltGirl; two-girl scenes)
        else if (k == "--finder") finder = v;
        else if (k == "--profile") profile = v;
        else if (k == "--traits") traits = v;
        else if (k == "--snap") { nectar::core::Scene::set_snap_text(true); --i; } // each line on whole pixels
        else if (k == "--finder-layout") finder_layout = v;
        else if (k == "--content") content = v;
        else if (k == "--overlay") overlay = v;
        else if (k == "--overlay-layout") overlay_layout = v;
        else if (k == "--overlay-content") overlay_content = v;
        else if (k == "--overlay-hide") overlay_hide.push_back(v);
        else {
            std::fprintf(stderr, "unknown option %s\n", k.c_str());
            return 2;
        }
    }
    if (console != "old" && console != "new" && console != "2ds") {
        std::fprintf(stderr, "--console is old, new or 2ds\n");
        return 2;
    }
    if (layout.empty()) layout = "layouts/" + scene + ".txt";
    if (out.empty()) out = "work/preview/current/" + scene + "/" + scene + "-" + console + ".png";

    std::string layout_text;
    if (!read_text(layout, &layout_text)) {
        std::fprintf(stderr, "can't read %s\n", layout.c_str());
        return 1;
    }

    nectar::platform::Options options;
    options.root = root.c_str();
    options.new_model = console == "new";
    options.wide_top = console != "2ds";
    if (!nectar::platform::init(options)) return 1;
    gfx::set_top_wide(options.wide_top);

    if (!content.empty()) nectar::core::Scene::set_content_dir(content.c_str());
    nectar::core::Scene s;
    char error[256] = "";
    if (!s.load(scene.c_str(), layout_text.data(), layout_text.size(), error, sizeof error)) {
        std::fprintf(stderr, "%s\n", error);
        return 1;
    }

    nectar::core::QuitMenu menu;
    if (!menu_prefix.empty()) {
        nectar::core::QuitMenu::hide_pieces(&s);
        if (!menu.open(&s, menu_prefix.c_str())) {
            std::fprintf(stderr, "--menu: no %sBubbleL/R in the scene\n", menu_prefix.c_str());
            return 1;
        }
    }
    for (const std::string& p : hide_prefixes) {
        for (int n = 0; n < s.node_count(); ++n) {
            const char* name = s.node_name(n);
            if (name && std::strncmp(name, p.c_str(), p.size()) == 0) s.set_hidden(n, true);
        }
    }
    for (const std::string& h : hide) {
        // A name, or a path from under the root (with a '/').
        int node = h.find('/') != std::string::npos ? s.find_path(h.c_str()) : s.find(h.c_str());
        if (node < 0) {
            std::fprintf(stderr, "--hide: no node %s\n", h.c_str());
            return 1;
        }
        s.set_hidden(node, true);
    }

    // --gift-column: the date gifts' column as the game places it (with the
    // phone slot on top, or the gifts alone before the HunieBee is unlocked).
    if (!gift_column.empty()) {
        namespace gc = nectar::core::gift_column;
        const bool phone = gift_column.rfind("phone", 0) == 0, left = gift_column.find(",left") != std::string::npos;
        const float x = gc::x(left);
        for (int k = 0; k < gc::kGifts; ++k) {
            char path[96];
            std::snprintf(path, sizeof path, "GirlUI/GirlStatsUI/GirlUIItems/GirlUIItem%d", k);
            s.set_place(s.find_path(path), x, gc::gift_y(k, phone), gc::kScale);
        }
        s.set_place(s.find_path("PhoneSlotBack"), x - 19.6f, gc::kTop - 19.6f, 1.75f);
        s.set_place(s.find_path("PhoneSlotIcon"), x - 10.5f, gc::kTop - 13.0f, 3.75f);
        s.set_hidden(s.find_path("PhoneSlotBack"), !phone);
        s.set_hidden(s.find_path("PhoneSlotIcon"), !phone);
    }

    // --settings: the title's Settings panel as the game shows it, the
    // game's own SettingsApp laying out the page of that frame (its number in
    // SettingsApp::Frame); ",code" with the hidden menus' code entered,
    // ",nomod" without a texture mod converted.
    static nectar::core::Settings mock_settings;
    static nectar::core::SaveStore mock_store;
    static nectar::core::Tweens mock_tweens;
    static nectar::core::ButtonLooks mock_looks;
    static nectar::core::SettingsApp mock_app;
    if (!settings_page.empty()) {
        namespace nc = nectar::core;
        const bool code = settings_page.find(",code") != std::string::npos;
        const bool mod = settings_page.find(",nomod") == std::string::npos;
        nc::load_content_mod(mod ? nc::Scene::content_dir() : "no-content-mod");
        mock_settings.hidden_menus_always = code;
        char serr[256] = "";
        if (!mock_looks.init(&s, &mock_tweens) ||
            !mock_app.bind(&s, &mock_looks, &mock_settings, &mock_store, nc::SettingsApp::Where::Title, s.find("SettingsArrowLeft"),
                           s.find("SettingsArrowRight"), s.find("SettingsReloadNote"), serr, sizeof serr)) {
            std::fprintf(stderr, "--settings: %s\n", serr[0] ? serr : "can't bind the Settings app");
            return 1;
        }
        s.set_hidden(s.find("LoadScreenSettings"), false);
        mock_app.set_note_allowed(true);
        mock_app.open();
        mock_app.show_frame(std::atoi(settings_page.c_str()));
        mock_app.refresh();
        std::printf("settings: page of frame %d (%d, %s)\n", mock_app.frame(), std::atoi(settings_page.c_str()),
                    mod ? "the mod" : "no mod");
    }

    // --lazy: a lazy sprite's sheet loaded by its key, then its sprite set, as
    // game code does (PuzzleView: the date's grid art by the place's key).
    for (const std::string& a : lazies) {
        const std::size_t eq = a.find('='), colon = a.find(':', eq == std::string::npos ? 0 : eq);
        const std::size_t colon2 = colon == std::string::npos ? colon : a.find(':', colon + 1);
        const int node = eq == std::string::npos ? -1 : s.find_path(a.substr(0, eq).c_str());
        const std::string collection = colon2 == std::string::npos ? std::string() : a.substr(colon2 + 1);
        const std::string sprite = a.substr(colon + 1, colon2 == std::string::npos ? std::string::npos : colon2 - colon - 1);
        char lerr[256] = "";
        if (node < 0 || colon == std::string::npos ||
            !s.load_lazy(node, a.substr(eq + 1, colon - eq - 1).c_str(), lerr, sizeof lerr, collection.empty() ? nullptr : collection.c_str()) ||
            !s.set_sprite(node, sprite.c_str())) {
            std::fprintf(stderr, "--lazy %s: %s\n", a.c_str(), lerr[0] ? lerr : "no node, or no such sprite");
            return 1;
        }
    }

    // --sprite / --text: what game code would set (another state to show).
    for (int pass = 0; pass < 2; ++pass) {
        for (const std::string& a : pass == 0 ? sprites : texts) {
            const std::size_t eq = a.find('=');
            const int node = eq == std::string::npos ? -1 : s.find_path(a.substr(0, eq).c_str());
            if (node < 0) {
                std::fprintf(stderr, "%s: no node %s\n", pass == 0 ? "--sprite" : "--text", a.c_str());
                return 1;
            }
            if (pass == 0) s.set_sprite(node, a.substr(eq + 1).c_str());
            else s.set_text(node, a.substr(eq + 1).c_str());
        }
    }

    // The phone app's colour: PhoneAppColor tinted so its light middle
    // (#f1eee7) becomes it, as LocationScreen::show_app does.
    if (!app_color.empty()) {
        unsigned rgb = 0;
        std::sscanf(app_color.c_str() + (app_color[0] == '#' ? 1 : 0), "%x", &rgb);
        const unsigned want[3] = {rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255}, base[3] = {0xf1, 0xee, 0xe7};
        std::uint8_t t[3];
        for (int k = 0; k < 3; ++k) t[k] = static_cast<std::uint8_t>(std::min(255u, (want[k] * 255 + base[k] / 2) / base[k]));
        s.set_color_override(s.find("PhoneAppColor"), gfx::Color{t[0], t[1], t[2], 255});
    }

    for (const std::string& p : shows) {
        const int node = s.find_path(p.c_str());
        if (node < 0) {
            std::fprintf(stderr, "--show: no node %s\n", p.c_str());
            return 1;
        }
        s.set_active(node, true);
    }
    for (const std::string& p : unhides) {
        const int node = s.find_path(p.c_str());
        if (node < 0) {
            std::fprintf(stderr, "--unhide: no node %s\n", p.c_str());
            return 1;
        }
        s.set_hidden(node, false);
    }
    for (const std::string& a : alphas) {
        const std::size_t eq = a.find('=');
        const int node = eq == std::string::npos ? -1 : s.find_path(a.substr(0, eq).c_str());
        if (node < 0) {
            std::fprintf(stderr, "--alpha: no node %s\n", a.c_str());
            return 1;
        }
        if (nectar::core::NodeAnim* n = s.anim(node)) n->alpha = std::strtof(a.substr(eq + 1).c_str(), nullptr);
    }

    for (const std::string& c : colors) {
        const std::size_t eq = c.find('=');
        const int node = eq == std::string::npos ? -1 : s.find_path(c.substr(0, eq).c_str());
        if (node < 0) {
            std::fprintf(stderr, "--color: no node %s\n", c.c_str());
            return 1;
        }
        const unsigned long v = std::strtoul(c.substr(eq + 1).c_str(), nullptr, 16);
        s.set_color_override(node, gfx::Color{static_cast<std::uint8_t>(v >> 24), static_cast<std::uint8_t>(v >> 16),
                                              static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v)});
    }

    for (const std::string& r : rots) {
        const std::size_t eq = r.find('=');
        const std::string name = r.substr(0, eq);
        const int node = name.find('/') != std::string::npos ? s.find_path(name.c_str()) : s.find(name.c_str());
        if (nectar::core::NodeAnim* n = s.anim(node)) n->rotation = std::strtof(r.substr(eq + 1).c_str(), nullptr) * 3.14159265f / 180.0f;
    }
    for (const std::string& r : set_zs) {
        const std::size_t eq = r.find('=');
        const std::string name = r.substr(0, eq);
        const int node = name.find('/') != std::string::npos ? s.find_path(name.c_str()) : s.find(name.c_str());
        nectar::core::NodeAnim* n = s.anim(node);
        if (!n) {
            std::fprintf(stderr, "--set-z: no node %s\n", name.c_str());
            return 1;
        }
        n->z = std::strtof(r.substr(eq + 1).c_str(), nullptr);
    }
    for (const std::string& f : flips) {
        const int node = f.find('/') != std::string::npos ? s.find_path(f.c_str()) : s.find(f.c_str());
        if (nectar::core::NodeAnim* n = s.anim(node)) n->sy = -n->sy;
    }

    // The item bubble as the game lays it out (core/item_bubble.h), pointing at
    // x0..x1, y0..y1 with its tail at (ax, ay); its labels from --text.
    nectar::core::ItemBubble item_bubble;
    if (!bubble.empty()) {
        // (A 7th value, 1: left only, as a date's column has it, 2: right only;
        // an 8th: the top limit beside it.)
        float r[8] = {};
        std::sscanf(bubble.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f", &r[0], &r[1], &r[2], &r[3], &r[4], &r[5], &r[6], &r[7]);
        if (!item_bubble.bind(&s)) {
            std::fprintf(stderr, "--bubble: no item bubble in this scene (convert again)\n");
            return 1;
        }
        item_bubble.set_hidden(false);
        item_bubble.set_top_limit(r[7]);
        item_bubble.layout(r[0], r[1], r[2], r[3], r[4], r[5], r[6] == 1, r[6] == 2);
        item_bubble.place(1, 1);
        for (int node : {item_bubble.name_label(), item_bubble.type_label(), item_bubble.desc_label(), item_bubble.value_label()}) {
            float l = 0, r = 0, h = 0;
            s.text_extent(node, &l, &r, &h);
            std::printf("bubble: %s ink %.1f..%.1f, %.1f high, %d lines\n", s.node_name(node), l, r, h, s.text_lines(node));
        }
        static const char* const kSides[] = {"above", "below", "right", "left"};
        std::printf("bubble: %s\n", kSides[static_cast<int>(item_bubble.side())]);
    }

    // The Messages app as the game fills it (core/messages_app.h): the first N
    // texts of content/messages.txt, the first two unread, times made up.
    nectar::core::MessagesApp messages_app;
    if (messages >= 0) {
        if (!messages_app.bind(&s)) {
            std::fprintf(stderr, "--messages: no Messages app in this scene (convert again)\n");
            return 1;
        }
        std::string text;
        read_text(root + nectar::core::Scene::content_dir() + "/messages.txt", &text);
        std::vector<nectar::core::MessagesApp::Entry> list;
        static const char* const kWhen[4] = {"Mon 03 | Morning", "Sun 02 | Night", "Sat 01 | Evening", "Fri 07 | Afternoon"};
        std::size_t p = 0;
        while (p < text.size() && static_cast<int>(list.size()) < messages) {
            std::size_t e = text.find('\n', p);
            if (e == std::string::npos) e = text.size();
            const std::string line = text.substr(p, e - p);
            p = e + 1;
            int id = 0, sender = 0, photo = 0, index = 0;
            char first[32] = "";
            if (std::sscanf(line.c_str(), "message %d %d %d %d %31s", &id, &sender, &photo, &index, first) == 5) {
                nectar::core::MessagesApp::Entry en;
                en.sender = first;
                en.photo = photo != 0;
                en.viewed = list.size() >= 2;
                en.when = kWhen[list.size() % 4];
                list.push_back(en);
            } else if (line.rfind("text ", 0) == 0 && !list.empty()) {
                std::string t = line.substr(5);
                for (std::size_t k = 0; (k = t.find("\\n", k)) != std::string::npos;) t.replace(k, 2, "\n");
                list.back().text = t;
            }
        }
        messages_app.fill(list);
        messages_app.show(true);
        messages_app.scroll_to(scroll);
        std::printf("messages: %d, %.0f units tall\n", static_cast<int>(list.size()), messages_app.content_height());
    }

    // The Messages photo viewer's photo, loaded as the game does
    // (LocationScreen::load_photo: the gallery's sheet into MessagePhoto).
    if (!photo.empty()) {
        const int node = s.find("MessagePhoto");
        const std::size_t dot = photo.find('.');
        char perr[160] = "";
        if (node < 0 || dot == std::string::npos ||
            !s.load_lazy(node, photo.substr(dot + 1).c_str(), perr, sizeof perr, photo.substr(0, dot).c_str(), "gallery")) {
            std::fprintf(stderr, "--photo: %s\n", node < 0 ? "no MessagePhoto (convert again)" : perr);
            return 1;
        }
        s.set_sprite(node, photo.substr(dot + 1).c_str());
        s.load_depth_mesh(node, photo.substr(dot + 1).c_str()); // (with --eye: bent by its depth, layouts/depth under --root)
        s.set_hidden(node, false);
    }

    // Her and the alt girl as the game draws them (core/girl: her pieces in
    // the PC's layer containers from her own sheet, the alt girl mirrored at
    // the left as the PC's AltGirl; two-girl scenes).
    nectar::core::Girl main_girl, alt_girl;
    std::vector<nectar::core::GirlDef> girl_defs;
    nectar::core::UnityRandom girl_random(7);
    auto draw_girl = [&](const std::string& name, bool alt) -> bool {
        if (girl_defs.empty()) {
            std::string text;
            read_text(root + nectar::core::Scene::content_dir() + "/girls.txt", &text);
            nectar::core::parse_girls(text.data(), text.size(), &girl_defs);
        }
        const nectar::core::GirlDef* def = nullptr;
        for (const auto& g : girl_defs) {
            std::string n = g.name;
            for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (n == name) def = &g;
        }
        const char* flag = alt ? "--alt-girl" : "--girl";
        if (!def) {
            std::fprintf(stderr, "%s: no such girl %s\n", flag, name.c_str());
            return false;
        }
        const char* prefix = alt ? "Alt" : "";
        nectar::core::Girl& g = alt ? alt_girl : main_girl;
        char gerr[160] = "";
        const int body = s.find((std::string(prefix) + "GirlBodyArt").c_str());
        nectar::core::Scene::set_mod(girl_mod.c_str()); // (as LocationScreen: for her sheet's load only)
        const bool loaded = body >= 0 && s.load_chosen(body, def->collection.c_str(), gerr, sizeof gerr);
        nectar::core::Scene::set_mod("");
        if (!loaded || !g.bind(&s, def, gerr, sizeof gerr, prefix)) {
            std::fprintf(stderr, "%s: %s\n", flag, body < 0 ? "no girl art in this scene (convert again)" : gerr);
            return false;
        }
        g.set_flip(alt);
        nectar::core::GirlLookChoice look;
        look.met_status = 3;
        if (!girl_look.empty()) {
            // --girl-look hairstyle,outfit[,flags]: her hairstyle and outfit
            // (indexes into hers); flags b the bonus round, u its underwear
            // off, n nude, d Kyu's disguise, x both extras shown.
            int h = 0, o = 0;
            char flags[16] = "";
            std::sscanf(girl_look.c_str(), "%d,%d,%15s", &h, &o, flags);
            look.hairstyle = h;
            look.outfit = o;
            look.bonus_round = std::strchr(flags, 'b') != nullptr;
            look.underwear_off = std::strchr(flags, 'u') != nullptr;
            look.nude = std::strchr(flags, 'n') != nullptr;
            look.disguise = std::strchr(flags, 'd') != nullptr;
            look.all_extras = std::strchr(flags, 'x') != nullptr;
        }
        g.show(look, &girl_random);
        if (alt) s.set_hidden(s.find("AltGirl"), false);
        return true;
    };
    if (!girl_name.empty() && !draw_girl(girl_name, false)) return 1;
    if (!alt_girl_name.empty() && !draw_girl(alt_girl_name, true)) return 1;

    // --girl-3d: each girl's depth (layouts/girl-depth/<girl>.txt) handed to
    // the scene as LocationScreen::set_girl_depth does; drawn with --eye.
    nectar::core::GirlDepth girl_depths[2];
    if (girl_3d) {
        const std::string names[2] = {girl_name, alt_girl_name};
        const char* roots[2] = {"Girl/GirlContainer/GirlPieceContainers", "AltGirl/GirlContainer/GirlPieceContainers"};
        for (int k = 0; k < 2; ++k) {
            if (names[k].empty()) continue;
            std::string text;
            const std::string path = "layouts/girl-depth/" + names[k] + ".txt";
            if (!read_text(path, &text) || !nectar::core::parse_girl_depth(text.data(), text.size(), &girl_depths[k])) {
                std::fprintf(stderr, "--girl-3d: can't read %s\n", path.c_str());
                return 1;
            }
            s.set_composite(k, s.find_path(roots[k]), &girl_depths[k], k == 1);
        }
        if (hud_ceiling) nectar::core::set_hud_depth_ceiling(s);
    }

    // The Girl Finder as the game fills it (core/girl_finder_app.h).
    if (!finder.empty()) {
        // "girls:<spec>": the Girls app's grid instead.
        const bool girls_app = finder.rfind("girls:", 0) == 0;
        if (girls_app) finder = finder.substr(6);
        nectar::core::GirlFinderApp app;
        if (!(girls_app ? app.bind(&s, "GirlProfilesCellApp", "GirlProfilesIconsContainer", "GirlProfilesIcon") : app.bind(&s))) {
            std::fprintf(stderr, "--finder: no Girl Finder in this scene (convert again)\n");
            return 1;
        }
        static const char* const kNames[12] = {"tiffany", "aiko", "kyanna", "audrey", "lola", "nikki",
                                               "jessie", "beli", "kyu", "momo", "celeste", "venus"};
        const bool busy = finder[0] == '!';
        const std::string spec = busy ? finder.substr(1) : finder;
        nectar::core::GirlFinderApp::Entry entries[12];
        for (int i = 0; i < 12 && i < static_cast<int>(spec.size()); ++i) {
            nectar::core::GirlFinderApp::Entry& e = entries[i];
            const char c = spec[static_cast<std::size_t>(i)];
            e.name = kNames[i];
            e.shown = c != '-';
            e.unknown = c == 'u';
            e.enabled = c == 'm' || c == 'u';
            e.note = c == 'o' ? nectar::core::GirlFinderApp::Note::Out
                     : c == 'a' ? nectar::core::GirlFinderApp::Note::Asleep : nectar::core::GirlFinderApp::Note::None;
        }
        const std::string fl = finder_layout.substr(0, finder_layout.find(':'));
        const float arg = finder_layout.find(':') != std::string::npos ? std::strtof(finder_layout.substr(finder_layout.find(':') + 1).c_str(), nullptr) : 0;
        app.set_layout(fl == "scroll"   ? nectar::core::GirlFinderApp::Layout::Scroll
                       : fl == "pages"  ? nectar::core::GirlFinderApp::Layout::Pages
                       : fl == "labels" ? nectar::core::GirlFinderApp::Layout::Labels
                                        : nectar::core::GirlFinderApp::Layout::Fit);
        // Sample places for the labels (the longest names among them).
        static const char* const kPlaces[12] = {"Vinnie's Restaurant", "University Campus", "Corkscrew Carnival", "Lusties Nightclub",
                                                "Gold Falls Casino", "Turtle Bay Beach", "Dawnwood Park", "Your Bedroom",
                                                "Water Park", "Hiking Trail", "Tennis Courts", "Bourgeois Mall"};
        for (int i = 0; i < 12; ++i) entries[i].place = entries[i].note == nectar::core::GirlFinderApp::Note::None ? kPlaces[i] : "";
        app.fill(entries, busy);
        if (fl == "scroll" || fl == "labels") app.scroll_to(arg);
        if (fl == "pages") app.set_page(static_cast<int>(arg));
        app.show(true);
    }

    // Her profile as the game fills and lays it out (core/profile_app.h).
    nectar::core::Tweens tweens;
    nectar::core::ButtonLooks looks;
    nectar::core::ProfileApp profile_app;
    if (!profile.empty()) {
        std::vector<std::string> part;
        std::stringstream ps(profile);
        for (std::string w; std::getline(ps, w, ':');) part.push_back(w);
        while (part.size() < 5) part.push_back(part.size() == 3 ? "0" : "");
        static const char* const kTabs[] = {"preferences", "details", "collection", "style", "photos"};
        int tab = -1;
        for (int t = 0; t < 5; ++t) tab = part[1] == kTabs[t] ? t : tab;
        const std::string flags = part[4];
        const std::string dir = root + nectar::core::Scene::content_dir() + "/";
        std::string girls_text, items_text, photos_text, bonus_text;
        std::vector<nectar::core::GirlDef> girls;
        std::vector<nectar::core::GalleryGirl> photo_girls;
        read_text(dir + "girls.txt", &girls_text);
        read_text(dir + "items.txt", &items_text);
        read_text(dir + "photos.txt", &photos_text);
        read_text(dir + "bonus.txt", &bonus_text);
        nectar::core::parse_girls(girls_text.data(), girls_text.size(), &girls);
        nectar::core::parse_gallery_photos(photos_text.data(), photos_text.size(), &photo_girls);
        nectar::core::parse_gallery_bonus(bonus_text.data(), bonus_text.size(), &photo_girls);
        const nectar::core::GirlDef* girl = nullptr;
        for (const auto& g : girls) {
            std::string n = g.name;
            for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (n == part[0]) girl = &g;
        }
        if (!girl || tab < 0 || !looks.init(&s, &tweens) || !profile_app.bind(&s, &looks)) {
            std::fprintf(stderr, "--profile: %s\n", !girl ? "no such girl" : tab < 0 ? "no such tab" : "no profile app (convert again)");
            return 1;
        }
        nectar::core::ProfileApp::Source src;
        src.girl = girl;
        for (const auto& pg : photo_girls) {
            if (pg.id == girl->id) src.photos = &pg;
        }
        // items.txt: "item <id> <type> <subtype> <value> <icon> <name>".
        std::stringstream is(items_text);
        std::vector<std::pair<int, std::pair<int, std::string>>> items;
        for (std::string line; std::getline(is, line);) {
            int id = 0, type = 0;
            char icon[96] = "";
            if (std::sscanf(line.c_str(), "item %d %d %*d %*d %95s", &id, &type, icon) == 3) items.push_back({id, {type, icon}});
        }
        for (int id : girl->collection_items) {
            std::string icon;
            int type = -1;
            for (const auto& it : items) {
                if (it.first == id) type = it.second.first, icon = it.second.second;
            }
            src.collection_icons.push_back(icon);
            src.collection_types.push_back(type);
        }
        const bool none = flags.find('n') != std::string::npos;
        src.relationship = 3;
        src.appetite = 7;
        src.inebriation = 4;
        src.details_known = none ? 0u : 0xfffu & ~((1u << 4) | (1u << 9));
        src.hide_details = flags.find('h') != std::string::npos;
        for (int k = 0; k < 24 && !none; k += 2) src.collected.push_back(k);
        if (!none) src.photos_earned = {0, 1, 3};
        src.bonus_earned = !none;
        src.unlocked_hairstyles = none ? std::vector<int>{0} : std::vector<int>{0, 1, 2};
        src.unlocked_outfits = none ? std::vector<int>{0} : std::vector<int>{0, 1};
        src.hairstyle = 1 % static_cast<int>(src.unlocked_hairstyles.size() + 1);
        src.outfit = 0;
        src.censored = flags.find('c') != std::string::npos;
        profile_app.fill(nectar::core::ProfileApp::make_data(src));
        profile_app.show(true);
        profile_app.set_tab(tab, std::atoi(part[2].c_str()));
        char perr[160] = "";
        if (!profile_app.load_photos(perr, sizeof perr)) std::fprintf(stderr, "--profile: photos: %s\n", perr);
        profile_app.set_offset(std::strtof(part[3].c_str(), nullptr));
        for (std::size_t k = 0; k + 1 < flags.size(); ++k) {
            if (flags[k] < '0' || flags[k] > '4') continue;
            if (flags[k + 1] != 'v') continue;
            s.update();
            const int photo = flags[k] - '0';
            // The PC opens a photo on its last alternate.
            profile_app.show_variants(photo, profile_app.data().variants[photo] - 1);
        }
        if (const int strip = s.find("PhoneTopStrip"); strip >= 0) s.set_hidden(strip, true);
        std::printf("profile: %s, %s page %d of %d\n", girl->name.c_str(), kTabs[tab], profile_app.page() + 1, profile_app.pages());
    }

    // The Traits app as the game fills and lays it out (core/traits_app.h),
    // sample levels 2 0 6 1 3 0 1 4 and 5,000 hunie.
    nectar::core::TraitsApp traits_app;
    if (!traits.empty()) {
        if (!looks.init(&s, &tweens) || !traits_app.bind(&s, &looks)) {
            std::fprintf(stderr, "--traits: no Traits app in this scene\n");
            return 1;
        }
        static const int kLevels[8] = {2, 0, 6, 1, 3, 0, 1, 4};
        static const char* const kIcons[8] = {"item_icon_trumpet", "item_icon_sun_lotion", "item_icon_wine_bottle",
                                              "item_icon_slik_blindfold", "item_icon_ice_skates", "item_icon_bandages",
                                              "item_icon_jeweled_turban", "item_icon_roulette_wheel"};
        s.update(); // placed once, as the game's scene is before the app shows
        traits_app.set_hidden(false);
        traits_app.refresh(kLevels, kIcons, 5000);
        traits_app.set_page(std::atoi(traits.c_str()));
        const std::size_t colon = traits.find(':');
        traits_app.set_offset(colon == std::string::npos ? 0.0f : std::strtof(traits.c_str() + colon + 1, nullptr));
        std::printf("traits: page %d\n", traits_app.page() + 1);
    }

    nectar::core::Scene o;
    if (!overlay.empty()) {
        if (overlay_layout.empty()) overlay_layout = "layouts/" + overlay + ".txt";
        if (overlay_content.empty()) overlay_content = "content-" + overlay;
        std::string text;
        if (!read_text(overlay_layout, &text)) {
            std::fprintf(stderr, "can't read %s\n", overlay_layout.c_str());
            return 1;
        }
        const std::string main_content = nectar::core::Scene::content_dir();
        nectar::core::Scene::set_content_dir(overlay_content.c_str());
        const bool loaded = o.load(overlay.c_str(), text.data(), text.size(), error, sizeof error);
        nectar::core::Scene::set_content_dir(main_content.c_str());
        if (!loaded) {
            std::fprintf(stderr, "overlay: %s\n", error);
            return 1;
        }
        for (const std::string& h : overlay_hide) {
            int node = o.find(h.c_str());
            if (node < 0) {
                std::fprintf(stderr, "--overlay-hide: no node %s\n", h.c_str());
                return 1;
            }
            o.set_hidden(node, true);
        }
    }

    // A backdrop (a console screenshot, for what the preview doesn't draw):
    // w, h (int32) then tiled RGBA8 texels.
    auto draw_backdrop = [](const std::string& path, gfx::Screen screen) {
        if (path.empty()) return;
        std::FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) {
            std::fprintf(stderr, "backdrop: can't read %s\n", path.c_str());
            return;
        }
        std::int32_t wh[2] = {};
        std::vector<std::uint8_t> texels;
        if (std::fread(wh, sizeof wh, 1, f) == 1 && wh[0] > 0 && wh[1] > 0) {
            texels.resize(static_cast<std::size_t>(wh[0]) * wh[1] * 4);
            if (std::fread(texels.data(), 1, texels.size(), f) != texels.size()) texels.clear();
        }
        std::fclose(f);
        if (texels.empty()) return;
        const gfx::Texture t = gfx::create_texture(wh[0], wh[1], gfx::TextureFormat::RGBA8, texels.data(), texels.size());
        const float w = static_cast<float>(gfx::screen_width(screen)), h = static_cast<float>(gfx::kScreenHeight);
        const float corners[8] = {0, 0, w, 0, 0, h, w, h};
        const float uv[4] = {0, 0, 1, 1};
        gfx::draw_quad(t, corners, uv, {255, 255, 255, 255});
    };
    // --layers-out prefix (tools/girl-depth): the main girl as the
    // game draws her, for her depth: <prefix>-full.png (her picture, straight
    // alpha: drawn over black and over white) and <prefix>-<node>.png for each
    // piece she shows (its coverage, grey), and on stdout each piece's art and
    // where her art's space is on the screen. The scene's other nodes as the
    // other options leave them (hide the place and the UI to have her alone).
    if (!layers_out.empty()) {
        auto render = [&](bool white) {
            gfx::begin_frame();
            gfx::begin_screen(gfx::Screen::Top, white ? gfx::Color{255, 255, 255, 255} : gfx::Color{0, 0, 0, 255});
            s.set_eye_shift(0);
            s.draw(gfx::Screen::Top);
            gfx::begin_screen(gfx::Screen::Bottom, {0, 0, 0, 255});
            gfx::end_frame();
            const auto fb = nectar::preview::framebuffer(gfx::Screen::Top);
            return std::vector<std::uint8_t>(fb.rgba, fb.rgba + fb.width * fb.height * 4);
        };
        struct Art {
            int node;
            std::string name, sprite;
        };
        std::vector<Art> arts;
        for (int l = 0; l < nectar::core::kLayerCount; ++l) {
            const int n = s.find(nectar::core::Girl::layer_node(l));
            if (n >= 0 && !s.hidden(n) && !main_girl.art_sprite(l).empty()) arts.push_back({n, nectar::core::Girl::layer_node(l), main_girl.art_sprite(l)});
            if (l == nectar::core::kLayerBra || l == nectar::core::kLayerPanties) {
                // The game's own over a mod's (<sprite>@game).
                const char* game = l == nectar::core::kLayerBra ? "GirlBraGameArt" : "GirlPantiesGameArt";
                const int g = s.find(game);
                if (g >= 0 && !s.hidden(g) && !main_girl.art_sprite(l).empty()) arts.push_back({g, game, main_girl.art_sprite(l) + "@game"});
            }
        }
        const std::vector<std::uint8_t> b = render(false), w = render(true);
        // Back to front, as drawn (a larger z draws first).
        std::stable_sort(arts.begin(), arts.end(), [&](const Art& x, const Art& y) { return s.world_z(x.node) > s.world_z(y.node); });
        const auto fb = nectar::preview::framebuffer(gfx::Screen::Top);
        const std::size_t px = static_cast<std::size_t>(fb.width) * fb.height;
        std::vector<std::uint8_t> full(px * 4);
        for (std::size_t i = 0; i < px; ++i) {
            const float a = std::clamp(1.0f - ((w[i * 4] - b[i * 4]) + (w[i * 4 + 1] - b[i * 4 + 1]) + (w[i * 4 + 2] - b[i * 4 + 2])) / (3 * 255.0f), 0.0f, 1.0f);
            for (int k = 0; k < 3; ++k) full[i * 4 + k] = static_cast<std::uint8_t>(a > 0.004f ? std::min(255.0f, b[i * 4 + k] / a + 0.5f) : 0);
            full[i * 4 + 3] = static_cast<std::uint8_t>(a * 255 + 0.5f);
        }
        nectar::converter::write_png_rgba8(layers_out + "-full.png", fb.width, fb.height, full);
        for (const Art& art : arts) {
            std::vector<bool> was;
            for (const Art& other : arts) was.push_back(s.hidden(other.node));
            for (const Art& other : arts) s.set_hidden(other.node, other.node != art.node);
            const std::vector<std::uint8_t> lb = render(false), lw = render(true);
            for (std::size_t k = 0; k < arts.size(); ++k) s.set_hidden(arts[k].node, was[k]);
            std::vector<std::uint8_t> cover(px * 4, 255);
            for (std::size_t i = 0; i < px; ++i) {
                const float a = std::clamp(1.0f - ((lw[i * 4] - lb[i * 4]) + (lw[i * 4 + 1] - lb[i * 4 + 1]) + (lw[i * 4 + 2] - lb[i * 4 + 2])) / (3 * 255.0f), 0.0f, 1.0f);
                cover[i * 4] = cover[i * 4 + 1] = cover[i * 4 + 2] = static_cast<std::uint8_t>(a * 255 + 0.5f);
            }
            nectar::converter::write_png_rgba8(layers_out + "-" + art.name + ".png", fb.width, fb.height, cover);
            std::printf("art %s %s\n", art.name.c_str(), art.sprite.c_str());
        }
        // Her art's space (the art nodes' parent) on the screen: its origin
        // and px a stage unit.
        const int body = s.find("GirlBodyArt");
        const int frame = body >= 0 ? s.parent(body) : -1;
        float fx = 0, fy = 0;
        s.screen_position(frame, &fx, &fy);
        std::printf("frame %g %g %g %d %d\n", fx, fy, s.screen_scale(frame), fb.width, fb.height);
        return 0;
    }

    gfx::begin_frame();
    gfx::begin_screen(gfx::Screen::Top, {0, 0, 0, 255});
    draw_backdrop(backdrop_top, gfx::Screen::Top);
    s.set_eye_shift(eye);
    s.draw(gfx::Screen::Top);
    s.set_eye_shift(0);
    o.draw(gfx::Screen::Top);
    menu.draw(gfx::Screen::Top);
    gfx::begin_screen(gfx::Screen::Bottom, {0, 0, 0, 255});
    draw_backdrop(backdrop_bottom, gfx::Screen::Bottom);
    s.draw(gfx::Screen::Bottom);
    o.draw(gfx::Screen::Bottom);
    menu.draw(gfx::Screen::Bottom);
    gfx::end_frame();
    for (const std::string& h : hits) {
        // The bottom screen's button under x,y (logical px), and where each
        // talk option's origin is, to compare.
        float x = 0, y = 0;
        std::sscanf(h.c_str(), "%f,%f", &x, &y);
        const int b = s.hit_test(gfx::Screen::Bottom, x, y);
        int option = -1;
        for (int i = 0; i < 5; ++i) {
            char p[96];
            std::snprintf(p, sizeof p, "UIWindows/TalkWindow/TalkOptionsContainer/TalkOption%d", i);
            if (s.find_path(p) == b) option = i;
        }
        std::printf("hit %s: node %d (talk option %d)\n", h.c_str(), b, option);
    }
    for (const std::string& p : poss) {
        // Where a node's origin is drawn (logical px) and its px per game unit.
        float x = 0, y = 0;
        const int node = s.find(p.c_str());
        s.screen_position(node, &x, &y);
        std::string path;
        for (int k = node; k >= 0; k = s.parent(k)) path = std::string(s.node_name(k) ? s.node_name(k) : "?") + (path.empty() ? "" : "/") + path;
        std::printf("pos %s: %g, %g (%g px a unit, depth %g) %s\n", p.c_str(), x, y, s.screen_scale(node), s.world_depth(node), path.c_str());
    }
    for (const std::string& z : zs) {
        const int node = z.find('/') != std::string::npos ? s.find_path(z.c_str()) : s.find(z.c_str());
        std::printf("z %s: %g\n", z.c_str(), s.world_z(node));
    }
    for (const std::string& r : rects) {
        const int node = r.find('/') != std::string::npos ? s.find_path(r.c_str()) : s.find(r.c_str());
        float a0 = 0, b0 = 0, a1 = 0, b1 = 0;
        const bool own = s.node_rect(node, &a0, &b0, &a1, &b1);
        std::printf("rect %s: own %s %g,%g .. %g,%g\n", r.c_str(), own ? "yes" : "no", a0, b0, a1, b1);
        if (s.button_rect(node, &a0, &b0, &a1, &b1)) std::printf("rect %s: button %g,%g .. %g,%g\n", r.c_str(), a0, b0, a1, b1);
        for (int k = 0; k < s.node_count(); ++k) {
            if (s.parent(k) != node) continue;
            if (s.node_rect(k, &a0, &b0, &a1, &b1)) std::printf("  child %s: %g,%g .. %g,%g\n", s.node_name(k) ? s.node_name(k) : "?", a0, b0, a1, b1);
            else std::printf("  child %s: (no rect)\n", s.node_name(k) ? s.node_name(k) : "?");
        }
    }

    const auto top = nectar::preview::framebuffer(gfx::Screen::Top);
    const auto bottom = nectar::preview::framebuffer(gfx::Screen::Bottom);
    std::filesystem::create_directories(std::filesystem::path(out).parent_path());

    // Both screens at 2x as they look: the 800px top keeps its width and
    // doubles its rows; the 400px top doubles both.
    const int W = 800, gap = 16, H = 480 + gap + 480;
    std::vector<std::uint8_t> img(static_cast<std::size_t>(W) * H * 4, 0);
    for (std::size_t i = 3; i < img.size(); i += 4) img[i] = 255;
    place(top, top.width == 800 ? 1 : 2, 2, &img, W, 0, 0);
    place(bottom, 2, 2, &img, W, (W - 640) / 2, 480 + gap);
    std::string base = out.substr(0, out.size() - 4);
    bool ok = nectar::converter::write_png_rgba8(out, W, H, img) &&
              nectar::converter::write_png_rgba8(base + "-top.png", top.width, top.height,
                                                 std::vector<std::uint8_t>(top.rgba, top.rgba + top.width * top.height * 4)) &&
              nectar::converter::write_png_rgba8(base + "-bottom.png", bottom.width, bottom.height,
                                                 std::vector<std::uint8_t>(bottom.rgba, bottom.rgba + bottom.width * bottom.height * 4));
    std::printf("%s: %s, textures %.2f MB -> %s\n", scene.c_str(), console.c_str(), s.texture_bytes() / 1048576.0,
                out.c_str());
    o.unload();
    s.unload();
    nectar::platform::shutdown();
    return ok ? 0 : 1;
}
