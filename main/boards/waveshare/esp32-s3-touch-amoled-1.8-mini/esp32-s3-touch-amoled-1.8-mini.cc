// Mini Taco on the Waveshare ESP32-S3-Touch-AMOLED-1.8. Everything the Mini does is in ../mini_common. This file is
// only what this board is made of. One build runs on both boards Waveshare made under this name:
//   the first board: SH8601 screen chip, FT3168 touch chip at I2C address 0x38
//   V2:              CO5300 screen chip (its picture starts at column 16), CST820 touch chip at 0x15
// It asks which touch address answers at the start, as Waveshare's own code does, and logs what it found.
// Status: builds. It has never run on either board. README.md gives each pin's source and what to check first.
#include "../mini_common/mini_board.h"

#include "codecs/es8311_audio_codec.h"
#include "esp_io_expander_tca9554.h"
#include "esp_lcd_co5300.h"
#include "esp_lcd_sh8601.h"
#include <esp_lcd_touch_cst816s.h>
#include <esp_lcd_touch_ft5x06.h>

// Both lists are Waveshare's own for this board (waveshare_boards, include/waveshare_amoled_1_8.h).
static const sh8601_lcd_init_cmd_t v1_init[] = {
    {0x11, (uint8_t[]){0x00}, 0, 120},
    {0x44, (uint8_t[]){0x01, 0xD1}, 2, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 10},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0x6F}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xBF}, 4, 0},
    {0x51, (uint8_t[]){0x00}, 1, 10},
    {0x29, (uint8_t[]){0x00}, 0, 10},
    {0x51, (uint8_t[]){0xFF}, 1, 0},
};
static const co5300_lcd_init_cmd_t v2_init[] = {
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0xFF}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0x6F}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xBF}, 4, 0},
    {0x11, (uint8_t[]){0x00}, 0, 100},
    {0x29, (uint8_t[]){0x00}, 0, 0},
};

// Claude Charm: the same codec, but the taco hears what is played so his mouth can follow it.
// This board has one ES8311 chip and one microphone: no second microphone and no echo reference. The stock codec
// class says so itself (one input channel, no reference), and the audio engine leaves echo cancelling off for it.
class CharmAudioCodec : public Es8311AudioCodec {
public:
    using Es8311AudioCodec::Es8311AudioCodec;
    void OutputData(std::vector<int16_t>& data) override {
        TacoCharacter::HearOutput(data.data(), data.size());
        // Mini Taco: the bass this small speaker cannot play is taken out before the amplifier (mini_logic.h).
        high_pass_.Process(data.data(), data.size());
        Es8311AudioCodec::OutputData(data);
    }

protected:
    // Mini Taco: the Mini's own volume scale (mini::ChipVolume in mini_logic.h), in place of the stock one.
    int ChipVolume(int volume) const override { return mini::ChipVolume(volume); }

private:
    mini::SpeakerHighPass high_pass_{AUDIO_OUTPUT_SAMPLE_RATE};
};

class WaveshareEsp32s3TouchAMOLED1inch8Mini : public MiniTacoBoard {
private:
    esp_io_expander_handle_t io_expander_ = nullptr;
    mini::Amoled18 found_;
    bool touch_answers_ = false;

