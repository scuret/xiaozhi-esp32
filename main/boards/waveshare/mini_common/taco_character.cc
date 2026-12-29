#include "taco_character.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>

#include "application.h"
#include "assets.h"
#include "settings.h"

#define TAG "TacoCharacter"

std::atomic<uint8_t> TacoCharacter::loud_{0};
std::atomic<uint32_t> TacoCharacter::loud_ms_{0};

static uint32_t BootMs() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

// Runs on the audio task. A new block can only raise the level; it falls on its own between words.
void TacoCharacter::HearOutput(const int16_t* pcm, size_t samples) {
    uint32_t now = BootMs();
    uint8_t block = taco_loudness(pcm, samples);
    uint8_t left = taco_loud_decay(loud_, now - loud_ms_);
    loud_ = block > left ? block : left;
    loud_ms_ = now;
}

// Runs on the LVGL task. Only a sideways drag turns him, so taps and up or down swipes stay free for other uses.
void TacoCharacter::OnTouch(lv_event_t* e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t* indev = lv_event_get_indev(e);
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        taco_head_release(&head_);
        if (code == LV_EVENT_RELEASED && press_far_ <= kTapSlop && lv_tick_get() - press_ms_ <= kTapMs && on_tap_) {
            on_tap_();
        }
        return;
    }
    if (indev == nullptr || (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING)) {
        return;
    }
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    if (code == LV_EVENT_PRESSED) {
        press_ = p;
        press_ms_ = lv_tick_get();
        press_far_ = 0;
        taco_head_press(&head_);
    } else {
        int far = LV_MAX(LV_ABS(p.x - press_.x), LV_ABS(p.y - press_.y));
        if (far > press_far_) {
            press_far_ = far;
        }
        taco_head_drag(&head_, p.x - press_.x, p.y - press_.y, lv_tick_get());
    }
}

