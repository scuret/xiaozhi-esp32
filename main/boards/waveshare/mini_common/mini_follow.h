// Mini Taco: the follow-up window's listening mark. After Taco answers, the Mini opens its microphone by itself
// for a few seconds (mini_follow_logic.h), and nobody tapped, so the screen has to say so. The mark is a soft
// green ring that breathes round the ear in the bottom left corner, the same ear that is the "ears off" switch:
// the ears are open now. It is one LVGL object with a border, and it takes no touches.
// Its size is in each board's mini_layout.h (kFollowRing, kFollowRingWidth).
// Status: builds. Never seen on a board.
#ifndef MINI_FOLLOW_H
#define MINI_FOLLOW_H

#include <lvgl.h>

#include "display/display.h"
#include "mini_timer_logic.h"

class MiniFollow {
public:
    // Call once on the taco's own screen, beside the ear, before the things that cover him are made.
    void Begin(Display* display);
    // Display lock held. Shows or hides the ring.
    void Show(bool on);
    bool showing() const { return showing_; }

private:
    static constexpr uint32_t kBreathMs = 900;
    static constexpr uint32_t kColor = mini::kTimerLettuce;

    lv_obj_t* ring_ = nullptr;
    bool showing_ = false;  // display lock
};

#endif
