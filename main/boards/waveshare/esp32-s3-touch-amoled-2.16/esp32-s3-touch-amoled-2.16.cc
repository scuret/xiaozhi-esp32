// Mini Taco on the Waveshare ESP32-S3-Touch-AMOLED-2.16. Everything the Mini does is in ../mini_common. This file
// is only what this board is made of: its CO5300 panel, its CST9217 touch chip, its two-chip audio codec, and its
// PWR and volume buttons on pins of their own.
#include "../mini_common/mini_board.h"

#include "codecs/box_audio_codec.h"
#include "esp_lcd_co5300.h"
#include <esp_lcd_touch_cst9217.h>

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

// Claude Charm: the same codec, but the taco hears what is played so his mouth can follow it.
class CharmAudioCodec : public BoxAudioCodec {
public:
    using BoxAudioCodec::BoxAudioCodec;
    void OutputData(std::vector<int16_t>& data) override {
        TacoCharacter::HearOutput(data.data(), data.size());
        MiniPlayLevel::Hear(data.data(), data.size());  // Mini Taco: voice interrupt needs to know how loud he is
        // Mini Taco: the bass this small speaker cannot play is taken out before the amplifier (mini_logic.h).
        high_pass_.Process(data.data(), data.size());
        BoxAudioCodec::OutputData(data);
    }

    // Mini Taco: the Mini's own volume scale (mini::ChipVolume in mini_logic.h), in place of the stock one.
    void SetOutputVolume(int volume) override {
        ESP_ERROR_CHECK(esp_codec_dev_set_out_vol(output_dev_, mini::ChipVolume(volume)));
        AudioCodec::SetOutputVolume(volume);
    }
    void EnableOutput(bool enable) override {
        BoxAudioCodec::EnableOutput(enable);
        if (enable) {
            esp_codec_dev_set_out_vol(output_dev_, mini::ChipVolume(output_volume_));
        }
    }

private:
    mini::SpeakerHighPass high_pass_{AUDIO_OUTPUT_SAMPLE_RATE};
};

class WaveshareEsp32s3TouchAMOLED2inch16 : public MiniTacoBoard {
private:
    Button power_button_;
    Button volume_button_;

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
        AttachDisplay(panel_io, panel, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y);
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
        AttachTouch(tp);
    }

    void InitializeButtons() {
        InitializeBootButton();

        // Mini Taco: the PWR button. The power chip itself switches the Mini on at a press, with the processor
        // still off, and cuts the power after a 4 second hold whatever the firmware is doing. The firmware also
        // sees the button, so a 2 second hold says goodbye and switches off cleanly, and a short press lights a
        // sleeping screen. On a charger the power chip may keep the Mini on.
        power_button_.OnClick([this]() { OnPwrClick("pin"); });

        // Mini Taco: the third button, marked IO18, is the volume.
        volume_button_.OnClick([this]() { OnVolumeClick(); });
        power_button_.OnLongPress([this]() { OnPwrHold("pin"); });
    }

public:
    WaveshareEsp32s3TouchAMOLED2inch16() : power_button_(POWER_BUTTON_GPIO, true, 2000),
                                           volume_button_(VOLUME_BUTTON_GPIO) {
        InitializePowerSaveTimer();
        InitializeCodecI2c();
        InitializeAxp2101();
        InitializeSpi();
        InitializeDisplay();
        InitializeTouch();
        InitializeButtons();
        InitializeTools();
        InitializeLineTimer();
        InitializeMotionAndAlarm();
        FinishStart();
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
};

DECLARE_BOARD(WaveshareEsp32s3TouchAMOLED2inch16);
