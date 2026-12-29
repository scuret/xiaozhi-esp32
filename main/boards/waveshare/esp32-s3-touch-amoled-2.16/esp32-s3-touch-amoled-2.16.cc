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
#include "assets/lang_config.h"

#include <atomic>
#include <cstring>
#include <cJSON.h>
#include <esp_timer.h>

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
        // Mini Taco: approval cards and reminder cards cover the taco until they are answered.
        cards_.Begin(this, on_card_answer_);
    }

    TacoCharacter& taco() { return taco_; }
    CharmCards& cards() { return cards_; }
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
    std::atomic<int64_t> last_busy_s_{0};
    std::atomic<bool> dimmed_{false};

    static int64_t NowSeconds() { return esp_timer_get_time() / 1000000; }

    void MarkBusy() {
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
        if (state == kDeviceStateListening || state == kDeviceStateSpeaking || state == kDeviceStateConnecting) {
            MarkBusy();
            return;
        }
        if (state != kDeviceStateIdle || display_ == nullptr) {
            return;  // starting, setting up Wi-Fi, pairing or updating: leave it alone
        }
        int64_t idle = NowSeconds() - last_busy_s_;
        int64_t touch = lv_display_get_inactive_time(nullptr) / 1000;
        if (touch < idle) {
            idle = touch;
        }
        if (idle < kDimSeconds && dimmed_) {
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
        power_button_.OnClick([this]() { MarkBusy(); });

        // Mini Taco: the third button, marked IO18, is the volume. Each press is one step louder, and from the
        // loudest it goes back round to the quietest. The server keeps the volume, inside what the grown-up
        // allows, so the press goes there and the new volume comes back through the volume tool.
        volume_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            DeviceState state = app.GetDeviceState();
            if (state != kDeviceStateIdle && state != kDeviceStateSpeaking && state != kDeviceStateListening) {
                return;  // starting, setting up Wi-Fi, pairing or updating
            }
            MarkBusy();
            app.StayConnected();  // if the line had closed, open it first: both run in order on the main task
            app.SendMcpMessage("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/volume\",\"params\":{}}");
            esp_timer_stop(volume_beep_timer_);
            esp_timer_start_once(volume_beep_timer_, 700 * 1000);
        });
        power_button_.OnLongPress([this]() {
            ESP_LOGI(TAG, "PWR held: switching off");
            display_->SetChatMessage("system", "Goodbye!");
            vTaskDelay(pdMS_TO_TICKS(900));
            pmic_->PowerOff();
        });
    }

    // Mini Taco: a tap on the taco starts a question, and the server ends it after a pause. A tap while he listens
    // sends the question now, and a tap while he talks stops him.
    void OnTacoTap() {
        auto& app = Application::GetInstance();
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

    // A card was answered on the screen. The server decides what the answer does.
    void OnCardAnswer(const std::string& id, const char* answer, bool read) {
        MarkBusy();
        cJSON* params = cJSON_CreateObject();
        cJSON_AddStringToObject(params, "id", id.c_str());
        cJSON_AddStringToObject(params, "answer", answer);
        cJSON_AddBoolToObject(params, "read", read);
        cJSON* note = cJSON_CreateObject();
        cJSON_AddStringToObject(note, "jsonrpc", "2.0");
        cJSON_AddStringToObject(note, "method", "notifications/card");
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
        mcp_server.AddTool("self.system.reconfigure_wifi",
            "End this conversation and enter WiFi configuration mode.\n"
            "**CAUTION** You must ask the user to confirm this action.",
            PropertyList(), [this](const PropertyList& properties) {
                EnterWifiConfigMode();
                return true;
            });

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
