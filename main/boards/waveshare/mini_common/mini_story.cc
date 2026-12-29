#include "mini_story.h"

#include <cstring>

#include "mini_layout.h"
#include "mini_touch.h"
#include "mini_logic.h"

namespace {

// One rectangle or, with round set, one circle or pill. Drawn in order on a 480 x 480 canvas, which
// mini::FitStoryShape fits to this board's screen. On a 480 x 480 screen nothing moves.
struct Shape {
    int16_t x, y, w, h;
    uint32_t color;
    bool round;
};
struct Scene {
    const char* name;
    uint32_t sky_top, sky_bottom;
    const Shape* shapes;
    size_t count;
};

constexpr uint32_t kSun = 0xFFD54A, kWhite = 0xFFFFFF, kTrunk = 0x6B4423, kLeaf = 0x2E7D32, kWood = 0x5D4037;

const Shape kForest[] = {
    {0, 330, 480, 150, 0x3E8E41, false}, {360, 50, 80, 80, kSun, true}, {200, 370, 80, 130, 0xC9A66B, true},
    {70, 250, 24, 100, kTrunk, false}, {22, 150, 120, 120, kLeaf, true},
    {390, 260, 22, 90, kTrunk, false}, {346, 170, 110, 110, kLeaf, true},
    {228, 230, 28, 120, kTrunk, false}, {170, 110, 144, 144, 0x388E3C, true},
};
const Shape kOcean[] = {
    {60, 50, 90, 90, kSun, true}, {0, 280, 480, 200, 0x1976D2, false},
    {310, 150, 8, 104, kWood, false}, {318, 160, 60, 70, kWhite, false}, {250, 250, 130, 36, 0x8D5A2B, true},
    {40, 310, 120, 10, 0x64B5F6, true}, {220, 350, 160, 10, 0x64B5F6, true}, {90, 400, 140, 10, 0x64B5F6, true},
    {300, 430, 120, 10, 0x64B5F6, true},
};
const Shape kSpace[] = {
    {60, 70, 6, 6, kWhite, true}, {150, 40, 5, 5, kWhite, true}, {220, 120, 6, 6, kWhite, true}, {120, 200, 5, 5, kWhite, true},
    {400, 60, 6, 6, kWhite, true}, {440, 300, 5, 5, kWhite, true}, {250, 380, 6, 6, kWhite, true}, {340, 420, 5, 5, kWhite, true},
    {40, 420, 6, 6, kWhite, true}, {280, 110, 150, 150, 0xE07A3F, true}, {250, 176, 210, 18, 0xF2C28B, true},
    {70, 290, 90, 90, 0xD9D9D9, true}, {95, 315, 20, 20, 0xB0B0B0, true}, {125, 342, 14, 14, 0xB0B0B0, true},
};
const Shape kCastle[] = {
    {0, 350, 480, 130, 0x4CAF50, false}, {236, 110, 6, 100, kWood, false}, {242, 112, 50, 30, 0xE53935, false},
    {140, 210, 200, 150, 0x9E9E9E, false}, {100, 150, 60, 210, 0x8A8A8A, false}, {320, 150, 60, 210, 0x8A8A8A, false},
    {100, 130, 16, 22, 0x8A8A8A, false}, {122, 130, 16, 22, 0x8A8A8A, false}, {144, 130, 16, 22, 0x8A8A8A, false},
    {320, 130, 16, 22, 0x8A8A8A, false}, {342, 130, 16, 22, 0x8A8A8A, false}, {364, 130, 16, 22, 0x8A8A8A, false},
    {120, 200, 20, 30, 0x37474F, false}, {340, 200, 20, 30, 0x37474F, false}, {212, 280, 56, 80, kWood, false},
};
const Shape kMountain[] = {
    {380, 40, 70, 70, kSun, true}, {180, 150, 400, 400, 0x607D8B, true}, {330, 156, 100, 56, kWhite, true},
    {-60, 200, 340, 340, 0x78909C, true}, {64, 204, 92, 50, kWhite, true}, {0, 390, 480, 90, 0x558B2F, false},
};
const Shape kFarm[] = {
    {60, 50, 80, 80, kSun, true}, {0, 320, 480, 160, 0x7CB342, false}, {0, 400, 480, 14, 0xDCE775, false},
    {0, 440, 480, 14, 0xDCE775, false}, {250, 210, 150, 130, 0xC62828, false}, {235, 180, 180, 40, 0x8E1B1B, false},
    {305, 270, 40, 70, kWhite, false}, {30, 312, 170, 6, 0xECEFF1, false}, {30, 300, 8, 40, 0xECEFF1, false},
    {70, 300, 8, 40, 0xECEFF1, false}, {110, 300, 8, 40, 0xECEFF1, false}, {150, 300, 8, 40, 0xECEFF1, false},
    {192, 300, 8, 40, 0xECEFF1, false},
};
const Shape kCity[] = {
    {380, 40, 60, 60, 0xFFF8E1, true}, {20, 220, 90, 200, 0x37474F, false}, {120, 150, 80, 270, 0x455A64, false},
    {210, 260, 70, 160, 0x37474F, false}, {290, 110, 90, 310, 0x546E7A, false}, {390, 240, 70, 180, 0x455A64, false},
    {40, 250, 16, 20, 0xFFEB3B, false}, {74, 300, 16, 20, 0xFFEB3B, false}, {138, 180, 16, 20, 0xFFEB3B, false},
    {166, 250, 16, 20, 0xFFEB3B, false}, {138, 320, 16, 20, 0xFFEB3B, false}, {228, 290, 16, 20, 0xFFEB3B, false},
    {310, 140, 16, 20, 0xFFEB3B, false}, {344, 210, 16, 20, 0xFFEB3B, false}, {310, 290, 16, 20, 0xFFEB3B, false},
    {410, 270, 16, 20, 0xFFEB3B, false}, {0, 420, 480, 60, 0x263238, false},
};
const Shape kDesert[] = {
    {70, 50, 100, 100, 0xFF7043, true}, {0, 340, 480, 140, 0xE0B070, false}, {-80, 290, 360, 200, 0xD9A45B, true},
    {240, 300, 340, 200, 0xCF9A52, true}, {330, 200, 34, 150, kLeaf, true}, {300, 250, 40, 16, kLeaf, true},
    {300, 216, 16, 50, kLeaf, true}, {356, 270, 40, 16, kLeaf, true}, {380, 232, 16, 54, kLeaf, true},
};
const Shape kSnow[] = {
    {0, 340, 480, 140, 0xE3EEF7, false}, {98, 310, 14, 40, kWood, false}, {60, 230, 90, 90, 0x1B5E20, true},
    {75, 180, 60, 60, 0x1B5E20, true}, {388, 320, 14, 40, kWood, false}, {355, 250, 80, 80, 0x1B5E20, true},
    {368, 206, 54, 54, 0x1B5E20, true}, {200, 280, 110, 110, kWhite, true}, {218, 214, 76, 76, kWhite, true},
    {232, 170, 48, 48, kWhite, true}, {244, 186, 6, 6, 0x212121, true}, {262, 186, 6, 6, 0x212121, true},
    {252, 196, 18, 6, 0xFF7043, true}, {50, 60, 8, 8, kWhite, true}, {160, 110, 8, 8, kWhite, true},
    {300, 60, 8, 8, kWhite, true}, {420, 130, 8, 8, kWhite, true}, {240, 30, 8, 8, kWhite, true},
};
const Shape kNight[] = {
    {340, 60, 90, 90, 0xFFF4C2, true}, {60, 80, 6, 6, kWhite, true}, {150, 40, 5, 5, kWhite, true},
    {230, 130, 6, 6, kWhite, true}, {110, 190, 5, 5, kWhite, true}, {300, 200, 5, 5, kWhite, true},
    {-100, 330, 420, 300, 0x16213E, true}, {200, 350, 420, 300, 0x1A2748, true}, {168, 245, 134, 30, kWood, false},
    {180, 270, 110, 90, 0x3E2723, false}, {215, 295, 36, 36, kSun, false},
};

#define SHAPES(a) a, sizeof(a) / sizeof(a[0])
const Scene kScenes[] = {
    {"night", 0x0B1033, 0x25306B, SHAPES(kNight)},   // first: the one shown for a name this firmware does not know
    {"forest", 0x7EC8F2, 0xCDEBFA, SHAPES(kForest)}, {"ocean", 0x8FD3F4, 0xE3F6FD, SHAPES(kOcean)},
    {"space", 0x05061A, 0x1A1040, SHAPES(kSpace)},   {"castle", 0x9AD0F5, 0xE6F4FD, SHAPES(kCastle)},
    {"mountain", 0x8EC5FC, 0xE0F0FF, SHAPES(kMountain)}, {"farm", 0x8FD3F4, 0xE3F6FD, SHAPES(kFarm)},
    {"city", 0x283593, 0xF48FB1, SHAPES(kCity)},     {"desert", 0xFFCC80, 0xFFF3E0, SHAPES(kDesert)},
    {"snow", 0xB3D4F0, 0xEFF6FC, SHAPES(kSnow)},
};

}  // namespace

