#include "wifi_board.h"
#include "display/lcd_display.h"
#include "lvgl_theme.h"
#include "esp_lcd_co5300.h"

#include "codecs/box_audio_codec.h"
#include "application.h"
#include "button.h"
#include "led/single_led.h"
#include "mcp_server.h"
#include "config.h"
#include "power_save_timer.h"
#include "axp2101.h"
#include "i2c_device.h"

#include <esp_log.h>
#include <esp_lcd_panel_vendor.h>
#include <driver/i2c_master.h>
#include <driver/spi_master.h>
#include "esp_io_expander_tca9554.h"
#include "settings.h"
#include "taco_character.h"
#include "charm_cards.h"
#include "mini_wifi.h"
#include "mini_story.h"
#include "mini_motion.h"
#include "mini_alarm.h"
#include "assets/lang_config.h"

#include <algorithm>
#include <atomic>
#include <expected>
#include <cstring>
#include <cJSON.h>
#include <esp_timer.h>
#include <ssid_manager.h>
#include <wifi_manager.h>

#include <esp_lcd_touch_cst9217.h>
#include <esp_lvgl_port.h>
#include <lvgl.h>

#define TAG "WaveshareEsp32s3TouchAMOLED2inch16"

class Pmic : public Axp2101 {
public:
    Pmic(i2c_master_bus_handle_t i2c_bus, uint8_t addr) : Axp2101(i2c_bus, addr) {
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

static const co5300_lcd_init_cmd_t vendor_specific_init[] = {
    {0x11, (uint8_t[]){0x00}, 0, 600}, // Sleep out

    {0xFE, (uint8_t[]){0x20}, 1, 0},
    {0x19, (uint8_t[]){0x10}, 1, 0},
    {0x1C, (uint8_t[]){0xA0}, 1, 0},

    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0xFF}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0xDF}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xDF}, 4, 0},
    {0x36, (uint8_t[]){0xA0}, 1, 0},
    {0x29, (uint8_t[]){0x00}, 0, 600},
};

// 在waveshare_amoled_1_75类之前添加新的显示类
class CustomLcdDisplay : public SpiLcdDisplay {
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

