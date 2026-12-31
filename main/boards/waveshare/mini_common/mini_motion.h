// Mini Taco: shake and tilt play, from the board's motion chip (QMI8658, on the shared I2C bus).
// Shaken, the taco gets dizzy. Tilted left or right, he leans. Laid on its screen, it goes nearly dark.
// The thinking is in mini_logic.h, which is tested on a computer. If the chip does not answer, all of this is off
// and nothing else is affected.
// Status: builds. The chip's settings come from its datasheet. Which way it sits is fixed in each board's
// mini_layout.h (MOTION_SCREEN_SIGN, MOTION_UP_AXIS). The first firmware learned it from touches, and on the real
// board it learned the wrong axis. The next took it from Waveshare's demo, and on the real 2.16 that was a quarter
// turn off: the taco leaned when the Mini was tipped toward and away. The 2.16's up axis was corrected on
// 2026-12-30 from what the board did. Its screen sign, and both of the 1.8's numbers, are not yet confirmed.
#ifndef MINI_MOTION_H
#define MINI_MOTION_H

#include <atomic>
#include <functional>
#include <mutex>

#include <driver/i2c_master.h>
#include <lvgl.h>

#include "display/display.h"
#include "mini_hop_logic.h"
#include "mini_i2c.h"
#include "mini_lift_logic.h"
#include "mini_logic.h"

class MiniMotion {
public:
    // All of these run on the LVGL task with the display lock held.
    struct Hooks {
        std::function<void()> shake;
        std::function<void()> pickup;
        std::function<void(bool down)> face_down;
        std::function<void(int deg)> lean;  // called while he is tilted; right is positive
        std::function<void()> lift;         // picked up: still, then a push and a tilt (mini_lift_logic.h)
        // While hops are counted: the size of the pull in g at each reading, and when (ms since the start).
        std::function<void(float g, int64_t now_ms)> hop;
    };
    void Begin(i2c_master_bus_handle_t bus, Display* display, Hooks hooks);
    // Any thread. Kept across restarts.
    void SetEnabled(bool on);
    bool found() const { return found_; }
    // True while the chip answers: found at the start, and not given up on since.
    bool working() const { return found_ && errors_ < kMaxErrors; }
    // Any thread. While a tilt game runs the chip is read even when shake and tilt play is switched off, and the
    // taco does not get dizzy or lean. Lying face down is still noticed.
    void SetGame(bool on) { game_ = on; }
    // Display lock held. While hops are counted the chip is read every mini::kHopReadMs, and each reading's size
    // goes to the hop hook. The taco does not get dizzy or lean, and everything else keeps its usual 50 ms pace.
    void SetHop(bool on);
    // Any thread. Pick up to wake: while on, the chip is read for lifts even when shake and tilt play is off.
    // The board keeps the setting.
    void SetLift(bool on) { lift_on_ = on; }
    // LVGL task. How the Mini is tipped, for the tilt games, as two angles in degrees (mini::MotionSense::Tilt):
    // right is the roll (the right edge lower), down is the pitch (0 on its back, 90 upright). False when not known.
    bool Tilt(float* right, float* down) const { return working() && sense_.Tilt(right, down); }
    // Any thread. The latest reading, for the health report. With shake and tilt play and pick up to wake both
    // off, the chip is still read about once a second so this stays true.
    mini::MotionHealth Health();

private:
    static constexpr uint32_t kTickMs = 50;
    static constexpr int kMaxErrors = 20;
    static constexpr int kHealthTicks = 20;  // with everything off, one reading in this many ticks

    void Tick();

    MiniI2c chip_;
    Hooks hooks_;
    mini::MotionSense sense_;
    mini::LiftWake lift_;
    mini::MotionSense::Learned saved_;
    bool found_ = false;
    bool face_down_ = false;
    int errors_ = 0;
    std::atomic<bool> enabled_{true};
    std::atomic<bool> game_{false};
    std::atomic<bool> lift_on_{false};
    std::atomic<bool> hop_{false};
    lv_timer_t* timer_ = nullptr;
    int64_t slow_ms_ = 0;  // when the 50 ms readers last ran, while hops are counted
    int idle_ticks_ = 0;
    int lean_ = 0;
    void Note(bool sense_down);   // LVGL task: copies the reading into health_
    std::mutex health_mutex_;
    mini::MotionHealth health_;   // guarded by health_mutex_
};

#endif
