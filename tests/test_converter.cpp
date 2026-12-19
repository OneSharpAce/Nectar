// Host tests for the shared formats and the converter's building blocks.
// (Checks against the game's own files are in tools/verify-t1.py / verify-t2.py.)

#include "test.h"

#include "nectar/converter/container_writer.h"
#include "nectar/converter/image.h"
#include "nectar/converter/packer.h"
#include "nectar/converter/texture_encode.h"
#include "nectar/formats/layout.h"
#include "nectar/formats/sheet.h"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

using namespace nectar;
using namespace nectar::converter;

namespace {

struct Collect : formats::LayoutSink {
    int views = 0;
    formats::LayoutView last_view;
    std::vector<std::string> paths;
    std::vector<formats::LayoutNode> nodes;
    void view(formats::LayoutScreen, const formats::LayoutView& v) override {
        ++views;
        last_view = v;
    }
    void node(const formats::LayoutNode& n) override {
        paths.emplace_back(n.path, n.path_len);
        nodes.push_back(n);
    }
};

bool parse(const char* text, Collect* c, formats::LayoutError* e) {
    return formats::parse_layout(text, std::strlen(text), c, e);
}

} // namespace

TEST(layout_parses_views_and_nodes) {
    const char* text =
        "# comment\n"
        "view top fit\n"
        "view bottom 0.5 -140 -330   # trailing comment\n"
        "\n"
        "node A/B screen=bottom pos=160,210 scale=0.9\n"
        "node A/C move=0,-12 hide\n";
    Collect c;
    formats::LayoutError e;
    CHECK(parse(text, &c, &e));
    CHECK_EQ(c.views, 2);
    CHECK(c.last_view.mode == formats::LayoutView::Mode::Explicit);
    CHECK(std::fabs(c.last_view.scale - 0.5f) < 1e-6f && std::fabs(c.last_view.y + 330) < 1e-4f);
    CHECK_EQ(c.paths.size(), 2u);
    CHECK(c.paths[0] == "A/B" && c.paths[1] == "A/C");
    CHECK(c.nodes[0].has_screen && c.nodes[0].screen == formats::LayoutScreen::Bottom);
    CHECK(c.nodes[0].has_pos && c.nodes[0].pos[0] == 160 && c.nodes[0].pos[1] == 210);
    CHECK(c.nodes[0].has_scale && std::fabs(c.nodes[0].scale - 0.9f) < 1e-6f);
    CHECK(c.nodes[1].has_move && c.nodes[1].move[1] == -12 && c.nodes[1].hide);
}

TEST(layout_fill_colors_and_comments) {
    struct Fills : formats::LayoutSink {
        int count = 0;
        formats::LayoutFill last;
        void view(formats::LayoutScreen, const formats::LayoutView&) override {}
        void node(const formats::LayoutNode&) override {}
        void fill(const formats::LayoutFill& f) override {
            ++count;
            last = f;
        }
    } sink;
    formats::LayoutError e;
    const char* text = "# comment\nfill bottom #fbb4ed #EE91DC80   # trailing comment\n";
    CHECK(formats::parse_layout(text, std::strlen(text), &sink, &e));
    CHECK_EQ(sink.count, 1);
    CHECK(sink.last.screen == formats::LayoutScreen::Bottom);
    CHECK(sink.last.top[0] == 0xfb && sink.last.top[1] == 0xb4 && sink.last.top[2] == 0xed && sink.last.top[3] == 255);
    CHECK(sink.last.bottom[0] == 0xee && sink.last.bottom[2] == 0xdc && sink.last.bottom[3] == 0x80);
    const char* bad = "fill bottom #12345\n";
    CHECK(!formats::parse_layout(bad, std::strlen(bad), &sink, &e));
}

TEST(layout_font_tint) {
    struct Tints : formats::LayoutSink {
        int count = 0;
        std::string font;
        std::uint8_t dark[3] = {}, light[3] = {};
        void view(formats::LayoutScreen, const formats::LayoutView&) override {}
        void node(const formats::LayoutNode&) override {}
        void font_tint(const char* f, std::size_t n, const std::uint8_t d[3], const std::uint8_t l[3]) override {
            ++count;
            font.assign(f, n);
            for (int k = 0; k < 3; ++k) dark[k] = d[k], light[k] = l[k];
        }
    } sink;
    formats::LayoutError e;
    const char* text = "fonttint font_exo_black_34px_aquablue #b4b4b4,#FFFFFF\n";
    CHECK(formats::parse_layout(text, std::strlen(text), &sink, &e));
    CHECK_EQ(sink.count, 1);
    CHECK(sink.font == "font_exo_black_34px_aquablue");
    CHECK(sink.dark[0] == 0xb4 && sink.dark[2] == 0xb4 && sink.light[1] == 0xff);
    for (const char* bad : {"fonttint f #b4b4b4\n", "fonttint f #b4b4b4,#zzzzzz\n", "fonttint #b4b4b4,#ffffff\n"}) {
        CHECK(!formats::parse_layout(bad, std::strlen(bad), &sink, &e));
    }
}

