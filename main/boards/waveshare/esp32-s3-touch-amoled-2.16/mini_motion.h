// Mini Taco: shake and tilt play, from the board's motion chip (QMI8658, on the shared I2C bus).
// Shaken, the taco gets dizzy. Tilted, he leans. Picked up, the screen wakes. Laid on its screen, it goes dark.
// The thinking is in mini_logic.h, which is tested on a computer. If the chip does not answer, all of this is off
// and nothing else is affected.
// Status: builds. Never run on the board. The chip's settings come from its datasheet, and nobody has checked which
// way it sits on the board, so the Mini learns that from touches (see mini_logic.h).
#ifndef MINI_MOTION_H
#define MINI_MOTION_H

#include <atomic>
#include <functional>

#include <driver/i2c_master.h>
#include <lvgl.h>

#include "display/display.h"
#include "mini_i2c.h"
#include "mini_logic.h"

class MiniMotion {
public:
    // All of these run on the LVGL task with the display lock held.
    struct Hooks {
        std::function<void()> shake;
        std::function<void()> pickup;
        std::function<void(bool down)> face_down;
        std::function<void(int deg)> lean;  // called while he is tilted; right is positive
    };
    void Begin(i2c_master_bus_handle_t bus, Display* display, Hooks hooks);
    // Any thread. Kept across restarts.
    void SetEnabled(bool on);
    // Any thread. While set, a touch teaches it nothing: the screen is dark, and the touch may be a pocket.
    void IgnoreTouch(bool on) { ignore_touch_ = on; }
    bool found() const { return found_; }

private:
    static constexpr uint32_t kTickMs = 50;
    static constexpr int kMaxErrors = 20;

    void Tick();

    MiniI2c chip_;
    Hooks hooks_;
    mini::MotionSense sense_;
    mini::MotionSense::Learned saved_;
    bool found_ = false;
    bool face_down_ = false;
    int errors_ = 0;
    std::atomic<bool> enabled_{true};
    std::atomic<bool> ignore_touch_{false};
};

#endif
