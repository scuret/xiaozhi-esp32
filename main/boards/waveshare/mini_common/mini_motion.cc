#include "mini_motion.h"

#include <cmath>

#include <esp_log.h>
#include <esp_timer.h>

#include "mini_layout.h"
#include "settings.h"

#define TAG "MiniMotion"

// QMI8658 registers, from its datasheet.
static constexpr uint8_t kWhoAmI = 0x00, kCtrl1 = 0x02, kCtrl2 = 0x03, kCtrl7 = 0x08, kAccel = 0x35;
static constexpr uint8_t kChipId = 0x05;
static constexpr float kPerG = 8192.f;  // at the 4 g range

void MiniMotion::Begin(i2c_master_bus_handle_t bus, Display* display, Hooks hooks) {
    hooks_ = std::move(hooks);
    uint8_t id = 0;
    // The address depends on one pin of the chip. Waveshare's examples use 0x6B.
    if (!(chip_.Begin(bus, 0x6B) || chip_.Begin(bus, 0x6A)) || !chip_.Read(kWhoAmI, &id, 1) || id != kChipId) {
        ESP_LOGW(TAG, "No motion chip answered (id 0x%02x). Shake and tilt play is off.", id);
        return;
    }
    // Count up through the registers on a read; 4 g range at about 60 readings a second; accelerometer only.
    if (!chip_.Write(kCtrl1, 0x40) || !chip_.Write(kCtrl2, 0x17) || !chip_.Write(kCtrl7, 0x01)) {
        ESP_LOGW(TAG, "The motion chip did not take its settings. Shake and tilt play is off.");
        return;
    }
    found_ = true;
    Settings settings("charm");
    enabled_ = settings.GetBool("motion", true);
    // Which way the chip sits is fixed by the board (its mini_layout.h). Earlier firmware learned it from touches and kept
    // what it learned in "m_screen" and "m_up". Those could be wrong, and are no longer read or written.
    saved_.screen = MOTION_SCREEN_SIGN;
    saved_.up = MOTION_UP_AXIS;
    sense_.Restore(saved_);
    ESP_LOGI(TAG, "Motion chip found. Fixed mounting: screen side %d, up axis %d.", saved_.screen, saved_.up);
    DisplayLockGuard lock(display);
    timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<MiniMotion*>(lv_timer_get_user_data(t))->Tick(); }, kTickMs, this);
}

// Display lock held.
void MiniMotion::SetHop(bool on) {
    if (hop_.exchange(on) == on || timer_ == nullptr) {
        return;
    }
    slow_ms_ = 0;
    lv_timer_set_period(timer_, on ? mini::kHopReadMs : kTickMs);
}

void MiniMotion::SetEnabled(bool on) {
    if (enabled_.exchange(on) != on) {
        Settings("charm", true).SetBool("motion", on);
    }
}

// Runs on the LVGL task, with the display lock held.
void MiniMotion::Tick() {
    if (!found_ || errors_ >= kMaxErrors) {
        return;
    }
    const bool game = game_;
    const bool hop = hop_;
    const bool play = enabled_ || game || hop;
    const bool lift = lift_on_;
    if (!play) {
        if (face_down_) {
            face_down_ = false;
            if (hooks_.face_down) hooks_.face_down(false);
        }
        // With nothing to do the chip is still read now and then, for the health report only.
        if (!lift && ++idle_ticks_ < kHealthTicks) {
            return;
        }
    }
    idle_ticks_ = 0;
    uint8_t raw[6];
    if (!chip_.Read(kAccel, raw, sizeof(raw))) {
        if (++errors_ == kMaxErrors) {
            ESP_LOGW(TAG, "The motion chip stopped answering. Shake and tilt play is off until the next start.");
        }
        std::lock_guard<std::mutex> lock(health_mutex_);
        health_.errors = errors_;
        return;
    }
    errors_ = 0;
    auto axis = [&raw](int i) { return static_cast<int16_t>(raw[i] | (raw[i + 1] << 8)) / kPerG; };
    if (hop) {
        const float x = axis(0), y = axis(2), z = axis(4);
        const int64_t now_ms = esp_timer_get_time() / 1000;
        if (hooks_.hop) hooks_.hop(std::sqrt(x * x + y * y + z * z), now_ms);
        // The readers below were written for one reading every 50 ms, and keep that pace.
        if (now_ms - slow_ms_ < static_cast<int64_t>(kTickMs) - 5) {
            return;
        }
        slow_ms_ = now_ms;
    }
    // Pick up to wake. The board decides whether the screen may light: this only says "that was a lift".
    if (lift && lift_.Feed(axis(0), axis(2), axis(4), esp_timer_get_time() / 1000) && hooks_.lift) {
        hooks_.lift();
    }
    // touched is always false: the mounting is fixed, so touches teach it nothing.
    auto out = sense_.Feed(axis(0), axis(2), axis(4), lv_tick_get(), false);
    lean_ = out.lean_known ? out.lean_deg : 0;
    Note(out.face_down);
    if (!play) {
        return;  // read for a lift or for the health report: nothing is done with it
    }
    if (out.face_down != face_down_) {
        face_down_ = out.face_down;
        if (hooks_.face_down) hooks_.face_down(face_down_);
    }
    if (face_down_ || game || hop) {
        return;
    }
    if (out.shake && hooks_.shake) hooks_.shake();
    if (out.pickup && hooks_.pickup) hooks_.pickup();
    if (out.lean_known && out.lean_deg != 0 && hooks_.lean) hooks_.lean(out.lean_deg);
}

// LVGL task, display lock held.
void MiniMotion::Note(bool sense_down) {
    float roll = 0, pitch = 0;
    sense_.Tilt(&roll, &pitch);
    std::lock_guard<std::mutex> lock(health_mutex_);
    health_.errors = errors_;
    health_.x = sense_.gx();
    health_.y = sense_.gy();
    health_.z = sense_.gz();
    health_.roll = roll;
    health_.pitch = pitch;
    health_.lean = lean_;
    health_.face_down = sense_down;
}

mini::MotionHealth MiniMotion::Health() {
    std::lock_guard<std::mutex> lock(health_mutex_);
    mini::MotionHealth m = health_;
    m.ok = found_ && m.errors < kMaxErrors;
    m.up_axis = MOTION_UP_AXIS;
    m.sign = MOTION_SCREEN_SIGN;
    return m;
}