TEST(layout_reports_errors_with_line) {
    Collect c;
    formats::LayoutError e;
    CHECK(!parse("view top fit\nnode X size=3\n", &c, &e));
    CHECK_EQ(e.line, 2);
    CHECK(!parse("view left fit\n", &c, &e));
    CHECK(!parse("node X pos=1\n", &c, &e));
    CHECK(!parse("frob\n", &c, &e));
}

TEST(layout_view_fit_and_crop) {
    float s, x, y;
    formats::LayoutView fit;
    formats::resolve_view(fit, 400, 240, &s, &x, &y); // 4:3 into 5:3: borders left/right
    CHECK(std::fabs(s - 240.0f / 900) < 1e-6f && std::fabs(x - 40) < 1e-3f && std::fabs(y) < 1e-3f);
    formats::LayoutView crop;
    crop.mode = formats::LayoutView::Mode::Crop;
    formats::resolve_view(crop, 400, 240, &s, &x, &y); // fills the width, cuts top/bottom
    CHECK(std::fabs(s - 400.0f / 1200) < 1e-6f && std::fabs(x) < 1e-3f && std::fabs(y + 30) < 1e-3f);
}

TEST(container_round_trip) {
    ContainerWriter w;
    std::uint32_t hello = w.add_string("hello");
    CHECK_EQ(w.add_string("hello"), hello); // deduplicated
    std::vector<std::uint32_t> data{1, 2, 3};
    w.add_array(formats::fourcc("TEST"), data);
    std::vector<std::uint8_t> bytes = w.build(formats::kKindScene, 7, 0xABCD);
    formats::FileView v{bytes.data(), bytes.size()};
    CHECK(v.valid(formats::kKindScene, 7));
    CHECK(!v.valid(formats::kKindSheet, 7));
    CHECK(!v.valid(formats::kKindScene, 8));
    CHECK_EQ(v.header()->source_hash, 0xABCDu);
    std::size_t n = 0;
    const auto* p = static_cast<const std::uint32_t*>(v.section(formats::fourcc("TEST"), 4, &n));
    CHECK(p != nullptr && n == 3 && p[2] == 3);
    CHECK(std::strcmp(v.string(hello), "hello") == 0);
    for (std::uint16_t i = 0; i < v.header()->section_count; ++i) {
        CHECK_EQ(v.entries()[i].offset % formats::kSectionAlign, 0u);
    }
}

