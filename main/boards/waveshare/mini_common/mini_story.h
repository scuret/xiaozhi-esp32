// Mini Taco: story pictures. While Taco tells a story, the server names one of ten simple scenes and the Mini draws
// it from plain shapes, with a short caption. With two choices, the child taps one to pick what happens next, and
// the tap goes to the server as the next turn. Nothing is downloaded: every scene is drawn here.
// A tap anywhere else on the picture is a tap on the taco (start a question, send it, or stop him talking).
// Status: builds. Never run on the board, so nobody has seen how the scenes look on the real screen.
#ifndef MINI_STORY_H
#define MINI_STORY_H

#include <functional>
#include <string>

#include <lvgl.h>

#include "display/display.h"

class MiniStory {
public:
    using ChoiceFn = std::function<void(const std::string& id, int choice)>;
    // Call once after the display's own screen is built, before the cards so a card covers a picture.
    void Begin(Display* display, ChoiceFn on_choice, std::function<void()> on_tap);
    // Any thread. An unknown scene shows a plain night sky. Empty choices show no buttons.
    void Show(const std::string& id, const std::string& scene, const std::string& caption, const std::string& a,
              const std::string& b);
    // Any thread.
    void Clear();
    // Display lock held. True while a picture covers the taco.
    bool Showing() const { return panel_ != nullptr && !lv_obj_has_flag(panel_, LV_OBJ_FLAG_HIDDEN); }
    // Display lock held. True while a picture shows with two choices to tap.
    bool Choosing() const { return Showing() && row_ != nullptr && !lv_obj_has_flag(row_, LV_OBJ_FLAG_HIDDEN); }

private:
    static constexpr size_t kMaxCaption = 30;
    static constexpr size_t kMaxChoice = 22;
    static constexpr uint32_t kWaitMs = 4000;

    void Press(int choice);
    void Enable(bool on);

    Display* display_ = nullptr;
    ChoiceFn on_choice_;
    std::function<void()> on_tap_;
    std::string id_;
    lv_obj_t* panel_ = nullptr;
    lv_obj_t* art_ = nullptr;
    lv_obj_t* caption_box_ = nullptr;
    lv_obj_t* caption_ = nullptr;
    lv_obj_t* row_ = nullptr;
    lv_obj_t* button_[2] = {nullptr, nullptr};
    lv_obj_t* label_[2] = {nullptr, nullptr};
    lv_timer_t* wait_timer_ = nullptr;
};

#endif
