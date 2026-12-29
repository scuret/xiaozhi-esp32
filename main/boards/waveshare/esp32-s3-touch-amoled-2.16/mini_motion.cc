#include "mini_motion.h"

#include <esp_log.h>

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
    saved_.screen = static_cast<int8_t>(settings.GetInt("m_screen", 0));
    saved_.up = static_cast<int8_t>(settings.GetInt("m_up", 0));
    sense_.Restore(saved_);
    ESP_LOGI(TAG, "Motion chip found. Screen side %d, up %d (0 is not learned yet).", saved_.screen, saved_.up);
    DisplayLockGuard lock(display);
    lv_timer_create([](lv_timer_t* t) { static_cast<MiniMotion*>(lv_timer_get_user_data(t))->Tick(); }, kTickMs, this);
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
    if (!enabled_) {
        if (face_down_) {
            face_down_ = false;
            if (hooks_.face_down) hooks_.face_down(false);
        }
        return;
    }
    uint8_t raw[6];
    if (!chip_.Read(kAccel, raw, sizeof(raw))) {
        if (++errors_ == kMaxErrors) {
            ESP_LOGW(TAG, "The motion chip stopped answering. Shake and tilt play is off until the next start.");
        }
        return;
    }
    errors_ = 0;
    auto axis = [&raw](int i) { return static_cast<int16_t>(raw[i] | (raw[i + 1] << 8)) / kPerG; };
    bool touched = !ignore_touch_ && lv_display_get_inactive_time(nullptr) < 300;
    auto out = sense_.Feed(axis(0), axis(2), axis(4), lv_tick_get(), touched);

    auto learned = sense_.learned();
    if (!(learned == saved_)) {
        saved_ = learned;
        Settings settings("charm", true);
        settings.SetInt("m_screen", learned.screen);
        settings.SetInt("m_up", learned.up);
        ESP_LOGI(TAG, "Learned which way the chip sits: screen side %d, up %d", learned.screen, learned.up);
    }
    if (out.face_down != face_down_) {
        face_down_ = out.face_down;
        if (hooks_.face_down) hooks_.face_down(face_down_);
    }
    if (face_down_) {
        return;
    }
    if (out.shake && hooks_.shake) hooks_.shake();
    if (out.pickup && hooks_.pickup) hooks_.pickup();
    if (out.lean_known && out.lean_deg != 0 && hooks_.lean) hooks_.lean(out.lean_deg);
}
