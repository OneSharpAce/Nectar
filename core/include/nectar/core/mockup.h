#pragma once
// Layout mockups: placeholder boxes at real screen sizes, with working
// touch areas, showing two ways to split the 1200x900 game across the 3DS's
// two screens. The tests run them; the app doesn't.
//
//   Layout A: scene on top; touch puzzle grid / buttons / phone below
//   Layout B: the original 4:3 screen scaled onto the top screen
//             (grid driven by D-pad + A); phone and menus below
//
// Each layout has two scenes: Date (puzzle) and Location (talk, gifts,
// travel). Positions in layout B are approximate (scaled from 1200x900).

#include "nectar/platform/gfx.h"
#include "nectar/platform/input.h"

#include <cstdint>

namespace nectar::mock {

enum class Layout : std::uint8_t { A, B };
enum class Scene : std::uint8_t { Date, Location };

enum BoxFlags : std::uint8_t {
    kTouch = 1 << 0,       // reacts to taps
    kDragSource = 1 << 1,  // can be dragged onto a drop target
    kDropTarget = 1 << 2,
    kLabelCenter = 1 << 3, // label centered (default: top-left)
    kNoFill = 1 << 4,      // label only
};

struct Box {
    gfx::Screen screen;
    float x, y, w, h;
    gfx::Color color;
    const char* label;
    std::uint8_t flags;
};

struct Grid {
    gfx::Screen screen;
    float x, y, cell;
    int cols, rows;
    bool touch; // false: D-pad cursor + A
};

struct Page {
    const Box* boxes;
    int box_count;
    bool has_grid;
    Grid grid;
};

const Page& page(Layout layout, Scene scene);

struct GridCell {
    int col = 0, row = 0;
};
inline bool operator==(GridCell a, GridCell b) { return a.col == b.col && a.row == b.row; }

bool grid_cell_at(const Grid& grid, float x, float y, GridCell* out);
// The cells a drag from `from` to `to` covers. A token moves along one row or
// column, whichever axis the drag moved further on (row on a tie). Returns
// the count written (at most `max`), in order from `from`.
int drag_line(GridCell from, GridCell to, GridCell* out, int max);

class MockupApp {
public:
    void update(const input::State& in, float dt);
    void draw(gfx::Screen screen) const;

    Layout layout() const { return layout_; }
    Scene scene() const { return scene_; }
    // "Layout A - Date" plus the controls.
    const char* status() const;
    // The last thing the player did ("tap Talk", "move (2,3) -> (5,3)").
    const char* last_event() const { return event_; }

private:
    void reset_interaction();
    void set_event(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    void update_touch(const input::State& in);
    void update_cursor(const input::State& in);
    int hit_box(gfx::Screen screen, float x, float y, std::uint8_t flags) const;
    void draw_grid(const Grid& grid) const;

    Layout layout_ = Layout::A;
    Scene scene_ = Scene::Date;
    float time_ = 0;

    // Touch
    bool touch_was_down_ = false;
    float touch_x_ = 0, touch_y_ = 0;
    int pressed_box_ = -1;

    // Grid move in progress (touch on A, D-pad + A on B)
    bool grid_active_ = false;
    GridCell grid_from_, grid_to_;
    GridCell cursor_;

    char event_[96] = "";
    mutable char status_[96] = "";
};

} // namespace nectar::mock
