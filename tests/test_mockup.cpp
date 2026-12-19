#include "test.h"

#include "nectar/core/mockup.h"

#include <cstring>

using namespace nectar;
using namespace nectar::mock;

namespace {

const Layout kLayouts[] = {Layout::A, Layout::B};
const Scene kScenes[] = {Scene::Date, Scene::Location};

input::State touch_at(float x, float y) {
    input::State s;
    s.touch.down = true;
    s.touch.x = x;
    s.touch.y = y;
    return s;
}

input::State buttons(std::uint32_t pressed, std::uint32_t held = 0, std::uint32_t released = 0) {
    input::State s;
    s.pressed = pressed;
    s.held = held | pressed;
    s.released = released;
    return s;
}

// Center of the box with this label on the current page.
bool find_box(const MockupApp& app, const char* label, float* x, float* y) {
    const Page& p = page(app.layout(), app.scene());
    for (int i = 0; i < p.box_count; ++i) {
        if (std::strcmp(p.boxes[i].label, label) == 0) {
            *x = p.boxes[i].x + p.boxes[i].w / 2;
            *y = p.boxes[i].y + p.boxes[i].h / 2;
            return true;
        }
    }
    return false;
}

void tap(MockupApp& app, float x, float y) {
    app.update(touch_at(x, y), 0.016f);
    app.update({}, 0.016f);
}

} // namespace

TEST(mockup_boxes_fit_their_screens) {
    for (Layout l : kLayouts) {
        for (Scene s : kScenes) {
            const Page& p = page(l, s);
            CHECK(p.box_count > 0);
            for (int i = 0; i < p.box_count; ++i) {
                const Box& b = p.boxes[i];
                CHECK(b.x >= 0 && b.y >= 0 && b.w > 0 && b.h > 0);
                CHECK(b.x + b.w <= gfx::screen_width(b.screen) + 0.01f);
                CHECK(b.y + b.h <= gfx::kScreenHeight + 0.01f);
            }
            if (p.has_grid) {
                const Grid& g = p.grid;
                CHECK(g.x + g.cols * g.cell <= gfx::screen_width(g.screen) + 0.01f);
                CHECK(g.y + g.rows * g.cell <= gfx::kScreenHeight + 0.01f);
            }
        }
    }
}

TEST(mockup_grids_are_8x7) {
    CHECK(page(Layout::A, Scene::Date).has_grid);
    CHECK(page(Layout::B, Scene::Date).has_grid);
    CHECK(page(Layout::A, Scene::Date).grid.touch);
    CHECK(!page(Layout::B, Scene::Date).grid.touch);
    CHECK_EQ(page(Layout::A, Scene::Date).grid.cols, 8);
    CHECK_EQ(page(Layout::A, Scene::Date).grid.rows, 7);
}

TEST(grid_cell_at_edges) {
    Grid g{gfx::Screen::Bottom, 48, 15, 30, 8, 7, true};
    GridCell c;
    CHECK(grid_cell_at(g, 48, 15, &c));
    CHECK(c == (GridCell{0, 0}));
    CHECK(grid_cell_at(g, 48 + 8 * 30 - 0.1f, 15 + 7 * 30 - 0.1f, &c));
    CHECK(c == (GridCell{7, 6}));
    CHECK(!grid_cell_at(g, 47.9f, 20, &c));
    CHECK(!grid_cell_at(g, 48 + 8 * 30, 20, &c));
    CHECK(!grid_cell_at(g, 60, 15 + 7 * 30, &c));
}

TEST(drag_line_follows_dominant_axis) {
    GridCell out[8];
    int n = drag_line({2, 3}, {5, 4}, out, 8); // mostly right
    CHECK_EQ(n, 4);
    CHECK(out[0] == (GridCell{2, 3}));
    CHECK(out[3] == (GridCell{5, 3}));

    n = drag_line({4, 6}, {3, 1}, out, 8); // mostly up
    CHECK_EQ(n, 6);
    CHECK(out[5] == (GridCell{4, 1}));

    n = drag_line({1, 1}, {3, 3}, out, 8); // tie: row
    CHECK(out[n - 1] == (GridCell{3, 1}));

    n = drag_line({1, 1}, {1, 1}, out, 8);
    CHECK_EQ(n, 1);
}

