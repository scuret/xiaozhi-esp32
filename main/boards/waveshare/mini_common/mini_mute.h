// Mini Taco: "ears off". A switch on the screen that shuts the microphone, for a child or a grown-up.
//
// The switch is a small ear in the bottom left corner of the taco's own screen. Holding a finger on it for one
// second flips it: a ring fills round the ear while the finger is down, and letting go early does nothing. A tap
// meant for the taco, a brush, or a finger sliding past never flips it. This was chosen over a tap with a
// "sure?" question because a child who cannot read can do it, and over a side button because the 1.8 board has
// no button to spare.
//
// Ears off: the ear turns tomato red with a line through it and stays that way, beside the taco. Each flip, and
// each try to talk while the ears are off, shows a large ear in the middle of the screen for a moment with
// "Ears off" or "Ears on". Everything is drawn from shapes: there are no new pictures.
// The board keeps the setting, tells the server, and shuts the microphone (mini_board.h, SetMuted).
// Status: builds. Never run on a board.
#ifndef MINI_MUTE_H
#define MINI_MUTE_H

#include <atomic>
#include <functional>

#include <lvgl.h>

#include "display/display.h"
#include "mini_timer_logic.h"

class MiniMute {
public:
    struct Hooks {
        std::function<void(bool muted)> flip;  // LVGL task: the switch was held. The board decides and calls Set.
        std::function<void()> busy;            // a finger on the switch counts as use
    };
    // Call once the taco is on the display's own screen, and before the things that cover him are made.
    void Begin(Display* display, Hooks hooks);
    // Any task. The ear's look. announce: also show the large ear with its words for a moment.
    void Set(bool muted, bool announce);
    // Any task. Someone tried to talk with the ears off: show the large ear for a moment, so they see why.
    void Nudge();
    bool muted() const { return muted_; }

private:
    static constexpr int kSize = 64;
    static constexpr uint32_t kHoldTickMs = 40, kBadgeMs = 1600;
    static constexpr uint32_t kTomato = mini::kTimerTomato, kLettuce = mini::kTimerLettuce;

    static int64_t NowMs();
    void OnEar(lv_event_t* e);
    void HoldTick();
    void DrawSwitch(lv_event_t* e);
    void ShowBadge();
    // An ear from two arcs and a line, with a line through it when off. size is the height it is drawn at.
    static void DrawEar(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t size, lv_color_t color, bool crossed, lv_color_t cross);

    Display* display_ = nullptr;
    Hooks hooks_;
    std::atomic<bool> muted_{false};
    mini::EarHold hold_;          // LVGL task
    lv_obj_t* ear_ = nullptr;
    lv_timer_t* hold_timer_ = nullptr;
    lv_obj_t* badge_ = nullptr;
    lv_obj_t* badge_ear_ = nullptr;
    lv_obj_t* badge_text_ = nullptr;
    lv_timer_t* badge_timer_ = nullptr;
};

#endif