void MiniStory::Begin(Display* display, ChoiceFn on_choice, std::function<void()> on_tap) {
    display_ = display;
    on_choice_ = std::move(on_choice);
    on_tap_ = std::move(on_tap);
    DisplayLockGuard lock(display_);
    panel_ = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(panel_);
    lv_obj_set_size(panel_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_grad_dir(panel_, LV_GRAD_DIR_VER, 0);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(panel_, [](lv_event_t* e) {
        auto self = static_cast<MiniStory*>(lv_event_get_user_data(e));
        if (self->on_tap_) self->on_tap_();
    }, LV_EVENT_CLICKED, this);

    art_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(art_);
    lv_obj_set_size(art_, LV_PCT(100), LV_PCT(100));
    lv_obj_remove_flag(art_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(art_, LV_OBJ_FLAG_CLICKABLE);

    caption_box_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(caption_box_);
    lv_obj_set_size(caption_box_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(caption_box_, DISPLAY_WIDTH - 2 * DISPLAY_CORNER_INSET, 0);
    lv_obj_set_style_bg_color(caption_box_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(caption_box_, LV_OPA_60, 0);
    lv_obj_set_style_radius(caption_box_, 22, 0);
    lv_obj_set_style_pad_hor(caption_box_, 18, 0);
    lv_obj_set_style_pad_ver(caption_box_, 8, 0);
    lv_obj_align(caption_box_, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_remove_flag(caption_box_, LV_OBJ_FLAG_CLICKABLE);
    caption_ = lv_label_create(caption_box_);
    lv_obj_set_style_text_color(caption_, lv_color_white(), 0);

    row_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(row_);
    lv_obj_set_size(row_, DISPLAY_WIDTH - 2 * DISPLAY_CORNER_INSET, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(row_, 12, 0);
    lv_obj_align(row_, LV_ALIGN_BOTTOM_MID, 0, -36);
    lv_obj_remove_flag(row_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(row_, LV_OBJ_FLAG_CLICKABLE);
    mini::ForgiveRow(row_);
    for (int i = 0; i < 2; i++) {
        button_[i] = lv_button_create(row_);
        mini::Forgive(button_[i]);
        lv_obj_set_size(button_[i], LV_PCT(100), 68);
        lv_obj_set_style_radius(button_[i], 34, 0);
        lv_obj_set_style_bg_color(button_[i], lv_color_white(), 0);
        lv_obj_set_style_bg_opa(button_[i], LV_OPA_90, 0);
        lv_obj_set_style_bg_opa(button_[i], LV_OPA_50, LV_STATE_DISABLED);
        lv_obj_set_style_bg_color(button_[i], lv_color_hex(0xFFB000), LV_STATE_PRESSED);
        lv_obj_set_style_shadow_width(button_[i], 0, 0);
        label_[i] = lv_label_create(button_[i]);
        lv_obj_set_style_text_color(label_[i], lv_color_hex(0x202020), 0);
        lv_obj_center(label_[i]);
    }
    lv_obj_add_event_cb(button_[0], [](lv_event_t* e) { static_cast<MiniStory*>(lv_event_get_user_data(e))->Press(0); },
                        LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(button_[1], [](lv_event_t* e) { static_cast<MiniStory*>(lv_event_get_user_data(e))->Press(1); },
                        LV_EVENT_CLICKED, this);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
}

void MiniStory::Show(const std::string& id, const std::string& scene, const std::string& caption, const std::string& a,
                     const std::string& b) {
    if (panel_ == nullptr) {
        return;
    }
    const Scene* pick = &kScenes[0];
    for (const auto& s : kScenes) {
        if (scene == s.name) pick = &s;
    }
    DisplayLockGuard lock(display_);
    id_ = id;
    lv_obj_set_style_bg_color(panel_, lv_color_hex(pick->sky_top), 0);
    lv_obj_set_style_bg_grad_color(panel_, lv_color_hex(pick->sky_bottom), 0);
    lv_obj_clean(art_);
    for (size_t i = 0; i < pick->count; i++) {
        const Shape& s = pick->shapes[i];
        lv_obj_t* o = lv_obj_create(art_);
        lv_obj_remove_style_all(o);
        const mini::StoryBox box = mini::FitStoryShape({s.x, s.y, s.w, s.h}, s.round, DISPLAY_WIDTH, DISPLAY_HEIGHT);
        lv_obj_set_pos(o, box.x, box.y);
        lv_obj_set_size(o, box.w, box.h);
        lv_obj_set_style_bg_color(o, lv_color_hex(s.color), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        if (s.round) lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    }
    if (caption.empty()) {
        lv_obj_add_flag(caption_box_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_label_set_text(caption_, caption.substr(0, kMaxCaption).c_str());
        lv_obj_remove_flag(caption_box_, LV_OBJ_FLAG_HIDDEN);
    }
    if (a.empty() || b.empty()) {
        lv_obj_add_flag(row_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_label_set_text(label_[0], a.substr(0, kMaxChoice).c_str());
        lv_label_set_text(label_[1], b.substr(0, kMaxChoice).c_str());
        lv_obj_remove_flag(row_, LV_OBJ_FLAG_HIDDEN);
    }
    Enable(true);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_HIDDEN);
}

void MiniStory::Clear() {
    if (panel_ == nullptr) {
        return;
    }
    DisplayLockGuard lock(display_);
    id_.clear();
    Enable(true);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clean(art_);
}

// Display lock held. Also drops the timer that brings the buttons back.
void MiniStory::Enable(bool on) {
    for (lv_obj_t* button : button_) {
        if (on) {
            lv_obj_remove_state(button, LV_STATE_DISABLED);
        } else {
            lv_obj_add_state(button, LV_STATE_DISABLED);
        }
    }
    if (on && wait_timer_ != nullptr) {
        lv_timer_delete(wait_timer_);
        wait_timer_ = nullptr;
    }
}

// Runs on the LVGL task, with the display lock held.
void MiniStory::Press(int choice) {
    if (id_.empty() || wait_timer_ != nullptr) {
        return;
    }
    Enable(false);
    if (on_choice_) on_choice_(id_, choice);
    // The server answers with the next picture, or takes this one away. If it was busy and did neither, the
    // buttons come back so the choice can be tapped again.
    wait_timer_ = lv_timer_create(
        [](lv_timer_t* t) {
            auto self = static_cast<MiniStory*>(lv_timer_get_user_data(t));
            self->wait_timer_ = nullptr;  // a timer that has run its one time deletes itself
            self->Enable(true);
        },
        kWaitMs, this);
    lv_timer_set_repeat_count(wait_timer_, 1);
}
