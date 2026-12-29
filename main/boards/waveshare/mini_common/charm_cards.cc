#include "charm_cards.h"

#include <algorithm>

#include <esp_log.h>

#include "mini_layout.h"
#include "mini_touch.h"

#define TAG "CharmCards"

static lv_obj_t* MakeButton(lv_obj_t* parent, const char* text, uint32_t color, lv_obj_t** label_out) {
    lv_obj_t* button = lv_button_create(parent);
    lv_obj_set_height(button, 84);
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_style_radius(button, 42, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_50, LV_STATE_DISABLED);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_center(label);
    if (label_out != nullptr) {
        *label_out = label;
    }
    mini::Forgive(button);
    return button;
}

void CharmCards::Begin(Display* display, AnswerFn on_answer) {
    display_ = display;
    on_answer_ = std::move(on_answer);
    DisplayLockGuard lock(display_);
    // A child of the screen, made last, so it draws over everything and uses the screen's own font.
    panel_ = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(panel_);
    lv_obj_set_size(panel_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(panel_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(panel_, DISPLAY_CORNER_INSET, 0);
    lv_obj_set_style_pad_ver(panel_, 36, 0);
    lv_obj_set_style_pad_row(panel_, 14, 0);
    lv_obj_set_flex_flow(panel_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);  // touches stop here, so the taco under the card is not tapped

    title_ = lv_label_create(panel_);
    lv_obj_set_width(title_, LV_PCT(100));
    lv_label_set_long_mode(title_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(title_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(title_, lv_color_hex(0xFFB000), 0);

    box_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(box_);
    lv_obj_set_width(box_, LV_PCT(100));
    lv_obj_set_flex_grow(box_, 1);
    lv_obj_add_flag(box_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(box_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(box_, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_event_cb(box_, [](lv_event_t* e) { static_cast<CharmCards*>(lv_event_get_user_data(e))->Label(); },
                        LV_EVENT_SCROLL, this);
    body_ = lv_label_create(box_);
    lv_obj_set_width(body_, LV_PCT(100));
    lv_label_set_long_mode(body_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(body_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(body_, lv_color_white(), 0);

    count_ = lv_label_create(panel_);
    lv_obj_set_style_text_color(count_, lv_color_hex(0x999999), 0);

    lv_obj_t* row = lv_obj_create(panel_);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 20, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    mini::ForgiveRow(row);
    no_ = MakeButton(row, "No", 0x555555, nullptr);
    yes_ = MakeButton(row, "Yes", 0x1E8E5A, &yes_label_);
    lv_obj_add_event_cb(no_, [](lv_event_t* e) { static_cast<CharmCards*>(lv_event_get_user_data(e))->Press(false); },
                        LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(yes_, [](lv_event_t* e) { static_cast<CharmCards*>(lv_event_get_user_data(e))->Press(true); },
                        LV_EVENT_CLICKED, this);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
}

void CharmCards::Show(const Card& in) {
    if (panel_ == nullptr || in.id.empty()) {
        return;
    }
    Card card = in;
    if (card.title.size() > kMaxTitle) card.title.resize(kMaxTitle);
    if (card.body.size() > kMaxBody) card.body.resize(kMaxBody);
    DisplayLockGuard lock(display_);
    auto it = std::find_if(cards_.begin(), cards_.end(), [&](const Card& c) { return c.id == card.id; });
    if (it != cards_.end()) {
        *it = card;
    } else if (cards_.size() < kMaxCards) {
        cards_.push_back(card);
    } else {
        ESP_LOGW(TAG, "Too many cards. Dropped one.");
        return;
    }
    // A card that is already being read stays put; the new one waits its turn behind it.
    if (cards_.front().id == card.id) {
        Draw();
    } else {
        Label();
    }
}

void CharmCards::Clear(const std::string& id) {
    if (panel_ == nullptr) {
        return;
    }
    DisplayLockGuard lock(display_);
    bool front = !cards_.empty() && (id == "*" || cards_.front().id == id);
    if (id == "*") {
        cards_.clear();
    } else {
        cards_.erase(std::remove_if(cards_.begin(), cards_.end(), [&](const Card& c) { return c.id == id; }), cards_.end());
    }
    if (front) {
        Draw();
    } else {
        Label();
    }
}

// Display lock held.
void CharmCards::Draw() {
    StopWaiting();  // whatever was waiting for an answer is no longer the card in front
    if (cards_.empty()) {
        lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    const Card& card = cards_.front();
    lv_label_set_text(title_, card.title.c_str());
    lv_label_set_text(body_, card.body.c_str());
    if (IsConfirm()) {
        lv_obj_remove_flag(no_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(no_, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(panel_);
    lv_obj_scroll_to_y(box_, 0, LV_ANIM_OFF);
    Label();
}

// Display lock held. Sets what the buttons say and whether they can be pressed.
void CharmCards::Label() {
    if (cards_.empty()) {
        return;
    }
    if (cards_.size() > 1) {
        lv_label_set_text_fmt(count_, "1 of %u", static_cast<unsigned>(cards_.size()));
        lv_obj_remove_flag(count_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(count_, LV_OBJ_FLAG_HIDDEN);
    }
    lv_label_set_text(yes_label_, !IsConfirm() ? "OK" : ReadToEnd() ? "Yes" : "More");
    bool wait = !waiting_.empty() && waiting_ == cards_.front().id;
    for (lv_obj_t* button : {no_, yes_}) {
        if (wait) {
            lv_obj_add_state(button, LV_STATE_DISABLED);
        } else {
            lv_obj_remove_state(button, LV_STATE_DISABLED);
        }
    }
}

// Display lock held.
bool CharmCards::ReadToEnd() {
    lv_obj_update_layout(panel_);
    return lv_obj_get_scroll_bottom(box_) <= 4;
}

// Runs on the LVGL task, with the display lock held.
void CharmCards::Press(bool yes) {
    if (cards_.empty() || waiting_ == cards_.front().id) {
        return;
    }
    bool confirm = IsConfirm();
    bool read = ReadToEnd();
    if (confirm && yes && !read) {
        lv_obj_scroll_by_bounded(box_, 0, -(lv_obj_get_height(box_) * 3 / 4), LV_ANIM_ON);
        return;
    }
    std::string id = cards_.front().id;
    waiting_ = id;
    Label();
    if (on_answer_) {
        on_answer_(id, !confirm ? "done" : yes ? "approve" : "deny", read);
    }
    // The server takes the card away when it has the answer. If it never does (the answer was lost, or the server
    // said no), the buttons come back so it can be pressed again.
    if (wait_timer_ != nullptr) {
        lv_timer_delete(wait_timer_);
    }
    wait_timer_ = lv_timer_create(
        [](lv_timer_t* t) {
            auto self = static_cast<CharmCards*>(lv_timer_get_user_data(t));
            self->wait_timer_ = nullptr;  // a timer that has run its one time deletes itself
            self->waiting_.clear();
            self->Label();
        },
        kWaitMs, this);
    lv_timer_set_repeat_count(wait_timer_, 1);
}

// Display lock held.
void CharmCards::StopWaiting() {
    waiting_.clear();
    if (wait_timer_ != nullptr) {
        lv_timer_delete(wait_timer_);
        wait_timer_ = nullptr;
    }
}
