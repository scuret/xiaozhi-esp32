#include "mini_mute.h"

#include <esp_timer.h>

#include "mini_layout.h"

int64_t MiniMute::NowMs() { return esp_timer_get_time() / 1000; }

void MiniMute::Begin(Display* display, Hooks hooks) {
    display_ = display;
    hooks_ = std::move(hooks);
    DisplayLockGuard lock(display_);

    // The switch: an ear in the bottom left corner, on the taco's own screen.
    ear_ = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(ear_);
    lv_obj_set_size(ear_, kSize, kSize);
    lv_obj_align(ear_, LV_ALIGN_BOTTOM_LEFT, mini_layout::kCornerButton - kSize / 2, -(mini_layout::kCornerButton - kSize / 2));
    lv_obj_add_flag(ear_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(ear_, LV_OBJ_FLAG_SCROLLABLE);
    // Without the lock, a finger that slides off the ear lets go of it, and the hold ends.
    lv_obj_remove_flag(ear_, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_set_ext_click_area(ear_, 4 + mini_layout::kTouchSlop);
    lv_obj_add_event_cb(ear_, [](lv_event_t* e) { static_cast<MiniMute*>(lv_event_get_user_data(e))->OnEar(e); },
                        LV_EVENT_ALL, this);
    hold_timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<MiniMute*>(lv_timer_get_user_data(t))->HoldTick(); },
                                  kHoldTickMs, this);
    lv_timer_pause(hold_timer_);

    // The large ear with its words, on the top layer so it shows over anything. It takes no touches.
    badge_ = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(badge_);
    lv_obj_set_size(badge_, 236, 196);
    lv_obj_align(badge_, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(badge_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(badge_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(badge_, 32, 0);
    lv_obj_set_style_border_width(badge_, 3, 0);
    lv_obj_set_style_border_opa(badge_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(badge_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(badge_, LV_OBJ_FLAG_SCROLLABLE);
    badge_ear_ = lv_obj_create(badge_);
    lv_obj_remove_style_all(badge_ear_);
    lv_obj_set_size(badge_ear_, 110, 110);
    lv_obj_align(badge_ear_, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_remove_flag(badge_ear_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(badge_ear_, [](lv_event_t* e) {
        auto self = static_cast<MiniMute*>(lv_event_get_user_data(e));
        lv_area_t a;
        lv_obj_get_coords(lv_event_get_target_obj(e), &a);
        bool muted = self->muted_;
        DrawEar(lv_event_get_layer(e), (a.x1 + a.x2 + 1) / 2, (a.y1 + a.y2 + 1) / 2, 84,
                muted ? lv_color_hex(0xB0B0B0) : lv_color_white(), muted, lv_color_hex(kTomato));
    }, LV_EVENT_DRAW_MAIN, this);
    badge_text_ = lv_label_create(badge_);
    lv_label_set_text(badge_text_, "");
    lv_obj_set_style_text_color(badge_text_, lv_color_white(), 0);
    lv_obj_align(badge_text_, LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_obj_add_flag(badge_, LV_OBJ_FLAG_HIDDEN);
    badge_timer_ = lv_timer_create([](lv_timer_t* t) {
        auto self = static_cast<MiniMute*>(lv_timer_get_user_data(t));
        lv_obj_add_flag(self->badge_, LV_OBJ_FLAG_HIDDEN);
        lv_timer_pause(t);
    }, kBadgeMs, this);
    lv_timer_pause(badge_timer_);
}

void MiniMute::Set(bool muted, bool announce) {
    muted_ = muted;
    if (display_ == nullptr) {
        return;  // the screen is not built yet: Begin draws the ear as it stands
    }
    DisplayLockGuard lock(display_);
    if (ear_ == nullptr) {
        return;
    }
    lv_obj_invalidate(ear_);
    if (announce) {
        ShowBadge();
    }
}

void MiniMute::Nudge() {
    if (display_ == nullptr) {
        return;
    }
    DisplayLockGuard lock(display_);
    if (ear_ != nullptr && muted_) {
        ShowBadge();
    }
}

// Display lock held.
void MiniMute::ShowBadge() {
    bool muted = muted_;
    // The top layer has no font of its own: use the screen's.
    lv_obj_set_style_text_font(badge_, lv_obj_get_style_text_font(lv_screen_active(), LV_PART_MAIN), 0);
    lv_obj_set_style_border_color(badge_, lv_color_hex(muted ? kTomato : kLettuce), 0);
    lv_label_set_text(badge_text_, muted ? "Ears off" : "Ears on");
    lv_obj_remove_flag(badge_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(badge_);
    lv_obj_invalidate(badge_);
    lv_timer_reset(badge_timer_);
    lv_timer_resume(badge_timer_);
}

// LVGL task. A finger on the ear, lifting from it, or sliding off it.
void MiniMute::OnEar(lv_event_t* e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_DRAW_MAIN) {
        DrawSwitch(e);
    } else if (code == LV_EVENT_PRESSED) {
        if (hooks_.busy) hooks_.busy();
        hold_.Down(NowMs());
        lv_timer_resume(hold_timer_);
        lv_obj_invalidate(ear_);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        hold_.Up();
        lv_timer_pause(hold_timer_);
        lv_obj_invalidate(ear_);
    }
}

// LVGL task, while a finger is on the ear: the ring fills, and at one second the switch flips.
void MiniMute::HoldTick() {
    if (hold_.Tick(NowMs()) == mini::EarHold::Do::kFlip) {
        lv_timer_pause(hold_timer_);
        if (hooks_.flip) hooks_.flip(!muted_);
    }
    lv_obj_invalidate(ear_);
}

// Ears on: a quiet gray ear. Ears off: a tomato red disc with a white ear and a line through it. While a finger
// holds it, a white ring fills round it.
void MiniMute::DrawSwitch(lv_event_t* e) {
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    const int32_t cx = (a.x1 + a.x2 + 1) / 2, cy = (a.y1 + a.y2 + 1) / 2;
    const bool muted = muted_;
    if (muted) {
        lv_draw_rect_dsc_t disc;
        lv_draw_rect_dsc_init(&disc);
        disc.bg_color = lv_color_hex(kTomato);
        disc.bg_opa = LV_OPA_COVER;
        disc.radius = LV_RADIUS_CIRCLE;
        lv_area_t d = {cx - 25, cy - 25, cx + 25, cy + 25};
        lv_draw_rect(layer, &disc, &d);
    }
    DrawEar(layer, cx, cy, 34, muted ? lv_color_white() : lv_color_hex(0x8A8A8A), muted, lv_color_white());
    int permille = hold_.permille(NowMs());
    if (permille > 0) {
        lv_draw_arc_dsc_t ring;
        lv_draw_arc_dsc_init(&ring);
        ring.center.x = cx;
        ring.center.y = cy;
        ring.radius = kSize / 2;
        ring.width = 5;
        ring.rounded = 1;
        ring.opa = LV_OPA_COVER;
        ring.color = lv_color_white();
        int sweep = 360 * permille / 1000;
        if (sweep >= 360) sweep = 359;
        if (sweep > 0) {
            ring.start_angle = 270;                 // from the top, clockwise
            ring.end_angle = (270 + sweep) % 360;
            lv_draw_arc(layer, &ring);
        }
    }
}

void MiniMute::DrawEar(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t size, lv_color_t color, bool crossed, lv_color_t cross) {
    // Worked out for an ear 34 high, and scaled from there.
    auto s = [size](int32_t v) { return v * size / 34; };
    const int32_t stroke = LV_MAX(3, s(4));
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = color;
    arc.opa = LV_OPA_COVER;
    arc.width = stroke;
    arc.rounded = 1;
    // The outer rim: from the left side, over the top, and down the right side.
    arc.center.x = cx;
    arc.center.y = cy - s(4);
    arc.radius = static_cast<uint16_t>(s(13));
    arc.start_angle = 165;
    arc.end_angle = 60;
    lv_draw_arc(layer, &arc);
    // The fold inside it.
    arc.center.x = cx + s(1);
    arc.center.y = cy - s(4);
    arc.radius = static_cast<uint16_t>(s(6));
    arc.width = LV_MAX(2, s(3));
    arc.start_angle = 190;
    arc.end_angle = 50;
    lv_draw_arc(layer, &arc);
    // The lobe: from the rim's right end down and back to the left.
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = color;
    line.opa = LV_OPA_COVER;
    line.width = stroke;
    line.round_start = 1;
    line.round_end = 1;
    line.p1.x = cx + s(6);
    line.p1.y = cy + s(6);
    line.p2.x = cx - s(2);
    line.p2.y = cy + s(15);
    lv_draw_line(layer, &line);
    if (crossed) {
        line.color = cross;
        line.width = stroke + 1;
        line.p1.x = cx - s(14);
        line.p1.y = cy - s(16);
        line.p2.x = cx + s(14);
        line.p2.y = cy + s(16);
        lv_draw_line(layer, &line);
    }
}
