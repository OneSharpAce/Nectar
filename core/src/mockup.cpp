#include "nectar/core/mockup.h"

#include <cstdarg>
#include <cstdio>

namespace nectar::mock {
namespace {

using gfx::Color;
using gfx::Screen;
constexpr Screen T = Screen::Top;
constexpr Screen B = Screen::Bottom;

// Placeholder palette: one color per kind of element.
constexpr Color kBlack{0, 0, 0, 255};
constexpr Color kPanel{28, 30, 42, 255};
constexpr Color kArt{52, 70, 96, 255};      // background art
constexpr Color kHud{40, 42, 60, 255};
constexpr Color kHudItem{72, 74, 104, 255};
constexpr Color kGirl{170, 90, 130, 255};
constexpr Color kDialog{226, 226, 236, 255};
constexpr Color kAffection{200, 80, 120, 255};
constexpr Color kPassion{226, 146, 60, 255};
constexpr Color kButton{70, 112, 160, 255};
constexpr Color kItem{104, 146, 86, 255};
constexpr Color kDrop{140, 100, 196, 255};
constexpr Color kCellA{66, 78, 112, 255};
constexpr Color kCellB{56, 66, 98, 255};
constexpr Color kHighlight{240, 200, 80, 255};
constexpr Color kOutline{0, 0, 0, 110};

constexpr std::uint8_t C = kLabelCenter;
constexpr std::uint8_t kButtonFlags = kTouch | kLabelCenter;
constexpr std::uint8_t kSlotFlags = kTouch | kDragSource | kLabelCenter;

// ---- Layout A ------------------------------------------------------------
constexpr Box kHudBoxes[] = {
    {T, 0, 0, 400, 18, kHud, "", 0},
    {T, 4, 2, 120, 14, kHudItem, "Day 3 - Evening", C},
    {T, 150, 2, 100, 14, kHudItem, "Hunie 1,250", C},
    {T, 296, 2, 100, 14, kHudItem, "Money $340", C},
};

constexpr Box kADateBoxes[] = {
    {T, 0, 0, 400, 240, kArt, "", 0},
    kHudBoxes[0], kHudBoxes[1], kHudBoxes[2], kHudBoxes[3],
    {T, 20, 24, 170, 216, kGirl, "Girl (layered pieces)", C},
    {T, 200, 30, 192, 62, kDialog, "Dialog bubble", C},
    {T, 200, 98, 192, 46, kArt, "(background art, cropped to 5:3)", C | kNoFill},
    {T, 200, 150, 192, 16, kAffection, "Affection 1,240 / 2,175", C},
    {T, 200, 170, 192, 16, kPassion, "Passion level 3", C},
    {T, 200, 190, 94, 16, kHudItem, "Moves 14", C},
    {T, 298, 190, 94, 16, kHudItem, "Sentiment 6", C},
    {T, 200, 210, 192, 22, kHudItem, "Status effects", C},

    {B, 0, 0, 320, 240, kPanel, "", 0},
    {B, 48, 0, 240, 14, kDrop, "Drag an item up here to give it", kDropTarget | C},
    {B, 4, 20, 40, 40, kItem, "Item 1", kSlotFlags},
    {B, 4, 66, 40, 40, kItem, "Item 2", kSlotFlags},
    {B, 4, 112, 40, 40, kItem, "Item 3", kSlotFlags},
    {B, 4, 158, 40, 40, kItem, "Item 4", kSlotFlags},
    {B, 4, 204, 40, 32, kButton, "Menu", kButtonFlags},
    {B, 290, 15, 28, 210, kPanel, "spare", C | kNoFill},
};

constexpr Box kLocationBottom[] = {
    {B, 0, 0, 320, 240, kPanel, "", 0},
    {B, 8, 8, 148, 44, kButton, "Talk", kButtonFlags},
    {B, 164, 8, 148, 44, kButton, "Gift", kButtonFlags | kDropTarget},
    {B, 8, 58, 148, 44, kButton, "Ask on a date", kButtonFlags},
    {B, 164, 58, 148, 44, kButton, "Travel", kButtonFlags},
    {B, 8, 112, 48, 48, kHudItem, "Profiles", kButtonFlags},
    {B, 59, 112, 48, 48, kHudItem, "Bag", kButtonFlags},
    {B, 110, 112, 48, 48, kHudItem, "Store", kButtonFlags},
    {B, 161, 112, 48, 48, kHudItem, "Messages", kButtonFlags},
    {B, 212, 112, 48, 48, kHudItem, "Traits", kButtonFlags},
    {B, 263, 112, 48, 48, kHudItem, "Settings", kButtonFlags},
    {B, 8, 172, 48, 48, kItem, "Slot 1", kSlotFlags},
    {B, 59, 172, 48, 48, kItem, "Slot 2", kSlotFlags},
    {B, 110, 172, 48, 48, kItem, "Slot 3", kSlotFlags},
    {B, 161, 172, 48, 48, kItem, "Slot 4", kSlotFlags},
    {B, 212, 172, 48, 48, kItem, "Slot 5", kSlotFlags},
    {B, 263, 172, 48, 48, kItem, "Slot 6", kSlotFlags},
};

constexpr Box kALocationBoxes[] = {
    {T, 0, 0, 400, 240, kArt, "", 0},
    kHudBoxes[0], kHudBoxes[1], kHudBoxes[2], kHudBoxes[3],
    {T, 20, 24, 170, 216, kGirl, "Girl (layered pieces)", C},
    {T, 200, 30, 192, 110, kDialog, "Dialog / talk text", C},
    {T, 200, 150, 192, 24, kHudItem, "Location: Cafe - Evening", C},
    {T, 200, 180, 192, 52, kHudItem, "Her mood / relationship", C},

    kLocationBottom[0], kLocationBottom[1], kLocationBottom[2], kLocationBottom[3],
    kLocationBottom[4], kLocationBottom[5], kLocationBottom[6], kLocationBottom[7],
    kLocationBottom[8], kLocationBottom[9], kLocationBottom[10], kLocationBottom[11],
    kLocationBottom[12], kLocationBottom[13], kLocationBottom[14], kLocationBottom[15],
    kLocationBottom[16],
};

// ---- Layout B: 1200x900 scaled by 320/1200 into x 40..360 ----------------
// Original board: 8x7 squares of 82 px, about x 514..1170, y 286..860.
constexpr float kBScale = 320.0f / 1200.0f;
constexpr float kBGridX = 40 + 514 * kBScale;
constexpr float kBGridY = 286 * kBScale;
constexpr float kBCell = 82 * kBScale;

constexpr Box kBFrame[] = {
    {T, 0, 0, 40, 240, kBlack, "", 0},
    {T, 360, 0, 40, 240, kBlack, "", 0},
    {T, 40, 0, 320, 240, kArt, "", 0},
    {T, 40, 0, 320, 24, kHud, "HUD: time, hunie, money (approx.)", C},
    {T, 44, 30, 120, 210, kGirl, "Girl", C},
};

constexpr Box kBDateBoxes[] = {
    kBFrame[0], kBFrame[1], kBFrame[2], kBFrame[3], kBFrame[4],
    {T, kBGridX, 28, 8 * kBCell, 44, kHudItem, "Meters + moves (approx.)", C},

    {B, 0, 0, 320, 240, kPanel, "", 0},
    {B, 8, 8, 304, 150, kHudItem, "Magnifier: zoomed view around the cursor", C},
    {B, 8, 166, 96, 66, kItem, "Items", kButtonFlags},
    {B, 112, 166, 96, 66, kButton, "Phone", kButtonFlags},
    {B, 216, 166, 96, 66, kButton, "Menu", kButtonFlags},
};

constexpr Box kBLocationBoxes[] = {
    kBFrame[0], kBFrame[1], kBFrame[2], kBFrame[3], kBFrame[4],
    {T, 176, 40, 176, 90, kDialog, "Dialog", C},
    {T, 176, 140, 176, 90, kHudItem, "Action menu (approx.)", C},

    kLocationBottom[0], kLocationBottom[1], kLocationBottom[2], kLocationBottom[3],
    kLocationBottom[4], kLocationBottom[5], kLocationBottom[6], kLocationBottom[7],
    kLocationBottom[8], kLocationBottom[9], kLocationBottom[10], kLocationBottom[11],
    kLocationBottom[12], kLocationBottom[13], kLocationBottom[14], kLocationBottom[15],
    kLocationBottom[16],
};

template <int N>
constexpr int count(const Box (&)[N]) { return N; }

const Page kPages[2][2] = {
    {
        {kADateBoxes, count(kADateBoxes), true, {B, 48, 15, 30, 8, 7, true}},
        {kALocationBoxes, count(kALocationBoxes), false, {}},
    },
    {
        {kBDateBoxes, count(kBDateBoxes), true, {T, kBGridX, kBGridY, kBCell, 8, 7, false}},
        {kBLocationBoxes, count(kBLocationBoxes), false, {}},
    },
};

bool contains(const Box& b, float x, float y) {
    return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
}

Color darker(Color c) {
    return {static_cast<std::uint8_t>(c.r * 3 / 4), static_cast<std::uint8_t>(c.g * 3 / 4),
            static_cast<std::uint8_t>(c.b * 3 / 4), c.a};
}

Color label_color(Color fill) {
    int luma = (fill.r * 299 + fill.g * 587 + fill.b * 114) / 1000;
    return luma > 150 ? Color{20, 20, 30, 255} : Color{240, 240, 245, 255};
}

void draw_label(const Box& b, Color text_color) {
    if (!b.label[0]) return;
    float size = 10;
    float w = gfx::text_width(size, b.label);
    if (w > b.w - 4) {
        size = 8;
        w = gfx::text_width(size, b.label);
    }
    float x = b.x + 3, y = b.y + 2;
    if (b.flags & kLabelCenter) {
        x = b.x + (b.w - w) / 2;
        y = b.y + (b.h - size) / 2 - 1;
    }
    gfx::draw_text(x, y, size, text_color, b.label);
}

} // namespace

const Page& page(Layout layout, Scene scene) {
    return kPages[static_cast<int>(layout)][static_cast<int>(scene)];
}

bool grid_cell_at(const Grid& g, float x, float y, GridCell* out) {
    if (x < g.x || y < g.y) return false;
    int col = static_cast<int>((x - g.x) / g.cell);
    int row = static_cast<int>((y - g.y) / g.cell);
    if (col >= g.cols || row >= g.rows) return false;
    *out = {col, row};
    return true;
}

int drag_line(GridCell from, GridCell to, GridCell* out, int max) {
    int dx = to.col - from.col, dy = to.row - from.row;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    bool along_row = adx >= ady;
    int steps = along_row ? adx : ady;
    int step = (along_row ? dx : dy) < 0 ? -1 : 1;
    int n = 0;
    for (int i = 0; i <= steps && n < max; ++i) {
        GridCell c = from;
        if (along_row) c.col += i * step;
        else c.row += i * step;
        out[n++] = c;
    }
    return n;
}

// ---- MockupApp -------------------------------------------------------------

void MockupApp::reset_interaction() {
    pressed_box_ = -1;
    grid_active_ = false;
    touch_was_down_ = false;
}

void MockupApp::set_event(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(event_, sizeof event_, fmt, args);
    va_end(args);
}

const char* MockupApp::status() const {
    std::snprintf(status_, sizeof status_, "Layout %s - %s   X layout  Y scene  L 400/800",
                  layout_ == Layout::A ? "A" : "B", scene_ == Scene::Date ? "Date" : "Location");
    return status_;
}

int MockupApp::hit_box(Screen screen, float x, float y, std::uint8_t flags) const {
    const Page& p = page(layout_, scene_);
    for (int i = p.box_count - 1; i >= 0; --i) {
        const Box& b = p.boxes[i];
        if (b.screen == screen && (b.flags & flags) && contains(b, x, y)) return i;
    }
    return -1;
}

void MockupApp::update(const input::State& in, float dt) {
    time_ += dt;
    if (in.pressed & input::kX) {
        layout_ = layout_ == Layout::A ? Layout::B : Layout::A;
        reset_interaction();
        set_event("switched to layout %s", layout_ == Layout::A ? "A" : "B");
    }
    if (in.pressed & input::kY) {
        scene_ = scene_ == Scene::Date ? Scene::Location : Scene::Date;
        reset_interaction();
        set_event("switched to %s", scene_ == Scene::Date ? "Date" : "Location");
    }
    update_touch(in);
    update_cursor(in);
}

void MockupApp::update_touch(const input::State& in) {
    const Page& p = page(layout_, scene_);
    bool down = in.touch.down;
    bool start = down && !touch_was_down_;
    bool end = !down && touch_was_down_;
    if (down) {
        touch_x_ = in.touch.x;
        touch_y_ = in.touch.y;
    }

    bool touch_grid = p.has_grid && p.grid.touch && p.grid.screen == Screen::Bottom;
    if (start) {
        GridCell cell;
        if (touch_grid && grid_cell_at(p.grid, touch_x_, touch_y_, &cell)) {
            grid_active_ = true;
            grid_from_ = grid_to_ = cell;
        } else {
            pressed_box_ = hit_box(Screen::Bottom, touch_x_, touch_y_, kTouch);
        }
    } else if (down && grid_active_ && touch_grid) {
        GridCell cell;
        if (grid_cell_at(p.grid, touch_x_, touch_y_, &cell)) grid_to_ = cell;
    }

    if (end) {
        if (grid_active_ && touch_grid) {
            if (grid_to_ == grid_from_) {
                set_event("tap cell (%d,%d)", grid_from_.col, grid_from_.row);
            } else {
                GridCell line[8];
                int n = drag_line(grid_from_, grid_to_, line, 8);
                set_event("move (%d,%d) -> (%d,%d)", grid_from_.col, grid_from_.row,
                          line[n - 1].col, line[n - 1].row);
            }
            grid_active_ = false;
        } else if (pressed_box_ >= 0) {
            const Box& src = p.boxes[pressed_box_];
            int target = hit_box(Screen::Bottom, touch_x_, touch_y_, kTouch | kDropTarget);
            if (target == pressed_box_) {
                set_event("tap %s", src.label);
            } else if (target >= 0 && (src.flags & kDragSource) &&
                       (p.boxes[target].flags & kDropTarget)) {
                set_event("%s dropped on %s", src.label, p.boxes[target].label);
            } else {
                set_event("%s: drag cancelled", src.label);
            }
        }
        pressed_box_ = -1;
    }
    touch_was_down_ = down;
}

void MockupApp::update_cursor(const input::State& in) {
    const Page& p = page(layout_, scene_);
    if (!p.has_grid || p.grid.touch) return;
    GridCell& c = grid_active_ ? grid_to_ : cursor_;
    if ((in.pressed & input::kLeft) && c.col > 0) --c.col;
    if ((in.pressed & input::kRight) && c.col < p.grid.cols - 1) ++c.col;
    if ((in.pressed & input::kUp) && c.row > 0) --c.row;
    if ((in.pressed & input::kDown) && c.row < p.grid.rows - 1) ++c.row;

    if (in.pressed & input::kA) {
        grid_active_ = true;
        grid_from_ = grid_to_ = cursor_;
    } else if ((in.released & input::kA) && grid_active_) {
        GridCell line[8];
        int n = drag_line(grid_from_, grid_to_, line, 8);
        if (n > 1) {
            set_event("move (%d,%d) -> (%d,%d)", grid_from_.col, grid_from_.row,
                      line[n - 1].col, line[n - 1].row);
        } else {
            set_event("select cell (%d,%d)", grid_from_.col, grid_from_.row);
        }
        cursor_ = line[n - 1];
        grid_active_ = false;
    }
}

void MockupApp::draw_grid(const Grid& g) const {
    GridCell line[8];
    int n = grid_active_ ? drag_line(grid_from_, grid_to_, line, 8) : 0;
    for (int r = 0; r < g.rows; ++r) {
        for (int c = 0; c < g.cols; ++c) {
            bool lit = false;
            for (int i = 0; i < n; ++i) lit = lit || (line[i] == GridCell{c, r});
            Color fill = lit ? kHighlight : ((r + c) % 2 ? kCellB : kCellA);
            float x = g.x + c * g.cell, y = g.y + r * g.cell;
            gfx::fill_rect(x, y, g.cell, g.cell, fill);
            // Token placeholder: a smaller square, so spacing reads like the game.
            float inset = g.cell * 0.15f;
            gfx::outline_rect(x + inset, y + inset, g.cell - 2 * inset, g.cell - 2 * inset, 1,
                              kOutline);
        }
    }
    if (!g.touch) {
        // Cursor for D-pad play, blinking at 2 Hz.
        const GridCell& c = grid_active_ ? grid_to_ : cursor_;
        bool on = static_cast<int>(time_ * 4) % 2 == 0;
        Color color = on ? Color{255, 255, 255, 255} : kHighlight;
        gfx::outline_rect(g.x + c.col * g.cell, g.y + c.row * g.cell, g.cell, g.cell, 2, color);
    }
}

void MockupApp::draw(Screen screen) const {
    const Page& p = page(layout_, scene_);
    for (int i = 0; i < p.box_count; ++i) {
        const Box& b = p.boxes[i];
        if (b.screen != screen) continue;
        if (!(b.flags & kNoFill)) {
            bool pressed = i == pressed_box_ && touch_was_down_;
            Color fill = pressed ? kHighlight : b.color;
            gfx::fill_rect(b.x, b.y, b.w, b.h, fill);
            gfx::outline_rect(b.x, b.y, b.w, b.h, 1, darker(fill));
            draw_label(b, label_color(fill));
        } else {
            draw_label(b, {200, 200, 210, 255});
        }
    }
    if (p.has_grid && p.grid.screen == screen) draw_grid(p.grid);

    // What's being dragged follows the finger.
    if (screen == Screen::Bottom && touch_was_down_ && pressed_box_ >= 0) {
        const Box& src = p.boxes[pressed_box_];
        if (src.flags & kDragSource) {
            Box ghost{Screen::Bottom, touch_x_ - 18, touch_y_ - 18, 36, 36, src.color, src.label,
                      kLabelCenter};
            gfx::fill_rect(ghost.x, ghost.y, ghost.w, ghost.h, {src.color.r, src.color.g,
                                                                src.color.b, 200});
            gfx::outline_rect(ghost.x, ghost.y, ghost.w, ghost.h, 1, kHighlight);
            draw_label(ghost, label_color(src.color));
        }
    }
}

} // namespace nectar::mock
