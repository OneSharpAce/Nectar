#pragma once
// The phone's Messages app: the PC's messages app and its texts, laid out as
// the PC does (newest first, up to 20, the texts alternating sides, each
// bubble taller by its lines past three), the list scrolled by the finger
// (the phone shows about half the PC's height).
// The texts and times are the caller's; this fills, sizes and stacks them.
// The game and nectar-preview (--messages) both draw it with this code.

#include "nectar/core/scene.h"

#include <string>
#include <vector>

namespace nectar::core {

class MessagesApp {
public:
    static constexpr int kMessages = 20; // the PC's most texts kept

    struct Entry {
        std::string text;   // its text (the female player's alt text if she is one)
        std::string sender; // the girl's first name ("Sent by", her <name>_mini portrait)
        std::string when;   // "Mon 03 | Morning"
        bool viewed = false;
        bool photo = false; // a photo attached (its View Photo button)
    };

    bool bind(Scene* scene);
    bool bound() const { return root_ >= 0; }
    int root() const { return root_; }
    // The texts as the PC lays them out; none: the PC's no-messages note
    // (the phone's error box) instead.
    void fill(const std::vector<Entry>& entries);
    // Shown (the phone on Messages) or not: the app, and its empty note
    // when there are no texts.
    void show(bool shown);
    // How far the list is scrolled (its units, 0 at the top), kept within it;
    // set_visible_height: how much of it the phone shows (its units).
    void scroll_to(float offset);
    float scroll() const { return scroll_; }
    float content_height() const { return content_; }
    void set_visible_height(float units) { visible_ = units; }
    // A message's photo button under (x, y) (bottom px), or -1; a message's
    // photo button node.
    int photo_button_at(float x, float y) const;
    int photo_button(int message) const { return message >= 0 && message < kMessages ? msgs_[message].photo : -1; }

private:
    struct Message {
        int node = -1, bubble = -1, background = -1, label = -1, time = -1, time_label = -1, photo = -1;
        int sender = -1, icon = -1, badge = -1;
        // Their places as converted (the PC moves them from there).
        float y = 0, sender_x = 0, background_x = 0, label_x = 0, time_x = 0, time_y = 0, photo_x = 0, photo_y = 0, badge_y = 0;
        // Where fill stacked it in the list, and how tall (its units).
        float top = 0, height = 0;
    };
    Scene* scene_ = nullptr;
    int root_ = -1, container_ = -1, error_ = -1, error_label_ = -1, error_overlay_ = -1, error_background_ = -1;
    float container_y_ = 0, error_label_y_ = 0, error_background_y_ = 0;
    int count_ = 0;
    Message msgs_[kMessages];
    float content_ = 0, visible_ = 291, scroll_ = 0;
};

} // namespace nectar::core