    // The expander holds the screen's reset (EXIO0), the screen's power enable (EXIO1), and the touch chip's reset
    // (EXIO2). They are pulsed low once, as the stock firmware for this board does. EXIO7 is the memory card's chip
    // select, held high so the card stays off the bus. EXIO4 follows the PWR key and is left as an input.
    void InitializeTca9554() {
        esp_err_t ret = esp_io_expander_new_i2c_tca9554(i2c_bus_, I2C_ADDRESS, &io_expander_);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "The expander did not answer (%s). The screen cannot be reset.", esp_err_to_name(ret));
            return;
        }
        const uint32_t resets = IO_EXPANDER_PIN_NUM_0 | IO_EXPANDER_PIN_NUM_1 | IO_EXPANDER_PIN_NUM_2;
        ret = esp_io_expander_set_dir(io_expander_, resets | IO_EXPANDER_PIN_NUM_7, IO_EXPANDER_OUTPUT);
        ret |= esp_io_expander_set_dir(io_expander_, IO_EXPANDER_PIN_NUM_4, IO_EXPANDER_INPUT);
        ret |= esp_io_expander_set_level(io_expander_, IO_EXPANDER_PIN_NUM_7, 1);
        ret |= esp_io_expander_set_level(io_expander_, resets, 1);
        vTaskDelay(pdMS_TO_TICKS(100));
        ret |= esp_io_expander_set_level(io_expander_, resets, 0);
        vTaskDelay(pdMS_TO_TICKS(300));
        ret |= esp_io_expander_set_level(io_expander_, resets, 1);
        vTaskDelay(pdMS_TO_TICKS(150));  // Waveshare waits this long before it asks the touch chip anything
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "The expander did not take its settings.");
        }
    }

    // Which board is this? Asked right after the reset, while the touch chip is sure to be awake.
    void FindBoard() {
        bool at_15 = i2c_master_probe(i2c_bus_, mini::kTouchAddrCst820, 100) == ESP_OK;
        bool at_38 = i2c_master_probe(i2c_bus_, mini::kTouchAddrFt3168, 100) == ESP_OK;
        found_ = mini::PickAmoled18(at_15, at_38);
        touch_answers_ = found_.rev != mini::Amoled18::Rev::kNone;
        if (touch_answers_) {
            ESP_LOGI(TAG, "1.8 board found: %s", found_.name);
        } else {
            // Waveshare now ships V2 only, so that is the better guess. The screen may still work; touch will not.
            found_ = mini::PickAmoled18(true, false);
            ESP_LOGE(TAG, "1.8 board: no touch chip answered at 0x15 or 0x38. Trying the V2 screen, with no touch.");
        }
    }

    void InitializeDisplay() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;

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

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = EXAMPLE_PIN_NUM_LCD_RST;  // none: the expander did the reset
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = 16;
        if (found_.rev == mini::Amoled18::Rev::kV1) {
            const sh8601_vendor_config_t vendor_config = {
                .init_cmds = &v1_init[0],
                .init_cmds_size = sizeof(v1_init) / sizeof(v1_init[0]),
                .flags = {
                    .use_qspi_interface = 1,
                }};
            panel_config.vendor_config = (void*)&vendor_config;
            ESP_ERROR_CHECK(esp_lcd_new_panel_sh8601(panel_io, &panel_config, &panel));
            esp_lcd_panel_reset(panel);
            esp_lcd_panel_init(panel);
        } else {
            const co5300_vendor_config_t vendor_config = {
                .init_cmds = &v2_init[0],
                .init_cmds_size = sizeof(v2_init) / sizeof(v2_init[0]),
                .flags = {
                    .use_qspi_interface = 1,
                }};
            panel_config.vendor_config = (void*)&vendor_config;
            ESP_ERROR_CHECK(esp_lcd_new_panel_co5300(panel_io, &panel_config, &panel));
            esp_lcd_panel_reset(panel);
            esp_lcd_panel_init(panel);
            // The 368 visible columns start at column 16 of this panel's memory. The panel driver adds it.
            esp_lcd_panel_set_gap(panel, found_.offset_x, 0);
        }
        esp_lcd_panel_invert_color(panel, false);
        esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);
        esp_lcd_panel_disp_on_off(panel, true);
        AttachDisplay(panel_io, panel, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y);
    }

    // A touch chip that fails to start is logged and left out: the Mini still starts, and BOOT still works.
    void InitializeTouch() {
        if (!touch_answers_) {
            return;
        }
        esp_lcd_touch_handle_t tp = nullptr;
        esp_lcd_touch_config_t tp_cfg = {
            .x_max = DISPLAY_WIDTH,
            .y_max = DISPLAY_HEIGHT,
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
        const bool v1 = found_.rev == mini::Amoled18::Rev::kV1;
        esp_lcd_panel_io_handle_t tp_io_handle = NULL;
        esp_lcd_panel_io_i2c_config_t tp_io_config = {};
        tp_io_config.dev_addr = v1 ? mini::kTouchAddrFt3168 : mini::kTouchAddrCst820;
        tp_io_config.scl_speed_hz = 400 * 1000;
        tp_io_config.control_phase_bytes = 1;
        tp_io_config.dc_bit_offset = 0;
        tp_io_config.lcd_cmd_bits = 8;
        tp_io_config.lcd_param_bits = 0;
        tp_io_config.flags.disable_control_phase = 1;
        esp_err_t ret = esp_lcd_new_panel_io_i2c(i2c_bus_, &tp_io_config, &tp_io_handle);
        if (ret == ESP_OK) {
            ret = v1 ? esp_lcd_touch_new_i2c_ft5x06(tp_io_handle, &tp_cfg, &tp)
                     : esp_lcd_touch_new_i2c_cst816s(tp_io_handle, &tp_cfg, &tp);
        }
        if (ret != ESP_OK || tp == nullptr) {
            ESP_LOGE(TAG, "The touch chip did not start (%s). The screen will not take touches.", esp_err_to_name(ret));
            return;
        }
        AttachTouch(tp);
    }

public:
    WaveshareEsp32s3TouchAMOLED1inch8Mini() {
        InitializePowerSaveTimer();
        InitializeCodecI2c();
        InitializeTca9554();
        FindBoard();
        // Waveshare's own code sets the power chip's rails and charger on the first board only, and leaves V2 as
        // it powers on. This does the same.
        InitializeAxp2101(found_.rev == mini::Amoled18::Rev::kV1);
        InitializeSpi();
        InitializeDisplay();
        InitializeTouch();
        // BOOT is the only button with a pin. A short click is the volume and a hold is talking (mini_layout.h).
        // PWR is read from the power chip (KeyTick).
        InitializeBootButton();
        InitializeTools();
        InitializeLineTimer();
        InitializeMotionAndAlarm();
        FinishStart();
    }

    virtual AudioCodec* GetAudioCodec() override {
        static CharmAudioCodec audio_codec(i2c_bus_, I2C_NUM_0, AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK, AUDIO_I2S_GPIO_BCLK, AUDIO_I2S_GPIO_WS, AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN, AUDIO_CODEC_ES8311_ADDR, true, false, AUDIO_CODEC_PA_VOLTAGE);
        return &audio_codec;
    }
};

DECLARE_BOARD(WaveshareEsp32s3TouchAMOLED1inch8Mini);
