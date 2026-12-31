// Mini Taco: everything the Mini's boards share. The display with the taco, cards, stories, the Wi-Fi screen and the
// volume picture; the screen's dimming and sleep; the line to the server; the side buttons; the server's tools; and
// the status report. A board file (one per board, in its own folder) includes this once, adds its pins, its panel,
// its touch chip, its audio codec, and any buttons only it has, and calls the steps below in order.
// The board's own folder supplies config.h (pins) and mini_layout.h (sizes, and what the board has).
#ifndef MINI_BOARD_H
#define MINI_BOARD_H

#include "wifi_board.h"
#include "display/lcd_display.h"
#include "lvgl_theme.h"

#include "application.h"
#include "button.h"
#include "led/single_led.h"
#include "mcp_server.h"
#include "config.h"
#include "mini_layout.h"
#include "power_save_timer.h"
#include "axp2101.h"
#include "i2c_device.h"

#include <esp_log.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_lcd_panel_ops.h>
#include <driver/i2c_master.h>
#include <driver/spi_master.h>
#include "settings.h"
#include "taco_character.h"
#include "charm_cards.h"
#include "mini_follow.h"
#include "mini_follow_logic.h"
#include "mini_radio.h"
#include "mini_wifi.h"
#include "mini_story.h"
#include "mini_motion.h"
#include "mini_alarm.h"
#include "mini_game.h"
#include "mini_portal.h"
#include "mini_timer.h"
#include "mini_mute.h"
#include "mini_walkie.h"
#include "mini_barge_logic.h"
#include "mini_hmm_logic.h"
#include "mini_hop.h"
#include "mini_offline.h"
#include "mini_logic.h"
#include "assets/lang_config.h"

#include <algorithm>
#include <atomic>
#include <expected>
#include <mutex>
#include <cstring>
#include <cJSON.h>
#include <esp_timer.h>
#include <ssid_manager.h>
#include <wifi_manager.h>
#include <esp_app_desc.h>
#include <esp_heap_caps.h>
#include <esp_image_format.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <nvs.h>
#include "assets.h"
#include "system_info.h"


#include <esp_lcd_touch.h>
#include <esp_lvgl_port.h>
#include <lvgl.h>

#define TAG MINI_BOARD_TAG

class Pmic : public Axp2101 {
public:
    // setup false leaves the chip's rails and charger exactly as they were at power-on.
    Pmic(i2c_master_bus_handle_t i2c_bus, uint8_t addr, bool setup = true) : Axp2101(i2c_bus, addr) {
        if (!setup) {
            return;
        }
        WriteReg(0x22, 0b110); // PWRON > OFFLEVEL as POWEROFF Source enable
        WriteReg(0x27, 0x10);  // hold 4s to power off

        // Disable All DCs but DC1
        WriteReg(0x80, 0x01);
        // Disable All LDOs
        WriteReg(0x90, 0x00);
        WriteReg(0x91, 0x00);

        // Set DC1 to 3.3V
        WriteReg(0x82, (3300 - 1500) / 100);

        // Set ALDO1 to 3.3V
        WriteReg(0x92, (3300 - 500) / 100);

        // Enable ALDO1(MIC)
        WriteReg(0x90, 0x01);

        WriteReg(0x64, 0x02); // CV charger voltage setting to 4.1V

        WriteReg(0x61, 0x02); // set Main battery precharge current to 50mA
        WriteReg(0x62, 0x08); // set Main battery charger current to 400mA ( 0x08-200mA, 0x09-300mA, 0x0A-400mA )
        WriteReg(0x63, 0x01); // set Main battery term charge current to 25mA
    }
};

#define LCD_OPCODE_WRITE_CMD (0x02ULL)
#define LCD_OPCODE_READ_CMD (0x03ULL)
#define LCD_OPCODE_WRITE_COLOR (0x32ULL)

// The Mini's screen: the stock screen with the taco in place of the emoji, and everything that covers him.
// Mini Taco: sounds stored in the program that the stock list of sounds does not name (sounds/hmm_1.ogg and
// hmm_2.ogg, made by firmware/tools/gen_mini_sounds.py in the minitaco repo). main/CMakeLists.txt
// embeds every .ogg in that folder, and these are the names the linker gives them.
extern const char mini_ogg_hmm_1_start[] asm("_binary_hmm_1_ogg_start");
extern const char mini_ogg_hmm_1_end[] asm("_binary_hmm_1_ogg_end");
extern const char mini_ogg_hmm_2_start[] asm("_binary_hmm_2_ogg_start");
extern const char mini_ogg_hmm_2_end[] asm("_binary_hmm_2_ogg_end");

class MiniDisplay : public SpiLcdDisplay {
public:
    static void rounder_event_cb(lv_event_t* e) {
        lv_area_t* area = (lv_area_t* )lv_event_get_param(e);
        uint16_t x1 = area->x1;
        uint16_t x2 = area->x2;

        uint16_t y1 = area->y1;
        uint16_t y2 = area->y2;

        // round the start of coordinate down to the nearest 2M number
        area->x1 = (x1 >> 1) << 1;
        area->y1 = (y1 >> 1) << 1;
        // round the end of coordinate up to the nearest 2N+1 number
        area->x2 = ((x2 >> 1) << 1) + 1;
        area->y2 = ((y2 >> 1) << 1) + 1;
    }

    MiniDisplay(esp_lcd_panel_io_handle_t io_handle,
                     esp_lcd_panel_handle_t panel_handle,
                     int width,
                     int height,
                     int offset_x,
                     int offset_y,
                     bool mirror_x,
                     bool mirror_y,
                     bool swap_xy)
        : SpiLcdDisplay(io_handle, panel_handle,
                        width, height, offset_x, offset_y, mirror_x, mirror_y, swap_xy) {
        // Note: UI customization should be done in SetupUI(), not in constructor
        // to ensure lvgl objects are created before accessing them

        // Mini Taco: the screen is always black with white text, so the taco's
        // own black background runs edge to edge. Whatever theme was stored is ignored.
        auto dark = LvglThemeManager::GetInstance().GetTheme("dark");
        if (dark != nullptr) {
            current_theme_ = dark;
        }
    }