TEST(packer_keeps_groups_together) {
    // Three groups: big UI art, a font of 80 glyphs, another of 40; the
    // glyphs fill the gaps the art leaves, each font on a run of pages.
    std::vector<PackItem> items;
    std::vector<int> group;
    for (int i = 0; i < 6; ++i) { items.push_back({500 + (i * 101) % 400, 300 + (i * 67) % 500}); group.push_back(7); }
    for (int i = 0; i < 80; ++i) { items.push_back({20 + i % 13, 30 + i % 7}); group.push_back(3); }
    for (int i = 0; i < 40; ++i) { items.push_back({40 + i % 9, 50 + i % 5}); group.push_back(11); }
    PackResult r = pack_grouped(items, group, 1024);
    CHECK_EQ(r.placements.size(), items.size());
    CHECK(r.page_w.size() >= 2); // the art alone is over a page
    for (std::size_t p = 0; p < r.page_w.size(); ++p) {
        CHECK(r.page_w[p] >= 8 && r.page_w[p] <= 1024 && (r.page_w[p] & (r.page_w[p] - 1)) == 0);
        CHECK(r.page_h[p] >= 8 && r.page_h[p] <= 1024 && (r.page_h[p] & (r.page_h[p] - 1)) == 0);
    }
    for (std::size_t a = 0; a < items.size(); ++a) {
        const PackPlacement& pa = r.placements[a];
        CHECK(pa.x + items[a].w <= r.page_w[static_cast<std::size_t>(pa.page)]);
        CHECK(pa.y + items[a].h <= r.page_h[static_cast<std::size_t>(pa.page)]);
        for (std::size_t b = a + 1; b < items.size(); ++b) {
            const PackPlacement& pb = r.placements[b];
            if (pa.page != pb.page) continue;
            bool overlap = pa.x < pb.x + items[b].w && pb.x < pa.x + items[a].w && pa.y < pb.y + items[b].h &&
                           pb.y < pa.y + items[a].h;
            CHECK(!overlap);
        }
    }
    // Each font's glyphs on one page (they fit in the art's gaps), and
    // where the biggest glyph went: the first page with room.
    for (int g : {3, 11}) {
        int page = -1;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (group[i] != g) continue;
            if (page < 0) page = r.placements[i].page;
            CHECK_EQ(r.placements[i].page, page);
        }
        CHECK_EQ(page, 0);
    }
    // Capped at 256 tall (the shared pages): no page taller, everything placed.
    std::vector<PackItem> low;
    std::vector<int> low_group;
    for (int i = 0; i < 300; ++i) { low.push_back({20 + i % 50, 20 + i % 40}); low_group.push_back(i % 5); }
    PackResult c = pack_grouped(low, low_group, 1024, 256);
    CHECK_EQ(c.placements.size(), low.size());
    for (std::size_t p = 0; p < c.page_h.size(); ++p) CHECK(c.page_h[p] <= 256 && c.page_w[p] <= 1024);
    for (std::size_t a = 0; a < low.size(); ++a) {
        const PackPlacement& pa = c.placements[a];
        CHECK(pa.x + low[a].w <= c.page_w[static_cast<std::size_t>(pa.page)]);
        CHECK(pa.y + low[a].h <= c.page_h[static_cast<std::size_t>(pa.page)]);
    }
}

TEST(packer_places_without_overlap) {
    std::vector<PackItem> items;
    for (int i = 0; i < 60; ++i) items.push_back({20 + (i * 37) % 300, 10 + (i * 53) % 200});
    items.push_back({1024, 1024});
    PackResult r = pack_rects(items, 1024);
    CHECK_EQ(r.placements.size(), items.size());
    for (std::size_t p = 0; p < r.page_w.size(); ++p) {
        CHECK(r.page_w[p] >= 8 && r.page_w[p] <= 1024 && (r.page_w[p] & (r.page_w[p] - 1)) == 0);
        CHECK(r.page_h[p] >= 8 && r.page_h[p] <= 1024 && (r.page_h[p] & (r.page_h[p] - 1)) == 0);
    }
    for (std::size_t a = 0; a < items.size(); ++a) {
        const PackPlacement& pa = r.placements[a];
        CHECK(pa.x + items[a].w <= r.page_w[static_cast<std::size_t>(pa.page)]);
        CHECK(pa.y + items[a].h <= r.page_h[static_cast<std::size_t>(pa.page)]);
        for (std::size_t b = a + 1; b < items.size(); ++b) {
            const PackPlacement& pb = r.placements[b];
            if (pa.page != pb.page) continue;
            bool overlap = pa.x < pb.x + items[b].w && pb.x < pa.x + items[a].w && pa.y < pb.y + items[b].h &&
                           pb.y < pa.y + items[a].h;
            CHECK(!overlap);
        }
    }
}

TEST(image_premultiply_resize_and_solid) {
    Image img(4, 4);
    for (int i = 0; i < 16; ++i) {
        std::uint8_t* p = img.rgba.data() + i * 4;
        p[0] = 200; p[1] = 100; p[2] = 50; p[3] = 128;
    }
    premultiply(&img);
    CHECK_EQ(img.at(0, 0)[0], (200 * 128 + 127) / 255);
    std::uint32_t c = 0;
    CHECK(single_color(img, &c));
    Image same = resize_lanczos3(img, 4, 4);
    CHECK(same.rgba == img.rgba);
    Image small = resize_lanczos3(img, 2, 2);  // a flat color stays flat
    CHECK(single_color(small, &c));
    CHECK_EQ(small.at(1, 1)[3], 128);
    img.at(3, 3)[0] = 0;
    CHECK(!single_color(img, &c));
}

