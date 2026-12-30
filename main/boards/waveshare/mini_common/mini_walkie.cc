#include "mini_walkie.h"

#include <cstdint>

#include <esp_log.h>
#include <esp_timer.h>

#include "mini_layout.h"
#include "mini_timer_logic.h"
#include "mini_touch.h"

#define TAG "MiniWalkie"

int64_t MiniWalkie::NowMs() { return esp_timer_get_time() / 1000; }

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

// A point r from the middle, at deg degrees the way LVGL counts them: 0 is right, 90 is down.
static lv_point_t Polar(int32_t cx, int32_t cy, int32_t r, int deg) {
    deg = ((deg % 360) + 360) % 360;
    lv_point_t p;
    p.x = cx + r * lv_trigo_cos(static_cast<int16_t>(deg)) / 32768;
    p.y = cy + r * lv_trigo_sin(static_cast<int16_t>(deg)) / 32768;
    return p;
}

static void Disc(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t r, lv_color_t color) {
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = color;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.radius = LV_RADIUS_CIRCLE;
    lv_area_t a = {cx - r, cy - r, cx + r, cy + r};
    lv_draw_rect(layer, &dsc, &a);
}

lv_obj_t* MiniWalkie::MakeBand(int y, int height) {
    lv_obj_t* band = lv_obj_create(panel_);
    lv_obj_remove_style_all(band);
    lv_obj_set_size(band, LV_PCT(100), height);
    lv_obj_set_pos(band, 0, y);
    lv_obj_set_style_bg_color(band, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(band, LV_OPA_COVER, 0);
    lv_obj_remove_flag(band, LV_OBJ_FLAG_CLICKABLE);  // a touch on it falls through to the panel, and stops there
    lv_obj_remove_flag(band, LV_OBJ_FLAG_SCROLLABLE);
    return band;
}

// A button with a picture and a word. A tall one has the picture over the word, a low one has them side by side.
lv_obj_t* MiniWalkie::MakeButton(lv_obj_t* parent, int width, int height, uint32_t color, Icon icon, const char* text) {
    lv_obj_t* button = lv_button_create(parent);
    lv_obj_set_size(button, width, height);
    lv_obj_set_style_radius(button, height >= 90 ? 36 : height / 2, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    mini::Forgive(button);
    const bool tall = height >= 90;
    const int size = tall ? height / 2 - 4 : height - 28;
    lv_obj_t* picture = lv_obj_create(button);
    lv_obj_remove_style_all(picture);
    lv_obj_set_size(picture, size, size);
    lv_obj_remove_flag(picture, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(picture, reinterpret_cast<void*>(static_cast<intptr_t>(icon)));
    lv_obj_add_event_cb(picture, DrawIcon, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    if (tall) {
        lv_obj_align(picture, LV_ALIGN_TOP_MID, 0, 8);
        lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, -8);
    } else {
        lv_obj_align(picture, LV_ALIGN_LEFT_MID, 30, 0);
        lv_obj_align(label, LV_ALIGN_CENTER, size / 2 + 4, 0);
    }
    return button;
}

void MiniWalkie::Begin(Display* display, Hooks hooks) {
    display_ = display;
    hooks_ = std::move(hooks);
    DisplayLockGuard lock(display_);
    lv_obj_t* screen = lv_screen_active();
    const int height = DISPLAY_HEIGHT;
    const int words_w = DISPLAY_WIDTH - 2 * DISPLAY_CORNER_INSET;

    // A child of the screen, so it uses the screen's own font. Clear, and it takes every touch, so nothing under
    // a call can be tapped: not the taco, not the ear, and not a card.
    panel_ = lv_obj_create(screen);
    lv_obj_remove_style_all(panel_);
    lv_obj_set_size(panel_, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);

    // Incoming, calling, and the kind line: two black bands with the taco showing between them.
    top_ = MakeBand(0, mini_layout::kWalkieTop);
    mid_ = MakeBand(mini_layout::kWalkieTop, height - mini_layout::kWalkieTop - mini_layout::kWalkieBottom);
    bottom_ = MakeBand(height - mini_layout::kWalkieBottom, mini_layout::kWalkieBottom);
    title_ = lv_label_create(top_);
    lv_label_set_text(title_, "");
    lv_obj_set_width(title_, words_w);
    lv_label_set_long_mode(title_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(title_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(title_, lv_color_white(), 0);
    lv_obj_align(title_, LV_ALIGN_BOTTOM_MID, 0, -10);  // a long name grows upward, away from the taco

    // Red on the left and green on the right, as far apart as the screen allows.
    decline_ = MakeButton(bottom_, mini_layout::kWalkieButtonW, mini_layout::kWalkieButtonH, mini::kTimerTomato, kIconHangUp, "No thanks");
    lv_obj_align(decline_, LV_ALIGN_BOTTOM_LEFT, mini_layout::kWalkieButtonSide, -mini_layout::kWalkieButtonBottom);
    answer_ = MakeButton(bottom_, mini_layout::kWalkieButtonW, mini_layout::kWalkieButtonH, kGreen, kIconAnswer, "Answer");
    lv_obj_align(answer_, LV_ALIGN_BOTTOM_RIGHT, -mini_layout::kWalkieButtonSide, -mini_layout::kWalkieButtonBottom);
    cancel_ = MakeButton(bottom_, mini_layout::kWalkieCancelW, mini_layout::kWalkieButtonH, mini::kTimerTomato, kIconHangUp, "Cancel");
    lv_obj_align(cancel_, LV_ALIGN_BOTTOM_MID, 0, -mini_layout::kWalkieButtonBottom);
    lv_obj_add_event_cb(decline_, [](lv_event_t* e) {
        auto self = static_cast<MiniWalkie*>(lv_event_get_user_data(e));
        if (self->hooks_.busy) self->hooks_.busy();
        self->Act(self->call_.Decline());
    }, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(answer_, [](lv_event_t* e) {
        auto self = static_cast<MiniWalkie*>(lv_event_get_user_data(e));
        if (self->hooks_.busy) self->hooks_.busy();
        self->Act(self->call_.Answer(NowMs()));
    }, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(cancel_, [](lv_event_t* e) {
        auto self = static_cast<MiniWalkie*>(lv_event_get_user_data(e));
        if (self->hooks_.busy) self->hooks_.busy();
        self->Act(self->call_.Cancel());
    }, LV_EVENT_CLICKED, this);

    // The call screen: black over all three bands.
    open_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(open_);
    lv_obj_set_size(open_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(open_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(open_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(open_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(open_, LV_OBJ_FLAG_SCROLLABLE);
    name_ = lv_label_create(open_);
    lv_label_set_text(name_, "");
    lv_obj_set_width(name_, words_w - 24);
    lv_label_set_long_mode(name_, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(name_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(name_, lv_color_white(), 0);
    lv_obj_align(name_, LV_ALIGN_TOP_MID, 0, mini_layout::kWalkieNameTop);

    // The big round button. It keeps a finger that slides a little off it, so a talk is not cut short.
    talk_ = lv_obj_create(open_);
    lv_obj_remove_style_all(talk_);
    lv_obj_set_size(talk_, mini_layout::kWalkieTalk, mini_layout::kWalkieTalk);
    lv_obj_align(talk_, LV_ALIGN_TOP_MID, 0, mini_layout::kWalkieTalkTop);
    lv_obj_set_style_radius(talk_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(talk_, lv_color_hex(kBlue), 0);
    lv_obj_set_style_bg_opa(talk_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(talk_, lv_color_hex(mini::kTimerGold), 0);
    lv_obj_set_style_border_opa(talk_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(talk_, 0, 0);
    lv_obj_add_flag(talk_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(talk_, LV_OBJ_FLAG_SCROLLABLE);
    mini::Forgive(talk_);
    lv_obj_add_event_cb(talk_, [](lv_event_t* e) { static_cast<MiniWalkie*>(lv_event_get_user_data(e))->OnTalk(e); },
                        LV_EVENT_ALL, this);

    line_ = lv_label_create(open_);
    lv_label_set_text(line_, "");
    lv_obj_set_width(line_, words_w);
    lv_label_set_long_mode(line_, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(line_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(line_, lv_color_hex(0xB8B8B8), 0);
    lv_obj_align(line_, LV_ALIGN_TOP_MID, 0, mini_layout::kWalkieLineTop);

    // The red End: held for a moment, and it brightens while the finger is down.
    end_ = MakeButton(open_, mini_layout::kWalkieEndW, mini_layout::kWalkieEndH, mini::kTimerTomato, kIconHangUp, "End");
    lv_obj_align(end_, LV_ALIGN_BOTTOM_MID, 0, -mini_layout::kWalkieEndBottom);
    lv_obj_add_event_cb(end_, [](lv_event_t* e) { static_cast<MiniWalkie*>(lv_event_get_user_data(e))->OnEnd(e); },
                        LV_EVENT_ALL, this);

    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<MiniWalkie*>(lv_timer_get_user_data(t))->Tick(); }, kTickMs, this);
    lv_timer_pause(timer_);
}

const char* MiniWalkie::Ring(const std::string& id, const std::string& name, const mini::WalkieBlock& block) {
    if (display_ == nullptr) {
        return "The Mini is not ready.";
    }
    DisplayLockGuard lock(display_);
    auto what = call_.Ring(id, name, NowMs(), block);
    if (what.changed) ESP_LOGI(TAG, "call %s: ringing", id.c_str());
    Act(what);
    return what.error;
}

const char* MiniWalkie::Calling(const std::string& id, const std::string& name, const mini::WalkieBlock& block) {
    if (display_ == nullptr) {
        return "The Mini is not ready.";
    }
    DisplayLockGuard lock(display_);
    auto what = call_.Calling(id, name, NowMs(), block);
    if (what.changed) ESP_LOGI(TAG, "call %s: calling", id.c_str());
    Act(what);
    return what.error;
}

const char* MiniWalkie::Open(const std::string& id, const std::string& name, const mini::WalkieBlock& block) {
    if (display_ == nullptr) {
        return "The Mini is not ready.";
    }
    DisplayLockGuard lock(display_);
    auto what = call_.Open(id, name, NowMs(), block);
    if (what.changed) ESP_LOGI(TAG, "call %s: open", id.c_str());
    Act(what);
    return what.error;
}

const char* MiniWalkie::Floor(const std::string& id, const std::string& who) {
    if (display_ == nullptr) {
        return "The Mini is not ready.";
    }
    DisplayLockGuard lock(display_);
    auto what = call_.Floor(id, who, NowMs());
    Act(what);
    return what.error;
}

const char* MiniWalkie::Live(const std::string& id, bool on, bool can_cancel) {
    if (display_ == nullptr) {
        return "The Mini is not ready.";
    }
    DisplayLockGuard lock(display_);
    auto what = call_.Live(id, on, can_cancel, !hooks_.ears_on || hooks_.ears_on());
    if (what.changed) ESP_LOGI(TAG, "call %s: %s", id.c_str(), on ? "live, both ways" : "one side at a time");
    Act(what);
    return what.error;
}

void MiniWalkie::Close(const std::string& id, const std::string& why) {
    if (display_ == nullptr) {
        return;
    }
    DisplayLockGuard lock(display_);
    auto what = call_.Close(id, why, NowMs());
    if (what.changed) ESP_LOGI(TAG, "call %s: closed (%s)", id.c_str(), mini::WalkieWhyName(call_.why()));
    Act(what);
}

void MiniWalkie::TalkKey(bool down) {
    if (display_ == nullptr) {
        return;
    }
    DisplayLockGuard lock(display_);
    if (down) {
        TalkDown();
    } else {
        Act(call_.TalkUp());
    }
}

void MiniWalkie::Abort() {
    if (display_ == nullptr || !showing_) {
        return;  // the usual case, with no lock taken
    }
    DisplayLockGuard lock(display_);
    if (call_.active()) ESP_LOGI(TAG, "call %s: ended here", call_.id().c_str());
    Act(call_.Abort());
}

void MiniWalkie::LineLost() {
    if (display_ == nullptr || !active_) {
        return;
    }
    DisplayLockGuard lock(display_);
    if (call_.active()) ESP_LOGI(TAG, "call %s: the line closed", call_.id().c_str());
    Act(call_.LineLost(NowMs()));
}

bool MiniWalkie::Status(std::string* id, std::string* state) {
    if (display_ == nullptr || !active_) {
        return false;
    }
    DisplayLockGuard lock(display_);
    if (!call_.active()) {
        return false;
    }
    *id = call_.id();
    *state = mini::WalkieStateName(call_.state());
    return true;
}

// Display lock held. Carries out what the rules decided, in the order they ask for: the microphone shut, the
// server told, the microphone opened.
void MiniWalkie::Act(const mini::Walkie::Do& what) {
    if (what.mic_close && hooks_.mic) hooks_.mic(false);
    if (what.event != mini::WalkieEvent::kNone) {
        ESP_LOGI(TAG, "call %s: %s", call_.id().c_str(), mini::WalkieEventName(what.event));
        if (hooks_.event) hooks_.event(call_.id(), what.event);
    }
    if (what.mic_open && hooks_.mic) hooks_.mic(true);
    if (what.live_off && hooks_.live) hooks_.live(false);
    if (what.live_on && hooks_.live) hooks_.live(true);
    if (what.mute >= 0 && hooks_.live_mute) hooks_.live_mute(what.mute == 1);
    if (what.wake && hooks_.attention) hooks_.attention();
    if (what.chime && hooks_.chime) hooks_.chime();
    if (what.nudge && hooks_.ears_nudge) hooks_.ears_nudge();
    if (what.changed) Refresh();
}

// Display lock held. Makes the screen match the call.
void MiniWalkie::Refresh() {
    const int64_t now = NowMs();
    const mini::WalkieState state = call_.state();
    const bool showing = call_.showing(), was_showing = showing_;
    const bool open = state == mini::WalkieState::kOpen;
    const bool ringing = state == mini::WalkieState::kRinging && !call_.answered();
    active_ = call_.active();
    showing_ = showing;
    // The taco shows between the bands unless the call screen is up or something else already covers him.
    const bool window = showing && !open && (!hooks_.window_ok || hooks_.window_ok());
    window_shown_ = window;

    Show(open_, open);
    Show(mid_, !window);
    Show(decline_, ringing);
    Show(answer_, ringing);
    Show(cancel_, state == mini::WalkieState::kCalling);
    std::string title = call_.Title();
    if (title != title_shown_) {
        title_shown_ = title;
        lv_label_set_text(title_, title.c_str());
        lv_label_set_text(name_, call_.name().c_str());
    }
    if (open) {
        const mini::WalkiePicture picture = call_.picture();
        const bool waiting = call_.waiting(now);
        lv_obj_set_style_bg_color(talk_, lv_color_hex(picture == mini::WalkiePicture::kMe ? kGreen :
                                                      picture == mini::WalkiePicture::kThem ? kDark : kBlue), 0);
        lv_obj_set_style_border_width(talk_, waiting ? 6 : 0, 0);
        std::string line = end_hint_until_ms_ != 0 && now < end_hint_until_ms_ ? std::string("Hold to end") : call_.FloorLine(now);
        if (line != line_shown_) {
            line_shown_ = line;
            lv_label_set_text(line_, line.c_str());
        }
        lv_obj_set_style_text_color(line_, waiting ? lv_color_hex(mini::kTimerGold) : lv_color_hex(0xB8B8B8), 0);
        lv_obj_invalidate(talk_);
    }

    const int scale = window ? mini_layout::kWalkieTacoScale : 0;
    if (scale != scale_shown_) {
        scale_shown_ = scale;
        if (hooks_.taco_scale) hooks_.taco_scale(scale);
    }
    const bool covered = showing && !window;
    if (covered != covered_on_) {
        covered_on_ = covered;
        if (hooks_.covered) hooks_.covered(covered);
    }
    if (ringing != happy_on_) {
        happy_on_ = ringing;
        if (hooks_.happy) hooks_.happy(ringing);
    }

    if (showing && !was_showing) {
        line_check_ms_ = now;
        end_hint_until_ms_ = 0;
        end_hold_.Up();
        Show(panel_, true);
        lv_obj_move_foreground(panel_);
        lv_timer_resume(timer_);
    } else if (!showing && was_showing) {
        Show(panel_, false);
        lv_timer_pause(timer_);
        // A finger still on the glass when the call goes must not land on the taco under it.
        for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
            lv_indev_wait_release(indev);
        }
    }
}

// Every kTickMs on the LVGL task with the display lock held, while a call has the screen.
void MiniWalkie::Tick() {
    const int64_t now = NowMs();
    if (hooks_.playing) {
        Act(call_.Playing(hooks_.playing()));
    }
    Act(call_.Tick(now));
    if (end_hold_.Tick(now)) {
        Act(call_.End(now));
    }
    if (end_hint_until_ms_ != 0 && now >= end_hint_until_ms_) {
        end_hint_until_ms_ = 0;
        Refresh();
    }
    // The End button brightens as the hold fills.
    const int fill = end_hold_.permille(now) / 100;
    if (fill != end_fill_shown_) {
        end_fill_shown_ = fill;
        lv_obj_set_style_bg_color(end_, lv_color_hex(mini::MixRgb(mini::kTimerTomato, 0xFFFFFF, fill, 16)), 0);
    }
    if (!call_.showing()) {
        return;
    }
    if (call_.active() && now - line_check_ms_ >= kLineCheckMs) {
        line_check_ms_ = now;
        if (hooks_.check_line) hooks_.check_line();
    }
    // A card or a story that arrives during a call waits under it, and takes the taco's place between the bands.
    if (lv_obj_get_index(panel_) != static_cast<int32_t>(lv_obj_get_child_count(lv_obj_get_parent(panel_))) - 1) {
        lv_obj_move_foreground(panel_);
    }
    const bool open = call_.state() == mini::WalkieState::kOpen;
    if ((!open && (!hooks_.window_ok || hooks_.window_ok())) != window_shown_) {
        Refresh();
    }
    // The beat: the ring round the lit microphone, and the waves from the speaker.
    if (open && call_.picture() != mini::WalkiePicture::kNone) {
        const int pulse = static_cast<int>((now / kPulseMs) % 6);
        if (pulse != pulse_shown_) {
            pulse_shown_ = pulse;
            lv_obj_invalidate(talk_);
        }
    }
}

// Display lock held. The big button or BOOT went down.
void MiniWalkie::TalkDown() {
    if (hooks_.busy) hooks_.busy();
    if (hooks_.playing) {
        Act(call_.Playing(hooks_.playing()));  // as it is this moment, so a press never cuts a friend off
    }
    Act(call_.TalkDown(NowMs(), !hooks_.ears_on || hooks_.ears_on()));
}

// LVGL task.
void MiniWalkie::OnTalk(lv_event_t* e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_DRAW_MAIN) {
        DrawTalk(e);
    } else if (code == LV_EVENT_PRESSED) {
        TalkDown();
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        Act(call_.TalkUp());
    }
}

// LVGL task. The hold itself is counted in Tick.
void MiniWalkie::OnEnd(lv_event_t* e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        if (hooks_.busy) hooks_.busy();
        end_hold_.Down(NowMs());
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (end_hold_.Up() && call_.state() == mini::WalkieState::kOpen) {
            end_hint_until_ms_ = NowMs() + mini::kWalkieHintMs;  // let go too soon: say how
            Refresh();
        }
    }
}

// The big button's picture: who has the floor.
void MiniWalkie::DrawTalk(lv_event_t* e) {
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    const int32_t cx = (a.x1 + a.x2 + 1) / 2, cy = (a.y1 + a.y2 + 1) / 2, across = lv_area_get_width(&a);
    const int pulse = pulse_shown_ < 0 ? 0 : pulse_shown_;
    switch (call_.picture()) {
        case mini::WalkiePicture::kThem:
            DrawWaves(layer, cx, cy, across / 2, lv_color_hex(mini::kTimerGold), 1 + pulse % 3);
            break;
        case mini::WalkiePicture::kMe: {
            DrawMic(layer, cx, cy, across / 2, lv_color_white());
            lv_draw_arc_dsc_t ring;
            lv_draw_arc_dsc_init(&ring);
            ring.center.x = cx;
            ring.center.y = cy;
            ring.radius = static_cast<uint16_t>(across / 2 - 8);
            ring.width = 8;
            ring.color = lv_color_white();
            ring.opa = pulse % 2 == 0 ? LV_OPA_COVER : LV_OPA_30;
            ring.start_angle = 0;
            ring.end_angle = 360;
            lv_draw_arc(layer, &ring);
            break;
        }
        default:
            DrawMic(layer, cx, cy, across / 2, lv_color_white());
            break;
    }
}

void MiniWalkie::DrawIcon(lv_event_t* e) {
    lv_obj_t* obj = lv_event_get_target_obj(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    const int32_t cx = (a.x1 + a.x2 + 1) / 2, cy = (a.y1 + a.y2 + 1) / 2;
    const auto icon = static_cast<Icon>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(obj)));
    // Answer: the handset lifted and tilted. Hang up: the handset lying down.
    DrawHandset(lv_event_get_layer(e), cx, cy, lv_area_get_height(&a), lv_color_white(), icon == kIconAnswer ? 225 : 270);
}

void MiniWalkie::DrawHandset(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t size, lv_color_t color, int middle) {
    const int32_t r = size * 48 / 100, band = LV_MAX(4, size * 18 / 100);
    constexpr int kHalf = 58;  // the arch runs this many degrees to each side of its top
    // The arch is drawn about a point pushed away from its top, so the whole handset sits in the middle.
    const lv_point_t c = Polar(cx, cy, r * 55 / 100, middle + 180);
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center.x = c.x;
    arc.center.y = c.y;
    arc.radius = static_cast<uint16_t>(r);
    arc.width = static_cast<uint16_t>(band);
    arc.color = color;
    arc.opa = LV_OPA_COVER;
    arc.rounded = 1;
    arc.start_angle = ((middle - kHalf) % 360 + 360) % 360;
    arc.end_angle = ((middle + kHalf) % 360 + 360) % 360;
    lv_draw_arc(layer, &arc);
    // The ear and mouth pieces: a round end on each tip, set a little toward the inside of the arch.
    for (int side : {-kHalf, kHalf}) {
        const lv_point_t p = Polar(c.x, c.y, r - band * 9 / 10, middle + side);
        Disc(layer, p.x, p.y, band * 9 / 10, color);
    }
}

void MiniWalkie::DrawMic(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t size, lv_color_t color) {
    auto s = [size](int32_t hundredths) { return size * hundredths / 100; };
    const int32_t stroke = LV_MAX(3, s(7));
    // The capsule.
    lv_draw_rect_dsc_t body;
    lv_draw_rect_dsc_init(&body);
    body.bg_color = color;
    body.bg_opa = LV_OPA_COVER;
    body.radius = LV_RADIUS_CIRCLE;
    lv_area_t capsule = {cx - s(17), cy - s(44), cx + s(17), cy + s(12)};
    lv_draw_rect(layer, &body, &capsule);
    // The holder under it: the lower half of a circle.
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center.x = cx;
    arc.center.y = cy - s(2);
    arc.radius = static_cast<uint16_t>(s(30));
    arc.width = static_cast<uint16_t>(stroke);
    arc.color = color;
    arc.opa = LV_OPA_COVER;
    arc.rounded = 1;
    arc.start_angle = 0;
    arc.end_angle = 180;
    lv_draw_arc(layer, &arc);
    // The stem and the foot.
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = color;
    line.opa = LV_OPA_COVER;
    line.width = stroke;
    line.round_start = 1;
    line.round_end = 1;
    line.p1.x = cx;
    line.p1.y = cy + s(26);
    line.p2.x = cx;
    line.p2.y = cy + s(42);
    lv_draw_line(layer, &line);
    line.p1.x = cx - s(16);
    line.p1.y = cy + s(42);
    line.p2.x = cx + s(16);
    line.p2.y = cy + s(42);
    lv_draw_line(layer, &line);
}

void MiniWalkie::DrawWaves(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t size, lv_color_t color, int waves) {
    auto s = [size](int32_t hundredths) { return size * hundredths / 100; };
    const int32_t x0 = cx - s(48), mouth = x0 + s(40);
    lv_draw_rect_dsc_t box;
    lv_draw_rect_dsc_init(&box);
    box.bg_color = color;
    box.bg_opa = LV_OPA_COVER;
    box.radius = 4;
    lv_area_t box_area = {x0, cy - s(12), x0 + s(18), cy + s(12)};
    lv_draw_rect(layer, &box, &box_area);
    lv_draw_triangle_dsc_t cone;
    lv_draw_triangle_dsc_init(&cone);
    cone.color = color;
    cone.opa = LV_OPA_COVER;
    cone.p[0].x = x0 + s(14); cone.p[0].y = cy - s(12);
    cone.p[1].x = mouth;      cone.p[1].y = cy - s(34);
    cone.p[2].x = mouth;      cone.p[2].y = cy + s(34);
    lv_draw_triangle(layer, &cone);
    cone.p[1].x = x0 + s(14); cone.p[1].y = cy + s(12);
    lv_draw_triangle(layer, &cone);
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center.x = mouth;
    arc.center.y = cy;
    arc.width = static_cast<uint16_t>(LV_MAX(3, s(7)));
    arc.color = color;
    arc.opa = LV_OPA_COVER;
    arc.rounded = 1;
    arc.start_angle = 310;
    arc.end_angle = 50;
    for (int i = 0; i < waves && i < 3; i++) {
        arc.radius = static_cast<uint16_t>(s(22 + 16 * i));
        lv_draw_arc(layer, &arc);
    }
}