void TacoCharacter::Begin(lv_obj_t* parent, lv_obj_t* hide1, lv_obj_t* hide2) {
    hide_[0] = hide1;
    hide_[1] = hide2;
    image_ = lv_image_create(parent);
    lv_obj_center(image_);
    lv_obj_add_flag(image_, LV_OBJ_FLAG_HIDDEN);
    taco_head_init(&head_);
    lv_obj_add_flag(image_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(image_, [](lv_event_t* e) { static_cast<TacoCharacter*>(lv_event_get_user_data(e))->OnTouch(e); },
                        LV_EVENT_ALL, this);
    // The Spicy personality: he keeps the chili, and everyday faces swap for spicy ones.
    spicy_ = Settings("charm").GetBool("spicy", false);
    lv_timer_create([](lv_timer_t* t) { static_cast<TacoCharacter*>(lv_timer_get_user_data(t))->Tick(); },
                    kTickMs, this);
}

void TacoCharacter::SetSpicy(bool on) {
    if (spicy_.exchange(on) != on) {
        Settings("charm", true).SetBool("spicy", on);
    }
}

bool TacoCharacter::SetEmotion(const char* emotion) {
    int mood = taco_mood_from_emotion(emotion);
    if (mood < 0) {
        return false;
    }
    mood_ = mood;
    return ready_;
}

void TacoCharacter::Flash(const char* emotion, uint32_t ms) {
    int mood = taco_mood_from_emotion(emotion);
    if (mood < 0) {
        return;
    }
    flash_until_ = lv_tick_get() + ms;
    flash_mood_ = mood;
}

void TacoCharacter::Lean(int deg) {
    taco_head_lean(&head_, deg * 1000, lv_tick_get());
}

void TacoCharacter::SetScale(int scale) {
    scale = scale < 96 ? 96 : scale > 256 ? 256 : scale;
    if (scale == scale_ || image_ == nullptr) {
        return;
    }
    scale_ = scale;
    lv_image_set_scale(image_, static_cast<uint32_t>(scale));  // about his middle, which is where LVGL turns an image
    lv_obj_invalidate(image_);
}

void TacoCharacter::Fail(const char* why, int code) {
    ESP_LOGE(TAG, "%s (%d). Showing the stock emoji instead.", why, code);
    failed_ = true;
    ready_ = false;
    if (image_ != nullptr) {
        lv_obj_add_flag(image_, LV_OBJ_FLAG_HIDDEN);
    }
    for (auto obj : hide_) {
        if (obj != nullptr) {
            lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

bool TacoCharacter::Load() {
    void* data = nullptr;
    size_t size = 0;
    // The pack is read in place, so the pointer taken here must stay good until the next restart. A new picture
    // image is only ever written before settled() turns true (see Application::CheckAssetsVersion), and the Mini
    // restarts after it. Until then, and when the partition holds no valid image, the stock face shows.
    auto& assets = Assets::GetInstance();
    if (!assets.settled() || !assets.GetAssetData(kPackName, data, size)) {
        return false;  // the assets partition may not be ready yet: Tick tries again
    }
    pack_ = static_cast<taco_pack_t*>(heap_caps_calloc(1, sizeof(taco_pack_t), MALLOC_CAP_SPIRAM));
    if (pack_ == nullptr) {
        Fail("out of memory", 0);
        return false;
    }
    taco_err_t err = taco_pack_open(pack_, static_cast<const uint8_t*>(data), size);
    if (err != TACO_OK) {
        Fail("the pack is not valid", err);
        return false;
    }
    size_t n = static_cast<size_t>(pack_->w) * pack_->h;
    auto base = static_cast<uint8_t*>(heap_caps_malloc(n, MALLOC_CAP_SPIRAM));
    auto frame = static_cast<uint8_t*>(heap_caps_malloc(n, MALLOC_CAP_SPIRAM));
    auto scratch = static_cast<uint8_t*>(heap_caps_malloc(pack_->max_patch, MALLOC_CAP_SPIRAM));
    pixels_ = static_cast<uint16_t*>(heap_caps_calloc(n, sizeof(uint16_t), MALLOC_CAP_SPIRAM));
    if (base == nullptr || frame == nullptr || scratch == nullptr || pixels_ == nullptr) {
        Fail("out of memory", 1);
        return false;
    }
    taco_view_init(&view_, pack_, base, frame, scratch);

    dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc_.header.cf = LV_COLOR_FORMAT_RGB565;
    dsc_.header.w = pack_->w;
    dsc_.header.h = pack_->h;
    dsc_.header.stride = pack_->w * 2;
    dsc_.data_size = n * 2;
    dsc_.data = reinterpret_cast<const uint8_t*>(pixels_);
    lv_image_set_src(image_, &dsc_);
    lv_obj_remove_flag(image_, LV_OBJ_FLAG_HIDDEN);
    ready_ = true;
    ESP_LOGI(TAG, "Taco pack loaded: %u x %u, %u angles, %u KB of working memory", pack_->w, pack_->h,
             pack_->angles, static_cast<unsigned>((n * 4 + pack_->max_patch + sizeof(taco_pack_t)) / 1024));
    return true;
}

// Runs on the LVGL task, with the display lock held.
void TacoCharacter::Tick() {
    if (paused_) {
        return;
    }
    uint32_t now = lv_tick_get();
    if (!ready_) {
        if (failed_ || (last_try_ != 0 && now - last_try_ < 1000)) {
            return;
        }
        last_try_ = now ? now : 1;
        if (!Load()) {
            return;
        }
    }
    for (auto obj : hide_) {
        if (obj != nullptr) {
            lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        }
    }

    // Listening and speaking come from the device itself. Everything else is the last emotion set.
    int mood = mood_;
    bool spicy = spicy_;
    DeviceState state = Application::GetInstance().GetDeviceState();
    if (state == kDeviceStateListening) {
        mood = TACO_MOOD_listen;
    } else if (state == kDeviceStateSpeaking) {
        mood = TACO_MOOD_speak;
    } else {
        int flash = flash_mood_;
        if (flash >= 0 && static_cast<int32_t>(flash_until_ - now) > 0) {
            mood = flash;
        } else if (flash >= 0) {
            flash_mood_ = -1;
        } else if (sleepy_ && mood == TACO_MOOD_idle) {
            mood = TACO_MOOD_sleepy;
        }
        if (spicy) {
            mood = taco_spice(static_cast<taco_mood_t>(mood));
        }
    }
    if (mood != shown_) {
        shown_ = mood;
        mood_start_ = now;
    }

    taco_face_in_t in = {};
    in.mood = static_cast<taco_mood_t>(mood);
    in.spicy = spicy;
    in.ms = now - mood_start_;
    in.seed = 0x5eed;
    in.loud = taco_loud_decay(loud_, BootMs() - loud_ms_);

    taco_look_t look;
    taco_face(&in, &look);
    taco_rect_t dirty;
    unsigned angle = taco_head_step(&head_, now);  // a new angle redraws the whole sprite
    taco_err_t err = taco_view_set(&view_, angle, look.state, &dirty);
    if (err != TACO_OK) {
        Fail("could not draw the taco", err);
        return;
    }
    if (look.hot != hot_) {  // the red face is a palette swap, so every pixel changes
        hot_ = look.hot;
        dirty = {0, 0, pack_->w, pack_->h};
    }
    if (dirty.w == 0) {
        return;
    }
    for (unsigned y = dirty.y; y < static_cast<unsigned>(dirty.y) + dirty.h; y++) {
        taco_rect_t row = {dirty.x, static_cast<uint16_t>(y), dirty.w, 1};
        taco_view_rgb565(&view_, row, hot_, 0, pixels_ + static_cast<size_t>(y) * pack_->w + dirty.x);
    }
    if (scale_ != 256) {
        lv_obj_invalidate(image_);  // drawn smaller, the changed patch is not where it is at full size
        return;
    }
    lv_area_t at;
    lv_obj_get_coords(image_, &at);
    lv_area_t area = {at.x1 + dirty.x, at.y1 + dirty.y, at.x1 + dirty.x + dirty.w - 1, at.y1 + dirty.y + dirty.h - 1};
    lv_obj_invalidate_area(image_, &area);
}
