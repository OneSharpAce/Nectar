#pragma once

// START's menu: the PC tooltip's bubble in the middle of the bottom
// screen, over that screen's background alone (the place's blur in the game,
// the gradient on the title), both screens dimmed as the HunieBee's pause.
// In the game: "Anything since your last travel will be lost." over Return
// to Title and Exit Game; on the title: "Close Nectar?" over Exit Game. Its
// pieces are the layouts' Menu* lines (location.txt, title.txt), hidden by
// code until it opens. START, B or a tap outside the bubble closes it. The
// PC has no such menu (Nectar's own change).
//
// The same box offers a HuniePop3DS save on the title (its Offer* lines in
// title.txt): two lines over Load Save and Not Now.

#include "nectar/platform/gfx.h"
#include "nectar/platform/input.h"

namespace nectar::core {

class Scene;

class QuitMenu {
public:
    enum class Action { None, ReturnToTitle, ExitGame, LoadSave, NotNow, Cancel };

    // Hides the scene's Menu* and Offer* pieces: called as a scene with them
    // loads (the layout can't hide them: the converter leaves a hidden
    // sprite's art out).
    static void hide_pieces(Scene* scene);
    // Shows the scene's <prefix>* pieces: Menu (START's: the buttons it has,
    // Return to Title only in the game's, then Exit Game and Cancel) or
    // Offer (Load Save, Not Now). Cancel only closes it, as B does.
    // False, and nothing shown, when the scene lacks them.
    bool open(Scene* scene, const char* prefix = "Menu");
    void close();
    bool is_open() const { return scene_ != nullptr; }
    // While open: a tap on a button acts on its let-go over it; the D-pad
    // shows the frame on the first button, then moves it; A picks it.
    // Returns a chosen action (the menu closes with it).
    Action update(const input::State& in);
    // After the screen's own drawing: the dim, then (the bottom) the bubble,
    // its text and buttons and the frame.
    void draw(gfx::Screen screen) const;

private:
    static constexpr int kButtons = 3;
    struct Button {
        int box[2] = {-1, -1}; // the pink box's halves
        int label = -1;
        Action action = Action::None;
    };
    bool button_rect(int i, float* x0, float* y0, float* x1, float* y1) const;
    int button_at(float x, float y) const;
    void set_pressed(int i);

    Scene* scene_ = nullptr;
    int bubble_[2] = {-1, -1};
    int lines_[2] = {-1, -1};
    Button buttons_[kButtons];
    int button_count_ = 0;
    int nodes_[16] = {};
    int node_count_ = 0;
    int focus_ = -1;   // the D-pad's frame (-1: not shown yet)
    int pressed_ = -1; // the button under the finger
    bool was_down_ = false;
    float last_x_ = 0, last_y_ = 0;
};

} // namespace nectar::core