TEST(image_crop_extrudes_edges) {
    Image img(2, 2);
    for (int i = 0; i < 4; ++i) img.rgba[static_cast<std::size_t>(i) * 4] = static_cast<std::uint8_t>(10 * (i + 1));
    Image c = crop_with_border(img, 0, 0, 2, 2, 1);
    CHECK_EQ(c.width, 4);
    CHECK_EQ(c.at(0, 0)[0], 10); // repeated top-left pixel
    CHECK_EQ(c.at(3, 3)[0], 40); // repeated bottom-right pixel
    CHECK_EQ(c.at(1, 1)[0], 10);
}

TEST(rgba8_page_layout) {
    // Pixel (x, y) of an 8x8 image lands at Morton index, bytes A, B, G, R.
    Image img(8, 8);
    img.at(1, 0)[0] = 11; img.at(1, 0)[1] = 22; img.at(1, 0)[2] = 33; img.at(1, 0)[3] = 44;
    img.at(0, 1)[3] = 99;
    std::vector<std::uint8_t> out;
    encode_page(img, formats::PageFormat::RGBA8, &out);
    CHECK_EQ(out.size(), 256u);
    CHECK_EQ(out[1 * 4 + 0], 44); // x=1, y=0 -> index 1
    CHECK_EQ(out[1 * 4 + 3], 11);
    CHECK_EQ(out[2 * 4 + 0], 99); // x=0, y=1 -> index 2
    CHECK_EQ(encoded_size(formats::PageFormat::ETC1, 64, 32), 1024u);
    CHECK_EQ(encoded_size(formats::PageFormat::ETC1A4, 64, 32), 2048u);
}

namespace {
struct CollectSprites : formats::LayoutSink {
    std::vector<formats::LayoutSprite> sprites;
    std::vector<std::string> parents;
    void view(formats::LayoutScreen, const formats::LayoutView&) override {}
    void node(const formats::LayoutNode&) override {}
    void sprite(const formats::LayoutSprite& s) override {
        sprites.push_back(s);
        parents.emplace_back(s.parent ? std::string(s.parent, s.parent_len) : std::string());
    }
};
} // namespace

TEST(layout_sprite_crop_parent_blur_flags) {
    const char* text =
        "sprite Box UI:bar crop=884,5,152,37 screen=top pos=293.7,4 scale=1.25\n"
        "sprite Hair Girl:head parent=Stage/Girl/GirlContainer/GirlPieceContainers/GirlBackhair screen=top\n"
        "sprite Soft T:bg blur=1 lazy shared\n";
    CollectSprites c;
    formats::LayoutError e;
    CHECK(formats::parse_layout(text, std::strlen(text), &c, &e));
    CHECK_EQ(c.sprites.size(), 3u);
    CHECK(c.sprites[0].has_crop && c.sprites[0].crop[0] == 884 && c.sprites[0].crop[3] == 37);
    CHECK(c.parents[1] == "Stage/Girl/GirlContainer/GirlPieceContainers/GirlBackhair");
    CHECK(c.sprites[2].blur == 1 && c.sprites[2].lazy && c.sprites[2].shared);
    // A crop needs four numbers.
    const char* bad = "sprite Box UI:bar crop=1,2,3\n";
    CHECK(!formats::parse_layout(bad, std::strlen(bad), &c, &e));
}

// Texture mods: the atlas checksum table.
#include "nectar/converter/texture_mod.h"

TEST(girl_atlas_table_reads_atlases_and_mods) {
    const std::string text =
        "# comment\n"
        "atlas aiko resources.assets:64 crc32=1626700d\n"
        "atlas kyu resources.assets:88 crc32=20780839\n"
        "mod nude_during_sex_ea \"Nude During Sex (Enhanced Art)\" \"Zoiney\"\n"
        "mod-atlas nude_during_sex_ea aiko crc32=88150f8a\n";
    nectar::converter::AtlasTable t;
    std::string error;
    CHECK(nectar::converter::parse_atlas_table(text, &t, &error));
    CHECK(t.atlases.size() == 2);
    CHECK(t.atlases[1].girl == "kyu" && t.atlases[1].file == "resources.assets" && t.atlases[1].path_id == 88);
    CHECK(t.atlases[0].original == 0x1626700du);
    CHECK(t.mods.size() == 1);
    CHECK(t.mods[0].name == "Nude During Sex (Enhanced Art)" && t.mods[0].author == "Zoiney");
    CHECK(t.mods[0].crcs.at("aiko") == 0x88150f8au);
    CHECK(!nectar::converter::parse_atlas_table("atlas aiko resources.assets:64 crc=12\n", &t, &error));
}
