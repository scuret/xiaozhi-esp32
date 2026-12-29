// Mini Taco: the wake-up alarm and its light, and the board's clock chip (PCF85063, on the shared I2C bus).
// The alarm is kept on the Mini and rings by the Mini's own clock, so it works with Wi-Fi down. The clock chip keeps
// the time while the Mini is off, as long as the battery has charge: at a start without Wi-Fi the time comes from it.
// For some minutes before the alarm the whole screen glows warm and brightens. Then a sound repeats until Stop is
// tapped, or for five minutes. The Mini must be switched on: nothing here can switch it on.
// The when is worked out in mini_logic.h, which is tested on a computer.
// Status: builds. Never run on the board.
#ifndef MINI_ALARM_H
#define MINI_ALARM_H

#include <functional>

#include <driver/i2c_master.h>
#include <lvgl.h>

#include "display/display.h"
#include "mini_i2c.h"
#include "mini_logic.h"

class MiniAlarm {
public:
    // All of these run on the LVGL task with the display lock held.
    struct Hooks {
        std::function<void(int percent)> light;  // the screen brightness the light wants now
        std::function<void()> done;              // the alarm is over: back to the usual brightness
        std::function<void()> ring;              // play the alarm sound once
    };
    // Call once the display's own screen is built. Sets the time from the clock chip if the Mini has none yet.
    void Begin(i2c_master_bus_handle_t bus, Display* display, Hooks hooks);
    // Any thread. Kept across restarts.
    void Set(const mini::Alarm& alarm);
    // LVGL task. True while the light or the alarm is on the screen.
    bool showing() const { return showing_; }

private:
    static constexpr time_t kValidTime = 1735689600;  // 2025-01-01: before this the clock was never set
    static constexpr uint32_t kRingEveryS = 3;
    static constexpr uint32_t kClockCheckS = 60;

    void Tick();
    void SyncClock(time_t now);
    bool ReadClock(time_t* out);
    void Show(const mini::AlarmNow& now, const struct tm& t);
    void Hide();
    void Stop();

    Display* display_ = nullptr;
    MiniI2c clock_;
    bool clock_found_ = false;
    Hooks hooks_;
    mini::Alarm alarm_;  // guarded by the display lock
    bool showing_ = false;
    int stopped_ = -1;   // the alarm of the week that was stopped by hand
    uint32_t seconds_ = 0;
    lv_obj_t* panel_ = nullptr;
    lv_obj_t* title_ = nullptr;
    lv_obj_t* time_ = nullptr;
};

#endif
