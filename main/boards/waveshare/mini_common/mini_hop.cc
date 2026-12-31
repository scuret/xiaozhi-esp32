#include "mini_hop.h"

#include <esp_log.h>
#include <esp_timer.h>

#include "mini_layout.h"
#include "mini_timer_logic.h"

#define TAG "MiniHop"

int64_t MiniHop::NowMs() { return esp_timer_get_time() / 1000; }

void MiniHop::Begin(Display* display, Hooks hooks) {
    display_ = display;
    hooks_ = std::move(hooks);
    DisplayLockGuard lock(display_);
    Build();
    timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<MiniHop*>(lv_timer_get_user_data(t))->Tick(); }, kTickMs, this);
    lv_timer_pause(timer_);
}

// Display lock held. Everything is made once and hidden, so starting a count allocates nothing.
void MiniHop::Build() {
    panel_ = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(panel_);
    lv_obj_set_size(panel_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(panel_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(panel_, lv_color_white(), 0);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);  // touches stop here, so none reaches the taco underneath

    ring_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(ring_);
    lv_obj_set_size(ring_, mini_layout::kHopRing, mini_layout::kHopRing);
    lv_obj_align(ring_, LV_ALIGN_CENTER, 0, mini_layout::kHopRingDown);
    lv_obj_remove_flag(ring_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ring_, [](lv_event_t* e) { static_cast<MiniHop*>(lv_event_get_user_data(e))->DrawRing(e); },
                        LV_EVENT_DRAW_MAIN, this);

    // The count: room for two digits.
    number_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(number_);
    lv_obj_set_size(number_, mini_layout::kHopDigitW * 2 + mini_layout::kHopDigitGap, mini_layout::kHopDigitH);
    lv_obj_align(number_, LV_ALIGN_CENTER, 0, mini_layout::kHopRingDown - mini_layout::kHopNumberUp);
    lv_obj_remove_flag(number_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(number_, [](lv_event_t* e) { static_cast<MiniHop*>(lv_event_get_user_data(e))->DrawNumber(e); },
                        LV_EVENT_DRAW_MAIN, this);

    // The goal, under the number, in the screen's own font.
    goal_ = lv_label_create(panel_);
    lv_label_set_text(goal_, "");
    lv_obj_set_style_text_color(goal_, lv_color_hex(0xB8B8B8), 0);
    lv_obj_align(goal_, LV_ALIGN_CENTER, 0,
                 mini_layout::kHopRingDown - mini_layout::kHopNumberUp + mini_layout::kHopDigitH / 2 + mini_layout::kHopGoalGap);
    lv_obj_remove_flag(goal_, LV_OBJ_FLAG_CLICKABLE);

    // The X, in the top right corner. One tap ends the count: nothing is lost by ending one.
    lv_obj_t* close = lv_button_create(panel_);
    lv_obj_set_size(close, 52, 52);
    lv_obj_align(close, LV_ALIGN_TOP_RIGHT, -(mini_layout::kCornerButton - 26), mini_layout::kCornerButton - 26);
    lv_obj_set_style_radius(close, 26, 0);
    lv_obj_set_style_bg_color(close, lv_color_hex(0x3A3A3A), 0);
    lv_obj_set_style_bg_opa(close, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(close, 0, 0);
    lv_obj_set_ext_click_area(close, 8 + mini_layout::kTouchSlop);
    lv_obj_t* x = lv_label_create(close);
    lv_label_set_text(x, "X");
    lv_obj_set_style_text_color(x, lv_color_white(), 0);
    lv_obj_center(x);
    lv_obj_add_event_cb(close, [](lv_event_t* e) {
        auto self = static_cast<MiniHop*>(lv_event_get_user_data(e));
        if (self->hooks_.busy) self->hooks_.busy();
        if (self->running_) {
            self->End(mini::HopWhy::kStopped);
        }
        self->Hide();
    }, LV_EVENT_CLICKED, this);

    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
}

void MiniHop::Start(int target, int seconds) {
    if (panel_ == nullptr) {
        return;
    }
    DisplayLockGuard lock(display_);
    if (running_) {
        End(mini::HopWhy::kInterrupted);
    }
    const int64_t now = NowMs();
    run_.Start(target, seconds, now);
    busy_ms_ = now;
    lv_label_set_text_fmt(goal_, "of %d", run_.target());
    running_ = true;
    Refresh(true);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(panel_);
    lv_timer_resume(timer_);
    if (!showing_.exchange(true) && hooks_.showing) {
        hooks_.showing(true);
    }
    if (hooks_.counting) hooks_.counting(true);
    ESP_LOGI(TAG, "hop count started: %d hops in %d s", run_.target(), mini::ClampHopSeconds(seconds));
}

bool MiniHop::Stop(mini::HopWhy why) {
    if (panel_ == nullptr || !showing_) {
        return false;
    }
    DisplayLockGuard lock(display_);
    const bool was_running = running_;
    if (was_running) {
        End(why);
    }
    // Whatever stopped it wants the screen now.
    Hide();
    return was_running;
}

// Display lock held.
void MiniHop::Feed(float g, int64_t now_ms) {
    if (!running_ || !run_.Feed(g, now_ms)) {
        return;
    }
    if (hooks_.hop) hooks_.hop();
    Refresh(false);
    if (run_.Tick(now_ms) == mini::HopWhy::kTarget) {
        End(mini::HopWhy::kTarget);
    }
}

void MiniHop::HideEnd() {
    if (showing_ && !running_) {
        Hide();
    }
}

// Every kTickMs on the LVGL task with the display lock held, while the count has the screen.
void MiniHop::Tick() {
    const int64_t now = NowMs();
    if (!running_) {
        if (now - end_ms_ >= mini::kHopEndShowMs) {
            Hide();
        }
        return;
    }
    mini::HopWhy why = run_.Tick(now);
    if (why != mini::HopWhy::kNone) {
        End(why);
        return;
    }
    if (now - busy_ms_ >= 1000) {
        busy_ms_ = now;
        if (hooks_.busy) hooks_.busy();  // a count is use, for as long as it runs
    }
    Refresh(false);
}

// Display lock held. The count is over: the server is owed the result, and the last number stays a moment.
void MiniHop::End(mini::HopWhy why) {
    mini::HopResult result;
    const int64_t now = NowMs();
    if (!run_.End(why, now, &result)) {
        return;
    }
    running_ = false;
    end_ms_ = now;
    if (hooks_.counting) hooks_.counting(false);
    ESP_LOGI(TAG, "hop count ended: %d of %d in %d ms (%s)", result.count, result.target, static_cast<int>(result.ms),
             mini::HopWhyName(why));
    if (hooks_.ended) hooks_.ended(result);
    Refresh(true);
}

// Display lock held.
void MiniHop::Hide() {
    if (!showing_.exchange(false)) {
        return;
    }
    lv_timer_pause(timer_);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    // A finger still on the glass must not land on the taco and start him listening.
    for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
        lv_indev_wait_release(indev);
    }
    if (hooks_.showing) hooks_.showing(false);
}

// Display lock held. Draws again only what changed: the number when a hop counts, the ring a degree at a time.
void MiniHop::Refresh(bool force) {
    const int count = run_.count();
    if (force || count != shown_count_) {
        shown_count_ = count;
        lv_obj_invalidate(number_);
    }
    const int permille = running_ ? run_.permille(NowMs()) : 0;
    const int sweep = mini::TimerSweep(permille, kSpan);
    if (force || sweep != shown_sweep_) {
        shown_sweep_ = sweep;
        shown_color_ = mini::TimerColor(permille);
        lv_obj_invalidate(ring_);
    }
}

// The track, then the lit part over it, as the visual timer draws its ring.
void MiniHop::DrawRing(lv_event_t* e) {
    lv_obj_t* obj = lv_event_get_target_obj(e);
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center.x = (a.x1 + a.x2 + 1) / 2;
    arc.center.y = (a.y1 + a.y2 + 1) / 2;
    arc.radius = static_cast<uint16_t>(lv_area_get_width(&a) / 2);
    arc.width = mini_layout::kHopRingWidth;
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

// One or two digits from seven rounded bars each (mini::HopDigitBars), centered in the object.
void MiniHop::DrawNumber(lv_event_t* e) {
    lv_obj_t* obj = lv_event_get_target_obj(e);
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    const int w = mini_layout::kHopDigitW, h = mini_layout::kHopDigitH, t = mini_layout::kHopDigitBar;
    const int count = shown_count_ < 0 ? 0 : shown_count_ > 99 ? 99 : shown_count_;
    const int digits = count >= 10 ? 2 : 1;
    const int total = digits * w + (digits - 1) * mini_layout::kHopDigitGap;
    int x = (a.x1 + a.x2 + 1) / 2 - total / 2;
    const int y = a.y1;
    // Gold once the goal is reached, white until then.
    const bool reached = !running_ && count >= run_.target();
    lv_draw_rect_dsc_t bar;
    lv_draw_rect_dsc_init(&bar);
    bar.bg_color = reached ? lv_color_hex(mini::kTimerGold) : lv_color_white();
    bar.bg_opa = LV_OPA_COVER;
    bar.radius = t / 2;
    auto box = [&](int x1, int y1, int x2, int y2) {
        lv_area_t area = {x1, y1, x2, y2};
        lv_draw_rect(layer, &bar, &area);
    };
    const int half = (h - t) / 2;  // from the top of the top bar to the top of the middle bar
    for (int i = 0; i < digits; i++) {
        const int digit = digits == 2 && i == 0 ? count / 10 : count % 10;
        const uint8_t bars = mini::HopDigitBars(digit);
        const int gap = 3;  // between a bar's end and the corner, so the bars read as separate
        if (bars & 0x01) box(x + gap, y, x + w - 1 - gap, y + t - 1);                          // top
        if (bars & 0x40) box(x + gap, y + half, x + w - 1 - gap, y + half + t - 1);            // middle
        if (bars & 0x08) box(x + gap, y + h - t, x + w - 1 - gap, y + h - 1);                  // bottom
        if (bars & 0x20) box(x, y + gap, x + t - 1, y + half + t - 1 - gap);                   // top left
        if (bars & 0x02) box(x + w - t, y + gap, x + w - 1, y + half + t - 1 - gap);           // top right
        if (bars & 0x10) box(x, y + half + gap, x + t - 1, y + h - 1 - gap);                   // bottom left
        if (bars & 0x04) box(x + w - t, y + half + gap, x + w - 1, y + h - 1 - gap);           // bottom right
        x += w + mini_layout::kHopDigitGap;
    }
}
