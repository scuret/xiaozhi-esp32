#include "mini_follow.h"

#include "mini_layout.h"

void MiniFollow::Begin(Display* display) {
    DisplayLockGuard lock(display);
    ring_ = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(ring_);
    const int size = mini_layout::kFollowRing;
    lv_obj_set_size(ring_, size, size);
    // The same middle as the ear (mini_mute.cc).
    lv_obj_align(ring_, LV_ALIGN_BOTTOM_LEFT, mini_layout::kCornerButton - size / 2, -(mini_layout::kCornerButton - size / 2));
    lv_obj_set_style_radius(ring_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ring_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(ring_, lv_color_hex(kColor), 0);
    lv_obj_set_style_border_width(ring_, mini_layout::kFollowRingWidth, 0);
    lv_obj_set_style_border_opa(ring_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ring_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(ring_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ring_, LV_OBJ_FLAG_HIDDEN);
}

void MiniFollow::Show(bool on) {
    if (ring_ == nullptr || on == showing_) {
        return;
    }
    showing_ = on;
    if (!on) {
        lv_anim_delete(ring_, nullptr);
        lv_obj_add_flag(ring_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(ring_, LV_OBJ_FLAG_HIDDEN);
    // It breathes between faint and full, so it reads as "listening" and not as a button.
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ring_);
    lv_anim_set_values(&a, LV_OPA_30, LV_OPA_COVER);
    lv_anim_set_duration(&a, kBreathMs);
    lv_anim_set_reverse_duration(&a, kBreathMs);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_set_exec_cb(&a, [](void* obj, int32_t v) {
        lv_obj_set_style_border_opa(static_cast<lv_obj_t*>(obj), static_cast<lv_opa_t>(v), 0);
    });
    lv_anim_start(&a);
}