    CustomLcdDisplay(esp_lcd_panel_io_handle_t io_handle,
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
        // Mini Taco: a tap on the Wi-Fi icon opens the Wi-Fi screen. The icon is small, so the whole corner counts.
        lv_obj_t* corner = lv_obj_create(lv_screen_active());
        lv_obj_remove_style_all(corner);
        lv_obj_set_size(corner, 136, 84);
        lv_obj_align(corner, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_add_flag(corner, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(corner, [](lv_event_t* e) { static_cast<CustomLcdDisplay*>(lv_event_get_user_data(e))->wifi_.Open(); },
                            LV_EVENT_CLICKED, this);
        // Mini Taco: a story picture covers the taco while a story is told. Made before the cards, so a card covers it.
        story_.Begin(this, on_story_choice_, on_story_tap_);
        // Mini Taco: approval cards and reminder cards cover the taco until they are answered.
        cards_.Begin(this, on_card_answer_);
        wifi_.Begin(this, wifi_hooks_);
        // Mini Taco: bedtime. A faint amber wash over everything, like a night light. Touches pass through it.
        warm_ = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(warm_);
        lv_obj_set_size(warm_, LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_bg_color(warm_, lv_color_hex(0xFF6A00), 0);
        lv_obj_set_style_bg_opa(warm_, LV_OPA_20, 0);
        lv_obj_remove_flag(warm_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(warm_, LV_OBJ_FLAG_HIDDEN);
    }

    // Any thread. Bedtime: the amber wash, and a sleepy resting face.
    void SetBedtime(bool on) {
        bedtime_ = on;
        taco_.SetSleepy(on || face_down_);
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
    // LVGL task. "Off" on the charger: a black cover over everything that also swallows every touch.
    void SetAsleep(bool asleep) {
        if (cover_ == nullptr) {
            if (!asleep) {
                return;
            }
            cover_ = lv_obj_create(lv_layer_sys());
            lv_obj_remove_style_all(cover_);
            lv_obj_set_size(cover_, LV_PCT(100), LV_PCT(100));
            lv_obj_set_style_bg_color(cover_, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(cover_, LV_OPA_COVER, 0);
            lv_obj_add_flag(cover_, LV_OBJ_FLAG_CLICKABLE);
        }
        if (asleep) {
            lv_obj_remove_flag(cover_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(cover_, LV_OBJ_FLAG_HIDDEN);
        }
    }
    // LVGL task. Lying on its screen: a sleepy resting face.
    void SetFaceDown(bool down) {
        face_down_ = down;
        taco_.SetSleepy(down || bedtime_);
    }
    MiniStory& story() { return story_; }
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
    TacoCharacter taco_;
    CharmCards cards_;
    CharmCards::AnswerFn on_card_answer_;
    MiniWifi wifi_;
    MiniWifi::Hooks wifi_hooks_;
    MiniStory story_;
    MiniStory::ChoiceFn on_story_choice_;
    std::function<void()> on_story_tap_;
    lv_obj_t* warm_ = nullptr;
    std::atomic<bool> bedtime_{false};
    std::atomic<bool> face_down_{false};
    lv_obj_t* cover_ = nullptr;
};

class CustomBacklight : public Backlight {
public:
    CustomBacklight(esp_lcd_panel_io_handle_t panel_io) : Backlight(), panel_io_(panel_io) {}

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

// Claude Charm: the same codec, but the taco hears what is played so his mouth can follow it.
class CharmAudioCodec : public BoxAudioCodec {
public:
    using BoxAudioCodec::BoxAudioCodec;
    void OutputData(std::vector<int16_t>& data) override {
        TacoCharacter::HearOutput(data.data(), data.size());
        BoxAudioCodec::OutputData(data);
    }

    // Mini Taco: the stock scale runs from 50 dB below full to full, so 80 plays 10 dB down and anything under
    // 40 is close to silent on this small speaker. This scale runs from 30 dB below full at 1 to full at 100,
    // so the whole slider is usable: 80 plays 6 dB down and 25 plays 22 dB down. 0 is still silent.
    // The numbers are starting values: nobody has measured the speaker.
    static int ChipVolume(int volume) {
        if (volume <= 0) {
            return 0;
        }
        if (volume > 100) {
            volume = 100;
        }
        return 40 + (volume * 60 + 50) / 100;
    }
    void SetOutputVolume(int volume) override {
        ESP_ERROR_CHECK(esp_codec_dev_set_out_vol(output_dev_, ChipVolume(volume)));
        AudioCodec::SetOutputVolume(volume);
    }
    void EnableOutput(bool enable) override {
        BoxAudioCodec::EnableOutput(enable);
        if (enable) {
            esp_codec_dev_set_out_vol(output_dev_, ChipVolume(output_volume_));
        }
    }
};

class WaveshareEsp32s3TouchAMOLED2inch16 : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_;
    Pmic* pmic_ = nullptr;
    Button boot_button_;
    Button power_button_;
    Button volume_button_;
    CustomLcdDisplay* display_;
    CustomBacklight* backlight_;
    esp_io_expander_handle_t io_expander = NULL;
    PowerSaveTimer* power_save_timer_;

    // Mini Taco: the line to the server.
    // While the Mini is on its charger the line stays open, so a reminder is spoken when it is due and a change on
    // the admin page arrives at once. On battery the line stays open for kLingerSeconds after the last use, then
    // closes, and the stock timer dims the screen and switches the Mini off. These are starting values: the
    // battery cost of an open line has not been measured.
    static constexpr int64_t kLingerSeconds = 180;
    static constexpr int64_t kDimSeconds = 60;
    static constexpr uint32_t kLineTickMs = 5000;
    static constexpr uint8_t kDimBrightness = 20;
    static constexpr uint64_t kHoldNoteUs = 500 * 1000;
    esp_timer_handle_t hold_timer_ = nullptr;
    esp_timer_handle_t volume_beep_timer_ = nullptr;
    bool no_internet_shown_ = false;
    static constexpr const char* kDictateStartNote = "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/wifi_dictate\",\"params\":{\"start\":true}}";
    static constexpr const char* kDictateNote = "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/wifi_dictate\",\"params\":{}}";
    std::atomic<int64_t> last_busy_s_{0};
    std::atomic<bool> dimmed_{false};
    // Mini Taco: "off" while on the charger. The power chip will not cut the power with USB in, so the Mini goes
    // dark and deaf until PWR or the volume button is pressed. The wake-up alarm still rings.
    std::atomic<bool> asleep_{false};
    // The PWR key as the power chip itself reports it, read over I2C. This does not depend on pin 16.
    MiniI2c key_i2c_;
    bool key_ok_ = false;
    int64_t pwr_click_ms_ = 0;
    int64_t pwr_hold_ms_ = 0;
    // Mini Taco: shake and tilt play, and the wake-up alarm with the clock chip.
    MiniMotion motion_;
    MiniAlarm alarm_;
    bool face_down_ = false;  // LVGL task only
    static constexpr uint8_t kFaceDownBrightness = 1;
    static constexpr uint32_t kDizzyMs = 2500;

    static int64_t NowSeconds() { return esp_timer_get_time() / 1000000; }

    void MarkBusy() {
        if (asleep_) {
            return;
        }
        last_busy_s_ = NowSeconds();
        if (dimmed_.exchange(false)) {
            GetBacklight()->RestoreBrightness();
        }
        power_save_timer_->WakeUp();
    }

    // Every few seconds, on the LVGL task with the display lock held, so reading the touch time needs no lock.
    void LineTick() {
        auto& app = Application::GetInstance();
        DeviceState state = app.GetDeviceState();
        if (alarm_.showing()) {
            // The wake-up light sets the brightness itself, and the Mini must not doze off under it.
            last_busy_s_ = NowSeconds();
            power_save_timer_->WakeUp();
            return;
        }
        if (asleep_) {
            power_save_timer_->WakeUp();  // on the charger the stock timer must not try to cut the power
            if (GetBacklight()->brightness() != 0) {
                GetBacklight()->SetBrightness(0);  // the server may have set it since
            }
            return;
        }
        if (state == kDeviceStateListening || state == kDeviceStateSpeaking || state == kDeviceStateConnecting) {
            MarkBusy();
            return;
        }
        if (state != kDeviceStateIdle || display_ == nullptr) {
            return;  // starting, setting up Wi-Fi, pairing or updating: leave it alone
        }
        // Mini Taco: on Wi-Fi, but the server cannot be reached try after try. The usual cause away from home is
        // a network that wants a sign-in on a web page, which the Mini cannot do. Say so once, and take it back
        // when the line opens.
        bool stuck = WifiManager::GetInstance().IsConnected() && app.LineFailing();
        if (stuck != no_internet_shown_) {
            no_internet_shown_ = stuck;
            display_->SetChatMessage("system", stuck ? "This Wi-Fi is not letting me online. It may need a web sign-in. Tap the Wi-Fi icon to pick another." : "");
        }
        int64_t idle = NowSeconds() - last_busy_s_;
        int64_t touch = lv_display_get_inactive_time(nullptr) / 1000;
        if (touch < idle) {
            idle = touch;
        }
        if (idle < kDimSeconds && dimmed_ && !face_down_) {
            MarkBusy();
        }
        if (pmic_->IsDischarging() && idle >= kLingerSeconds) {
            app.RestWhenIdle();  // from here the stock timer dims the screen, then switches the Mini off
            return;
        }
        app.StayConnected();
        // An open line stops the stock timer, so the screen is dimmed here. It matters most on the charger, where
        // the Mini stays on all day.
        // The server sets the brightness again each time the line reopens, so the level is checked, not only the flag.
        if (face_down_) {
            return;  // lying on its screen: it is already dark
        }
        if (idle >= kDimSeconds && (!dimmed_ || GetBacklight()->brightness() != kDimBrightness)) {
            dimmed_ = true;
            GetBacklight()->SetBrightness(kDimBrightness);
        }
    }

    void InitializeLineTimer() {
        last_busy_s_ = NowSeconds();
        {
            DisplayLockGuard lock(display_);
            lv_timer_create([](lv_timer_t* t) { static_cast<WaveshareEsp32s3TouchAMOLED2inch16*>(lv_timer_get_user_data(t))->LineTick(); },
                            kLineTickMs, this);
            lv_timer_create([](lv_timer_t* t) { static_cast<WaveshareEsp32s3TouchAMOLED2inch16*>(lv_timer_get_user_data(t))->KeyTick(); },
                            150, this);
            // Mini Taco: while a Wi-Fi password is being spoken, the server is told so three times a second, on
            // the same line the sound travels on. The server treats sound as a password only while these arrive,
            // and the Mini asks the person to speak only once the server has answered. So a spoken password can
            // never be taken for a question, and a question can never be taken for a password.
            lv_timer_create([](lv_timer_t* t) {
                auto self = static_cast<WaveshareEsp32s3TouchAMOLED2inch16*>(lv_timer_get_user_data(t));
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
        // A short sound a moment after the volume button, so the child hears the new volume.
        esp_timer_create_args_t beep = {};
        beep.callback = [](void*) {
            auto& app = Application::GetInstance();
            app.Schedule([]() {
                auto& app = Application::GetInstance();
                auto& board = Board::GetInstance();
                board.GetDisplay()->ShowNotification("Volume " + std::to_string(board.GetAudioCodec()->output_volume()), 2000);
                if (app.GetDeviceState() == kDeviceStateIdle) {
                    app.PlaySound(Lang::Sounds::OGG_POPUP);
                }
            });
        };
        beep.name = "mini_volume";
        ESP_ERROR_CHECK(esp_timer_create(&beep, &volume_beep_timer_));
    }

    void InitializePowerSaveTimer() {
        power_save_timer_ = new PowerSaveTimer(-1, 60, 300);
        power_save_timer_->OnEnterSleepMode([this]() {
            GetDisplay()->SetPowerSaveMode(true);
            GetBacklight()->SetBrightness(20); });
        power_save_timer_->OnExitSleepMode([this]() {
            GetDisplay()->SetPowerSaveMode(false);
            GetBacklight()->RestoreBrightness(); });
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

    void InitializeTca9554(void) {
        esp_err_t ret = esp_io_expander_new_i2c_tca9554(i2c_bus_, I2C_ADDRESS, &io_expander);
        if (ret != ESP_OK)
            ESP_LOGE(TAG, "TCA9554 create returned error");
        ret = esp_io_expander_set_dir(io_expander, IO_EXPANDER_PIN_NUM_4, IO_EXPANDER_INPUT);
        ESP_ERROR_CHECK(ret);
    }

    void InitializeAxp2101() {
        ESP_LOGI(TAG, "Init AXP2101");
        pmic_ = new Pmic(i2c_bus_, 0x34);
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
    void InitializeButtons() {
        boot_button_.OnPressDown([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            if (asleep_) {
                Wake();
                return;
            }
            MarkBusy();
            app.SendMcpMessage("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/hold\",\"params\":{}}");
            app.StartListening();
            esp_timer_stop(hold_timer_);
            esp_timer_start_periodic(hold_timer_, kHoldNoteUs);
        });
        boot_button_.OnPressUp([this]() {
            esp_timer_stop(hold_timer_);
            Application::GetInstance().StopListening();
        });

        // Mini Taco: the PWR button. The power chip itself switches the Mini on at a press, with the processor
        // still off, and cuts the power after a 4 second hold whatever the firmware is doing. The firmware also
        // sees the button, so a 2 second hold says goodbye and switches off cleanly, and a short press wakes a
        // dimmed screen. On a charger the power chip may keep the Mini on.
        power_button_.OnClick([this]() { OnPwrClick("pin"); });

        // Mini Taco: the third button, marked IO18, is the volume. Each press is one step louder, and from the
        // loudest it goes back round to the quietest. The server keeps the volume, inside what the grown-up
        // allows, so the press goes there and the new volume comes back through the volume tool.
        volume_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            DeviceState state = app.GetDeviceState();
            if (state != kDeviceStateIdle && state != kDeviceStateSpeaking && state != kDeviceStateListening) {
                return;  // starting, setting up Wi-Fi, pairing or updating
            }
            if (asleep_) {
                Wake();
                return;
            }
            MarkBusy();
            // Something to see at once, so a press is never silent. The number follows when the server answers.
            display_->ShowNotification("Volume", 1500);
            app.StayConnected();  // if the line had closed, open it first: both run in order on the main task
            app.SendMcpMessage("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/volume\",\"params\":{}}");
            esp_timer_stop(volume_beep_timer_);
            esp_timer_start_once(volume_beep_timer_, 700 * 1000);
        });
        power_button_.OnLongPress([this]() { OnPwrHold("pin"); });
    }

    // Mini Taco: PWR is read two ways, because nobody has measured which works on this board: on pin 16, and from
    // the power chip's own key reports. Whichever sees the press first acts, and the other is ignored.
    void OnPwrClick(const char* via) {
        int64_t now = esp_timer_get_time() / 1000;
        if (now - pwr_click_ms_ < 700 || now - pwr_hold_ms_ < 3000) {
            return;
        }
        pwr_click_ms_ = now;
        ESP_LOGI(TAG, "PWR pressed (%s)", via);
        ButtonNote("pwr", via);
        if (asleep_) {
            Wake();
        } else {
            MarkBusy();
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
        if (asleep_) {
            Wake();
            return;
        }
        Application::GetInstance().Schedule([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateSpeaking) {
                app.AbortSpeaking(kAbortReasonNone);
            } else if (app.GetDeviceState() == kDeviceStateListening) {
                app.StopListening();
            }
            display_->SetChatMessage("system", "Goodbye!");
            vTaskDelay(pdMS_TO_TICKS(900));
            display_->SetChatMessage("system", "");
            if (pmic_->IsDischarging()) {
                pmic_->PowerOff();
                vTaskDelay(pdMS_TO_TICKS(1500));  // still here: the power chip kept the Mini on
            }
            Sleep();
        });
    }
    // Main task. "Off" while the power stays on: dark, deaf, and off the line.
    void Sleep() {
        ESP_LOGI(TAG, "asleep until PWR or the volume button");
        asleep_ = true;
        dimmed_ = false;
        Application::GetInstance().RestWhenIdle();
        {
            DisplayLockGuard lock(display_);
            display_->SetAsleep(true);
        }
        GetBacklight()->SetBrightness(0);
    }
    void Wake() {
        if (!asleep_.exchange(false)) {
            return;
        }
        ESP_LOGI(TAG, "awake");
        Application::GetInstance().Schedule([this]() {
            {
                DisplayLockGuard lock(display_);
                display_->SetAsleep(false);
            }
            GetBacklight()->RestoreBrightness();
            MarkBusy();
        });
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
        if (asleep_) {
            return;
        }
        MarkBusy();
        switch (app.GetDeviceState()) {
            case kDeviceStateIdle:
                app.StartListening();
                break;
            case kDeviceStateListening:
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
                if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle) {
                    return;
                }
                MarkBusy();
                display_->taco().Flash("silly", kDizzyMs);  // "silly" is his dizzy face
            },
            .pickup = [this]() {
                // Wake a dimmed screen. Nothing else: a Mini riding in a bag must still be able to switch itself off.
                if (dimmed_ && !face_down_) {
                    MarkBusy();
                }
            },
            .face_down = [this](bool down) {
                face_down_ = down;
                display_->SetFaceDown(down);
                if (alarm_.showing()) {
                    return;
                }
                if (down) {
                    dimmed_ = true;
                    GetBacklight()->SetBrightness(kFaceDownBrightness);
                } else {
                    dimmed_ = true;  // so MarkBusy brings the brightness back
                    MarkBusy();
                }
            },
            .lean = [this](int deg) { display_->taco().Lean(deg); },
        });
        alarm_.Begin(i2c_bus_, display_, {
            .light = [this](int percent) {
                if (asleep_.exchange(false)) {
                    display_->SetAsleep(false);  // LVGL task: the alarm wakes a Mini that was switched "off" on its charger
                }
                dimmed_ = false;
                power_save_timer_->WakeUp();
                if (GetBacklight()->brightness() != percent) {
                    GetBacklight()->SetBrightness(static_cast<uint8_t>(percent));
                }
            },
            .done = [this]() {
                GetBacklight()->RestoreBrightness();
                last_busy_s_ = NowSeconds();
            },
            .ring = []() {
                Application::GetInstance().Schedule([]() {
                    auto& app = Application::GetInstance();
                    if (app.GetDeviceState() == kDeviceStateIdle) {
                        app.PlaySound(Lang::Sounds::OGG_SUCCESS);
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

    void InitializeDisplay() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;

        // 液晶屏控制IO初始化
        ESP_LOGD(TAG, "Install panel IO");
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = EXAMPLE_PIN_NUM_LCD_CS;
        io_config.dc_gpio_num = GPIO_NUM_NC;
        io_config.spi_mode = 0;
        io_config.pclk_hz = 40 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 32;
        io_config.lcd_param_bits = 8;
        io_config.flags.quad_mode = true;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &io_config, &panel_io));

        // 初始化液晶屏驱动芯片
        ESP_LOGD(TAG, "Install LCD driver");
        const co5300_vendor_config_t vendor_config = {
            .init_cmds = &vendor_specific_init[0],
            .init_cmds_size = sizeof(vendor_specific_init) / sizeof(co5300_lcd_init_cmd_t),
            .flags = {
                .use_qspi_interface = 1,
            }};

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = EXAMPLE_PIN_NUM_LCD_RST;
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = 16;
        panel_config.vendor_config = (void* )&vendor_config;
        ESP_ERROR_CHECK(esp_lcd_new_panel_co5300(panel_io, &panel_config, &panel));
        esp_lcd_panel_reset(panel);
        esp_lcd_panel_init(panel);
        esp_lcd_panel_invert_color(panel, false);
        esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);
        esp_lcd_panel_disp_on_off(panel, true);
        display_ = new CustomLcdDisplay(panel_io, panel,
                                        DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
        display_->taco().OnTap([this]() { OnTacoTap(); });
        display_->OnCardAnswer([this](const std::string& id, const char* answer, bool read) { OnCardAnswer(id, answer, read); });
        display_->SetStoryHooks([this](const std::string& id, int choice) { OnStoryChoice(id, choice); }, [this]() { OnTacoTap(); });
        display_->SetWifiHooks({
            .busy = [this]() { MarkBusy(); },
            .phone_setup = [this]() { EnterWifiConfigMode(); },
            // Hearing a password needs the server, so the Mini must be idle and online.
            .listen_start = [this]() {
                auto& app = Application::GetInstance();
                if (app.GetDeviceState() != kDeviceStateIdle || !WifiManager::GetInstance().IsConnected()) {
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
        backlight_ = new CustomBacklight(panel_io);
        backlight_->RestoreBrightness();
    }

    void InitializeTouch() {
        esp_lcd_touch_handle_t tp;
        esp_lcd_touch_config_t tp_cfg = {
            .x_max = DISPLAY_WIDTH - 1,
            .y_max = DISPLAY_HEIGHT - 1,
            .rst_gpio_num = PIN_NUM_TOUCH_RST,
            .int_gpio_num = PIN_NUM_TOUCH_INT,
            .levels = {
                .reset = 0,
                .interrupt = 0,
            },
            .flags = {
                .swap_xy = 0,
                .mirror_x = 0,
                .mirror_y = 0,
            },
        };
        esp_lcd_panel_io_handle_t tp_io_handle = NULL;
        esp_lcd_panel_io_i2c_config_t tp_io_config = ESP_LCD_TOUCH_IO_I2C_CST9217_CONFIG();
        tp_io_config.scl_speed_hz = 400*  1000;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus_, &tp_io_config, &tp_io_handle));
        ESP_LOGI(TAG, "Initialize touch controller");
        ESP_ERROR_CHECK(esp_lcd_touch_new_i2c_cst9217(tp_io_handle, &tp_cfg, &tp));
        const lvgl_port_touch_cfg_t touch_cfg = {
            .disp = lv_display_get_default(),
            .handle = tp,
        };
        lvgl_port_add_touch(&touch_cfg);
        ESP_LOGI(TAG, "Touch panel initialized successfully");
    }

    // 初始化工具
    void InitializeTools() {
        auto &mcp_server = McpServer::GetInstance();
        // Mini Taco: the stock tool that starts the phone hotspot page from a message is left out. The page is an
        // open network, so it is started only by a person at the Mini (the Wi-Fi screen's "Use a phone").

        // Mini Taco: the server's own tools. Claude is never given these; the Taco server calls them itself.
        mcp_server.AddTool("self.card.show",
            "Show a card on the screen. kind is \"confirm\" (Yes or No) or \"checkin\" (OK).",
            PropertyList({Property("id", kPropertyTypeString), Property("kind", kPropertyTypeString),
                          Property("title", kPropertyTypeString), Property("body", kPropertyTypeString)}),
            [this](const PropertyList& properties) {
                MarkBusy();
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
        mcp_server.AddTool("self.taco.set_spicy",
            "Switch the taco's Spicy faces on or off.",
            PropertyList({Property("on", kPropertyTypeBoolean)}),
            [this](const PropertyList& properties) {
                display_->taco().SetSpicy(properties["on"].value<bool>());
                return true;
            });
    }

public:
    WaveshareEsp32s3TouchAMOLED2inch16() : boot_button_(BOOT_BUTTON_GPIO), power_button_(POWER_BUTTON_GPIO, true, 2000),
                                           volume_button_(VOLUME_BUTTON_GPIO) {
        InitializePowerSaveTimer();
        InitializeCodecI2c();
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75
        InitializeTca9554();
#endif
        InitializeAxp2101();
        InitializeSpi();
        InitializeDisplay();
        InitializeTouch();
        InitializeButtons();
        InitializeTools();
        InitializeLineTimer();
        InitializeMotionAndAlarm();
        WifiManager::GetInstance().SetConnectFailedCallback([this](const std::string& ssid, int reason, bool chosen) {
            display_->wifi().OnConnectFailed(ssid, reason, chosen);
        });
    }

    // Mini Taco: with no saved network, or none of them near, the Wi-Fi screen opens. The station keeps looking
    // in the background and joins a network it knows the moment one appears, which closes the screen again.
    // The stock firmware started the phone hotspot page here, which left a Mini away from home stuck on it.
    bool OnNoKnownNetwork(bool have_saved) override {
        display_->wifi().Open(have_saved ? "No known Wi-Fi nearby" : "Pick a network", true);
        return true;
    }

    // Mini Taco: the phone setup page is an open network, so it must not be able to point the Mini at another
    // server. With the advanced settings left out, the page can only save a Wi-Fi network.
    bool PortalAdvancedSettings() override { return false; }

    void SetNetworkEventCallback(NetworkEventCallback callback) override {
        WifiBoard::SetNetworkEventCallback([this, callback](NetworkEvent event, const std::string& data) {
            if (event == NetworkEvent::Connected) {
                display_->wifi().OnConnected(data);
            }
            if (callback) {
                callback(event, data);
            }
        });
    }

    virtual AudioCodec* GetAudioCodec() override {
        static CharmAudioCodec audio_codec(
            i2c_bus_, 
            AUDIO_INPUT_SAMPLE_RATE, 
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK, 
            AUDIO_I2S_GPIO_BCLK, 
            AUDIO_I2S_GPIO_WS, 
            AUDIO_I2S_GPIO_DOUT, 
            AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN, 
            AUDIO_CODEC_ES8311_ADDR, 
            AUDIO_CODEC_ES7210_ADDR, 
            AUDIO_INPUT_REFERENCE,
            30.0f, -1, 0.0f, AUDIO_CODEC_PA_VOLTAGE);
        return &audio_codec;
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

DECLARE_BOARD(WaveshareEsp32s3TouchAMOLED2inch16);
