#include "mini_alarm.h"

#include <cstdio>
#include <cstdlib>
#include <sys/time.h>

#include <esp_log.h>

#include "mini_layout.h"
#include "mini_touch.h"
#include "settings.h"

#define TAG "MiniAlarm"

static constexpr uint8_t kClockAddr = 0x51, kSeconds = 0x04;

void MiniAlarm::Begin(i2c_master_bus_handle_t bus, Display* display, Hooks hooks) {
    display_ = display;
    hooks_ = std::move(hooks);
    clock_found_ = clock_.Begin(bus, kClockAddr);
    if (!clock_found_) {
        ESP_LOGW(TAG, "No clock chip answered. The alarm works only after the Mini has been online since it started.");
    } else if (time(nullptr) < kValidTime) {
        time_t kept = 0;
        if (ReadClock(&kept)) {
            struct timeval tv = {kept, 0};
            settimeofday(&tv, nullptr);
            ESP_LOGI(TAG, "Time set from the clock chip");
        } else {
            ESP_LOGI(TAG, "The clock chip has no time yet. It is set the first time the Mini is online.");
        }
    }
    {
        Settings settings("charm");
        alarm_.on = settings.GetBool("al_on", false);
        alarm_.minute = settings.GetInt("al_min", 420);
        alarm_.days = settings.GetInt("al_days", 0);
        alarm_.light = settings.GetInt("al_light", 0);
    }

    DisplayLockGuard lock(display_);
    // On the top layer, so it covers cards, the Wi-Fi screen, and a story picture.
    panel_ = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(panel_);
    lv_obj_set_size(panel_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(panel_, DISPLAY_CORNER_INSET, 0);
    lv_obj_set_style_pad_ver(panel_, 70, 0);
    lv_obj_set_flex_flow(panel_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel_, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);  // touches stop here

    title_ = lv_label_create(panel_);
    lv_obj_set_style_text_color(title_, lv_color_hex(0x402000), 0);
    time_ = lv_label_create(panel_);
    lv_obj_set_style_text_color(time_, lv_color_hex(0x402000), 0);

    lv_obj_t* stop = lv_button_create(panel_);
    lv_obj_set_size(stop, mini_layout::kAlarmStopW, 96);
    mini::Forgive(stop);
    lv_obj_set_style_radius(stop, 48, 0);
    lv_obj_set_style_bg_color(stop, lv_color_hex(0x402000), 0);
    lv_obj_set_style_bg_opa(stop, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(stop, 0, 0);
    lv_obj_t* label = lv_label_create(stop);
    lv_label_set_text(label, "Stop");
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_center(label);
    lv_obj_add_event_cb(stop, [](lv_event_t* e) { static_cast<MiniAlarm*>(lv_event_get_user_data(e))->Stop(); },
                        LV_EVENT_CLICKED, this);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);

    lv_timer_create([](lv_timer_t* t) { static_cast<MiniAlarm*>(lv_timer_get_user_data(t))->Tick(); }, 1000, this);
}

void MiniAlarm::Set(const mini::Alarm& alarm) {
    DisplayLockGuard lock(display_);
    if (alarm == alarm_) {
        return;
    }
    alarm_ = alarm;
    stopped_ = -1;
    Settings settings("charm", true);
    settings.SetBool("al_on", alarm.on);
    settings.SetInt("al_min", alarm.minute);
    settings.SetInt("al_days", alarm.days);
    settings.SetInt("al_light", alarm.light);
    ESP_LOGI(TAG, "Alarm %s: minute %d, days 0x%02x, light %d min", alarm.on ? "on" : "off", alarm.minute, alarm.days, alarm.light);
}

bool MiniAlarm::ReadClock(time_t* out) {
    uint8_t raw[7];
    struct tm t = {};
    if (!clock_found_ || !clock_.Read(kSeconds, raw, sizeof(raw)) || !mini::ClockDecode(raw, &t)) {
        return false;
    }
    // The Mini keeps local time as if it were UTC (the server sends it that way), so no time zone is involved.
    *out = mktime(&t);
    return *out >= kValidTime;
}

// Once the Mini knows the time, the clock chip is kept in step with it.
void MiniAlarm::SyncClock(time_t now) {
    if (!clock_found_ || now < kValidTime) {
        return;
    }
    time_t kept = 0;
    if (ReadClock(&kept) && std::llabs(static_cast<long long>(kept) - static_cast<long long>(now)) <= 2) {
        return;
    }
    struct tm t = {};
    localtime_r(&now, &t);
    uint8_t raw[7];
    mini::ClockEncode(t, raw);
    if (clock_.Write(kSeconds, raw, sizeof(raw))) {
        ESP_LOGI(TAG, "Clock chip set");
    }
}

// Every second, on the LVGL task with the display lock held.
void MiniAlarm::Tick() {
    time_t now = time(nullptr);
    if (seconds_++ % kClockCheckS == 5) {
        SyncClock(now);
    }
    if (now < kValidTime) {
        return;  // the time is not known, so no alarm can be trusted
    }
    struct tm t = {};
    localtime_r(&now, &t);
    auto state = mini::AlarmAt(alarm_, t.tm_wday, t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec);
    if (state.phase == mini::AlarmPhase::kNone) {
        stopped_ = -1;
        if (showing_) Hide();
        return;
    }
    if (state.which == stopped_) {
        return;
    }
    Show(state, t);
    if (state.phase == mini::AlarmPhase::kRing && seconds_ % kRingEveryS == 0 && hooks_.ring) {
        hooks_.ring();
    }
}

// Display lock held. The glow goes from a deep ember to a warm yellow as the light fills.
void MiniAlarm::Show(const mini::AlarmNow& now, const struct tm& t) {
    auto mix = [&now](int from, int to) { return static_cast<uint8_t>(from + (to - from) * now.progress / 100); };
    lv_obj_set_style_bg_color(panel_, lv_color_make(mix(0x60, 0xFF), mix(0x1C, 0xC0), mix(0x00, 0x60)), 0);
    lv_label_set_text(title_, now.phase == mini::AlarmPhase::kRing ? "Good morning!" : "Almost time to wake up");
    int hour = t.tm_hour % 12 == 0 ? 12 : t.tm_hour % 12;
    lv_label_set_text_fmt(time_, "%d:%02d %s", hour, t.tm_min, t.tm_hour < 12 ? "AM" : "PM");
    if (!showing_) {
        showing_ = true;
        // The top layer has no font of its own: use the screen's, which is set by the time anything shows.
        lv_obj_set_style_text_font(panel_, lv_obj_get_style_text_font(lv_screen_active(), LV_PART_MAIN), 0);
        lv_obj_remove_flag(panel_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(panel_);
    }
    if (hooks_.light) hooks_.light(5 + now.progress * 95 / 100);
}

void MiniAlarm::Hide() {
    showing_ = false;
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    if (hooks_.done) hooks_.done();
}

// Runs on the LVGL task. Stop ends this alarm, light and sound, until its next day.
void MiniAlarm::Stop() {
    time_t now = time(nullptr);
    struct tm t = {};
    localtime_r(&now, &t);
    stopped_ = mini::AlarmAt(alarm_, t.tm_wday, t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec).which;
    Hide();
}