    virtual void SetupUI() override {
        // Call parent SetupUI() first to create all lvgl objects
        SpiLcdDisplay::SetupUI();

        DisplayLockGuard lock(this);
        if (top_bar_ != nullptr) {
            lv_obj_set_style_pad_left(top_bar_, DISPLAY_CORNER_INSET, 0);
            lv_obj_set_style_pad_right(top_bar_, DISPLAY_CORNER_INSET, 0);
        }
        lv_obj_set_style_pad_left(status_bar_, DISPLAY_CORNER_INSET, 0);
        lv_obj_set_style_pad_right(status_bar_, DISPLAY_CORNER_INSET, 0);

        // Keep the centered labels clear of the side icons inside the inset:
        // the left slot fits the network icon (30 px + gap), the right slot
        // also fits the mute icon next to the battery icon.
        constexpr int kIconSlot = DISPLAY_CORNER_INSET + 38;
        constexpr int kRightSlot = DISPLAY_CORNER_INSET + 72;
        constexpr int kLabelWidth = DISPLAY_WIDTH - kIconSlot - kRightSlot;
        constexpr int kLabelOffset = (kIconSlot - kRightSlot) / 2;
        lv_obj_set_width(status_label_, kLabelWidth);
        lv_obj_set_width(notification_label_, kLabelWidth);
        lv_obj_align(status_label_, LV_ALIGN_CENTER, kLabelOffset, 0);
        lv_obj_align(notification_label_, LV_ALIGN_CENTER, kLabelOffset, 0);
        lv_display_add_event_cb(display_, rounder_event_cb, LV_EVENT_INVALIDATE_AREA, NULL);

        // Claude Charm: the taco takes the place of the stock emoji, in the same box.
        if (emoji_box_ != nullptr) {
            taco_.Begin(emoji_box_, emoji_label_, emoji_image_);
        }
        // Mini Taco: the visual timer's ring goes round the taco, and the "ears off" switch sits in the corner
        // beside him. Both are made here, before the story, the cards, the Wi-Fi screen, and the games, so each
        // of those covers them and a finger on one of those can never reach the switch.
        {
            MiniTimer::Hooks hooks = timer_hooks_;
            hooks.taco_scale = [this](int scale) {
                timer_scale_ = scale;
                ApplyTacoScale();
            };
            hooks.happy = [this](bool on) { taco_.Flash("happy", on ? static_cast<uint32_t>(mini::kTimerChimeMs) : 0); };
            timer_.Begin(this, hooks);
        }
        mute_.Begin(this, mute_hooks_);
        // Mini Taco: the follow-up window's listening mark, a soft ring round that ear.
        follow_mark_.Begin(this);
        // Mini Taco: a tap on the Wi-Fi icon opens the Wi-Fi screen. The icon is small, so the whole corner counts.
        lv_obj_t* corner = lv_obj_create(lv_screen_active());
        lv_obj_remove_style_all(corner);
        lv_obj_set_size(corner, 136, 84);
        lv_obj_align(corner, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_add_flag(corner, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(corner, [](lv_event_t* e) { static_cast<MiniDisplay*>(lv_event_get_user_data(e))->wifi_.Open(); },
                            LV_EVENT_CLICKED, this);
        // Mini Taco: the offline mark, in that corner. It takes no touches, so the corner still opens the Wi-Fi screen.
        offline_.BeginMark(this);
        // Mini Taco: a story picture covers the taco while a story is told. Made before the cards, so a card covers it.
        story_.Begin(this, on_story_choice_, on_story_tap_);
        // The timer's small ring shows over a story picture, and under a card.
        timer_.BuildSmall();
        // Mini Taco: approval cards and reminder cards cover the taco until they are answered.
        cards_.Begin(this, on_card_answer_);
        wifi_.Begin(this, wifi_hooks_);
        // Mini Taco: the offline menu. A game it starts is made after it, so the game covers it.
        offline_.Begin(this, offline_hooks_);
        // Mini Taco: a tilt game covers the taco, and he is not drawn while it does.
        {
            auto board_showing = game_hooks_.showing;
            game_hooks_.showing = [this, board_showing](bool on) {
                game_showing_ = on;
                UpdatePaused();
                if (board_showing) board_showing(on);
            };
            game_.Begin(this, game_hooks_);
        }
        // Mini Taco: the hop counter covers the taco too, and he is not drawn under it.
        {
            hop_hooks_.showing = [this](bool on) {
                hop_showing_ = on;
                UpdatePaused();
            };
            hop_.Begin(this, hop_hooks_);
        }
        // Mini Taco: the walkie-talkie. Made last on this screen, so a call covers the taco, a story, a card, and
        // the "ears off" switch, and a finger on a call can reach none of them.
        {
            MiniWalkie::Hooks hooks = walkie_hooks_;
            // While a call shows the taco between its bands, the call says how big he is, not the timer.
            hooks.taco_scale = [this](int scale) {
                walkie_scale_ = scale;
                ApplyTacoScale();
            };
            hooks.happy = [this](bool on) {
                taco_.Flash("happy", on ? static_cast<uint32_t>(mini::kWalkieRingMs + mini::kWalkieRingGraceMs) : 0);
            };
            hooks.covered = [this](bool on) {
                walkie_covers_ = on;
                UpdatePaused();
            };
            hooks.window_ok = [this]() { return !story_.Showing() && !cards_.Showing() && !wifi_.IsOpen() && !game_showing_; };
            walkie_.Begin(this, hooks);
        }
        BuildPowerMark();
        // Mini Taco: Find my Taco. A clear cover takes the touch that stops the chime, so it does nothing else.
        chirp_cover_ = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(chirp_cover_);
        lv_obj_set_size(chirp_cover_, LV_PCT(100), LV_PCT(100));
        lv_obj_add_flag(chirp_cover_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(chirp_cover_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_event_cb(chirp_cover_, [](lv_event_t* e) {
            auto self = static_cast<MiniDisplay*>(lv_event_get_user_data(e));
            if (self->on_chirp_touch_) self->on_chirp_touch_();
        }, LV_EVENT_PRESSED, this);
        // Mini Taco: bedtime. A faint amber wash over everything, like a night light. Touches pass through it.
        warm_ = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(warm_);
        lv_obj_set_size(warm_, LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_bg_color(warm_, lv_color_hex(0xFF6A00), 0);
        lv_obj_set_style_bg_opa(warm_, LV_OPA_20, 0);
        lv_obj_remove_flag(warm_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(warm_, LV_OBJ_FLAG_HIDDEN);
        BuildVolume();
    }

    // Any thread. The volume as a picture: a speaker, and `count` bars with `level` of them lit, for `ms`.
    // No words and no numbers, so a child who cannot read yet can use it. Nothing shows while the screen is dark.
    void ShowVolume(int level, int count, uint32_t ms) {
        DisplayLockGuard lock(this);
        if (volume_box_ == nullptr || dark_) {
            return;
        }
        count = mini::ClampBarCount(count);
        level = mini::ClampBarLevel(level, count);
        for (int i = 0; i < mini::kVolumeBars; i++) {
            if (i < count) {
                lv_obj_remove_flag(volume_bar_[i], LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(volume_bar_[i], LV_OBJ_FLAG_HIDDEN);
            }
            lv_obj_set_style_bg_color(volume_bar_[i], i < level ? lv_color_white() : lv_color_hex(kBarUnlit), 0);
        }
        lv_obj_remove_flag(volume_box_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(volume_box_);
        lv_timer_set_period(volume_timer_, ms);
        lv_timer_reset(volume_timer_);
        lv_timer_resume(volume_timer_);
    }

    // Any thread. Bedtime: the amber wash, and a sleepy resting face.
    void SetBedtime(bool on) {
        bedtime_ = on;
        UpdateSleepy();
        DisplayLockGuard lock(this);
        if (warm_ == nullptr) {
            return;
        }
        if (on) {
            lv_obj_remove_flag(warm_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(warm_, LV_OBJ_FLAG_HIDDEN);
        }
    }
    bool bedtime() const { return bedtime_; }
    // Display lock held. The follow-up window's listening mark.
    void SetFollowMark(bool on) { follow_mark_.Show(on); }
    // Display lock held. A dark screen: a black cover over everything that also swallows every touch, the panel
    // switched off, and the taco not drawn. "Off" on the charger and the screen going dark both use it. The board
    // decides when, and sets the brightness.
    void SetDark(bool dark) {
        if (cover_ == nullptr) {
            if (!dark) {
                return;
            }
            cover_ = lv_obj_create(lv_layer_sys());
            lv_obj_remove_style_all(cover_);
            lv_obj_set_size(cover_, LV_PCT(100), LV_PCT(100));
            lv_obj_set_style_bg_color(cover_, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(cover_, LV_OPA_COVER, 0);
            lv_obj_add_flag(cover_, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_flag(cover_, LV_OBJ_FLAG_HIDDEN);
        }
        if (dark == dark_) {
            return;
        }
        dark_ = dark;
        UpdatePaused();
        if (dark) {
            HideVolume();
            lv_obj_remove_flag(cover_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(cover_, LV_OBJ_FLAG_HIDDEN);
            // A finger already on the glass when the screen lights must not land on whatever is under it.
            for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
                lv_indev_wait_release(indev);
            }
        }
        if (kPanelOffWhenDark) {
            esp_lcd_panel_disp_on_off(panel_, !dark);
        }
    }
    // Display lock held.
    bool dark() const { return dark_; }
    // Display lock held. A dim screen: everything still shows, under a clear cover that takes the first touch. That
    // touch brightens the screen and does nothing else. The board sets the brightness.
    void SetDim(bool dim) {
        if (dim_cover_ == nullptr) {
            if (!dim) {
                return;
            }
            dim_cover_ = lv_obj_create(lv_layer_sys());
            lv_obj_remove_style_all(dim_cover_);
            lv_obj_set_size(dim_cover_, LV_PCT(100), LV_PCT(100));
            lv_obj_set_style_bg_opa(dim_cover_, LV_OPA_TRANSP, 0);
            lv_obj_add_flag(dim_cover_, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_flag(dim_cover_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_event_cb(dim_cover_, [](lv_event_t* e) {
                auto self = static_cast<MiniDisplay*>(lv_event_get_user_data(e));
                if (self->on_dim_touch_) {
                    self->on_dim_touch_();
                }
            }, LV_EVENT_PRESSED, this);
        }
        if (dim == dim_) {
            return;
        }
        dim_ = dim;
        if (dim) {
            lv_obj_remove_flag(dim_cover_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(dim_cover_, LV_OBJ_FLAG_HIDDEN);
            // The finger that brightened the screen must not land on whatever is under it.
            for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
                lv_indev_wait_release(indev);
            }
        }
    }
    // Display lock held.
    bool dim() const { return dim_; }
    // Set before the screen first dims. Called on the LVGL task when a finger lands on the dim screen.
    void OnDimTouch(std::function<void()> fn) { on_dim_touch_ = std::move(fn); }
#if MINI_TOUCH_DOT
    // A bring-up aid, switched on in the board's mini_layout.h. A small bright dot shows where LVGL placed each
    // touch, for about 400 ms after the finger lands and again after it lifts, over every screen. The log says
    // what the touch chip reported, where LVGL put it, and what it landed on. The dot takes no touches, counts as
    // no activity, and is not drawn on a dark screen. Only the touch is watched: nothing about it is changed.
    void WatchTouch(lv_indev_t* indev) {
        if (indev == nullptr || touch_dot_ != nullptr) {
            return;
        }
        DisplayLockGuard lock(this);
        // Made before the dark and dim covers, which are made when first needed, so it sits under both.
        touch_dot_ = lv_obj_create(lv_layer_sys());
        lv_obj_remove_style_all(touch_dot_);
        lv_obj_set_size(touch_dot_, kTouchDotSize, kTouchDotSize);
        lv_obj_set_style_radius(touch_dot_, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(touch_dot_, lv_color_hex(0x00FFFF), 0);
        lv_obj_set_style_bg_opa(touch_dot_, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(touch_dot_, lv_color_hex(0xFF00FF), 0);
        lv_obj_set_style_border_width(touch_dot_, 2, 0);
        lv_obj_set_style_border_opa(touch_dot_, LV_OPA_COVER, 0);
        lv_obj_remove_flag(touch_dot_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(touch_dot_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(touch_dot_, LV_OBJ_FLAG_HIDDEN);
        touch_dot_timer_ = lv_timer_create([](lv_timer_t* t) {
            auto self = static_cast<MiniDisplay*>(lv_timer_get_user_data(t));
            lv_obj_add_flag(self->touch_dot_, LV_OBJ_FLAG_HIDDEN);
            lv_timer_pause(t);
        }, kTouchDotMs, this);
        lv_timer_pause(touch_dot_timer_);
        // The driver's own reader still does the reading. This only notes what it reported.
        touch_read_ = lv_indev_get_read_cb(indev);
        lv_indev_set_user_data(indev, this);
        lv_indev_set_read_cb(indev, [](lv_indev_t* in, lv_indev_data_t* data) {
            auto self = static_cast<MiniDisplay*>(lv_indev_get_user_data(in));
            self->touch_read_(in, data);
            if (data->state == LV_INDEV_STATE_PRESSED) {
                self->touch_chip_ = data->point;
            }
        });
        lv_indev_add_event_cb(indev, [](lv_event_t* e) {
            static_cast<MiniDisplay*>(lv_event_get_user_data(e))->OnTouchSeen(e, true);
        }, LV_EVENT_PRESSED, this);
        lv_indev_add_event_cb(indev, [](lv_event_t* e) {
            static_cast<MiniDisplay*>(lv_event_get_user_data(e))->OnTouchSeen(e, false);
        }, LV_EVENT_RELEASED, this);
        ESP_LOGI(MINI_BOARD_TAG, "touch dot on (MINI_TOUCH_DOT): a dot shows where each touch lands");
    }
#endif
    // LVGL task. Lying on its screen: a sleepy resting face.
    void SetFaceDown(bool down) {
        face_down_ = down;
        UpdateSleepy();
    }
    // Any thread. The battery: under 15 percent and not charging, the resting face is the sleepy one and a small
    // red battery shows under the status bar. While charging, a small green battery with a bolt shows there.
    void SetPower(bool low, bool charging) {
        low_battery_ = low;
        UpdateSleepy();
        const int mark = low ? 1 : charging ? 2 : 0;
        if (mark == power_mark_state_) {
            return;
        }
        DisplayLockGuard lock(this);
        power_mark_state_ = mark;
        if (power_mark_ == nullptr) {
            return;
        }
        if (mark == 0) {
            lv_obj_add_flag(power_mark_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(power_mark_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_invalidate(power_mark_);
        }
    }
    // Any thread. Find my Taco: while on, a touch anywhere only stops the chime.
    void SetChirp(bool on) {
        DisplayLockGuard lock(this);
        if (chirp_cover_ == nullptr) {
            return;
        }
        if (on) {
            lv_obj_remove_flag(chirp_cover_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(chirp_cover_);
        } else if (!lv_obj_has_flag(chirp_cover_, LV_OBJ_FLAG_HIDDEN)) {
            lv_obj_add_flag(chirp_cover_, LV_OBJ_FLAG_HIDDEN);
            for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
                lv_indev_wait_release(indev);
            }
        }
    }
    // Set before SetupUI runs. Called on the LVGL task when a finger lands during Find my Taco.
    void OnChirpTouch(std::function<void()> fn) { on_chirp_touch_ = std::move(fn); }
    MiniGame& game() { return game_; }
    // Set before SetupUI runs.
    void SetGameHooks(MiniGame::Hooks hooks) { game_hooks_ = std::move(hooks); }
    MiniHop& hop() { return hop_; }
    // Set before SetupUI runs. The display fills in the hook that hides the taco.
    void SetHopHooks(MiniHop::Hooks hooks) { hop_hooks_ = std::move(hooks); }
    MiniOffline& offline() { return offline_; }
    // Set before SetupUI runs.
    void SetOfflineHooks(MiniOffline::Hooks hooks) { offline_hooks_ = std::move(hooks); }
    MiniStory& story() { return story_; }
    MiniTimer& timer() { return timer_; }
    MiniMute& mute() { return mute_; }
    MiniWalkie& walkie() { return walkie_; }
    // Set before SetupUI runs. The display fills in the hooks that change the taco.
    void SetWalkieHooks(MiniWalkie::Hooks hooks) { walkie_hooks_ = std::move(hooks); }
    // Set before SetupUI runs. The display fills in the two hooks that change the taco.
    void SetTimerHooks(MiniTimer::Hooks hooks) { timer_hooks_ = std::move(hooks); }
    void SetMuteHooks(MiniMute::Hooks hooks) { mute_hooks_ = std::move(hooks); }
    // Set before SetupUI runs.
    void SetStoryHooks(MiniStory::ChoiceFn on_choice, std::function<void()> on_tap) {
        on_story_choice_ = std::move(on_choice);
        on_story_tap_ = std::move(on_tap);
    }

    TacoCharacter& taco() { return taco_; }
    CharmCards& cards() { return cards_; }
    MiniWifi& wifi() { return wifi_; }
    // Set before SetupUI runs.
    void SetWifiHooks(MiniWifi::Hooks hooks) { wifi_hooks_ = std::move(hooks); }
    // Set before SetupUI runs.
    void OnCardAnswer(CharmCards::AnswerFn fn) { on_card_answer_ = std::move(fn); }


    // Mini Taco: what the child said and what the taco says are heard, not shown. Notices from the device itself,
    // such as the pairing code, Wi-Fi setup, and an update, still show.
    virtual void SetChatMessage(const char* role, const char* content) override {
        if (role != nullptr && (strcmp(role, "user") == 0 || strcmp(role, "assistant") == 0)) {
            SpiLcdDisplay::SetChatMessage(role, "");
            return;
        }
        SpiLcdDisplay::SetChatMessage(role, content);
    }

    virtual bool SetEmotion(const char* emotion) override {
        if (taco_.SetEmotion(emotion)) {
            return true;
        }
        return SpiLcdDisplay::SetEmotion(emotion);
    }

private:
    // The panel's own display-off command while the screen is dark. Never tried on the board: if the screen does not
    // come back after a sleep, set this to false. The black cover and brightness 0 still make it dark.
    static constexpr bool kPanelOffWhenDark = true;
    static constexpr uint32_t kBarUnlit = 0x3A3A3A;

    // The volume picture, on the top layer so it shows over a card or a story picture. Drawn from plain shapes,
    // so it needs no font.
    void BuildVolume() {
        constexpr int kBarW = 30, kBarGap = 12, kBarMin = 28, kBarStep = 16;
        constexpr int kBarMax = kBarMin + kBarStep * (mini::kVolumeBars - 1);
        constexpr int kSpeakerW = 58, kSpeakerH = 76, kSpeakerGap = 26, kPad = 26, kBorder = 3;
        constexpr int kBarsW = mini::kVolumeBars * kBarW + (mini::kVolumeBars - 1) * kBarGap;
        volume_box_ = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(volume_box_);
        lv_obj_set_size(volume_box_, kPad * 2 + kSpeakerW + kSpeakerGap + kBarsW, kPad * 2 + kBarMax);
        lv_obj_align(volume_box_, LV_ALIGN_BOTTOM_MID, 0, -44);
        lv_obj_set_style_bg_color(volume_box_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(volume_box_, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(volume_box_, 32, 0);
        lv_obj_set_style_border_color(volume_box_, lv_color_white(), 0);
        lv_obj_set_style_border_width(volume_box_, kBorder, 0);
        lv_obj_set_style_border_opa(volume_box_, LV_OPA_COVER, 0);
        lv_obj_remove_flag(volume_box_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(volume_box_, LV_OBJ_FLAG_SCROLLABLE);
        // Children are placed from the inside of the border.
        const int left = kPad - kBorder, top = kPad - kBorder;
        lv_obj_t* speaker = lv_obj_create(volume_box_);
        lv_obj_remove_style_all(speaker);
        lv_obj_set_size(speaker, kSpeakerW, kSpeakerH);
        lv_obj_set_pos(speaker, left, top + (kBarMax - kSpeakerH) / 2);
        lv_obj_remove_flag(speaker, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(speaker, DrawSpeaker, LV_EVENT_DRAW_MAIN, nullptr);
        for (int i = 0; i < mini::kVolumeBars; i++) {
            int height = kBarMin + kBarStep * i;
            lv_obj_t* bar = lv_obj_create(volume_box_);
            lv_obj_remove_style_all(bar);
            lv_obj_set_size(bar, kBarW, height);
            lv_obj_set_pos(bar, left + kSpeakerW + kSpeakerGap + i * (kBarW + kBarGap), top + kBarMax - height);
            lv_obj_set_style_bg_color(bar, lv_color_hex(kBarUnlit), 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(bar, 6, 0);
            lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
            volume_bar_[i] = bar;
        }
        lv_obj_add_flag(volume_box_, LV_OBJ_FLAG_HIDDEN);
        volume_timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<MiniDisplay*>(lv_timer_get_user_data(t))->HideVolume(); },
                                        2000, this);
        lv_timer_pause(volume_timer_);
    }
    void UpdateSleepy() { taco_.SetSleepy(bedtime_ || face_down_ || low_battery_); }
    // Display lock held. He is not drawn while the screen is dark, a game has it, or a call covers him.
    void UpdatePaused() { taco_.SetPaused(dark_ || game_showing_ || hop_showing_ || walkie_covers_); }
    // Display lock held. His size: a call that shows him decides, and otherwise the timer does.
    void ApplyTacoScale() { taco_.SetScale(walkie_scale_ > 0 ? walkie_scale_ : timer_scale_); }

    // The battery mark, drawn from shapes: an outline with a nub, a red sliver when low, and green with a white
    // bolt when charging. It sits under the right end of the status bar.
    void BuildPowerMark() {
        power_mark_ = lv_obj_create(lv_screen_active());
        lv_obj_remove_style_all(power_mark_);
        lv_obj_set_size(power_mark_, 44, 22);
        lv_obj_update_layout(status_bar_);
        lv_obj_align(power_mark_, LV_ALIGN_TOP_RIGHT, -DISPLAY_CORNER_INSET, lv_obj_get_height(status_bar_) + 6);
        lv_obj_remove_flag(power_mark_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(power_mark_, [](lv_event_t* e) {
            static_cast<MiniDisplay*>(lv_event_get_user_data(e))->DrawPowerMark(e);
        }, LV_EVENT_DRAW_MAIN, this);
        if (power_mark_state_ == 0) {
            lv_obj_add_flag(power_mark_, LV_OBJ_FLAG_HIDDEN);
        }
    }
    void DrawPowerMark(lv_event_t* e) {
        lv_layer_t* layer = lv_event_get_layer(e);
        lv_area_t a;
        lv_obj_get_coords(lv_event_get_target_obj(e), &a);
        const bool low = power_mark_state_ == 1;
        const lv_color_t color = low ? lv_color_hex(0xFF4030) : lv_color_hex(0x58D068);
        lv_draw_rect_dsc_t dsc;
        lv_draw_rect_dsc_init(&dsc);
        dsc.radius = 5;
        dsc.bg_opa = LV_OPA_TRANSP;
        dsc.border_color = lv_color_white();
        dsc.border_width = 2;
        dsc.border_opa = LV_OPA_COVER;
        lv_area_t body = {a.x1, a.y1, a.x2 - 5, a.y2};
        lv_draw_rect(layer, &dsc, &body);
        lv_draw_rect_dsc_init(&dsc);
        dsc.bg_color = lv_color_white();
        dsc.bg_opa = LV_OPA_COVER;
        dsc.radius = 2;
        lv_area_t nub = {a.x2 - 4, a.y1 + 6, a.x2, a.y2 - 6};
        lv_draw_rect(layer, &dsc, &nub);
        dsc.bg_color = color;
        lv_area_t fill = {a.x1 + 4, a.y1 + 4, low ? a.x1 + 10 : a.x2 - 9, a.y2 - 4};
        lv_draw_rect(layer, &dsc, &fill);
        if (!low) {
            // The bolt: two small triangles that meet in the middle.
            const int32_t mx = (a.x1 + a.x2 - 5) / 2, my = (a.y1 + a.y2) / 2;
            lv_draw_triangle_dsc_t bolt;
            lv_draw_triangle_dsc_init(&bolt);
            bolt.color = lv_color_white();
            bolt.opa = LV_OPA_COVER;
            bolt.p[0].x = mx + 3; bolt.p[0].y = a.y1 + 3;
            bolt.p[1].x = mx - 6; bolt.p[1].y = my + 1;
            bolt.p[2].x = mx + 1; bolt.p[2].y = my + 1;
            lv_draw_triangle(layer, &bolt);
            bolt.p[0].x = mx - 3; bolt.p[0].y = a.y2 - 3;
            bolt.p[1].x = mx + 6; bolt.p[1].y = my - 1;
            bolt.p[2].x = mx - 1; bolt.p[2].y = my - 1;
            lv_draw_triangle(layer, &bolt);
        }
    }

    // Display lock held.
    void HideVolume() {
        if (volume_box_ != nullptr) {
            lv_obj_add_flag(volume_box_, LV_OBJ_FLAG_HIDDEN);
            lv_timer_pause(volume_timer_);
        }
    }
    // A loudspeaker seen from the side: a small box with a cone opening to the right.
    static void DrawSpeaker(lv_event_t* e) {
        lv_obj_t* obj = lv_event_get_target_obj(e);
        lv_layer_t* layer = lv_event_get_layer(e);
        lv_area_t a;
        lv_obj_get_coords(obj, &a);
        const int32_t width = lv_area_get_width(&a), height = lv_area_get_height(&a);
        const int32_t mid = a.y1 + height / 2, box_w = width * 2 / 5, box_half = height / 5;
        lv_draw_rect_dsc_t box;
        lv_draw_rect_dsc_init(&box);
        box.bg_color = lv_color_white();
        box.bg_opa = LV_OPA_COVER;
        box.radius = 4;
        lv_area_t box_area = {a.x1, mid - box_half, a.x1 + box_w, mid + box_half};
        lv_draw_rect(layer, &box, &box_area);
        lv_draw_triangle_dsc_t cone;
        lv_draw_triangle_dsc_init(&cone);
        cone.color = lv_color_white();
        cone.opa = LV_OPA_COVER;
        const int32_t x0 = a.x1 + box_w - 4, x1 = a.x2;
        cone.p[0].x = x0; cone.p[0].y = mid - box_half;
        cone.p[1].x = x1; cone.p[1].y = a.y1;
        cone.p[2].x = x1; cone.p[2].y = a.y2;
        lv_draw_triangle(layer, &cone);
        cone.p[1].x = x0; cone.p[1].y = mid + box_half;
        lv_draw_triangle(layer, &cone);
    }

    TacoCharacter taco_;
    CharmCards cards_;
    CharmCards::AnswerFn on_card_answer_;
    MiniWifi wifi_;
    MiniWifi::Hooks wifi_hooks_;
    MiniStory story_;
    MiniTimer timer_;
    MiniTimer::Hooks timer_hooks_;
    MiniMute mute_;
    MiniMute::Hooks mute_hooks_;
    MiniFollow follow_mark_;
    MiniWalkie walkie_;
    MiniWalkie::Hooks walkie_hooks_;
    bool walkie_covers_ = false;  // display lock
    int timer_scale_ = 256;       // display lock: the taco's size as the timer wants it
    int walkie_scale_ = 0;        // display lock: as a call wants it, or 0
    MiniStory::ChoiceFn on_story_choice_;
    std::function<void()> on_story_tap_;
    lv_obj_t* warm_ = nullptr;
    std::atomic<bool> bedtime_{false};
    std::atomic<bool> face_down_{false};
    std::atomic<bool> low_battery_{false};
    std::atomic<int> power_mark_state_{0};  // 0 none, 1 low, 2 charging
    lv_obj_t* power_mark_ = nullptr;
    lv_obj_t* chirp_cover_ = nullptr;
    std::function<void()> on_chirp_touch_;
    MiniGame game_;
    MiniGame::Hooks game_hooks_;
    bool game_showing_ = false;  // display lock
    MiniHop hop_;
    MiniHop::Hooks hop_hooks_;
    bool hop_showing_ = false;   // display lock
    MiniOffline offline_;
    MiniOffline::Hooks offline_hooks_;
    lv_obj_t* cover_ = nullptr;
    bool dark_ = false;  // display lock
    lv_obj_t* dim_cover_ = nullptr;
    bool dim_ = false;   // display lock
    std::function<void()> on_dim_touch_;
    lv_obj_t* volume_box_ = nullptr;
    lv_obj_t* volume_bar_[mini::kVolumeBars] = {};
    lv_timer_t* volume_timer_ = nullptr;
#if MINI_TOUCH_DOT
    static constexpr int kTouchDotSize = 14;
    static constexpr uint32_t kTouchDotMs = 400, kTouchLogEveryMs = 250;
    lv_obj_t* touch_dot_ = nullptr;
    lv_timer_t* touch_dot_timer_ = nullptr;
    lv_indev_read_cb_t touch_read_ = nullptr;
    lv_point_t touch_chip_ = {0, 0};   // what the touch chip's driver last reported
    lv_point_t touch_down_ = {0, 0};   // where LVGL put the finger when it landed
    uint32_t touch_logged_ms_ = 0;

    // LVGL task. A finger landed (down) or lifted. The dot goes where it landed, both times.
    void OnTouchSeen(lv_event_t* e, bool down) {
        if (dark_) {
            return;  // a dark screen stays dark
        }
        if (down) {
            lv_indev_get_point(lv_indev_active(), &touch_down_);
            const uint32_t now = lv_tick_get();
            if (now - touch_logged_ms_ >= kTouchLogEveryMs) {
                touch_logged_ms_ = now;
                auto on = static_cast<lv_obj_t*>(lv_event_get_param(e));
                if (on != nullptr) {
                    lv_area_t a;
                    lv_obj_get_coords(on, &a);
                    // "from its middle": right and down are positive.
                    ESP_LOGI(MINI_BOARD_TAG, "touch: chip %d,%d  screen %d,%d  on a %dx%d thing at %d,%d (%+d,%+d from its middle)",
                             (int)touch_chip_.x, (int)touch_chip_.y, (int)touch_down_.x, (int)touch_down_.y,
                             (int)lv_area_get_width(&a), (int)lv_area_get_height(&a), (int)a.x1, (int)a.y1,
                             (int)(touch_down_.x - (a.x1 + a.x2) / 2), (int)(touch_down_.y - (a.y1 + a.y2) / 2));
                } else {
                    ESP_LOGI(MINI_BOARD_TAG, "touch: chip %d,%d  screen %d,%d  on nothing", (int)touch_chip_.x,
                             (int)touch_chip_.y, (int)touch_down_.x, (int)touch_down_.y);
                }
            }
        }
        lv_obj_set_pos(touch_dot_, touch_down_.x - kTouchDotSize / 2, touch_down_.y - kTouchDotSize / 2);
        lv_obj_remove_flag(touch_dot_, LV_OBJ_FLAG_HIDDEN);
        lv_timer_reset(touch_dot_timer_);
        lv_timer_resume(touch_dot_timer_);
    }
#endif
};

class MiniBacklight : public Backlight {
public:
    MiniBacklight(esp_lcd_panel_io_handle_t panel_io) : Backlight(), panel_io_(panel_io) {}

protected:
    esp_lcd_panel_io_handle_t panel_io_;

    virtual void SetBrightnessImpl(uint8_t brightness) override {
        auto display = Board::GetInstance().GetDisplay();
        DisplayLockGuard lock(display);
        uint8_t data[1] = {((uint8_t)((255*  brightness) / 100))};
        int lcd_cmd = 0x51;
        lcd_cmd &= 0xff;
        lcd_cmd <<= 8;
        lcd_cmd |= LCD_OPCODE_WRITE_CMD << 24;
        esp_lcd_panel_io_tx_param(panel_io_, lcd_cmd, &data, sizeof(data));
    }
};

// mini::ResetReasonName works from numbers so a computer can test it. These are the numbers it assumes.
static_assert(ESP_RST_POWERON == 1 && ESP_RST_SW == 3 && ESP_RST_PANIC == 4 && ESP_RST_INT_WDT == 5 &&
              ESP_RST_TASK_WDT == 6 && ESP_RST_WDT == 7 && ESP_RST_DEEPSLEEP == 8 && ESP_RST_BROWNOUT == 9,
              "esp_reset_reason_t changed: update mini::ResetReasonName");

// Mini Taco: how loud the speaker is being driven right now, for the voice interrupt (mini_barge_logic.h). The
// board's codec class gives it the sound on its way out, and the audio task asks.
class MiniPlayLevel {
public:
    // The codec's output task.
    static void Hear(const int16_t* pcm, size_t samples) {
        const float db = mini::LevelDb(pcm, samples, 4);  // every fourth sample is plenty for a level
        const int64_t now = esp_timer_get_time() / 1000;
        std::lock_guard<std::mutex> lock(Mutex());
        Hold().Feed(db, now);
    }
    // Any task.
    static float Now(int64_t now_ms) {
        std::lock_guard<std::mutex> lock(Mutex());
        return Hold().Now(now_ms);
    }

private:
    static std::mutex& Mutex() { static std::mutex m; return m; }
    static mini::LevelHold& Hold() { static mini::LevelHold h; return h; }
};

class MiniTacoBoard : public WifiBoard {
protected:
    i2c_master_bus_handle_t i2c_bus_;
    Pmic* pmic_ = nullptr;
    Button boot_button_;
    MiniDisplay* display_;
    MiniBacklight* backlight_;
    PowerSaveTimer* power_save_timer_;

    // Mini Taco: the line to the server.
    // While the Mini is on its charger the line stays open, so a reminder is spoken when it is due and a change on
    // the admin page arrives at once. On battery the line stays open for kLingerSeconds after the last use, then
    // closes, and the stock timer switches the Mini off. These are starting values: the battery cost of an open
    // line has not been measured.
    static constexpr int64_t kLingerSeconds = 180;
    static constexpr uint32_t kLineTickMs = 5000;
    static constexpr uint32_t kScreenTickMs = 250;
    // The volume bars stay this long after a press, and this long after the new volume arrives.
    static constexpr uint32_t kVolumePressMs = 1500;
    static constexpr uint32_t kVolumeShownMs = 2000;
    static constexpr uint64_t kHoldNoteUs = 500 * 1000;
    esp_timer_handle_t hold_timer_ = nullptr;
    esp_timer_handle_t volume_beep_timer_ = nullptr;
    bool no_internet_shown_ = false;
    static constexpr const char* kDictateStartNote = "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/wifi_dictate\",\"params\":{\"start\":true}}";
    static constexpr const char* kDictateNote = "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/wifi_dictate\",\"params\":{}}";
    // Mini Taco: two kinds of dark, and one dim. They are separate states, and only the dark screen itself is shared.
    //
    // "Off" (off_): PWR was held while on the charger. The power chip will not cut the power with USB in, so the
    // Mini goes dark and deaf and closes its line until a side button is pressed. The wake-up alarm still rings.
    //
    // The screen's own states (sleep_): lit, dim after mini::kScreenDimMs with nothing happening, and dark after
    // mini::kScreenSleepMs without use. The Mini stays on its line through both, and a new card, the alarm, or Taco
    // speaking lights the screen again.
    //   Dim: the taco still shows, at mini::DimBrightness. A touch or a side button brings full brightness back.
    //   The touch does nothing else. A button does its usual job as well.
    //   Dark: a touch does nothing, because the Mini may be in a pocket. A side button lights it, and that press
    //   does nothing else.
    // mini_logic.h decides when to dim, darken, and wake, and ScreenTick carries it out.
    //
    // On battery the stock power timer still switches the Mini off about five minutes after its line closes, which
    // is long before the thirty minutes. So on battery the screen dims and then the Mini switches off, as it did
    // before. The dark screen is reached on the charger.
    std::atomic<bool> off_{false};
    std::mutex sleep_mutex_;
    mini::ScreenSleep sleep_;   // guarded by sleep_mutex_
    mini::SeenIds seen_cards_;  // guarded by sleep_mutex_
    std::atomic<bool> boot_swallowed_{false};
    // A board with no volume button: BOOT is both. A short click is the volume, and a hold is talking.
    std::mutex boot_key_mutex_;
    mini::BootKey boot_key_;  // guarded by boot_key_mutex_
    esp_timer_handle_t boot_hold_timer_ = nullptr;
    // The volume bars as the server last gave them. Until it has, they are worked out from the volume number.
    std::atomic<int> volume_level_{0};
    std::atomic<int> volume_count_{mini::kVolumeBars};
    std::atomic<bool> server_bars_{false};
    // The PWR key as the power chip itself reports it, read over I2C. This does not depend on any pin.
    MiniI2c key_i2c_;
    bool key_ok_ = false;
    int64_t pwr_click_ms_ = 0;
    int64_t pwr_hold_ms_ = 0;
    // Mini Taco: shake and tilt play, and the wake-up alarm with the clock chip.
    MiniMotion motion_;
    MiniAlarm alarm_;
    std::atomic<bool> face_down_{false};
    static constexpr uint8_t kFaceDownBrightness = 1;
    // What ApplyScreen last set a dim screen to, so ScreenTick can put it back if the server changes the brightness.
    std::atomic<int> dim_level_{mini::kScreenDimBrightness};
    static constexpr uint32_t kDizzyMs = 2500;
    // Mini Taco: the battery as the power chip last gave it (PowerTick), for the status report and the marks.
    static constexpr uint32_t kPowerTickMs = 5000;
    std::mutex power_mutex_;
    mini::PowerNow power_;  // guarded by power_mutex_
    // Mini Taco: one finished game the server has not been told about yet. Kept in the settings store too, so it
    // is still sent after a restart.
    std::mutex game_mutex_;
    bool game_pending_ = false;      // guarded by game_mutex_
    mini::GameResult game_result_;   // guarded by game_mutex_
    // Mini Taco: the visual timer. One ended timer the server has not been told about yet, kept the way a game's
    // result is. The settings store also holds the id of a timer that is counting ("timer_run"), so one cut off
    // by a restart is reported as interrupted at the next start.
    std::mutex timer_mutex_;
    bool timer_pending_ = false;      // guarded by timer_mutex_
    mini::TimerResult timer_result_;  // guarded by timer_mutex_
    // Mini Taco: "ears off". Kept in the settings store ("muted"). While set, nothing opens the microphone.
    std::atomic<bool> muted_{false};
    std::atomic<bool> mute_note_owed_{false};  // the switch was used and the server has not heard yet
    // Mini Taco: the walkie-talkie. walkie_mic_: the call wants its microphone open now. boot_walkie_: the BOOT
    // press that is down went to a call, so letting it go does too. Nothing about a call is kept across a restart.
    std::atomic<bool> walkie_mic_{false};
    std::atomic<bool> boot_walkie_{false};
    // Mini Taco: the follow-up window (mini_follow_logic.h). The length is kept in the settings store
    // ("followup"), and starts at 0, which is off, until the server sets it.
    std::mutex follow_mutex_;
    mini::FollowUp follow_;  // guarded by follow_mutex_
    std::atomic<int> follow_seconds_{0};
    // Mini Taco: pick up to wake (mini_lift_logic.h). Kept in the settings store ("lift"), on unless switched off.
    // lift_unused_: lifts in a row that lit the screen with no touch or button after them. lift_lit_: the screen
    // was last lit by a lift, and nobody has touched the Mini since.
    std::atomic<bool> lift_on_{true};
    // Mini Taco: voice interrupt (mini_barge_logic.h). Only on a board with echo cancelling. Kept in the settings
    // store ("interrupt"), on unless switched off. speech_answer_: the speech in hand is an ordinary answer.
    std::atomic<bool> interrupt_on_{true};
    std::mutex barge_mutex_;
    mini::BargeIn barge_;         // guarded by barge_mutex_
    mini::BargeGuard barge_guard_;  // guarded by barge_mutex_
    bool speech_answer_ = false;  // main task
    // For the note to the server after each answer (main task, except barge_aec_, which the audio task writes).
    bool barge_asked_ = false;        // the application asked whether this speech may be stopped by voice
    bool barge_was_armed_ = false;    // and the answer was yes
    const char* barge_why_ = "";      // the one word for why not
    std::atomic<bool> barge_aec_{false};  // the echo canceller was running at the last frame looked at
    std::atomic<int> lift_unused_{0};
    std::atomic<bool> lift_lit_{false};
    // Mini Taco: Find my Taco.
    std::atomic<bool> chirping_{false};
    // The stored "hmm" (mini_hmm_logic.h). Off until the server switches it on, and not kept.
    std::atomic<bool> hmm_on_{false};
    mini::HmmTurn hmm_turn_;  // main task
    esp_timer_handle_t hmm_timer_ = nullptr;
    // The hop counter: a result the server has not had yet, and when it was made.
    std::mutex hop_mutex_;
    bool hop_pending_ = false;      // guarded by hop_mutex_
    mini::HopResult hop_result_;    // guarded by hop_mutex_
    int64_t hop_result_ms_ = 0;     // guarded by hop_mutex_
    // Offline (mini_offline_logic.h). none_known_: the start found no saved network near. link_: what ScreenTick
    // last worked out, a mini::Link. offline_best_: the best score of each game played from the offline menu since
    // the start. volume_cap_: the loudest the volume button goes with no server, or 0 when not yet fixed.
    std::atomic<bool> none_known_{false};
    std::atomic<int> link_{static_cast<int>(mini::Link::kOnline)};
    std::atomic<int> offline_best_[2] = {0, 0};
    std::atomic<int> volume_cap_{0};
    std::atomic<int64_t> chirp_until_ms_{0};
    std::atomic<int64_t> chirp_next_ms_{0};
    // Mini Taco: how many times this Mini has started, counted in the settings store.
    int boots_ = 0;
    // Mini Taco: Wi-Fi sign-in pages. portal_moves_ counts the times this start that the Mini left a network whose
    // page it could not pass for another saved one, so two such networks cannot bounce it for ever.
    MiniPortal portal_;
    std::atomic<int> portal_moves_{0};
    static constexpr int kMaxPortalMoves = 3;

    static int64_t NowMs() { return esp_timer_get_time() / 1000; }

    bool ScreenAsleep() {
        std::lock_guard<std::mutex> lock(sleep_mutex_);
        return sleep_.asleep();
    }
    // Lit at full brightness: not "off", not dark, and not dim.
    bool ScreenLit() {
        if (off_) {
            return false;
        }
        std::lock_guard<std::mutex> lock(sleep_mutex_);
        return sleep_.lit();
    }
    // The brightness the child or a grown-up chose, as Backlight::RestoreBrightness reads it.
    static int UsualBrightness() {
        Settings settings("display");
        int saved = settings.GetInt("brightness", 75);
        return saved <= 0 ? 10 : saved;
    }

    // ---- Offline ----
    static mini::Stage StageOf(DeviceState state) {
        switch (state) {
            case kDeviceStateStarting:
            case kDeviceStateWifiConfiguring: return mini::Stage::kStarting;
            case kDeviceStateActivating: return mini::Stage::kActivating;
            case kDeviceStateIdle: return mini::Stage::kIdle;
            case kDeviceStateConnecting:
            case kDeviceStateListening:
            case kDeviceStateSpeaking: return mini::Stage::kTalking;
            default: return mini::Stage::kOther;
        }
    }
    // Any task. Online, without Wi-Fi, or on Wi-Fi without the server, as things stand now.
    mini::Link LinkNow(DeviceState state) {
        auto& app = Application::GetInstance();
        mini::LinkNow now;
        now.stage = StageOf(state);
        now.wifi = WifiManager::GetInstance().IsConnected();
        now.none_known = none_known_;
        now.since_start_ms = NowMs();
        now.check_failing = app.ServerUnreachable();
        now.line_failing = app.LineFailing();
        return mini::LinkFor(now);
    }
    // Any task. A sound the Mini makes by itself may play: no voice is being heard or made.
    static bool ChimeMayNow() { return mini::ChimeMay(StageOf(Application::GetInstance().GetDeviceState())); }
    // Display lock held. What else has the screen, for the offline menu.
    mini::MenuScreen MenuScreenNow() {
        mini::MenuScreen s;
        s.off = off_;
        s.dark = display_->dark();
        s.alarm = alarm_.showing();
        s.card = display_->cards().Showing();
        s.game = display_->game().showing();
        s.timer_up = display_->timer().done();
        s.call = display_->walkie().showing();
        s.wifi_open = display_->wifi().IsOpen();
        s.hop = display_->hop().showing();
        return s;
    }
    // Any task. Opens the offline menu if nothing else needs the screen. True when the Mini is offline, whether
    // or not the menu could open: the caller must not try to listen.
    bool OfflineMenu() {
        mini::Link link = LinkNow(Application::GetInstance().GetDeviceState());
        if (mini::TacoTapFor(link) != mini::TacoTap::kMenu) {
            return false;
        }
        DisplayLockGuard lock(display_);
        if (mini::MenuMayShow(link, MenuScreenNow())) {
            display_->offline().Open(link);
        }
        return true;
    }
    // LVGL task, display lock held. A timer from the offline menu: the visual timer, with no label. The server
    // never made it, so its end is not reported (OnTimerEnded).
    void StartOfflineTimer(int minutes) {
        MarkBusy();
        display_->timer().Start(mini::kOfflineTimerId, "", minutes * 60);
    }
    // LVGL task, display lock held. A game from the offline menu. It ends as any game does, and its result is
    // owed to the server like any other.
    void StartOfflineGame(mini::GameKind kind) {
        if (!motion_.working()) {
            return;
        }
        MarkBusy();
        display_->timer().Cancel(mini::TimerWhy::kInterrupted);  // a game takes the screen from a timer
        display_->game().Start(kind, mini::kOfflineGameSeconds, offline_best_[kind == mini::GameKind::kSnake ? 0 : 1]);
    }
    // Any task. One press of the volume button with no server: one step louder, and from the loudest allowed
    // round to the quietest (mini::OfflineVolumeNext). The loudest allowed is the volume the Mini had the first
    // time this was pressed since the server last set it, kept across restarts until the server sets it again.
    void OfflineVolumeStep() {
        MarkBusy();
        Application::GetInstance().Schedule([this]() {
            auto codec = GetAudioCodec();
            int cap = volume_cap_;
            if (cap <= 0) {
                cap = mini::OfflineVolumeCap(codec->output_volume());
                volume_cap_ = cap;
                Settings("charm", true).SetInt("vol_cap", cap);
            }
            const int next = mini::OfflineVolumeNext(codec->output_volume(), cap);
            codec->SetOutputVolume(next);
            ESP_LOGI(TAG, "volume %d of %d at most (offline)", next, cap);
            display_->ShowVolume(mini::OfflineVolumeStep(next, cap), mini::kOfflineVolumeSteps, kVolumeShownMs);
            if (ChimeMayNow()) {
                Application::GetInstance().PlaySound(Lang::Sounds::OGG_POPUP);
            }
        });
    }

    // ---- The stored "hmm" ----
    // Main task. The listening ended: if a hum is wanted, it plays after a short wait, unless his answer comes
    // first.
    void OnListenEnd(bool heard, bool followup, bool by_server) {
        mini::HmmEnd end;
        end.heard = heard;
        end.followup = followup;
        end.by_server = by_server;
        mini::HmmBlock why = mini::HmmWanted(hmm_on_, end);
        if (why != mini::HmmBlock::kNone) {
            if (hmm_on_) {
                ESP_LOGI(TAG, "hmm: not played (%s)", mini::HmmBlockName(why));
            }
            return;
        }
        esp_timer_stop(hmm_timer_);
        esp_timer_start_once(hmm_timer_, mini::kHmmDelayMs * 1000);
    }
    // Main task, kHmmDelayMs after the listening ended.
    void PlayHmm() {
        auto& app = Application::GetInstance();
        DeviceState state = app.GetDeviceState();
        mini::HmmNow now;
        now.on = hmm_on_;
        now.speaking = state == kDeviceStateSpeaking;
        now.busy = state != kDeviceStateIdle && state != kDeviceStateListening && state != kDeviceStateSpeaking;
        now.ears_off = muted_;
        now.off = off_;
        now.chirp = chirping_;
        {
            DisplayLockGuard lock(display_);
            now.dark = display_->dark();
            now.call = display_->walkie().active() || display_->walkie().showing();
            now.game = display_->game().showing();
            now.hop = display_->hop().showing();
            now.alarm = alarm_.showing();
            now.wifi = display_->wifi().IsOpen();
            now.bedtime = display_->bedtime();
            now.timer_up = display_->timer().chiming() || display_->timer().done();
        }
        mini::HmmBlock why = mini::HmmBlocked(now);
        if (why != mini::HmmBlock::kNone) {
            ESP_LOGI(TAG, "hmm: not played (%s)", mini::HmmBlockName(why));
            return;
        }
        const int which = hmm_turn_.Next();
        const std::string_view sound = which == 0
            ? std::string_view(mini_ogg_hmm_1_start, static_cast<size_t>(mini_ogg_hmm_1_end - mini_ogg_hmm_1_start))
            : std::string_view(mini_ogg_hmm_2_start, static_cast<size_t>(mini_ogg_hmm_2_end - mini_ogg_hmm_2_start));
        // Left to end: an answer that starts while it plays is queued behind it, never over it.
        app.GetAudioService().PlaySoundKept(sound, mini::kHmmKeepMs);
        ESP_LOGI(TAG, "hmm: played (%d)", which + 1);
    }

    // ---- The hop counter ----
    // Display lock held, either task. A count ended: the server is told once, now if the line is open.
    void OnHopEnded(const mini::HopResult& result) {
        {
            std::lock_guard<std::mutex> lock(hop_mutex_);
            hop_result_ = result;
            hop_result_ms_ = NowMs();
            hop_pending_ = true;
        }
        MarkBusy();
        FlushHopResult(true);
    }
    // Any task. The same care as FlushGameResult: sent once, and never into a closed line. Unlike a game's, the
    // result is not kept across a restart, and one that has waited too long is dropped.
    void FlushHopResult(bool open_line) {
        {
            std::lock_guard<std::mutex> lock(hop_mutex_);
            if (!hop_pending_) {
                return;
            }
        }
        Application::GetInstance().Schedule([this, open_line]() {
            auto& app = Application::GetInstance();
            mini::HopResult result;
            {
                std::lock_guard<std::mutex> lock(hop_mutex_);
                if (!hop_pending_) {
                    return;
                }
                if (!mini::HopNoteFresh(NowMs() - hop_result_ms_)) {
                    hop_pending_ = false;
                    ESP_LOGI(TAG, "hop: the result waited too long for the line and was dropped");
                    return;
                }
                if (!app.LineOpen()) {
                    if (open_line) {
                        app.StayConnected();
                    }
                    return;
                }
                hop_pending_ = false;
                result = hop_result_;
            }
            if (cJSON* params = cJSON_Parse(mini::HopNoteJson(result).c_str())) {
                SendNote("notifications/hop", params);
            }
        });
    }

    // Any task. Someone really used the Mini: a touch on a lit screen, a tap on the taco, or a side button. Lifts
    // count again, and a shake counts as use again.
    void HandUsed() {
        lift_unused_ = 0;
        lift_lit_ = false;
        std::lock_guard<std::mutex> lock(barge_mutex_);
        barge_guard_.Touch();  // someone is really there: voice interrupt may be tried again
    }

    // ---- Voice interrupt ----
    // Main task, as an answer starts. True: the microphone stays open while he talks, and a child's voice may
    // stop him. The first thing in the way is the reason in the log.
    bool BargeMay(bool answer) {
        mini::BargeBlock block;
        block.no_echo_cancel = !mini_layout::kHasEchoCancel;
        block.setting_off = !interrupt_on_;
        block.marked = !answer;
        block.ears_off = muted_;
        block.off = off_;
        block.chirp = chirping_;
        block.face_down = face_down_;
        if (!block.no_echo_cancel && !block.setting_off && !block.marked) {
            DisplayLockGuard lock(display_);
            block.alarm = alarm_.showing();
            auto& timer = display_->timer();
            block.timer_up = timer.chiming() || timer.done();
            block.game = display_->game().showing() || display_->hop().showing();
            block.call = display_->walkie().active() || display_->walkie().showing();
            block.bedtime = display_->bedtime();
            block.card = display_->cards().Showing();
            block.wifi = display_->wifi().IsOpen();
        }
        std::lock_guard<std::mutex> lock(barge_mutex_);
        block.locked = barge_guard_.locked();
        barge_asked_ = true;
        barge_aec_ = false;
        if (const char* why = mini::WhyNoBarge(block)) {
            if (!block.no_echo_cancel && !block.setting_off && !block.marked) {
                ESP_LOGI(TAG, "voice interrupt: not for this answer (%s)", why);
            }
            barge_was_armed_ = false;
            barge_why_ = mini::WhyNoBargeWord(block);
            barge_.Stop();
            return false;
        }
        barge_was_armed_ = true;
        barge_why_ = "";
        barge_.Start(NowMs());
        return true;
    }
    // Main task, barge_mutex_ held. Tells the server what was measured during the answer that just ended or was
    // stopped: numbers and one fixed word, never sound (mini::BargeNoteJson). One try on a real board then shows
    // whether the interrupt was armed, how loud a voice was against his own, and which number is in the way.
    void SendBargeNote() {
        // Not asked at all: the application had the ears off or a live call on.
        const bool armed = barge_asked_ && barge_was_armed_;
        const std::string json = mini::BargeNoteJson(barge_, armed, barge_asked_ ? barge_why_ : "ears", barge_aec_.load());
        barge_asked_ = false;
        if (cJSON* params = cJSON_Parse(json.c_str())) {
            SendNote("notifications/interrupt", params);
        }
    }
    // Audio task, for each 60 ms of cleaned microphone sound while he talks. Levels only: no sound is kept.
    bool BargeHear(const int16_t* pcm, size_t samples, bool vad) {
        const int64_t now = NowMs();
        const float mic_db = mini::LevelDb(pcm, samples, 2);
        const float play_db = MiniPlayLevel::Now(now);
        barge_aec_ = Application::GetInstance().GetAudioService().IsDeviceAecRunning();
        std::lock_guard<std::mutex> lock(barge_mutex_);
        return barge_.Feed(now, static_cast<int>(samples / 16), mic_db, play_db, vad);
    }
    // Main task. He was stopped by a voice and the Mini is listening.
    void BargeFired() {
        {
            std::lock_guard<std::mutex> lock(barge_mutex_);
            barge_guard_.Fired();
            ESP_LOGI(TAG, "voice interrupt: a voice stopped him (%d frames heard, %d counted, loudest %.0f dB, his own voice left over %.0f dB under what is played)",
                     barge_.frames(), barge_.voiced_frames(), barge_.loudest_db(), -barge_.leak_db());
            SendBargeNote();
        }
        MarkBusy();
    }

    // LVGL task, display lock held. The motion chip saw a lift. A dim or dark screen lights, as it does for a
    // side button, but the lift is not counted as use: see mini::ScreenSleep::Lift.
    void OnLift() {
        if (!mini::LiftMayWake(lift_on_, off_, display_->bedtime(), ScreenLit(), lift_unused_)) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(sleep_mutex_);
            sleep_.Lift(NowMs());
        }
        lift_unused_++;
        lift_lit_ = true;
        ESP_LOGI(TAG, "screen awake (picked up, %d in a row with no touch)", lift_unused_.load());
        ApplyScreen();
    }

    // ---- The follow-up window ----
    // Display lock held. What is on the screen now, for mini::FollowBlocked.
    mini::FollowScreen FollowScreenNow(bool not_idle) {
        mini::FollowScreen s;
        s.not_idle = not_idle;
        s.ears_off = muted_;
        s.off = off_;
        s.line_closed = false;  // the application checks the line itself, on the main task
        s.card = display_->cards().Showing();
        auto& timer = display_->timer();
        s.timer = timer.running() || timer.chiming() || timer.done();
        s.game = display_->game().showing() || display_->hop().showing();
        s.call = display_->walkie().showing();
        s.story_choice = display_->story().Choosing();
        s.wifi = display_->wifi().IsOpen();
        s.alarm = alarm_.showing();
        s.dim = display_->dim();
        s.dark = display_->dark();
        s.face_down = face_down_;
        s.chirp = chirping_;
        return s;
    }
    // Main task. "tts stop" arrived and the Mini is back at rest: open the window, or say in the log why not.
    void OnSpeechEnd(int packets, bool aborted, bool asked) {
        auto& app = Application::GetInstance();
        {
            // Voice interrupt: what was learned in this answer, for tuning from the log, and whether the last
            // interrupt held any words.
            std::lock_guard<std::mutex> barge_lock(barge_mutex_);
            if (barge_.armed()) {
                ESP_LOGI(TAG, "voice interrupt: not needed (%d frames heard, %d counted, loudest %.0f dB, his own voice left over %.0f dB under what is played)",
                         barge_.frames(), barge_.voiced_frames(), barge_.loudest_db(), -barge_.leak_db());
                barge_.Stop();
            }
            // An answer on a board that can be interrupted: the server is told what was measured, armed or not.
            // A line that is not an answer (the hmm, a notice) says nothing.
            if (mini_layout::kHasEchoCancel && speech_answer_ && packets >= mini::kFollowMinPackets) {
                SendBargeNote();
            }
            const bool was_locked = barge_guard_.locked();
            barge_guard_.SpeechEnded(speech_answer_, packets);
            if (barge_guard_.locked() && !was_locked) {
                ESP_LOGI(TAG, "voice interrupt: two in a row held no words. Off until the Mini is touched.");
            }
        }
        mini::FollowBlock why = mini::FollowBlock::kNone;
        bool open;
        {
            DisplayLockGuard lock(display_);
            mini::FollowScreen screen = FollowScreenNow(app.GetDeviceState() != kDeviceStateIdle);
            screen.line_closed = !app.LineOpen();
            std::lock_guard<std::mutex> follow_lock(follow_mutex_);
            open = follow_.SpeechEnd(packets, aborted, asked, screen, NowMs(), &why);
        }
        if (!open) {
            if (follow_seconds_ > 0) {
                ESP_LOGI(TAG, "follow-up: not opened (%s)", mini::FollowBlockName(why));
            }
            return;
        }
        if (!app.StartFollowUp()) {
            std::lock_guard<std::mutex> follow_lock(follow_mutex_);
            follow_.Cancel();
            ESP_LOGI(TAG, "follow-up: the microphone did not open");
            return;
        }
        {
            // From here FollowTick may believe the application about whether the follow-up is still in hand.
            std::lock_guard<std::mutex> follow_lock(follow_mutex_);
            follow_.Started();
        }
        ESP_LOGI(TAG, "follow-up: listening for %d s", follow_seconds_.load());
    }
    // LVGL task, display lock held, a few times a second. Closes the window when its time is up, and shows the
    // listening mark while its microphone is open. True while a window is up and nothing has been heard in it.
    bool FollowTick() {
        auto& app = Application::GetInstance();
        mini::FollowUp::Do what;
        bool open, empty;
        {
            std::lock_guard<std::mutex> lock(follow_mutex_);
            if (!follow_.up()) {
                display_->SetFollowMark(false);
                return false;
            }
            const bool was_empty = follow_.empty();
            // The ring follows the microphone: "open" only once sound has really been captured for this window.
            const bool capturing = mini::FollowCapturing(app.FollowUpMicOpen(), app.FollowUpFrames(), 0);
            what = follow_.Tick(NowMs(), app.FollowUpActive(), capturing,
                                app.GetAudioService().IsVoiceDetected(), FollowScreenNow(false));
            open = follow_.open();
            // The tick that closes an empty window is still not use: the Mini is "listening" until the main task
            // has stopped it, and that moment must not restart the screen's minute.
            empty = follow_.empty() || (what == mini::FollowUp::Do::kClose && was_empty);
        }
        display_->SetFollowMark(open);
        if (what == mini::FollowUp::Do::kClose) {
            ESP_LOGI(TAG, "follow-up: closed");
            app.StopListening();
        }
        return empty;
    }

    // Any task. Use of the Mini that is not a button: it restarts the idle minute and the stock power timer.
    // It never lights a dark screen.
    void MarkBusy() {
        if (off_) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(sleep_mutex_);
            sleep_.Activity(NowMs());
        }
        power_save_timer_->WakeUp();
    }

    // Any task. Makes the screen match the states: dark while "off" or asleep, dim after a quiet minute, lit otherwise.
    // The wake-up light and lying face down set their own brightness, and both win over dim.
    void ApplyScreen() {
        DisplayLockGuard lock(display_);
        mini::ScreenSleep::Level level;
        {
            std::lock_guard<std::mutex> sleep_lock(sleep_mutex_);
            level = sleep_.level();
        }
        bool dark = off_ || level == mini::ScreenSleep::Level::kDark;
        bool dim = !dark && level == mini::ScreenSleep::Level::kDim;
        display_->SetDark(dark);
        display_->SetDim(dim);
        if (dark) {
            GetBacklight()->SetBrightness(0);
        } else if (alarm_.showing()) {
            // the wake-up light sets the brightness itself
        } else if (chirping_) {
            GetBacklight()->SetBrightness(100);  // Find my Taco: as bright as the screen goes
        } else if (face_down_) {
            GetBacklight()->SetBrightness(kFaceDownBrightness);
        } else if (dim) {
            dim_level_ = mini::DimBrightness(UsualBrightness());
            GetBacklight()->SetBrightness(static_cast<uint8_t>(dim_level_.load()));
        } else {
            GetBacklight()->RestoreBrightness();
        }
    }

    // Any task. Something that needs the child arrived: light the screen if it is dim or dark. This is not a way out
    // of "off".
    void WakeScreen() {
        if (off_) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(sleep_mutex_);
            sleep_.Attention(NowMs());
        }
        power_save_timer_->WakeUp();
        ApplyScreen();
    }

    // Every side button comes here first. True when the Mini was "off" or its screen was dark: the press lit it,
    // and the caller must do nothing else with that press. From a dim screen the press brings full brightness back
    // and this returns false, so the button does its usual job too: the taco was showing, and a press is meant.
    bool WakeByButton() {
        HandUsed();
        if (StopChirp()) {
            return true;  // Find my Taco was sounding: the press only stops it
        }
        if (display_->timer().Dismiss()) {
            MarkBusy();
            return true;  // "Time's up!" was showing: the press only takes it away
        }
        if (display_->hop().Stop(mini::HopWhy::kStopped)) {
            MarkBusy();
            return true;  // hops were being counted: the press only ends the count
        }
        if (off_) {
            SwitchOn();
            return true;
        }
        mini::ScreenSleep::Level was;
        {
            std::lock_guard<std::mutex> lock(sleep_mutex_);
            was = sleep_.Button(NowMs());
        }
        if (was == mini::ScreenSleep::Level::kLit) {
            return false;
        }
        ESP_LOGI(TAG, "screen %s (a button)", was == mini::ScreenSleep::Level::kDark ? "awake" : "bright again");
        power_save_timer_->WakeUp();
        Application::GetInstance().Schedule([this]() { ApplyScreen(); });
        return was == mini::ScreenSleep::Level::kDark;
    }

    // LVGL task, display lock held. A finger on the screen. On a dim screen it brings full brightness back at once,
    // and that touch does nothing else: the clear cover took it, and SetDim makes the rest of it wait for release.
    // It restarts the minute but is not counted as use, so one brush in a pocket does not keep the Mini switched on.
    void OnScreenTouch() {
        mini::ScreenSleep::Touched touched;
        {
            std::lock_guard<std::mutex> lock(sleep_mutex_);
            touched = sleep_.Touch(NowMs());
        }
        if (touched != mini::ScreenSleep::Touched::kIgnored) {
            HandUsed();
        }
        if (touched == mini::ScreenSleep::Touched::kWoke) {
            ESP_LOGI(TAG, "screen bright again (a touch)");
            ApplyScreen();
        }
    }

    // A few times a second, on the LVGL task with the display lock held: the screen's sleep.
    // What keeps the screen lit is decided here, and mini::ScreenSleep does the timing.
    void ScreenTick() {
        if (off_) {
            if (GetBacklight()->brightness() != 0) {
                GetBacklight()->SetBrightness(0);  // the server may have set it since
            }
            return;
        }
        DeviceState state = Application::GetInstance().GetDeviceState();
        bool wifi_open = display_->wifi().IsOpen();
        ChirpTick();
        // A game gives way to the alarm and to a card that needs an answer. Bedtime, face down, and "off" stop it
        // where they happen.
        auto& game = display_->game();
        if (game.showing() && (alarm_.showing() || display_->cards().Showing() || display_->dark())) {
            game.Stop(mini::GameWhy::kInterrupted);
        }
        // A timer gives way to the alarm and to a game. A card shows over it, and it goes on counting.
        auto& timer = display_->timer();
        if ((timer.running() || timer.done()) && (alarm_.showing() || game.showing())) {
            timer.Cancel(mini::TimerWhy::kInterrupted);
        }
        // A call gives way to the alarm: it ends, and the server is told.
        auto& walkie = display_->walkie();
        if (walkie.showing() && alarm_.showing()) {
            walkie.Abort();
        }
        // A hop count gives way to the alarm, a call, a card, and a dark screen. Its last number gives way to Taco
        // the moment he talks.
        auto& hop = display_->hop();
        if (hop.showing() && (alarm_.showing() || walkie.showing() || display_->cards().Showing() || display_->dark())) {
            hop.Stop(mini::HopWhy::kInterrupted);
        }
        if (state == kDeviceStateSpeaking) {
            hop.HideEnd();
        }
        // Offline: the mark, and a menu that goes away by itself when the Mini is online again, when something
        // else needs the screen, or when nobody has touched it for a while. A game or a timer is its own screen
        // and is not touched here.
        const mini::Link link = LinkNow(state);
        if (link_.exchange(static_cast<int>(link)) != static_cast<int>(link)) {
            ESP_LOGI(TAG, "link: %s", mini::LinkName(link));
        }
        auto& menu = display_->offline();
        menu.SetMark(link);
        if (menu.showing()) {
            const int64_t untouched = std::min<int64_t>(menu.untouched_ms(), lv_display_get_inactive_time(nullptr));
            if (!mini::MenuStays(link, MenuScreenNow(), untouched)) {
                menu.Close();
            }
        }
        // A Mini that never got online is "starting" or "activating" for as long as that lasts. Offline, that is
        // rest: the clock shows, and the screen dims and sleeps as it does online.
        const bool offline_rest = mini::OfflineRest(link, StageOf(state));
        Application::GetInstance().SetClockAlways(offline_rest);
        // A program or picture update restarts the Mini. One offered at the moment it gets online waits for these.
        Application::GetInstance().SetHoldUpdates(game.showing() || hop.showing() || timer.running() || timer.chiming());
        // While Taco listens, talks, or shows a story picture, the timer is the small ring in the corner. It is
        // there during a call too, where the call covers it, and it goes on counting.
        timer.SetTalking(state == kDeviceStateListening || state == kDeviceStateSpeaking ||
                         state == kDeviceStateConnecting || display_->story().Showing() || walkie.showing());
        // Away from home the network list can wait for hours, so waiting for Wi-Fi holds the screen only as long as
        // a card does.
        bool waiting_for_wifi = state == kDeviceStateWifiConfiguring || (wifi_open && state == kDeviceStateStarting);
        // A follow-up window in which nothing has been heard is not use: the minute before the screen dims
        // started when Taco stopped talking, and the window does not start it again.
        bool empty_follow = FollowTick() && state == kDeviceStateListening;
        mini::ScreenSleep::Now in;
        // Never dim or go dark under the alarm, or in any state but idle: listening, speaking, connecting, starting,
        // showing a pairing code, or updating. The seconds between a question and its answer are idle, and far under
        // a minute.
        // A game counts as use for as long as it has the screen, paused or not: it ends itself after three paused
        // minutes, and the screen dims a minute after that.
        // A timer that is counting or chiming keeps the screen lit for as long as it runs.
        // So does a call, from the first ring to the kind line at its end.
        in.busy = alarm_.showing() || game.showing() || hop.running() || chirping_ || timer.running() || timer.chiming() ||
                  walkie.showing() || (state != kDeviceStateIdle && !waiting_for_wifi && !empty_follow && !offline_rest);
        // A card or the Wi-Fi screen stays at full brightness for five minutes, then dims like anything else.
        // So does "Time's up!" once its chime has stopped.
        in.reading = display_->cards().Showing() || wifi_open || waiting_for_wifi || timer.done();
        if (lv_display_get_inactive_time(nullptr) < kScreenTickMs + 100) {
            OnScreenTouch();  // counts for nothing while the screen is dark
        }
        mini::ScreenSleep::Do what;
        {
            std::lock_guard<std::mutex> lock(sleep_mutex_);
            what = sleep_.Tick(NowMs(), in);
        }
        if (what != mini::ScreenSleep::Do::kNothing) {
            ESP_LOGI(TAG, "%s", what == mini::ScreenSleep::Do::kSleep ? "screen dark until a side button" :
                                what == mini::ScreenSleep::Do::kDim ? "screen dim until a touch or a side button" : "screen awake");
            ApplyScreen();
            return;
        }
        // The server may set the brightness while the screen is dark or dim, and a wake can land in the middle of a
        // fade.
        uint8_t level = GetBacklight()->brightness();
        if (display_->dark()) {
            if (level != 0) {
                GetBacklight()->SetBrightness(0);
            }
        } else if (alarm_.showing()) {
            // the wake-up light sets the brightness itself
        } else if (level == 0 || (chirping_ && level != 100)) {
            ApplyScreen();
        } else if (display_->dim() && !face_down_ && level != dim_level_) {
            ApplyScreen();  // works the dim brightness out again from the brightness now saved
        }
    }

    // Every few seconds, on the LVGL task with the display lock held: the line to the server.
    void LineTick() {
        auto& app = Application::GetInstance();
        DeviceState state = app.GetDeviceState();
        FlushGameResult(false);
        FlushTimerResult(false);
        FlushMuteNote(false);
        FlushHopResult(false);
        if (display_->timer().running() || display_->timer().chiming() || display_->walkie().showing()) {
            // A timer goes on counting with Wi-Fi down and the line closed, and the stock timer must not switch the
            // Mini off under it. Nor under a call.
            power_save_timer_->WakeUp();
        }
        if (alarm_.showing() || off_) {
            // The Mini must not doze off under the wake-up light, and on the charger the stock timer must not try to
            // cut the power.
            power_save_timer_->WakeUp();
            return;
        }
        if (state == kDeviceStateListening || state == kDeviceStateSpeaking || state == kDeviceStateConnecting) {
            bool empty_follow;
            {
                std::lock_guard<std::mutex> lock(follow_mutex_);
                empty_follow = follow_.empty();
            }
            if (!(state == kDeviceStateListening && empty_follow)) {
                power_save_timer_->WakeUp();  // ScreenTick counts these as use
            }
            return;
        }
        if (state != kDeviceStateIdle || display_ == nullptr) {
            // Starting, setting up Wi-Fi, pairing or updating: leave it alone. One thing only: a Mini on battery
            // that is offline and has not been used for a while may switch itself off, as it does online. The
            // stock power timer does that once the application calls these states rest.
            int64_t unused;
            {
                std::lock_guard<std::mutex> lock(sleep_mutex_);
                unused = sleep_.idle_ms(NowMs()) / 1000;
            }
            const bool rest = mini::OfflineRest(static_cast<mini::Link>(link_.load()), StageOf(state));
            app.SetOfflineRest(rest && display_ != nullptr && pmic_->IsDischarging() && unused >= kLingerSeconds);
            return;
        }
        app.SetOfflineRest(false);
        // Mini Taco: on Wi-Fi, but the server cannot be reached try after try. The usual cause away from home is
        // a network that wants a sign-in on a web page, which the Mini cannot do. Say so once, and take it back
        // when the line opens.
        bool stuck = WifiManager::GetInstance().IsConnected() && app.LineFailing();
        if (stuck && !no_internet_shown_ && !portal_.running()) {
            // The network may have closed again behind a sign-in page (they time out). Look, and deal with it.
            portal_.Check(WifiManager::GetInstance().GetSsid(), nullptr);
        }
        if (stuck != no_internet_shown_) {
            no_internet_shown_ = stuck;
            display_->SetChatMessage("system", stuck ? "This Wi-Fi is not letting me online. It may need a web sign-in. Tap the Wi-Fi icon to pick another." : "");
        }
        // Idle is counted the way the screen's sleep counts it, so a touch on a dark screen in a pocket does not
        // keep the line open or the Mini switched on.
        int64_t idle;
        {
            std::lock_guard<std::mutex> lock(sleep_mutex_);
            idle = sleep_.idle_ms(NowMs()) / 1000;
        }
        // A call needs the line however long the child only listens.
        if (pmic_->IsDischarging() && idle >= kLingerSeconds && !display_->walkie().active()) {
            app.RestWhenIdle();  // from here the stock timer switches the Mini off
            return;
        }
        app.StayConnected();
    }

    void InitializeLineTimer() {
        {
            std::lock_guard<std::mutex> lock(sleep_mutex_);
            sleep_.Start(NowMs());
        }
        {
            DisplayLockGuard lock(display_);
            lv_timer_create([](lv_timer_t* t) { static_cast<MiniTacoBoard*>(lv_timer_get_user_data(t))->LineTick(); },
                            kLineTickMs, this);
            lv_timer_create([](lv_timer_t* t) { static_cast<MiniTacoBoard*>(lv_timer_get_user_data(t))->ScreenTick(); },
                            kScreenTickMs, this);
            lv_timer_create([](lv_timer_t* t) { static_cast<MiniTacoBoard*>(lv_timer_get_user_data(t))->KeyTick(); },
                            150, this);
            lv_timer_create([](lv_timer_t* t) { static_cast<MiniTacoBoard*>(lv_timer_get_user_data(t))->PowerTick(); },
                            kPowerTickMs, this);
            // Mini Taco: while a Wi-Fi password is being spoken, the server is told so three times a second, on
            // the same line the sound travels on. The server treats sound as a password only while these arrive,
            // and the Mini asks the person to speak only once the server has answered. So a spoken password can
            // never be taken for a question, and a question can never be taken for a password.
            lv_timer_create([](lv_timer_t* t) {
                auto self = static_cast<MiniTacoBoard*>(lv_timer_get_user_data(t));
                if (self->display_->wifi().Dictating() && Application::GetInstance().GetDeviceState() == kDeviceStateListening) {
                    Application::GetInstance().SendMcpMessage(kDictateNote);
                }
            }, 300, this);
        }
        // While the side button is held, the server is told so twice a second. It then listens until the button
        // is let go, and does not end the question at a pause the way it does after a tap.
        esp_timer_create_args_t args = {};
        args.callback = [](void*) {
            Application::GetInstance().SendMcpMessage("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/hold\",\"params\":{}}");
        };
        args.name = "mini_hold";
        ESP_ERROR_CHECK(esp_timer_create(&args, &hold_timer_));
        // A short sound a moment after the volume button, so the child hears the new volume. The bars are shown
        // again then, which also covers a server that never says how many to light.
        esp_timer_create_args_t beep = {};
        beep.callback = [](void* arg) {
            auto self = static_cast<MiniTacoBoard*>(arg);
            Application::GetInstance().Schedule([self]() {
                auto& app = Application::GetInstance();
                self->ShowVolume(kVolumeShownMs);
                if (app.GetDeviceState() == kDeviceStateIdle) {
                    app.PlaySound(Lang::Sounds::OGG_POPUP);
                }
            });
        };
        beep.arg = this;
        beep.name = "mini_volume";
        ESP_ERROR_CHECK(esp_timer_create(&beep, &volume_beep_timer_));
    }

    void InitializePowerSaveTimer() {
        power_save_timer_ = new PowerSaveTimer(-1, 60, 300);
        // Mini Taco: the stock timer used to dim the screen to 20 here. The screen's own states do the dimming now
        // (mini::ScreenSleep), and by the time this runs the screen is dim or dark already, so the brightness is
        // left alone. The timer still switches the Mini off on battery, 300 seconds after its line closes.
        power_save_timer_->OnEnterSleepMode([this]() {
            GetDisplay()->SetPowerSaveMode(true); });
        power_save_timer_->OnExitSleepMode([this]() {
            GetDisplay()->SetPowerSaveMode(false);
            ApplyScreen(); });
        power_save_timer_->OnShutdownRequest([this](){ 
            pmic_->PowerOff(); });
        power_save_timer_->SetEnabled(true);
    }

    void InitializeCodecI2c() {
        // Initialize I2C peripheral
        i2c_master_bus_config_t i2c_bus_cfg = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = AUDIO_CODEC_I2C_SDA_PIN,
            .scl_io_num = AUDIO_CODEC_I2C_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));
    }

    // setup false: a board whose maker leaves the power chip's rails and charger at their power-on settings.
    void InitializeAxp2101(bool setup = true) {
        ESP_LOGI(TAG, "Init AXP2101");
        pmic_ = new Pmic(i2c_bus_, 0x34, setup);
        // The power chip's own PWR key reports: a short press and a 2 second hold. A 4 second hold still cuts the
        // power whatever the firmware is doing.
        key_ok_ = key_i2c_.Begin(i2c_bus_, 0x34);
        uint8_t enabled = 0;
        if (key_ok_ && key_i2c_.Read(0x41, &enabled, 1)) {
            key_i2c_.Write(0x41, static_cast<uint8_t>(enabled | 0x0C));
            key_i2c_.Write(0x27, 0x20);  // report a hold at 2 s, cut the power at 4 s, switch on at a short press
            key_i2c_.Write(0x49, 0x0F);
        } else {
            key_ok_ = false;
            ESP_LOGW(TAG, "the power chip's key reports are not available");
        }
        // The battery gauge. Three switches must be on for the chip to report a battery: the battery voltage
        // reading (0x30 bit 0), the gauge (0x18 bit 3), and battery detection (0x68 bit 0). The chip powers on with
        // the last two on, and Waveshare's code for the 1.8 V2 switches on the first. Each is set only if it is
        // off, and nothing else in those registers is touched. The line below shows what a real board holds.
        uint8_t adc = 0, gauge = 0, detect = 0;
        if (key_i2c_.Read(0x30, &adc, 1) && key_i2c_.Read(0x18, &gauge, 1) && key_i2c_.Read(0x68, &detect, 1)) {
            if ((adc & 0x01) == 0) key_i2c_.Write(0x30, static_cast<uint8_t>(adc | 0x01));
            if ((gauge & 0x08) == 0) key_i2c_.Write(0x18, static_cast<uint8_t>(gauge | 0x08));
            if ((detect & 0x01) == 0) key_i2c_.Write(0x68, static_cast<uint8_t>(detect | 0x01));
            vTaskDelay(pdMS_TO_TICKS(20));
            mini::PowerNow now = ReadPower();
            ESP_LOGI(TAG, "power chip at start: voltage reading 0x%02x, gauge 0x%02x, detection 0x%02x. Battery %s, %d percent, %d mV, %s, USB %s",
                     adc, gauge, detect, now.present ? "attached" : "NOT attached", now.percent, now.millivolts,
                     now.charging ? "charging" : "not charging", now.usb ? "in" : "out");
            std::lock_guard<std::mutex> lock(power_mutex_);
            power_ = now;
        } else {
            ESP_LOGW(TAG, "the power chip's battery gauge could not be read");
        }
    }

    // Any task. The battery, read from the power chip now. A failed read is "no battery", never a made-up number.
    mini::PowerNow ReadPower() {
        uint8_t status[2] = {0, 0}, percent = 0, vbat[2] = {0, 0};
        bool ok = key_i2c_.Read(0x00, status, 2) && key_i2c_.Read(0xA4, &percent, 1) && key_i2c_.Read(0x34, vbat, 2);
        return mini::DecodePower(ok, status[0], status[1], percent, vbat[0], vbat[1]);
    }
    mini::PowerNow Power() {
        std::lock_guard<std::mutex> lock(power_mutex_);
        return power_;
    }
    // Every few seconds on the LVGL task: the battery, and the marks and sleepy face that follow from it.
    void PowerTick() {
        mini::PowerNow now = ReadPower(), was;
        {
            std::lock_guard<std::mutex> lock(power_mutex_);
            was = power_;
            power_ = now;
        }
        if (now.present != was.present || now.charging != was.charging || now.usb != was.usb ||
            mini::LowBattery(now) != mini::LowBattery(was)) {
            ESP_LOGI(TAG, "power: battery %s, %d percent, %d mV, %s, USB %s%s", now.present ? "attached" : "not attached",
                     now.percent, now.millivolts, now.charging ? "charging" : "not charging", now.usb ? "in" : "out",
                     mini::LowBattery(now) ? ", LOW" : "");
        }
        display_->SetPower(mini::LowBattery(now), mini::ChargingMark(now));
    }

    // Any task. The network the Mini is on has a sign-in page it did not pass. show_list: the child asked for
    // another network. Otherwise the Mini looks by itself for another saved network in range and joins the
    // strongest, which is what it does when a saved network does not answer at all.
    void LeavePortalNetwork(const std::string& ssid, bool show_list) {
        if (show_list) {
            display_->wifi().Open("Pick another network", false);
            return;
        }
        if (portal_moves_++ >= kMaxPortalMoves) {
            return;
        }
        WifiManager::GetInstance().ScanNetworks([this, ssid](const std::vector<WifiScanEntry>& found) {
            Application::GetInstance().Schedule([this, ssid, found]() {
                auto& wifi = WifiManager::GetInstance();
                if (!wifi.IsConnected() || wifi.GetSsid() != ssid) {
                    return;  // it has moved on already
                }
                const auto saved = SsidManager::GetInstance().GetSsidList();
                const SsidItem* best = nullptr;
                int best_rssi = -128;
                uint8_t channel = 0;
                for (const auto& entry : found) {
                    for (const auto& item : saved) {
                        if (item.ssid == entry.ssid && item.ssid != ssid && entry.rssi > best_rssi) {
                            best = &item;
                            best_rssi = entry.rssi;
                            channel = entry.channel;
                        }
                    }
                }
                if (best == nullptr) {
                    ESP_LOGI(TAG, "portal: no other saved network is in range");
                    return;
                }
                ESP_LOGI(TAG, "portal: leaving \"%s\" for the saved network \"%s\"", ssid.c_str(), best->ssid.c_str());
                wifi.ConnectTo(best->ssid, best->password, channel);
            });
        });
    }

    // ---- Find my Taco ----
    // Main task. Lights the screen, puts on a happy face, and chimes until the time is up, a touch, or a button.
    void StartChirp(int seconds) {
        const int64_t now = NowMs();
        chirp_until_ms_ = now + mini::ClampChirpSeconds(seconds) * 1000;
        chirp_next_ms_ = now;
        chirping_ = true;
        WakeScreen();  // also sets the brightness, through ApplyScreen
        display_->SetChirp(true);
        display_->taco().Flash("happy", static_cast<uint32_t>(mini::ClampChirpSeconds(seconds)) * 1000);
        ESP_LOGI(TAG, "find: chiming for %d s", mini::ClampChirpSeconds(seconds));
    }
    // Any task. True when it was sounding.
    bool StopChirp() {
        if (!chirping_.exchange(false)) {
            return false;
        }
        ESP_LOGI(TAG, "find: stopped");
        display_->SetChirp(false);
        display_->taco().Flash("happy", 0);
        MarkBusy();
        ApplyScreen();
        return true;
    }
    // LVGL task, from ScreenTick. One chime every mini::kChirpEveryMs, at the volume the server last set.
    void ChirpTick() {
        if (!chirping_) {
            return;
        }
        const int64_t now = NowMs();
        if (now >= chirp_until_ms_ || off_) {
            StopChirp();
            return;
        }
        if (now >= chirp_next_ms_) {
            chirp_next_ms_ = now + mini::kChirpEveryMs;
            Application::GetInstance().Schedule([]() {
                if (ChimeMayNow()) {
                    Application::GetInstance().PlaySound(Lang::Sounds::OGG_SUCCESS);
                }
            });
        }
    }

    // ---- Games ----
    // Display lock held, either task. A game ended: keep the result until the server has it.
    void OnGameEnded(const mini::GameResult& result) {
        {
            std::lock_guard<std::mutex> lock(game_mutex_);
            game_result_ = result;
            game_pending_ = true;
        }
        // What a game started from the offline menu shows as the best so far. The server keeps the real one.
        auto& best = offline_best_[result.game == mini::GameKind::kSnake ? 0 : 1];
        if (result.score > best) {
            best = result.score;
        }
        Settings("charm", true).SetString("game_res", mini::PackGameResult(result));
        MarkBusy();
        FlushGameResult(true);
    }
    // Any task. Sends the kept result if the line is open. open_line: if it is closed, ask for it to be opened, and
    // the next LineTick sends the result. The check and the send run together on the main task, where the line
    // is opened and closed, so the result is sent once and never into a closed line.
    void FlushGameResult(bool open_line) {
        {
            std::lock_guard<std::mutex> lock(game_mutex_);
            if (!game_pending_) {
                return;
            }
        }
        Application::GetInstance().Schedule([this, open_line]() {
            auto& app = Application::GetInstance();
            if (!app.LineOpen()) {
                if (open_line) {
                    app.StayConnected();
                }
                return;
            }
            mini::GameResult result;
            {
                std::lock_guard<std::mutex> lock(game_mutex_);
                if (!game_pending_) {
                    return;
                }
                game_pending_ = false;
                result = game_result_;
            }
            Settings("charm", true).EraseKey("game_res");
            cJSON* params = cJSON_CreateObject();
            cJSON_AddStringToObject(params, "game", mini::GameName(result.game));
            cJSON_AddStringToObject(params, "state", "ended");
            cJSON_AddNumberToObject(params, "score", result.score);
            cJSON_AddNumberToObject(params, "seconds", result.seconds);
            cJSON_AddStringToObject(params, "why", mini::GameWhyName(result.why));
            SendNote("notifications/game", params);
        });
    }

    // ---- The visual timer ----
    // Display lock held, either task. A timer ended: keep the result until the server has it.
    void OnTimerEnded(const mini::TimerResult& result) {
        if (result.id == mini::kOfflineTimerId) {
            MarkBusy();
            return;  // started from the offline menu: the server never made it, and is not told
        }
        {
            std::lock_guard<std::mutex> lock(timer_mutex_);
            timer_result_ = result;
            timer_pending_ = true;
        }
        {
            Settings settings("charm", true);
            settings.SetString("timer_res", mini::PackTimerResult(result));
            settings.EraseKey("timer_run");
        }
        MarkBusy();
        FlushTimerResult(true);
    }
    // Any task. The same care as FlushGameResult: sent once, and never into a closed line.
    void FlushTimerResult(bool open_line) {
        {
            std::lock_guard<std::mutex> lock(timer_mutex_);
            if (!timer_pending_) {
                return;
            }
        }
        Application::GetInstance().Schedule([this, open_line]() {
            auto& app = Application::GetInstance();
            if (!app.LineOpen()) {
                if (open_line) {
                    app.StayConnected();
                }
                return;
            }
            mini::TimerResult result;
            {
                std::lock_guard<std::mutex> lock(timer_mutex_);
                if (!timer_pending_) {
                    return;
                }
                timer_pending_ = false;
                result = timer_result_;
            }
            Settings("charm", true).EraseKey("timer_res");
            cJSON* params = cJSON_CreateObject();
            cJSON_AddStringToObject(params, "id", result.id.c_str());
            cJSON_AddStringToObject(params, "state", mini::TimerStateName(result));
            if (!result.done) {
                cJSON_AddStringToObject(params, "why", mini::TimerWhyName(result.why));
            }
            SendNote("notifications/timer", params);
        });
    }

    // Any task. The follow-up window's length: 0 is off, 3 to 8 seconds. save: keep it across restarts.
    void SetFollowSeconds(int seconds, bool save) {
        seconds = mini::FollowSeconds(seconds);
        {
            std::lock_guard<std::mutex> lock(follow_mutex_);
            follow_.SetSeconds(seconds);
        }
        if (follow_seconds_.exchange(seconds) != seconds && save) {
            Settings("charm", true).SetInt("followup", seconds);
            ESP_LOGI(TAG, "follow-up window: %d s", seconds);
        }
    }

    // ---- Ears off ----
    // Any task. May the microphone open? Every way to start listening asks here first.
    bool EarsOn() const { return mini::MicMayOpen(muted_, off_); }
    // Any task. Someone tried to talk with the ears off: show why nothing happened.
    void EarsOffNudge() {
        if (muted_ && !off_) {
            display_->mute().Nudge();
        }
    }
    // Any task. Shuts or opens the ears. at_mini: the switch on the screen did it, so the server is told.
    void SetMuted(bool muted, bool at_mini) {
        bool changed = muted_.exchange(muted) != muted;
        if (muted) {
            display_->walkie().Abort();  // ears off during a call ends it, and the server is told
        }
        // The microphone first. This also ends a question that is being heard.
        Application::GetInstance().SetMicMuted(muted);
        if (muted) {
            esp_timer_stop(hold_timer_);  // no more "the button is held" notes
            display_->wifi().OnMuted();   // a spoken Wi-Fi password stops too
        }
        if (changed) {
            Settings("charm", true).SetBool("muted", muted);
            ESP_LOGI(TAG, "ears %s (%s)", muted ? "off" : "on", at_mini ? "the switch" : "the server");
        }
        display_->mute().Set(muted, changed && !off_);
        if (!changed) {
            return;
        }
        MarkBusy();
        if (at_mini) {
            Application::GetInstance().Schedule([]() {
                auto& app = Application::GetInstance();
                if (app.GetDeviceState() == kDeviceStateIdle) {
                    app.PlaySound(Lang::Sounds::OGG_POPUP);
                }
            });
            mute_note_owed_ = true;
            FlushMuteNote(true);
        }
    }
    // Any task. Tells the server how the switch stands now, once the line is open.
    void FlushMuteNote(bool open_line) {
        if (!mute_note_owed_) {
            return;
        }
        Application::GetInstance().Schedule([this, open_line]() {
            auto& app = Application::GetInstance();
            if (!app.LineOpen()) {
                if (open_line) {
                    app.StayConnected();
                }
                return;
            }
            if (!mute_note_owed_.exchange(false)) {
                return;
            }
            cJSON* params = cJSON_CreateObject();
            cJSON_AddBoolToObject(params, "muted", muted_.load());
            SendNote("notifications/mute", params);
        });
    }

    // ---- The walkie-talkie ----
    // Display lock held, either task. Opens or shuts the microphone for a call, the way a held question does:
    // the usual "listen start" in manual mode, sound, and "listen stop". The server knows this Mini is in a call
    // and sends the sound to the friend. No "the button is held" notes are sent.
    // Opening is queued behind the "talk_start" note, which the caller has just queued, so the server hears
    // "talk_start" first. Shutting is done before "talk_stop" is queued: the main task stops listening before it
    // runs its queue, so the server hears "listen stop" first.
    void WalkieMic(bool open) {
        auto& app = Application::GetInstance();
        walkie_mic_ = open;
        if (!open) {
            app.StopListening();
            return;
        }
        MarkBusy();
        app.Schedule([this]() {
            auto& app = Application::GetInstance();
            // Only from idle. From "speaking" this would cut the voice that is playing, and tell the server to
            // stop it. Let go already, or ears off: nothing opens.
            if (walkie_mic_ && EarsOn() && app.GetDeviceState() == kDeviceStateIdle) {
                app.StartListening();
            }
        });
    }
    // Any task. What stands in the way of a call showing on this Mini right now.
    mini::WalkieBlock WalkieBlockNow() {
        DeviceState state = Application::GetInstance().GetDeviceState();
        mini::WalkieBlock block;
        block.off = off_;
        block.muted = muted_;
        block.not_ready = state != kDeviceStateIdle && state != kDeviceStateSpeaking &&
                          state != kDeviceStateListening && state != kDeviceStateConnecting;
        DisplayLockGuard lock(display_);
        block.alarm = alarm_.showing();
        block.game = display_->game().showing();
        block.wifi_open = display_->wifi().IsOpen();
        return block;
    }
    // Main task. A call has just taken the screen: Find my Taco stops, and a question being asked ends here and
    // goes to Taco as it is.
    void WalkieTookScreen() {
        StopChirp();
        auto& app = Application::GetInstance();
        if (app.GetDeviceState() == kDeviceStateListening) {
            esp_timer_stop(hold_timer_);
            app.StopListening();
        }
    }

    void InitializeSpi() {
        spi_bus_config_t buscfg = {};
        buscfg.sclk_io_num = EXAMPLE_PIN_NUM_LCD_PCLK;
        buscfg.data0_io_num = EXAMPLE_PIN_NUM_LCD_DATA0;
        buscfg.data1_io_num = EXAMPLE_PIN_NUM_LCD_DATA1;
        buscfg.data2_io_num = EXAMPLE_PIN_NUM_LCD_DATA2;
        buscfg.data3_io_num = EXAMPLE_PIN_NUM_LCD_DATA3;
        buscfg.max_transfer_sz = DISPLAY_WIDTH*  DISPLAY_HEIGHT*  sizeof(uint16_t);
        buscfg.flags = SPICOMMON_BUSFLAG_QUAD;
        ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

    // Mini Taco: hold the side button to talk and let go to send. The server answers when the button is let go.
    // Main task or a button's task. The start of a held question.
    void StartHoldTalk() {
        auto& app = Application::GetInstance();
        // During a call BOOT is the big button on the screen: hold to talk to the friend. While a call rings or
        // is being made it does nothing. It never starts a question for Taco.
        if (display_->walkie().showing()) {
            boot_walkie_ = true;
            display_->walkie().TalkKey(true);
            return;
        }
        if (OfflineMenu()) {
            MarkBusy();
            return;  // offline: nothing can listen, and the button opens the menu of what still works
        }
        if (!EarsOn()) {
            EarsOffNudge();  // ears off: the button does not open the microphone
            return;
        }
        MarkBusy();
        {
            // A follow-up window that is up becomes an ordinary held question.
            std::lock_guard<std::mutex> lock(follow_mutex_);
            if (follow_.OnButton()) {
                app.PromoteFollowUp();
            }
        }
        app.SendMcpMessage("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/hold\",\"params\":{}}");
        app.StartListening();
        esp_timer_stop(hold_timer_);
        esp_timer_start_periodic(hold_timer_, kHoldNoteUs);
    }
    void StopHoldTalk() {
        if (boot_walkie_.exchange(false)) {
            display_->walkie().TalkKey(false);
            return;
        }
        esp_timer_stop(hold_timer_);
        Application::GetInstance().StopListening();
    }

    // Call once. A board with a volume button (mini_layout::kHasVolumeButton) talks from
    // the moment BOOT goes down. A board without one waits mini::kBootHoldMs first: let go before that and the press
    // was a click, which is one step of the volume.
    void InitializeBootButton() {
        if (!mini_layout::kHasVolumeButton) {
            esp_timer_create_args_t args = {};
            args.callback = [](void* arg) {
                auto self = static_cast<MiniTacoBoard*>(arg);
                // The lock is held while talking starts, so letting go at the same moment cannot stop it first.
                std::lock_guard<std::mutex> lock(self->boot_key_mutex_);
                if (self->boot_key_.Tick(NowMs()) == mini::BootKey::Do::kTalkStart) {
                    self->StartHoldTalk();
                }
            };
            args.arg = this;
            args.name = "mini_boot_hold";
            ESP_ERROR_CHECK(esp_timer_create(&args, &boot_hold_timer_));
        }
        boot_button_.OnPressDown([this]() {
            auto& app = Application::GetInstance();
            // A press that lights a dark screen does only that, and so does letting go of it.
            boot_swallowed_ = WakeByButton();
            if (boot_swallowed_) {
                return;
            }
            // While a game has the screen BOOT never talks and never steps the volume. It turns the piece in
            // Taco Stack, the moment it goes down.
            if (display_->game().showing()) {
                boot_swallowed_ = true;
                display_->game().TurnKey();
                return;
            }
            if (app.GetDeviceState() == kDeviceStateStarting &&
                (mini_layout::kHasVolumeButton || LinkNow(kDeviceStateStarting) == mini::Link::kOnline)) {
                // Still looking for Wi-Fi: the press opens the Mini's own Wi-Fi screen. It used to start the
                // phone setup page, which Mini builds no longer have.
                // A board whose BOOT is also its volume keeps it as the volume once the Mini counts as offline:
                // a click is one step, a hold opens the offline menu, and the menu has the Wi-Fi screen.
                boot_swallowed_ = true;
                display_->wifi().Open("Pick a network", false);
                return;
            }
            if (mini_layout::kHasVolumeButton) {
                StartHoldTalk();
                return;
            }
            MarkBusy();
            {
                std::lock_guard<std::mutex> lock(boot_key_mutex_);
                boot_key_.Down(NowMs());
            }
            esp_timer_stop(boot_hold_timer_);
            // A few milliseconds over, so the timer never fires a moment before the hold counts.
            esp_timer_start_once(boot_hold_timer_, (mini::kBootHoldMs + 5) * 1000);
        });
        boot_button_.OnPressUp([this]() {
            if (boot_swallowed_.exchange(false)) {
                return;
            }
            if (mini_layout::kHasVolumeButton) {
                StopHoldTalk();
                return;
            }
            esp_timer_stop(boot_hold_timer_);
            mini::BootKey::Do what;
            {
                std::lock_guard<std::mutex> lock(boot_key_mutex_);
                what = boot_key_.Up(NowMs());
                if (what == mini::BootKey::Do::kTalkStop) {
                    StopHoldTalk();
                }
            }
            if (what == mini::BootKey::Do::kVolume) {
                VolumeStep();
            }
        });
    }

    // Mini Taco: one step of the volume. Each press is one step louder, and from the loudest it goes back round to
    // the quietest. The server keeps the volume, inside what the grown-up allows, so the press goes there and the
    // new volume comes back through the volume tool. The caller has already let the press wake a dark screen.
    void VolumeStep() {
        auto& app = Application::GetInstance();
        DeviceState state = app.GetDeviceState();
        if (LinkNow(state) != mini::Link::kOnline) {
            OfflineVolumeStep();  // no server to keep the volume: the Mini steps it itself
            return;
        }
        if (state != kDeviceStateIdle && state != kDeviceStateSpeaking && state != kDeviceStateListening) {
            return;  // starting, setting up Wi-Fi, pairing or updating
        }
        MarkBusy();
        // The bars show at once, so a press is never silent. How many are lit follows when the server answers.
        ShowVolume(kVolumePressMs);
        app.StayConnected();  // if the line had closed, open it first: both run in order on the main task
        app.SendMcpMessage("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/volume\",\"params\":{}}");
        esp_timer_stop(volume_beep_timer_);
        esp_timer_start_once(volume_beep_timer_, 700 * 1000);
    }
    // A click of a volume button of its own.
    void OnVolumeClick() {
        if (WakeByButton()) {
            return;  // the screen was dark: this press lit it and does not change the volume
        }
        VolumeStep();
    }


    // Mini Taco: PWR is read from the power chip's own key reports (KeyTick, "chip"). A board that also has PWR on
    // a pin of its own (the 2.16, pin 16) reads that too ("pin"), because nobody has measured which works there.
    // Whichever sees the press first acts, and the other is ignored.
    void OnPwrClick(const char* via) {
        int64_t now = esp_timer_get_time() / 1000;
        if (now - pwr_click_ms_ < 700 || now - pwr_hold_ms_ < 3000) {
            return;
        }
        pwr_click_ms_ = now;
        ESP_LOGI(TAG, "PWR pressed (%s)", via);
        ButtonNote("pwr", via);
        if (!WakeByButton()) {
            MarkBusy();  // awake already: the press only restarts the idle minute
        }
    }
    void OnPwrHold(const char* via) {
        int64_t now = esp_timer_get_time() / 1000;
        if (now - pwr_hold_ms_ < 3000) {
            return;
        }
        pwr_hold_ms_ = now;
        ESP_LOGI(TAG, "PWR held (%s)", via);
        ButtonNote("pwr_hold", via);
        if (WakeByButton()) {
            return;  // the screen was dark: this hold lit it, and the next one says goodbye
        }
        if (display_->game().showing()) {
            display_->game().Stop(mini::GameWhy::kQuit);  // a hold during a game leaves the game, and only that
            return;
        }
        Application::GetInstance().Schedule([this]() {
            auto& app = Application::GetInstance();
            display_->walkie().Abort();  // a call ends here, and the server is told before the line closes
            if (app.GetDeviceState() == kDeviceStateSpeaking) {
                app.AbortSpeaking(kAbortReasonNone);
            } else if (app.GetDeviceState() == kDeviceStateListening) {
                app.StopListening();
            }
            // A timer ends here, before the power can go, so its result is kept for the server.
            display_->timer().Cancel(mini::TimerWhy::kInterrupted);
            display_->SetChatMessage("system", "Goodbye!");
            vTaskDelay(pdMS_TO_TICKS(900));
            display_->SetChatMessage("system", "");
            if (pmic_->IsDischarging()) {
                pmic_->PowerOff();
                vTaskDelay(pdMS_TO_TICKS(1500));  // still here: the power chip kept the Mini on
            }
            SwitchOff();
        });
    }
    // Main task. "Off" while the power stays on: dark, deaf, and off the line. This is not the screen's sleep.
    void SwitchOff() {
        ESP_LOGI(TAG, "off until a side button");
        off_ = true;
        StopChirp();
        display_->game().Stop(mini::GameWhy::kInterrupted);
        display_->hop().Stop(mini::HopWhy::kInterrupted);
        display_->offline().Close();
        display_->timer().Cancel(mini::TimerWhy::kInterrupted);
        display_->walkie().Abort();
        Application::GetInstance().RestWhenIdle();
        ApplyScreen();
    }
    // Any task. Back from "off", with the screen lit and its idle minute starting now.
    void SwitchOn() {
        if (!off_.exchange(false)) {
            return;
        }
        ESP_LOGI(TAG, "on again");
        {
            std::lock_guard<std::mutex> lock(sleep_mutex_);
            sleep_.Start(NowMs());
        }
        Application::GetInstance().Schedule([this]() {
            ApplyScreen();
            power_save_timer_->WakeUp();
        });
    }
    // Any task. The volume bars, as the server last gave them, or worked out from the volume number until it has.
    void ShowVolume(uint32_t ms) {
        int count = volume_count_, level = volume_level_;
        if (!server_bars_) {
            count = mini::kVolumeBars;
            level = mini::BarsFromVolume(GetAudioCodec()->output_volume(), count);
        }
        display_->ShowVolume(level, count, ms);
    }
    // LVGL task, a few times a second: what the power chip saw on its PWR key since the last look.
    void KeyTick() {
        uint8_t seen = 0;
        if (!key_ok_ || !key_i2c_.Read(0x49, &seen, 1) || (seen & 0x0C) == 0) {
            return;
        }
        key_i2c_.Write(0x49, static_cast<uint8_t>(seen & 0x0F));  // written back, the bits clear
        if (seen & 0x04) {
            OnPwrHold("chip");
        } else {
            OnPwrClick("chip");
        }
    }
    // Tells the server which button was seen and how, so its log shows what this board's buttons really do.
    void ButtonNote(const char* name, const char* via) {
        cJSON* params = cJSON_CreateObject();
        cJSON_AddStringToObject(params, "name", name);
        cJSON_AddStringToObject(params, "via", via);
        SendNote("notifications/button", params);
    }

    // Mini Taco: a tap on the taco starts a question, and the server ends it after a pause. A tap while he listens
    // sends the question now, and a tap while he talks stops him.
    void OnTacoTap() {
        auto& app = Application::GetInstance();
        if (!ScreenLit() || display_->game().showing() || display_->walkie().showing()) {
            // The dark and dim screens' covers, the game, and a call take every touch first: a second lock on the
            // door. A call never lets a question for Taco begin.
            return;
        }
        MarkBusy();
        HandUsed();
        if (OfflineMenu()) {
            return;  // offline: a tap opens the menu of what still works, and nothing tries to listen
        }
        mini::FollowUp::Tap follow_tap;
        {
            std::lock_guard<std::mutex> lock(follow_mutex_);
            follow_tap = follow_.OnTap();
        }
        switch (app.GetDeviceState()) {
            case kDeviceStateIdle:
                if (!EarsOn()) {
                    EarsOffNudge();  // ears off: a tap does not open the microphone
                    break;
                }
                app.StartListening();
                break;
            case kDeviceStateListening:
                if (follow_tap == mini::FollowUp::Tap::kPromote) {
                    // A tap in an empty follow-up window is an ordinary question: he goes on listening.
                    app.PromoteFollowUp();
                    break;
                }
                app.StopListening();
                break;
            case kDeviceStateSpeaking:
                app.Schedule([]() { Application::GetInstance().AbortSpeaking(kAbortReasonNone); });
                break;
            default:
                break;
        }
    }

    // Mini Taco: the motion chip and the clock chip. Both are allowed to be missing.
    void InitializeMotionAndAlarm() {
        motion_.Begin(i2c_bus_, display_, {
            .shake = [this]() {
                // Not while the screen is dark: a Mini in a pocket or a bag is shaken all day.
                if (off_ || ScreenAsleep() || Application::GetInstance().GetDeviceState() != kDeviceStateIdle) {
                    return;
                }
                // On a dim screen he still gets dizzy, but the shake does not count as use and does not brighten
                // the screen, for the same reason.
                // Nor on a screen that a lift lit and nobody has touched since: that may be a pocket too.
                if (ScreenLit() && !lift_lit_) {
                    MarkBusy();
                }
                display_->taco().Flash("silly", kDizzyMs);  // "silly" is his dizzy face
            },
            // Being picked up does nothing. It used to brighten a dimmed screen, but movement must not light a
            // sleeping one: a Mini riding in a pocket moves all the time.
            .pickup = nullptr,
            .face_down = [this](bool down) {
                // Nearly dark while it lies on its screen, and back when it is turned over. A dark screen stays
                // dark either way, and a dim one goes back to dim.
                face_down_ = down;
                display_->SetFaceDown(down);
                if (down) {
                    display_->game().Stop(mini::GameWhy::kInterrupted);
                }
                if (!alarm_.showing()) {
                    ApplyScreen();
                }
            },
            .lean = [this](int deg) { display_->taco().Lean(deg); },
            .lift = [this]() { OnLift(); },
            .hop = [this](float g, int64_t now_ms) { display_->hop().Feed(g, now_ms); },
        });
        motion_.SetLift(lift_on_);
        alarm_.Begin(i2c_bus_, display_, {
            .light = [this](int percent) {
                // LVGL task. The alarm switches on a Mini that was "off" on its charger, and lights a dim or dark screen.
                off_ = false;
                {
                    std::lock_guard<std::mutex> lock(sleep_mutex_);
                    sleep_.Attention(NowMs());
                }
                if (display_->dark() || display_->dim()) {
                    ApplyScreen();
                }
                power_save_timer_->WakeUp();
                if (GetBacklight()->brightness() != percent) {
                    GetBacklight()->SetBrightness(static_cast<uint8_t>(percent));
                }
            },
            .done = [this]() {
                MarkBusy();
                ApplyScreen();  // back to the usual brightness
            },
            // At rest, and also on a Mini that never got online: the alarm needs no network.
            .ring = []() {
                Application::GetInstance().Schedule([]() {
                    if (ChimeMayNow()) {
                        Application::GetInstance().PlaySound(Lang::Sounds::OGG_SUCCESS);
                    }
                });
            },
        });
    }

    // A choice on a story picture was tapped. The server makes it the child's next turn.
    void OnStoryChoice(const std::string& id, int choice) {
        MarkBusy();
        cJSON* params = cJSON_CreateObject();
        cJSON_AddStringToObject(params, "id", id.c_str());
        cJSON_AddNumberToObject(params, "choice", choice);
        SendNote("notifications/story_choice", params);
    }

    // A card was answered on the screen. The server decides what the answer does.
    void OnCardAnswer(const std::string& id, const char* answer, bool read) {
        MarkBusy();
        cJSON* params = cJSON_CreateObject();
        cJSON_AddStringToObject(params, "id", id.c_str());
        cJSON_AddStringToObject(params, "answer", answer);
        cJSON_AddBoolToObject(params, "read", read);
        SendNote("notifications/card", params);
    }

    // Its own function, so its many properties do not sit in InitializeTools' stack frame.
    __attribute__((noinline)) void AddInterruptTool(McpServer& mcp_server) {
        // The numbers are the server's to tune without a new build. Each has a wide range here and is brought
        // inside its own in mini::BargeTuned. They are not kept: the server sends them each time it connects.
        const mini::BargeTuning d;
        const struct { const char* name; int start, lo, hi; } numbers[] = {
            {"min_db", d.min_db, -200, 200}, {"over_db", d.over_db, -200, 200},
            {"sustain_ms", d.sustain_ms, 0, 100000}, {"gap_ms", d.gap_ms, 0, 100000}, {"settle_ms", d.settle_ms, 0, 100000},
            {"leak_start_db", d.leak_start_db, -200, 200}, {"leak_rise", d.leak_rise, -200, 200},
            {"leak_fall", d.leak_fall, -200, 200}, {"leak_floor_db", d.leak_floor_db, -200, 200},
        };
        // Added one at a time: ten properties built in one expression need more stack than a function may have.
        PropertyList list;
        list.AddProperty(Property("on", kPropertyTypeBoolean));
        for (const auto& n : numbers) {
            list.AddProperty(Property(n.name, kPropertyTypeInteger, n.start, n.lo, n.hi));
        }
        list.AddProperty(Property("vad", kPropertyTypeBoolean, d.need_vad));
        mcp_server.AddTool("self.interrupt.set",
            "Switch voice interrupt on or off: while Taco talks the Mini listens, and a child who starts talking "
            "stops him. on is kept across restarts. The other numbers tune the decision until the next restart: "
            "min_db and over_db (how loud a voice must be, and how far above Taco's own leftover voice), "
            "sustain_ms and gap_ms (how long, and the longest gap), settle_ms, vad (the voice detector must agree), "
            "leak_start_db, leak_rise, leak_fall, leak_floor_db. One left out goes back to its starting value.",
            list,
            [this](const PropertyList& properties) {
                bool on = properties["on"].value<bool>();
                if (interrupt_on_.exchange(on) != on) {
                    Settings("charm", true).SetBool("interrupt", on);
                    ESP_LOGI(TAG, "voice interrupt %s", on ? "on" : "off");
                }
                mini::BargeTuning t;
                t.min_db = properties["min_db"].value<int>();
                t.over_db = properties["over_db"].value<int>();
                t.sustain_ms = properties["sustain_ms"].value<int>();
                t.gap_ms = properties["gap_ms"].value<int>();
                t.settle_ms = properties["settle_ms"].value<int>();
                t.need_vad = properties["vad"].value<bool>();
                t.leak_start_db = properties["leak_start_db"].value<int>();
                t.leak_rise = properties["leak_rise"].value<int>();
                t.leak_fall = properties["leak_fall"].value<int>();
                t.leak_floor_db = properties["leak_floor_db"].value<int>();
                std::lock_guard<std::mutex> lock(barge_mutex_);
                barge_.Tune(t);
                const mini::BargeTuning& u = barge_.tuning();
                ESP_LOGI(TAG, "voice interrupt numbers: min %d dB, over %d dB, sustain %d ms, gap %d ms, settle %d ms, vad %d, leak start %d rise %d fall %d floor %d",
                         u.min_db, u.over_db, u.sustain_ms, u.gap_ms, u.settle_ms, u.need_vad ? 1 : 0, u.leak_start_db, u.leak_rise, u.leak_fall, u.leak_floor_db);
                return true;
            });
    }

    // The stored "hmm" and the hop counter. Their own function, for the same reason.
    __attribute__((noinline)) void AddHmmAndHopTools(McpServer& mcp_server) {
        mcp_server.AddTool("self.hmm.set",
            "Switch the Mini's own short \"hmm\" on or off: a soft stored hum (not Taco's voice) the moment a question "
            "ends, before the answer arrives. Not kept: it is off after every restart.",
            PropertyList({Property("on", kPropertyTypeBoolean)}),
            [this](const PropertyList& properties) {
                bool on = properties["on"].value<bool>();
                if (hmm_on_.exchange(on) != on) {
                    ESP_LOGI(TAG, "hmm %s", on ? "on" : "off");
                }
                return true;
            });
        mcp_server.AddTool("self.hop.start",
            "Count hops now: the Mini shows a big number and counts each hop from its motion chip until target hops "
            "or seconds have passed, the X or a side button. notifications/hop tells how it ended, once.",
            PropertyList({Property("target", kPropertyTypeInteger, mini::kHopMinTarget, mini::kHopMaxTarget),
                          Property("seconds", kPropertyTypeInteger, mini::kHopMinSeconds, mini::kHopMaxSeconds)}),
            [this](const PropertyList& properties) -> ToolResult {
                DeviceState state = Application::GetInstance().GetDeviceState();
                mini::HopBlock block;
                block.off = off_;
                block.not_ready = state != kDeviceStateIdle && state != kDeviceStateSpeaking &&
                                  state != kDeviceStateListening && state != kDeviceStateConnecting;
                block.no_motion = !motion_.working();
                {
                    DisplayLockGuard lock(display_);
                    block.call = display_->walkie().active() || display_->walkie().showing();
                    block.alarm = alarm_.showing();
                    block.wifi_open = display_->wifi().IsOpen();
                    block.game = display_->game().showing();
                    block.card = display_->cards().Showing();
                }
                if (const char* why = mini::WhyNoHop(block)) {
                    return std::unexpected(std::string(why));
                }
                StopChirp();
                WakeScreen();
                display_->offline().Close();
                display_->timer().Cancel(mini::TimerWhy::kInterrupted);  // a count takes the screen from a timer
                display_->hop().Start(properties["target"].value<int>(), properties["seconds"].value<int>());
                return true;
            });
        mcp_server.AddTool("self.hop.stop",
            "End the hop count now. notifications/hop says \"interrupted\". True even when none runs.",
            PropertyList(), [this](const PropertyList& properties) {
                display_->hop().Stop(mini::HopWhy::kInterrupted);
                return true;
            });
    }

    // Takes params.
    void SendNote(const char* method, cJSON* params) {
        cJSON* note = cJSON_CreateObject();
        cJSON_AddStringToObject(note, "jsonrpc", "2.0");
        cJSON_AddStringToObject(note, "method", method);
        cJSON_AddItemToObject(note, "params", params);
        char* text = cJSON_PrintUnformatted(note);
        cJSON_Delete(note);
        if (text == nullptr) {
            return;
        }
        auto& app = Application::GetInstance();
        app.StayConnected();  // if the line had closed, open it first: both run in order on the main task
        app.SendMcpMessage(text);
        cJSON_free(text);
    }

    // The board has made the panel. This makes the Mini's screen on it. offset_x is where the panel's first visible
    // column sits in its memory (0 on most; one of the 1.8 boards starts at 16).
    void AttachDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel, int offset_x, int offset_y) {
        display_ = new MiniDisplay(panel_io, panel,
                                        DISPLAY_WIDTH, DISPLAY_HEIGHT, offset_x, offset_y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
        display_->taco().OnTap([this]() { OnTacoTap(); });
        display_->OnDimTouch([this]() { OnScreenTouch(); });
        display_->OnCardAnswer([this](const std::string& id, const char* answer, bool read) { OnCardAnswer(id, answer, read); });
        display_->SetStoryHooks([this](const std::string& id, int choice) { OnStoryChoice(id, choice); }, [this]() { OnTacoTap(); });
        display_->SetWifiHooks({
            .busy = [this]() { MarkBusy(); },
            // Ears off: the Wi-Fi screen does not hear a password either.
            .muted = [this]() { return !EarsOn(); },
            // Hearing a password needs the server, so the Mini must be idle and online.
            .listen_start = [this]() {
                auto& app = Application::GetInstance();
                if (!EarsOn() || app.GetDeviceState() != kDeviceStateIdle || !WifiManager::GetInstance().IsConnected() ||
                    display_->walkie().showing()) {
                    return false;
                }
                MarkBusy();
                app.SendMcpMessage(kDictateStartNote);
                app.StartListening();
                return true;
            },
            .listen_stop = []() {
                auto& app = Application::GetInstance();
                DeviceState state = app.GetDeviceState();
                if (state == kDeviceStateListening || state == kDeviceStateConnecting) {
                    app.StopListening();
                }
            },
        });
        portal_.Begin(&display_->wifi(), {
            .busy = [this]() { MarkBusy(); },
            .other_wifi = [this](const std::string& ssid, bool show_list) { LeavePortalNetwork(ssid, show_list); },
        });
        display_->OnChirpTouch([this]() { StopChirp(); });
        display_->SetTimerHooks({
            .result = [this](const mini::TimerResult& result) { OnTimerEnded(result); },
            // The chime plays at the volume in use, and never over Taco's voice. Offline too.
            .chime = []() {
                Application::GetInstance().Schedule([]() {
                    if (ChimeMayNow()) {
                        Application::GetInstance().PlaySound(Lang::Sounds::OGG_SUCCESS);
                    }
                });
            },
            .attention = [this]() { WakeScreen(); },
            .busy = [this]() { MarkBusy(); },
            .taco_scale = nullptr,  // the display fills these two in
            .happy = nullptr,
        });
        display_->SetMuteHooks({
            .flip = [this](bool muted) { SetMuted(muted, true); },
            .busy = [this]() { MarkBusy(); },
        });
        display_->SetWalkieHooks({
            .event = [this](const std::string& id, mini::WalkieEvent event) {
                cJSON* params = cJSON_CreateObject();
                cJSON_AddStringToObject(params, "id", id.c_str());
                cJSON_AddStringToObject(params, "event", mini::WalkieEventName(event));
                SendNote("notifications/walkie", params);
            },
            .mic = [this](bool open) { WalkieMic(open); },
            // A live call: the application keeps the microphone open under the echo canceller while the friend's
            // voice plays, and holds its sound back while the big button is held.
            .live = [this](bool on) {
                if (on) MarkBusy();
                Application::GetInstance().SetLiveCall(on);
            },
            .live_mute = [](bool muted) { Application::GetInstance().SetLiveMuted(muted); },
            // The ring is the chime the timer uses, at the volume in use, and never over a voice.
            .chime = []() {
                Application::GetInstance().Schedule([]() {
                    auto& app = Application::GetInstance();
                    if (app.GetDeviceState() == kDeviceStateIdle) {
                        app.PlaySound(Lang::Sounds::OGG_SUCCESS);
                    }
                });
            },
            .attention = [this]() { WakeScreen(); },
            .busy = [this]() { MarkBusy(); },
            .ears_on = [this]() { return EarsOn(); },
            .ears_nudge = [this]() { EarsOffNudge(); },
            // A friend's voice arrives the way Taco's does, so "speaking" is all the Mini knows of it.
            .playing = []() { return Application::GetInstance().GetDeviceState() == kDeviceStateSpeaking; },
            // The line is opened and closed on the main task, so that is where it is asked about.
            .check_line = [this]() {
                Application::GetInstance().Schedule([this]() {
                    if (!Application::GetInstance().LineOpen()) {
                        display_->walkie().LineLost();
                    }
                });
            },
            .taco_scale = nullptr,  // the display fills these four in
            .happy = nullptr,
            .covered = nullptr,
            .window_ok = nullptr,
        });
        display_->SetGameHooks({
            .tilt = [this](float* right, float* down) { return motion_.Tilt(right, down); },
            .showing = [this](bool on) { motion_.SetGame(on); },
            .busy = [this]() { MarkBusy(); },
            .started = [this](mini::GameKind game) {
                cJSON* params = cJSON_CreateObject();
                cJSON_AddStringToObject(params, "game", mini::GameName(game));
                cJSON_AddStringToObject(params, "state", "started");
                cJSON_AddNumberToObject(params, "score", 0);
                cJSON_AddNumberToObject(params, "seconds", 0);
                SendNote("notifications/game", params);
            },
            .ended = [this](const mini::GameResult& result) { OnGameEnded(result); },
            .chime = [](bool best) {
                Application::GetInstance().Schedule([best]() {
                    if (ChimeMayNow()) {
                        Application::GetInstance().PlaySound(best ? Lang::Sounds::OGG_SUCCESS : Lang::Sounds::OGG_POPUP);
                    }
                });
            },
        });
        display_->SetHopHooks({
            .showing = nullptr,  // the display fills this in
            .counting = [this](bool on) { motion_.SetHop(on); },
            .ended = [this](const mini::HopResult& result) { OnHopEnded(result); },
            // One short tick for each hop, at the volume in use.
            .hop = []() {
                Application::GetInstance().Schedule([]() {
                    if (ChimeMayNow()) {
                        Application::GetInstance().PlaySound(Lang::Sounds::OGG_POPUP);
                    }
                });
            },
            .busy = [this]() { MarkBusy(); },
        });
        display_->SetOfflineHooks({
            .busy = [this]() { MarkBusy(); },
            .timer = [this](int minutes) { StartOfflineTimer(minutes); },
            .game = [this](mini::GameKind kind) { StartOfflineGame(kind); },
            .wifi = [this]() { display_->wifi().Open(); },
            .can_play = [this]() { return motion_.working(); },
        });
        backlight_ = new MiniBacklight(panel_io);
        backlight_->RestoreBrightness();
    }

    // The board has made its touch chip's driver. This hands it to the screen.
    void AttachTouch(esp_lcd_touch_handle_t tp) {
        const lvgl_port_touch_cfg_t touch_cfg = {
            .disp = lv_display_get_default(),
            .handle = tp,
        };
        lv_indev_t* indev = lvgl_port_add_touch(&touch_cfg);
        ESP_LOGI(TAG, "Touch panel initialized successfully");
#if MINI_TOUCH_DOT
        display_->WatchTouch(indev);
#else
        (void)indev;
#endif
    }

    // 初始化工具
    void InitializeTools() {
        auto &mcp_server = McpServer::GetInstance();
        // Mini Taco: there is no phone setup page in this build, and so no tool that starts one.

        // Mini Taco: the server's own tools. Claude is never given these; the Taco server calls them itself.
        mcp_server.AddTool("self.card.show",
            "Show a card on the screen. kind is \"confirm\" (Yes or No) or \"checkin\" (OK).",
            PropertyList({Property("id", kPropertyTypeString), Property("kind", kPropertyTypeString),
                          Property("title", kPropertyTypeString), Property("body", kPropertyTypeString)}),
            [this](const PropertyList& properties) {
                // A new card lights a sleeping screen. The server sends every waiting card again each time the line
                // reopens, and one the Mini has had before leaves the screen as it is.
                bool fresh;
                {
                    std::lock_guard<std::mutex> lock(sleep_mutex_);
                    fresh = seen_cards_.Add(properties["id"].value<std::string>());
                }
                if (fresh) {
                    WakeScreen();
                }
                display_->game().Stop(mini::GameWhy::kInterrupted);  // a card that needs an answer comes first
                display_->cards().Show({properties["id"].value<std::string>(), properties["kind"].value<std::string>(),
                                        properties["title"].value<std::string>(), properties["body"].value<std::string>()});
                return true;
            });
        mcp_server.AddTool("self.card.clear",
            "Take a card off the screen by its id. The id \"*\" takes every card away.",
            PropertyList({Property("id", kPropertyTypeString)}),
            [this](const PropertyList& properties) {
                display_->cards().Clear(properties["id"].value<std::string>());
                return true;
            });
        // Mini Taco: Wi-Fi. The admin page reads the names of the saved networks, adds one before a trip, and
        // forgets one. A saved password never leaves the Mini: there is no tool that returns it.
        mcp_server.AddTool("self.wifi.list",
            "The names of the saved Wi-Fi networks and the one in use. Never a password.",
            PropertyList(), [this](const PropertyList& properties) -> ToolResult {
                auto& wifi = WifiManager::GetInstance();
                auto needs = wifi.GetAuthFailed();
                cJSON* root = cJSON_CreateObject();
                cJSON_AddStringToObject(root, "current", wifi.IsConnected() ? wifi.GetSsid().c_str() : "");
                cJSON* saved = cJSON_AddArrayToObject(root, "saved");
                for (const auto& item : SsidManager::GetInstance().GetSsidList()) {
                    cJSON* one = cJSON_CreateObject();
                    cJSON_AddStringToObject(one, "ssid", item.ssid.c_str());
                    cJSON_AddBoolToObject(one, "needs_password", std::find(needs.begin(), needs.end(), item.ssid) != needs.end());
                    cJSON_AddItemToArray(saved, one);
                }
                cJSON_AddNumberToObject(root, "max", 10);
                char* text = cJSON_PrintUnformatted(root);
                cJSON_Delete(root);
                std::string result = text != nullptr ? text : "{}";
                cJSON_free(text);
                return result;
            });
        mcp_server.AddTool("self.wifi.add",
            "Save a Wi-Fi network, or change the password of a saved one. An empty password means the network has none.",
            PropertyList({Property("ssid", kPropertyTypeString), Property("password", kPropertyTypeString)}),
            [this](const PropertyList& properties) -> ToolResult {
                auto ssid = properties["ssid"].value<std::string>();
                auto password = properties["password"].value<std::string>();
                if (ssid.empty() || ssid.size() > 32) {
                    return std::unexpected(std::string("A network name is 1 to 32 characters."));
                }
                if (!password.empty() && (password.size() < MiniWifi::kMinPassword || password.size() > MiniWifi::kMaxPassword)) {
                    return std::unexpected(std::string("A Wi-Fi password is 8 to 63 characters."));
                }
                for (unsigned char ch : ssid + password) {
                    if (ch < 0x20 || ch == 0x7f) {
                        return std::unexpected(std::string("That has a character Wi-Fi cannot use."));
                    }
                }
                // A full list is not added to from far away: the network pushed out could be the one at home.
                auto saved = SsidManager::GetInstance().GetSsidList();
                bool known = std::any_of(saved.begin(), saved.end(), [&ssid](const auto& item) { return item.ssid == ssid; });
                if (!known && saved.size() >= 10) {
                    return std::unexpected(std::string("Ten networks are saved. Forget one first."));
                }
                SsidManager::GetInstance().AddSsid(ssid, password);
                return true;
            });
        mcp_server.AddTool("self.wifi.forget",
            "Forget a saved Wi-Fi network by its name.",
            PropertyList({Property("ssid", kPropertyTypeString)}),
            [this](const PropertyList& properties) -> ToolResult {
                MiniPortal::Forget(properties["ssid"].value<std::string>());  // and the tap on its sign-in page
                if (!SsidManager::GetInstance().RemoveSsid(properties["ssid"].value<std::string>())) {
                    return std::unexpected(std::string("That network is not saved."));
                }
                return true;
            });
        // A spoken password: the server says it is listening for one, then sends what it heard.
        mcp_server.AddTool("self.wifi.dictate_ready",
            "The server is ready to hear a spoken Wi-Fi password.",
            PropertyList(), [this](const PropertyList& properties) {
                display_->wifi().OnDictateReady();
                return true;
            });
        mcp_server.AddTool("self.wifi.dictated",
            "The characters heard for a spoken Wi-Fi password, or why none were.",
            PropertyList({Property("text", kPropertyTypeString), Property("error", kPropertyTypeString)}),
            [this](const PropertyList& properties) {
                display_->wifi().OnDictated(properties["text"].value<std::string>(), properties["error"].value<std::string>());
                return true;
            });
        mcp_server.AddTool("self.story.show",
            "Show a story picture. scene is one of: forest, ocean, space, castle, mountain, farm, city, desert, snow, night. a and b are two choices to tap, or both empty.",
            PropertyList({Property("id", kPropertyTypeString), Property("scene", kPropertyTypeString),
                          Property("caption", kPropertyTypeString), Property("a", kPropertyTypeString),
                          Property("b", kPropertyTypeString)}),
            [this](const PropertyList& properties) {
                MarkBusy();
                display_->story().Show(properties["id"].value<std::string>(), properties["scene"].value<std::string>(),
                                       properties["caption"].value<std::string>(), properties["a"].value<std::string>(),
                                       properties["b"].value<std::string>());
                return true;
            });
        mcp_server.AddTool("self.story.clear",
            "Take the story picture off the screen.",
            PropertyList(), [this](const PropertyList& properties) {
                display_->story().Clear();
                return true;
            });
        mcp_server.AddTool("self.taco.set_bedtime",
            "Switch the bedtime look on or off: a warm, dim screen and a sleepy taco.",
            PropertyList({Property("on", kPropertyTypeBoolean)}),
            [this](const PropertyList& properties) {
                if (properties["on"].value<bool>()) {
                    display_->game().Stop(mini::GameWhy::kInterrupted);
                }
                display_->SetBedtime(properties["on"].value<bool>());
                return true;
            });
        mcp_server.AddTool("self.taco.set_motion",
            "Switch shake and tilt play on or off.",
            PropertyList({Property("on", kPropertyTypeBoolean)}),
            [this](const PropertyList& properties) {
                motion_.SetEnabled(properties["on"].value<bool>());
                return true;
            });
        mcp_server.AddTool("self.alarm.set",
            "Set the wake-up alarm, which the device keeps and rings itself. minute is minutes after midnight, days has one bit a day with Sunday as bit 0, and light is the minutes of wake-up light before it.",
            PropertyList({Property("on", kPropertyTypeBoolean), Property("minute", kPropertyTypeInteger, 0, 1439),
                          Property("days", kPropertyTypeInteger, 0, 127), Property("light", kPropertyTypeInteger, 0, 30)}),
            [this](const PropertyList& properties) {
                mini::Alarm alarm;
                alarm.on = properties["on"].value<bool>();
                alarm.minute = properties["minute"].value<int>();
                alarm.days = properties["days"].value<int>();
                alarm.light = properties["light"].value<int>();
                alarm_.Set(alarm);
                return true;
            });
        // The volume as a picture. The server says how many bars to light, because only it knows the loudest a
        // grown-up allows. An older server never calls this, and the bars are then worked out from the volume number.
        mcp_server.AddTool("self.volume.show",
            "The volume as bars on the screen: count bars, with level of them lit. show puts them on the screen now; without it they are kept for the next press of the volume button.",
            PropertyList({Property("level", kPropertyTypeInteger, 0, mini::kVolumeBars), Property("count", kPropertyTypeInteger, 1, mini::kVolumeBars),
                          Property("show", kPropertyTypeBoolean)}),
            [this](const PropertyList& properties) {
                int count = mini::ClampBarCount(properties["count"].value<int>());
                volume_count_ = count;
                volume_level_ = mini::ClampBarLevel(properties["level"].value<int>(), count);
                server_bars_ = true;
                // The server has the volume in hand again: whatever the button's limit was offline is forgotten.
                if (volume_cap_.exchange(0) > 0) {
                    Settings("charm", true).EraseKey("vol_cap");
                }
                if (properties["show"].value<bool>()) {
                    ShowVolume(kVolumeShownMs);
                }
                return true;
            });
        // Mini Taco: the tilt games. The server decides whether a game may start and for how long. The Mini tells it
        // when one starts and ends with notifications/game.
        mcp_server.AddTool("self.game.start",
            "Start a tilt game on the screen now. game is \"snake\" or \"blocks\". best is the best score so far, to show.",
            PropertyList({Property("game", kPropertyTypeString),
                          Property("max_seconds", kPropertyTypeInteger, mini::kGameMinSeconds, mini::kGameMaxSeconds),
                          Property("best", kPropertyTypeInteger)}),
            [this](const PropertyList& properties) -> ToolResult {
                if (display_->walkie().active()) {
                    return std::unexpected(std::string("A call is on."));
                }
                mini::GameKind kind = mini::GameFromName(properties["game"].value<std::string>());
                DeviceState state = Application::GetInstance().GetDeviceState();
                mini::GameBlock block;
                block.bad_game = kind == mini::GameKind::kNone;
                block.off = off_;
                block.not_ready = state != kDeviceStateIdle && state != kDeviceStateSpeaking &&
                                  state != kDeviceStateListening && state != kDeviceStateConnecting;
                block.no_motion = !motion_.working();
                {
                    DisplayLockGuard lock(display_);
                    block.alarm = alarm_.showing();
                    block.wifi_open = display_->wifi().IsOpen();
                    block.card = display_->cards().Showing();
                }
                if (const char* why = mini::WhyNoGame(block)) {
                    return std::unexpected(std::string(why));
                }
                StopChirp();
                WakeScreen();
                display_->timer().Cancel(mini::TimerWhy::kInterrupted);  // a game takes the screen from a timer
                display_->hop().Stop(mini::HopWhy::kInterrupted);        // and from a hop count
                display_->offline().Close();
                display_->game().Start(kind, properties["max_seconds"].value<int>(), properties["best"].value<int>());
                return true;
            });
        mcp_server.AddTool("self.game.stop",
            "End a running game quietly, with no end screen. True even when none runs.",
            PropertyList(), [this](const PropertyList& properties) {
                display_->game().Stop(mini::GameWhy::kStopped);
                return true;
            });
        // Mini Taco: Find my Taco. The chime plays at the volume the server last set, which is never above the
        // loudest a grown-up allows: the server sets it first.
        mcp_server.AddTool("self.find.chirp",
            "Find my Taco: light the screen fully, show a happy face, and chime until seconds pass, a touch, or a button.",
            PropertyList({Property("seconds", kPropertyTypeInteger, mini::kChirpMinSeconds, mini::kChirpMaxSeconds)}),
            [this](const PropertyList& properties) -> ToolResult {
                if (off_) {
                    return std::unexpected(std::string("The Mini is switched off."));
                }
                StartChirp(properties["seconds"].value<int>());
                return true;
            });
        // Mini Taco: the visual timer. The Mini draws it and counts it down by its own clock, so it goes on with
        // Wi-Fi down. notifications/timer tells the server how each one ends, once.
        mcp_server.AddTool("self.timer.show",
            "Start a countdown on the screen now, in place of any that is running. At zero the Mini chimes and shows \"Time's up!\".",
            PropertyList({Property("id", kPropertyTypeString),
                          Property("seconds", kPropertyTypeInteger, mini::kTimerMinSeconds, mini::kTimerMaxSeconds),
                          Property("label", kPropertyTypeString, std::string(""))}),
            [this](const PropertyList& properties) -> ToolResult {
                std::string id = properties["id"].value<std::string>();
                mini::TimerBlock block;
                block.bad_id = !mini::TimerIdOk(id);
                block.off = off_;
                {
                    DisplayLockGuard lock(display_);
                    block.alarm = alarm_.showing();
                    block.game = display_->game().showing();
                    block.wifi_open = display_->wifi().IsOpen();
                }
                if (const char* why = mini::WhyNoTimer(block)) {
                    return std::unexpected(std::string(why));
                }
                StopChirp();
                WakeScreen();
                // A running timer is replaced, and its end is reported first (OnTimerEnded), which also clears the
                // old "timer_run". So the new id is written after the start.
                display_->timer().Start(id, properties["label"].value<std::string>(), properties["seconds"].value<int>());
                Settings("charm", true).SetString("timer_run", id);
                return true;
            });
        mcp_server.AddTool("self.timer.clear",
            "End the countdown quietly, or take \"Time's up!\" away. True even when none runs.",
            PropertyList(), [this](const PropertyList& properties) {
                display_->timer().Cancel(mini::TimerWhy::kCleared);
                return true;
            });
        // Mini Taco: "ears off". The same switch as the ear on the screen, for the admin page.
        mcp_server.AddTool("self.mute.set",
            "Shut or open the microphone. While muted the Mini never listens. Everything else works. Kept across restarts.",
            PropertyList({Property("muted", kPropertyTypeBoolean)}),
            [this](const PropertyList& properties) {
                SetMuted(properties["muted"].value<bool>(), false);
                return true;
            });
        // Mini Taco: the follow-up window. After a spoken answer the Mini listens by itself for this long.
        mcp_server.AddTool("self.followup.set",
            "After Taco answers, listen without a tap for this many seconds: 0 is off, 3 to 8 is on. Kept across restarts.",
            PropertyList({Property("seconds", kPropertyTypeInteger, 0, mini::kFollowMaxSeconds)}),
            [this](const PropertyList& properties) {
                SetFollowSeconds(properties["seconds"].value<int>(), true);
                return true;
            });
        // Mini Taco: pick up to wake.
        mcp_server.AddTool("self.lift.set",
            "Switch pick up to wake on or off: lifting the Mini lights a dim or dark screen. Kept across restarts.",
            PropertyList({Property("on", kPropertyTypeBoolean)}),
            [this](const PropertyList& properties) {
                bool on = properties["on"].value<bool>();
                if (lift_on_.exchange(on) != on) {
                    Settings("charm", true).SetBool("lift", on);
                    ESP_LOGI(TAG, "pick up to wake %s", on ? "on" : "off");
                }
                motion_.SetLift(on);
                return true;
            });
        // Mini Taco: the walkie-talkie. The server decides who may call whom, and relays the sound. The Mini is the
        // screen, the button, and the microphone, and tells the server what the child did with notifications/walkie.
        mcp_server.AddTool("self.walkie.ring",
            "Someone is calling: show \"<name> is calling\" with Answer and No thanks, and ring for up to 30 seconds. An error when the ears are off.",
            PropertyList({Property("id", kPropertyTypeString), Property("name", kPropertyTypeString)}),
            [this](const PropertyList& properties) -> ToolResult {
                bool fresh = !display_->walkie().active();
                if (const char* why = display_->walkie().Ring(properties["id"].value<std::string>(),
                                                              properties["name"].value<std::string>(), WalkieBlockNow())) {
                    return std::unexpected(std::string(why));
                }
                if (fresh) {
                    WalkieTookScreen();
                }
                return true;
            });
        mcp_server.AddTool("self.walkie.calling",
            "This Mini is calling someone: show \"Calling <name>...\" with a red Cancel.",
            PropertyList({Property("id", kPropertyTypeString), Property("name", kPropertyTypeString)}),
            [this](const PropertyList& properties) -> ToolResult {
                bool fresh = !display_->walkie().active();
                if (const char* why = display_->walkie().Calling(properties["id"].value<std::string>(),
                                                                 properties["name"].value<std::string>(), WalkieBlockNow())) {
                    return std::unexpected(std::string(why));
                }
                if (fresh) {
                    WalkieTookScreen();
                }
                return true;
            });
        mcp_server.AddTool("self.walkie.open",
            "The call is answered: show the call screen, with hold to talk and End. For a call that is ringing or being made here.",
            PropertyList({Property("id", kPropertyTypeString), Property("name", kPropertyTypeString)}),
            [this](const PropertyList& properties) -> ToolResult {
                if (const char* why = display_->walkie().Open(properties["id"].value<std::string>(),
                                                              properties["name"].value<std::string>(), WalkieBlockNow())) {
                    return std::unexpected(std::string(why));
                }
                return true;
            });
        mcp_server.AddTool("self.walkie.floor",
            "Who is talking in the call: who is \"me\", \"them\", or \"none\". While it is \"them\" the microphone stays shut.",
            PropertyList({Property("id", kPropertyTypeString), Property("who", kPropertyTypeString)}),
            [this](const PropertyList& properties) -> ToolResult {
                if (const char* why = display_->walkie().Floor(properties["id"].value<std::string>(),
                                                               properties["who"].value<std::string>())) {
                    return std::unexpected(std::string(why));
                }
                return true;
            });
        // Mini Taco: only a board with echo cancelling has these two tools, and that is how the server knows what
        // this Mini can do.
        if (mini_layout::kHasEchoCancel) {
            mcp_server.AddTool("self.walkie.live",
                "Make the open call live, both ways at once, with echo cancelling (on false: one side at a time again). "
                "Only when both Minis have this tool. An error when the ears are off or no such call is open.",
                PropertyList({Property("id", kPropertyTypeString), Property("on", kPropertyTypeBoolean, true)}),
                [this](const PropertyList& properties) -> ToolResult {
                    if (const char* why = display_->walkie().Live(properties["id"].value<std::string>(),
                                                                  properties["on"].value<bool>(), mini_layout::kHasEchoCancel)) {
                        return std::unexpected(std::string(why));
                    }
                    return true;
                });
            AddInterruptTool(mcp_server);
            AddHmmAndHopTools(mcp_server);
        }
        mcp_server.AddTool("self.walkie.close",
            "The call is over. why is ended, declined, no_answer, busy, unavailable, time_up, or limit. True even when no such call shows.",
            PropertyList({Property("id", kPropertyTypeString), Property("why", kPropertyTypeString, std::string("ended"))}),
            [this](const PropertyList& properties) {
                display_->walkie().Close(properties["id"].value<std::string>(), properties["why"].value<std::string>());
                return true;
            });
        mcp_server.AddTool("self.taco.set_spicy",
            "Switch the taco's Spicy faces on or off.",
            PropertyList({Property("on", kPropertyTypeBoolean)}),
            [this](const PropertyList& properties) {
                display_->taco().SetSpicy(properties["on"].value<bool>());
                return true;
            });
    }

    // The last step of a board's start.
    void FinishStart() {
        mini::RadioStart();
        {
            Settings settings("charm", true);
            boots_ = settings.GetInt("boots", 0) + 1;
            settings.SetInt("boots", boots_);
            // A game that ended just before the Mini went off is still owed to the server.
            mini::GameResult owed;
            if (mini::UnpackGameResult(settings.GetString("game_res", ""), &owed)) {
                std::lock_guard<std::mutex> lock(game_mutex_);
                game_result_ = owed;
                game_pending_ = true;
            }
            // So is a timer's end. A timer that was still counting when the Mini restarted or lost power is over:
            // the server hears "cancelled", "interrupted". It is the newer of the two, so it is the one kept.
            mini::TimerResult timer_owed;
            std::string cut_off = settings.GetString("timer_run", "");
            bool have_timer = mini::TimerOwedAtStart(settings.GetString("timer_res", ""), cut_off, &timer_owed);
            if (!cut_off.empty()) {
                if (have_timer) {
                    settings.SetString("timer_res", mini::PackTimerResult(timer_owed));
                }
                settings.EraseKey("timer_run");
            }
            if (have_timer) {
                std::lock_guard<std::mutex> lock(timer_mutex_);
                timer_result_ = timer_owed;
                timer_pending_ = true;
            }
            // The follow-up window's length (off until the server sets it), and pick up to wake (on).
            SetFollowSeconds(settings.GetInt("followup", 0), false);
            lift_on_ = settings.GetBool("lift", true);
            motion_.SetLift(lift_on_);
            interrupt_on_ = settings.GetBool("interrupt", true);
            volume_cap_ = settings.GetInt("vol_cap", 0);
            // Ears off survives a restart. The microphone is shut here, before anything can listen.
            if (settings.GetBool("muted", false)) {
                muted_ = true;
                Application::GetInstance().SetMicMuted(true);
                display_->mute().Set(true, false);
            }
        }
        // The stored "hmm": told when a listening ends, and a one-shot timer for the short wait before the hum.
        {
            esp_timer_create_args_t args = {};
            args.callback = [](void* arg) {
                auto self = static_cast<MiniTacoBoard*>(arg);
                Application::GetInstance().Schedule([self]() { self->PlayHmm(); });
            };
            args.arg = this;
            args.name = "mini_hmm";
            ESP_ERROR_CHECK(esp_timer_create(&args, &hmm_timer_));
        }
        Application::GetInstance().SetListenEndHook(
            [this](bool heard, bool followup, bool by_server) { OnListenEnd(heard, followup, by_server); });
        Application::GetInstance().SetSpeechHooks({
            .start = [this](bool allowed) {
                speech_answer_ = allowed;
                std::lock_guard<std::mutex> lock(follow_mutex_);
                follow_.SpeechStart(allowed);
            },
            .end = [this](int packets, bool aborted, bool asked) { OnSpeechEnd(packets, aborted, asked); },
        });
        if (mini_layout::kHasEchoCancel) {
            Application::GetInstance().SetBargeHooks({
                .may = [this](bool answer) { return BargeMay(answer); },
                .hear = [this](const int16_t* pcm, size_t samples, bool vad) { return BargeHear(pcm, samples, vad); },
                .fired = [this]() { BargeFired(); },
                .keep_packets = mini::kBargeKeepPackets,
            });
        }
        ESP_LOGI(TAG, "start number %d, after: %s", boots_, mini::ResetReasonName(static_cast<int>(esp_reset_reason())));
        WifiManager::GetInstance().SetConnectFailedCallback([this](const std::string& ssid, int reason, bool chosen) {
            display_->wifi().OnConnectFailed(ssid, reason, chosen);
        });
    }

public:
    // A board's constructor calls the steps in this order: InitializePowerSaveTimer, InitializeCodecI2c, anything on
    // the I2C bus the panel needs first, InitializeAxp2101, InitializeSpi, its own panel and AttachDisplay, its own
    // touch chip and AttachTouch, InitializeBootButton and its own buttons, InitializeTools, InitializeLineTimer,
    // InitializeMotionAndAlarm, FinishStart.
    MiniTacoBoard() : boot_button_(BOOT_BUTTON_GPIO) {}


    // Mini Taco: with no saved network, or none of them near, the Wi-Fi screen opens. The station keeps looking
    // in the background and joins a network it knows the moment one appears, which closes the screen again.
    // The stock firmware started the phone setup page here. Mini builds have no such page (CONFIG_MINI_TACO leaves
    // it out of the program), so this always opens the Wi-Fi screen.
    bool OnNoKnownNetwork(bool have_saved) override {
        none_known_ = true;  // the Mini is offline from here on, until it joins a network
        display_->wifi().Open(have_saved ? "No known Wi-Fi nearby" : "Pick a network", true);
        return true;
    }

    void SetNetworkEventCallback(NetworkEventCallback callback) override {
        WifiBoard::SetNetworkEventCallback([this, callback](NetworkEvent event, const std::string& data) {
            if (event == NetworkEvent::Connected) {
                display_->wifi().OnConnected(data);
                // Before the Mini talks to the server, find out whether this network is open or wants something
                // on a web page first (mini_portal.h). The rest of the firmware hears "connected" when that is
                // settled. If a page still stands in the way, the Mini goes on only when the server's address is
                // https, where such a page can read nothing the Mini sends. A test build for a plain http server
                // waits instead.
                portal_.Check(data, [callback, data](bool passed) {
                    if (!passed && strncmp(CONFIG_OTA_URL, "https://", 8) != 0) {
                        ESP_LOGW(TAG, "portal: not talking to a plain http server through a network with a sign-in page");
                        return;
                    }
                    if (callback) {
                        callback(NetworkEvent::Connected, data);
                    }
                });
                return;
            }
            if (event == NetworkEvent::Disconnected) {
                portal_.Cancel();
            }
            if (callback) {
                callback(event, data);
            }
        });
    }

    // Mini Taco: the stock status, plus the build's own name and how full the Mini is. The server reads this for
    // the admin page's storage section. Sizes are bytes.
    virtual std::string GetDeviceStatusJson() override {
        std::string stock = WifiBoard::GetDeviceStatusJson();
        cJSON* root = cJSON_Parse(stock.c_str());
        if (root == nullptr) {
            return stock;
        }
        auto app_desc = esp_app_get_description();
        cJSON_AddStringToObject(root, "build", mini::BuildName(app_desc->version, app_desc->app_elf_sha256).c_str());
        // Mini Taco: "ears off", and the visual timer while one counts down (null when none does).
        cJSON_AddBoolToObject(root, "muted", muted_.load());
        // The follow-up window's length in seconds (0 is off), and pick up to wake.
        cJSON_AddNumberToObject(root, "followup_s", follow_seconds_.load());
        cJSON_AddBoolToObject(root, "wake_on_lift", lift_on_.load());
        // Voice interrupt, on a board that can do it. A board that cannot says nothing.
        if (mini_layout::kHasEchoCancel) {
            cJSON_AddBoolToObject(root, "interrupt", interrupt_on_.load());
        }
        {
            std::string timer_id;
            int left_s = 0;
            if (display_->timer().Status(&timer_id, &left_s) && timer_id != mini::kOfflineTimerId) {
                cJSON* timer = cJSON_AddObjectToObject(root, "timer");
                cJSON_AddStringToObject(timer, "id", timer_id.c_str());
                cJSON_AddNumberToObject(timer, "left_s", left_s);
            } else {
                cJSON_AddNullToObject(root, "timer");
            }
        }
        // Mini Taco: the walkie-talkie. {id, state} while a call is being made, ringing, or open, and null otherwise.
        {
            std::string call_id, call_state;
            if (display_->walkie().Status(&call_id, &call_state)) {
                cJSON* walkie = cJSON_AddObjectToObject(root, "walkie");
                cJSON_AddStringToObject(walkie, "id", call_id.c_str());
                cJSON_AddStringToObject(walkie, "state", call_state.c_str());
            } else {
                cJSON_AddNullToObject(root, "walkie");
            }
        }

        cJSON* storage = cJSON_AddObjectToObject(root, "storage");
        cJSON_AddNumberToObject(storage, "flash", static_cast<double>(SystemInfo::GetFlashSize()));
        cJSON* partitions = cJSON_AddArrayToObject(storage, "partitions");
        uint32_t assets_size = 0;
        esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, nullptr);
        for (; it != nullptr; it = esp_partition_next(it)) {
            const esp_partition_t* part = esp_partition_get(it);
            cJSON* one = cJSON_CreateObject();
            cJSON_AddStringToObject(one, "label", part->label);
            cJSON_AddNumberToObject(one, "size", part->size);
            cJSON_AddItemToArray(partitions, one);
            if (strcmp(part->label, "assets") == 0) {
                assets_size = part->size;
            }
        }
        // The program: how much of its slot the running program takes. Worked out once: it cannot change while running.
        static uint32_t program_len = 0;
        const esp_partition_t* running = esp_ota_get_running_partition();
        if (running != nullptr) {
            if (program_len == 0) {
                const esp_partition_pos_t pos = {.offset = running->address, .size = running->size};
                esp_image_metadata_t meta = {};
                if (esp_image_get_metadata(&pos, &meta) == ESP_OK) {
                    program_len = meta.image_len;
                }
            }
            cJSON* program = cJSON_AddObjectToObject(storage, "program");
            cJSON_AddStringToObject(program, "slot", running->label);
            cJSON_AddNumberToObject(program, "size", running->size);
            if (program_len != 0) {
                cJSON_AddNumberToObject(program, "used", program_len);
            }
        }
        // The pictures: the image's length is the first part of its fingerprint. "none" means no valid image.
        if (assets_size != 0) {
            cJSON* pictures = cJSON_AddObjectToObject(storage, "pictures");
            cJSON_AddNumberToObject(pictures, "size", assets_size);
            std::string have = Assets::GetInstance().Fingerprint();
            uint32_t used = 0;
            if (mini::IsAssetsFingerprint(have)) {
                used = static_cast<uint32_t>(strtoul(have.c_str(), nullptr, 10)) + mini::kAssetsHeaderSize;
            }
            cJSON_AddNumberToObject(pictures, "used", used);
        }
        // Settings (NVS): counted in entries, not bytes.
        nvs_stats_t nvs = {};
        if (nvs_get_stats(nullptr, &nvs) == ESP_OK) {
            cJSON* settings = cJSON_AddObjectToObject(storage, "settings");
            cJSON_AddNumberToObject(settings, "used", nvs.used_entries);
            cJSON_AddNumberToObject(settings, "free", nvs.free_entries);
            cJSON_AddNumberToObject(settings, "total", nvs.total_entries);
        }
        cJSON* memory = cJSON_AddObjectToObject(storage, "memory");
        cJSON_AddNumberToObject(memory, "internal_free", heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        cJSON_AddNumberToObject(memory, "internal_total", heap_caps_get_total_size(MALLOC_CAP_INTERNAL));
        cJSON_AddNumberToObject(memory, "internal_min_free", heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
        cJSON_AddNumberToObject(memory, "psram_free", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        cJSON_AddNumberToObject(memory, "psram_total", heap_caps_get_total_size(MALLOC_CAP_SPIRAM));
        cJSON_AddNumberToObject(memory, "min_free", esp_get_minimum_free_heap_size());

        // The battery, from the power chip. With no battery attached: percent 0, charging false, millivolts 0, and
        // present false. present is one more than the server asked for, so it can tell "no battery" from "empty".
        mini::PowerNow now = Power();
        cJSON* power = cJSON_AddObjectToObject(root, "power");
        cJSON_AddNumberToObject(power, "percent", now.percent);
        cJSON_AddBoolToObject(power, "charging", now.charging);
        cJSON_AddBoolToObject(power, "usb", now.usb);
        cJSON_AddNumberToObject(power, "millivolts", now.millivolts);
        cJSON_AddBoolToObject(power, "present", now.present);

        // Wi-Fi sign-in pages: "none", "accepted", "signed_in", or "blocked", for the network the Mini is on.
        cJSON_AddStringToObject(root, "wifi_portal", mini::PortalStateName(portal_.state()));

        // Health. ssid_known: the Mini is on Wi-Fi, and the network is one it has saved.
        auto& wifi = WifiManager::GetInstance();
        bool ssid_known = false;
        if (wifi.IsConnected()) {
            std::string ssid = wifi.GetSsid();
            for (const auto& item : SsidManager::GetInstance().GetSsidList()) {
                ssid_known = ssid_known || item.ssid == ssid;
            }
        }
        cJSON* health = cJSON_AddObjectToObject(root, "health");
        cJSON_AddNumberToObject(health, "rssi", wifi.IsConnected() ? wifi.GetRssi() : 0);
        cJSON_AddBoolToObject(health, "ssid_known", ssid_known);
        cJSON_AddNumberToObject(health, "uptime_s", static_cast<double>(esp_timer_get_time() / 1000000));
        cJSON_AddNumberToObject(health, "boots", boots_);
        cJSON_AddStringToObject(health, "reset_reason", mini::ResetReasonName(static_cast<int>(esp_reset_reason())));
        cJSON_AddNumberToObject(health, "min_heap", esp_get_minimum_free_heap_size());
        // The power chip's own temperature, which it already measures. null when the reading is not usable.
        float celsius = 0;
        if (pmic_ != nullptr && pmic_->GetTemperature(celsius)) {
            cJSON_AddNumberToObject(health, "temp_c", static_cast<int>(celsius * 10 + (celsius < 0 ? -0.5f : 0.5f)) / 10.0);
        } else {
            cJSON_AddNullToObject(health, "temp_c");
        }
        // The motion chip's reading, so a wrong mounting shows on the admin page (mini::MotionHealth).
        {
            char motion_json[256];
            mini::MotionHealthJson(motion_.Health(), motion_json, sizeof(motion_json));
            if (cJSON* motion = cJSON_Parse(motion_json)) {
                cJSON_AddItemToObject(health, "motion", motion);
            }
        }

        char* text = cJSON_PrintUnformatted(root);
        cJSON_Delete(root);
        if (text == nullptr) {
            return stock;
        }
        std::string result(text);
        cJSON_free(text);
        return result;
    }


    virtual Display* GetDisplay() override {
        return display_;
    }

    virtual Backlight* GetBacklight() override {
        return backlight_;
    }

    virtual bool GetBatteryLevel(int &level, bool &charging, bool &discharging) override {
        static bool last_discharging = false;
        charging = pmic_->IsCharging();
        discharging = pmic_->IsDischarging();
        if (discharging != last_discharging)
        {
            power_save_timer_->SetEnabled(discharging);
            last_discharging = discharging;
        }

        level = pmic_->GetBatteryLevel();
        return true;
    }

    virtual void SetPowerSaveLevel(PowerSaveLevel level) override {
        if (level != PowerSaveLevel::LOW_POWER) {
            power_save_timer_->WakeUp();
        }
        WifiBoard::SetPowerSaveLevel(level);
    }
};

#endif  // MINI_BOARD_H
