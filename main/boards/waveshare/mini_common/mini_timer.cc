#include "mini_timer.h"

#include <esp_log.h>
#include <esp_timer.h>

#include "mini_layout.h"
#include "mini_touch.h"

#define TAG "MiniTimer"

int64_t MiniTimer::NowMs() { return esp_timer_get_time() / 1000; }

static void Show(lv_obj_t* obj, bool on) {
    if (obj == nullptr) {
        return;
    }
    if (on) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

void MiniTimer::Begin(Display* display, Hooks hooks) {
    display_ = display;
    hooks_ = std::move(hooks);
    DisplayLockGuard lock(display_);
    lv_obj_t* screen = lv_screen_active();

    // The big ring. It takes no touches, so a tap inside it still reaches the taco.
    ring_ = lv_obj_create(screen);
    lv_obj_remove_style_all(ring_);
    lv_obj_set_size(ring_, mini_layout::kTimerRing, mini_layout::kTimerRing);
    lv_obj_align(ring_, LV_ALIGN_CENTER, 0, 0);
    lv_obj_remove_flag(ring_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ring_, [](lv_event_t* e) {
        static_cast<MiniTimer*>(lv_event_get_user_data(e))->DrawRing(e, mini_layout::kTimerRingWidth);
    }, LV_EVENT_DRAW_MAIN, this);

    // Minutes and seconds in the ring's opening, and the label under them. Both use the screen's own font.
    time_ = lv_label_create(screen);
    lv_label_set_text(time_, "");
    lv_obj_set_style_text_color(time_, lv_color_white(), 0);
    lv_obj_align(time_, LV_ALIGN_TOP_MID, 0, mini_layout::kTimerTextTop);
    lv_obj_remove_flag(time_, LV_OBJ_FLAG_CLICKABLE);
    label_ = lv_label_create(screen);
    lv_label_set_text(label_, "");
    lv_obj_set_width(label_, mini_layout::kTimerLabelW);
    lv_label_set_long_mode(label_, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label_, lv_color_hex(0xB8B8B8), 0);
    const lv_font_t* font = lv_obj_get_style_text_font(screen, LV_PART_MAIN);
    lv_obj_align(label_, LV_ALIGN_TOP_MID, 0, mini_layout::kTimerTextTop + lv_font_get_line_height(font) + 2);
    lv_obj_remove_flag(label_, LV_OBJ_FLAG_CLICKABLE);

    // The small X in the bottom right corner. Two taps stop the timer.
    x_ = lv_button_create(screen);
    lv_obj_set_size(x_, 52, 52);
    lv_obj_align(x_, LV_ALIGN_BOTTOM_RIGHT, -(mini_layout::kCornerButton - 26), -(mini_layout::kCornerButton - 26));
    lv_obj_set_style_radius(x_, 26, 0);
    lv_obj_set_style_bg_color(x_, lv_color_hex(0x3A3A3A), 0);
    lv_obj_set_style_bg_opa(x_, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(x_, 0, 0);
    lv_obj_set_ext_click_area(x_, 6 + mini_layout::kTouchSlop);
    lv_obj_t* x = lv_label_create(x_);
    lv_label_set_text(x, "X");
    lv_obj_set_style_text_color(x, lv_color_white(), 0);
    lv_obj_center(x);
    lv_obj_add_event_cb(x_, [](lv_event_t* e) { static_cast<MiniTimer*>(lv_event_get_user_data(e))->OnX(); },
                        LV_EVENT_CLICKED, this);

    // "Time's up!", on the top layer so it shows over a card, a story, and the Wi-Fi screen. The clear cover takes
    // the touch that sends it away, so that touch does nothing else.
    done_cover_ = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(done_cover_);
    lv_obj_set_size(done_cover_, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(done_cover_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(done_cover_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(done_cover_, [](lv_event_t* e) {
        auto self = static_cast<MiniTimer*>(lv_event_get_user_data(e));
        if (self->hooks_.busy) self->hooks_.busy();
        self->Dismiss();
    }, LV_EVENT_PRESSED, this);
    lv_obj_t* box = lv_obj_create(done_cover_);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LV_HOR_RES - 2 * DISPLAY_CORNER_INSET, LV_SIZE_CONTENT);
    lv_obj_align(box, LV_ALIGN_BOTTOM_MID, 0, -18);  // low on the screen, so his face shows above it
    lv_obj_set_style_bg_color(box, lv_color_hex(mini::kTimerGold), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 28, 0);
    lv_obj_set_style_border_color(box, lv_color_white(), 0);
    lv_obj_set_style_border_width(box, 3, 0);
    lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(box, 14, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    done_label_ = lv_label_create(box);
    lv_label_set_text(done_label_, "Time's up!");
    lv_obj_set_width(done_label_, LV_PCT(100));
    lv_label_set_long_mode(done_label_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(done_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(done_label_, lv_color_hex(0x402000), 0);

    timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<MiniTimer*>(lv_timer_get_user_data(t))->Tick(); }, kTickMs, this);
    lv_timer_pause(timer_);
    Apply();
}

void MiniTimer::BuildSmall() {
    DisplayLockGuard lock(display_);
    lv_obj_t* screen = lv_screen_active();
    // The small ring, under the left end of the status bar. It takes no touches: the Wi-Fi corner is behind it.
    small_ = lv_obj_create(screen);
    lv_obj_remove_style_all(small_);
    lv_obj_set_size(small_, kSmallSize, kSmallSize);
    lv_obj_align(small_, LV_ALIGN_TOP_LEFT, mini_layout::kTimerSmallX, mini_layout::kTimerSmallY);
    lv_obj_set_style_bg_color(small_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(small_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(small_, LV_RADIUS_CIRCLE, 0);
    lv_obj_remove_flag(small_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(small_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(small_, [](lv_event_t* e) {
        static_cast<MiniTimer*>(lv_event_get_user_data(e))->DrawRing(e, kSmallWidth);
    }, LV_EVENT_DRAW_MAIN, this);
    small_time_ = lv_label_create(small_);
    lv_label_set_text(small_time_, "");
    lv_obj_set_style_text_font(small_time_, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(small_time_, lv_color_white(), 0);
    lv_obj_align(small_time_, LV_ALIGN_CENTER, 0, -2);
    lv_obj_remove_flag(small_time_, LV_OBJ_FLAG_CLICKABLE);
    Apply();
}

void MiniTimer::Start(const std::string& id, const std::string& label, int seconds) {
    if (display_ == nullptr) {
        return;  // the screen is not built yet
    }
    DisplayLockGuard lock(display_);
    bool was_done = count_.done();
    mini::TimerResult replaced;
    if (count_.Start(id, label, seconds, NowMs(), &replaced) && hooks_.result) {
        hooks_.result(replaced);
    }
    if (was_done && hooks_.happy) {
        hooks_.happy(false);
    }
    ESP_LOGI(TAG, "timer \"%s\" started: %d s", id.c_str(), mini::ClampTimerSeconds(seconds));
    confirm_.Reset();
    lv_label_set_text(label_, count_.label().c_str());
    ShowX(false);
    Apply();
    Refresh(NowMs(), true);
    lv_timer_resume(timer_);
}

bool MiniTimer::Cancel(mini::TimerWhy why) {
    if (display_ == nullptr) {
        return false;
    }
    DisplayLockGuard lock(display_);
    if (count_.phase() == mini::Countdown::Phase::kIdle) {
        return false;
    }
    bool was_done = count_.done();
    mini::TimerResult result;
    if (count_.Cancel(why, &result)) {
        ESP_LOGI(TAG, "timer \"%s\" cancelled (%s)", result.id.c_str(), mini::TimerWhyName(why));
        if (hooks_.result) hooks_.result(result);
    }
    if (was_done && hooks_.happy) {
        hooks_.happy(false);
    }
    Apply();
    return true;
}

bool MiniTimer::Dismiss() {
    if (display_ == nullptr || !done_) {
        return false;  // the usual case, with no lock taken: every side button asks
    }
    DisplayLockGuard lock(display_);
    if (!count_.Dismiss()) {
        return false;
    }
    if (hooks_.happy) hooks_.happy(false);
    Apply();
    // The finger that sent "Time's up!" away must not land on whatever is under it.
    for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
        lv_indev_wait_release(indev);
    }
    return true;
}

void MiniTimer::SetTalking(bool talking) {
    if (display_ == nullptr || talking == talking_) {
        return;
    }
    talking_ = talking;
    Apply();
    Refresh(NowMs(), true);
}

bool MiniTimer::Status(std::string* id, int* left_s) {
    if (display_ == nullptr || !running_) {
        return false;
    }
    DisplayLockGuard lock(display_);
    if (!count_.running()) {
        return false;
    }
    *id = count_.id();
    *left_s = count_.left_s(NowMs());
    return true;
}

// Display lock held. Makes the screen match the countdown: which parts show, and the taco's size.
void MiniTimer::Apply() {
    auto phase = count_.phase();
    running_ = phase == mini::Countdown::Phase::kRunning;
    done_ = phase == mini::Countdown::Phase::kDone;
    chiming_ = count_.chiming();
    mini::TimerView view = mini::TimerViewFor(phase, talking_);
    bool full = view == mini::TimerView::kFull, small = view == mini::TimerView::kSmall;
    Show(ring_, full);
    Show(time_, full);
    Show(label_, full);
    Show(x_, full && running_);
    Show(small_, small);
    if (done_cover_ != nullptr) {
        bool was_hidden = lv_obj_has_flag(done_cover_, LV_OBJ_FLAG_HIDDEN);
        Show(done_cover_, done_);
        if (done_ && was_hidden) {
            // The top layer has no font of its own: use the screen's.
            lv_obj_set_style_text_font(done_cover_, lv_obj_get_style_text_font(lv_screen_active(), LV_PART_MAIN), 0);
            std::string text = "Time's up!";
            if (!count_.label().empty()) {
                text += "\n" + count_.label();
            }
            lv_label_set_text(done_label_, text.c_str());
            lv_obj_move_foreground(done_cover_);
        }
    }
    int scale = full ? mini_layout::kTimerTacoScale : 256;
    if (scale != shown_scale_) {
        shown_scale_ = scale;
        if (hooks_.taco_scale) hooks_.taco_scale(scale);
    }
    if (phase == mini::Countdown::Phase::kIdle && timer_ != nullptr) {
        lv_timer_pause(timer_);
    }
}

// Every kTickMs on the LVGL task with the display lock held, while a timer is counting or "Time's up!" shows.
void MiniTimer::Tick() {
    int64_t now = NowMs();
    switch (count_.Tick(now)) {
        case mini::Countdown::Do::kDone:
            ESP_LOGI(TAG, "timer \"%s\" done", count_.id().c_str());
            if (hooks_.result) hooks_.result(count_.DoneResult());
            if (hooks_.attention) hooks_.attention();
            if (hooks_.happy) hooks_.happy(true);
            if (hooks_.chime) hooks_.chime();
            ShowX(false);
            Apply();
            Refresh(now, true);
            return;
        case mini::Countdown::Do::kChime:
            if (hooks_.chime) hooks_.chime();
            break;
        case mini::Countdown::Do::kQuiet:
            Apply();
            break;
        default:
            break;
    }
    if (x_armed_ && !confirm_.armed(now)) {
        ShowX(false);  // nobody tapped again: the X is plain again
    }
    Refresh(now, false);
}

// Display lock held. Redraws only what changed since the last look.
void MiniTimer::Refresh(int64_t now, bool force) {
    bool done = count_.done();
    int permille = done ? 1000 : count_.permille(now);
    int sweep = mini::TimerSweep(permille, kSpan);
    // At zero the whole ring is lit, and beats between gold and tomato while the chime repeats.
    bool pulse = done && count_.chiming() && (now / kPulseMs) % 2 == 1;
    int left = done ? 0 : count_.left_s(now);
    // The ring is drawn again only when it is a degree shorter (270 times in a timer at most) or the beat turns.
    // Its color changes at the same moments, so the smaller taco under it is not redrawn for a shade.
    if (force || sweep != shown_sweep_ || pulse != shown_pulse_) {
        shown_sweep_ = sweep;
        shown_color_ = done ? (pulse ? mini::kTimerTomato : mini::kTimerGold) : mini::TimerColor(permille);
        shown_pulse_ = pulse;
        if (ring_ != nullptr && !lv_obj_has_flag(ring_, LV_OBJ_FLAG_HIDDEN)) lv_obj_invalidate(ring_);
        if (small_ != nullptr && !lv_obj_has_flag(small_, LV_OBJ_FLAG_HIDDEN)) lv_obj_invalidate(small_);
    }
    if (force || left != shown_left_) {
        shown_left_ = left;
        std::string text = done ? "Time's up!" : mini::TimerText(left);
        lv_label_set_text(time_, text.c_str());
        lv_obj_set_style_text_color(time_, done ? lv_color_hex(mini::kTimerGold) : lv_color_white(), 0);
        if (small_time_ != nullptr) {
            lv_label_set_text(small_time_, done ? "0:00" : text.c_str());
        }
    }
}

// The track, then the lit part over it. The lit part ends at the ring's lower right end and its start moves
// clockwise as time passes, so the ring empties the way a clock's hand turns.
void MiniTimer::DrawRing(lv_event_t* e, int width) {
    lv_obj_t* obj = lv_event_get_target_obj(e);
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center.x = (a.x1 + a.x2 + 1) / 2;
    arc.center.y = (a.y1 + a.y2 + 1) / 2;
    arc.radius = static_cast<uint16_t>(lv_area_get_width(&a) / 2);
    arc.width = width;
    arc.rounded = 1;
    arc.opa = LV_OPA_COVER;
    arc.color = lv_color_hex(kTrack);
    arc.start_angle = (kOpenAt + 360 - kSpan) % 360;
    arc.end_angle = kOpenAt;
    lv_draw_arc(layer, &arc);
    if (shown_sweep_ > 0) {
        arc.color = lv_color_hex(shown_color_);
        arc.start_angle = (kOpenAt + 360 - shown_sweep_) % 360;
        arc.end_angle = kOpenAt;
        lv_draw_arc(layer, &arc);
    }
}

// LVGL task. The first tap on the X asks, and the second within a few seconds stops the timer.
void MiniTimer::OnX() {
    if (hooks_.busy) hooks_.busy();
    if (!count_.running()) {
        return;
    }
    if (confirm_.Tap(NowMs())) {
        Cancel(mini::TimerWhy::kTap);
        return;
    }
    ShowX(true);
}

// Display lock held. The X as it is, or tomato red with the question in place of the label.
void MiniTimer::ShowX(bool armed) {
    x_armed_ = armed;
    if (!armed) {
        confirm_.Reset();
    }
    lv_obj_set_style_bg_color(x_, lv_color_hex(armed ? mini::kTimerTomato : 0x3A3A3A), 0);
    lv_label_set_text(label_, armed ? "Tap X again to stop" : count_.label().c_str());
    lv_obj_set_style_text_color(label_, armed ? lv_color_hex(mini::kTimerTomato) : lv_color_hex(0xB8B8B8), 0);
}
