#include "nectar/core/messages_app.h"
#include "nectar/core/game_text.h"

#include "nectar/platform/gfx.h"

#include <cctype>
#include <cstdio>

namespace nectar::core {

namespace {
// The PC's texts: a bubble 140 tall for three lines, 23 a line more; 2
// between them; the list 12 shorter at its end (as the PC's app lays it out).
constexpr float kBubbleW = 456, kBubbleH = 140, kLine = 23, kGap = 2, kEndTrim = 12;
// An odd text's parts moved to the other side (as the PC does).
constexpr float kSenderShift = 401, kBackgroundShift = -19, kLabelShift = -61, kTimeShift = -131, kPhotoShift = 295;
constexpr float kBadgeUp = 17;
// The list the phone shows (its units: the app's top 12 down to the bottom
// row's case at 205 px); it's dragged with the finger (no scroll bar).
constexpr float kVisible = 291;
// The error box sits mid-way down the PC's 584 units of app; up by what the
// phone doesn't show, to the middle of its 291 (the PC's offset for the
// app's error box).
constexpr float kErrorRaise = (584 - kVisible) * 0.5f;
} // namespace

bool MessagesApp::bind(Scene* scene) {
    scene_ = scene;
    Scene& s = *scene;
    root_ = s.find_path("CellPhone/CellAppWindow/UICellApps/MessagesCellApp");
    container_ = root_ >= 0 ? s.find_child(root_, "MessagesMessageContainer") : -1;
    error_ = s.find_path("CellPhone/CellAppWindow/CellAppError");
    error_label_ = error_ >= 0 ? s.find_child(error_, "CellAppErrorLabel") : -1;
    error_overlay_ = error_ >= 0 ? s.find_child(error_, "CellAppErrorOverlay") : -1;
    error_background_ = error_ >= 0 ? s.find_child(error_, "CellAppErrorBackground") : -1;
    if (const NodeAnim* a = s.anim(error_label_)) error_label_y_ = a->y;
    if (const NodeAnim* a = s.anim(error_background_)) error_background_y_ = a->y;
    if (container_ < 0) {
        root_ = -1;
        return false;
    }
    if (const NodeAnim* a = s.anim(container_)) container_y_ = a->y;
    visible_ = kVisible;
    for (int i = 0; i < kMessages; ++i) {
        Message& m = msgs_[i];
        char name[32];
        std::snprintf(name, sizeof name, "MessagesMessage%d", i);
        m.node = s.find_child(container_, name);
        if (m.node < 0) continue;
        m.bubble = s.find_child(m.node, "MessagesMessageBubble");
        m.background = s.find_child(m.bubble, "MessagesMessageBackground");
        m.label = s.find_child(m.bubble, "MessagesMessageLabel");
        m.time = s.find_child(m.bubble, "MessagesMessageTime");
        m.time_label = s.find_child(m.time, "MessagesMessageTimeLabel");
        m.photo = s.find_child(m.bubble, "MessagesMessagePhotoButton");
        m.sender = s.find_child(m.node, "MessagesMessageSender");
        m.icon = s.find_child(m.sender, "MessagesMessageGirlIcon");
        m.badge = s.find_child(m.sender, "MessagesMessageNew");
        auto x_of = [&](int n) { const NodeAnim* a = s.anim(n); return a ? a->x : 0.0f; };
        auto y_of = [&](int n) { const NodeAnim* a = s.anim(n); return a ? a->y : 0.0f; };
        m.y = y_of(m.node);
        m.sender_x = x_of(m.sender);
        m.background_x = x_of(m.background);
        m.label_x = x_of(m.label);
        m.time_x = x_of(m.time);
        m.time_y = y_of(m.time);
        m.photo_x = x_of(m.photo);
        m.photo_y = y_of(m.photo);
        m.badge_y = y_of(m.badge);
    }
    return true;
}

void MessagesApp::fill(const std::vector<Entry>& entries) {
    if (!bound()) return;
    Scene& s = *scene_;
    const int count = static_cast<int>(entries.size()) < kMessages ? static_cast<int>(entries.size()) : kMessages;
    float y = 0;
    for (int i = 0; i < kMessages; ++i) {
        Message& m = msgs_[i];
        if (m.node < 0) continue;
        s.set_hidden(m.node, i >= count);
        if (i >= count) continue;
        const Entry& e = entries[static_cast<std::size_t>(i)];
        s.set_text(m.label, e.text.c_str());
        s.set_text(m.time_label, (game_text(GameText::SentBy) + e.sender + " | " + e.when).c_str());
        std::string icon;
        for (char ch : e.sender) icon += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        s.set_sprite(m.icon, (icon + "_mini").c_str());
        // Its bubble: 23 taller a line past three; the time and photo button
        // down with its bottom.
        const int lines = s.text_lines(m.label);
        const float h = kBubbleH + kLine * static_cast<float>(lines > 3 ? lines - 3 : 0);
        s.set_dimensions(m.background, kBubbleW, h);
        const bool odd = i % 2 != 0;
        auto at = [&](int n, float x, float yy) {
            if (NodeAnim* a = s.anim(n)) a->x = x, a->y = yy;
        };
        at(m.time, m.time_x + (odd ? kTimeShift : 0), m.time_y + (h - kBubbleH));
        at(m.photo, m.photo_x + (odd ? kPhotoShift : 0), m.photo_y + (h - kBubbleH));
        if (NodeAnim* a = s.anim(m.sender)) a->x = m.sender_x + (odd ? kSenderShift : 0);
        if (NodeAnim* a = s.anim(m.background)) a->x = m.background_x + (odd ? kBackgroundShift : 0);
        if (NodeAnim* a = s.anim(m.label)) a->x = m.label_x + (odd ? kLabelShift : 0);
        // "New" until read (its badge raised 17, as the PC does).
        if (NodeAnim* a = s.anim(m.badge)) {
            a->y = m.badge_y - kBadgeUp;
            a->alpha = e.viewed ? 0.0f : 1.0f;
        }
        // The photo button only with a photo (the PC disables it without one).
        s.set_hidden(m.photo, !e.photo);
        if (NodeAnim* a = s.anim(m.node)) a->y = m.y + y;
        m.top = y;
        m.height = h;
        y += h + kGap;
    }
    content_ = count ? y - kEndTrim : 0;
    count_ = count;
    scroll_to(0);
}

void MessagesApp::show(bool shown) {
    if (!bound()) return;
    Scene& s = *scene_;
    s.set_hidden(root_, !shown);
    // None: the NoMessagesYet note (as the PC's app shows its error box:
    // no overlay, its box at 0.32), in the middle of what the phone shows.
    if (error_ < 0) return;
    const bool error = shown && count_ == 0;
    s.set_hidden(error_, !error);
    if (!error) return;
    s.set_text(error_label_, game_text(GameText::NoMessagesYet));
    if (NodeAnim* a = s.anim(error_overlay_)) a->alpha = 0;
    if (NodeAnim* a = s.anim(error_background_)) a->alpha = 0.32f, a->y = error_background_y_ - kErrorRaise;
    if (NodeAnim* a = s.anim(error_label_)) a->alpha = 1, a->y = error_label_y_ - kErrorRaise;
}

void MessagesApp::scroll_to(float offset) {
    const float most = content_ > visible_ ? content_ - visible_ : 0;
    scroll_ = offset < 0 ? 0 : offset > most ? most : offset;
    if (NodeAnim* a = scene_->anim(container_)) a->y = container_y_ - scroll_;
    // Only the texts in view drawn (their words are most of the frame's
    // work, too much for the Old 3DS with all 20); the "New" badge and
    // portrait reach a little past a bubble's top.
    constexpr float kReach = 40;
    for (int i = 0; i < count_; ++i) {
        const Message& m = msgs_[i];
        if (m.node < 0) continue;
        scene_->set_hidden(m.node, m.top + m.height < scroll_ - kReach || m.top > scroll_ + visible_ + kReach);
    }
}

int MessagesApp::photo_button_at(float x, float y) const {
    const int b = scene_->hit_test(gfx::Screen::Bottom, x, y);
    for (int i = 0; i < kMessages; ++i) {
        if (b >= 0 && b == msgs_[i].photo && !scene_->hidden(msgs_[i].node) && !scene_->hidden(msgs_[i].photo)) return i;
    }
    return -1;
}

} // namespace nectar::core