TEST(mockup_a_touch_drag_moves_along_row) {
    MockupApp app;
    const Grid& g = page(Layout::A, Scene::Date).grid;
    auto center = [&](int col, int row, float* x, float* y) {
        *x = g.x + (col + 0.5f) * g.cell;
        *y = g.y + (row + 0.5f) * g.cell;
    };
    float x, y;
    center(1, 2, &x, &y);
    app.update(touch_at(x, y), 0.016f);
    center(6, 3, &x, &y);
    app.update(touch_at(x, y), 0.016f);
    app.update({}, 0.016f);
    CHECK(std::strcmp(app.last_event(), "move (1,2) -> (6,2)") == 0);
}

TEST(mockup_location_tap_and_drop) {
    MockupApp app;
    app.update(buttons(input::kY), 0.016f);
    CHECK(app.scene() == Scene::Location);

    float x, y;
    CHECK(find_box(app, "Talk", &x, &y));
    tap(app, x, y);
    CHECK(std::strcmp(app.last_event(), "tap Talk") == 0);

    float gx, gy;
    CHECK(find_box(app, "Slot 2", &x, &y));
    CHECK(find_box(app, "Gift", &gx, &gy));
    app.update(touch_at(x, y), 0.016f);
    app.update(touch_at(gx, gy), 0.016f);
    app.update({}, 0.016f);
    CHECK(std::strcmp(app.last_event(), "Slot 2 dropped on Gift") == 0);

    // Dropping on something that isn't a drop target cancels.
    float tx, ty;
    CHECK(find_box(app, "Talk", &tx, &ty));
    app.update(touch_at(x, y), 0.016f);
    app.update(touch_at(tx, ty), 0.016f);
    app.update({}, 0.016f);
    CHECK(std::strcmp(app.last_event(), "Slot 2: drag cancelled") == 0);
}

TEST(mockup_a_item_dropped_on_give_strip) {
    MockupApp app;
    float x, y, gx, gy;
    CHECK(find_box(app, "Item 1", &x, &y));
    CHECK(find_box(app, "Drag an item up here to give it", &gx, &gy));
    app.update(touch_at(x, y), 0.016f);
    app.update(touch_at(gx, gy), 0.016f);
    app.update({}, 0.016f);
    CHECK(std::strcmp(app.last_event(), "Item 1 dropped on Drag an item up here to give it") == 0);
}

TEST(mockup_b_dpad_cursor_moves_tokens) {
    MockupApp app;
    app.update(buttons(input::kX), 0.016f);
    CHECK(app.layout() == Layout::B);

    app.update(buttons(input::kRight), 0.016f);
    app.update(buttons(input::kRight), 0.016f);
    app.update(buttons(input::kDown), 0.016f);        // cursor at (2,1)
    app.update(buttons(input::kA), 0.016f);           // pick up
    app.update(buttons(input::kUp, input::kA), 0.016f); // to (2,0)
    app.update(buttons(0, 0, input::kA), 0.016f);     // drop
    CHECK(std::strcmp(app.last_event(), "move (2,1) -> (2,0)") == 0);

    app.update(buttons(input::kA), 0.016f);
    app.update(buttons(0, 0, input::kA), 0.016f);
    CHECK(std::strcmp(app.last_event(), "select cell (2,0)") == 0);

    // Up at the edge stays put.
    app.update(buttons(input::kUp), 0.016f);
    app.update(buttons(input::kA), 0.016f);
    app.update(buttons(0, 0, input::kA), 0.016f);
    CHECK(std::strcmp(app.last_event(), "select cell (2,0)") == 0);
}

TEST(mockup_draws_every_page_headless) {
    MockupApp app;
    for (int i = 0; i < 4; ++i) {
        app.draw(gfx::Screen::Top);
        app.draw(gfx::Screen::Bottom);
        app.update(buttons(i % 2 ? input::kX : input::kY), 0.016f);
    }
    CHECK(app.status()[0] != '\0');
}
