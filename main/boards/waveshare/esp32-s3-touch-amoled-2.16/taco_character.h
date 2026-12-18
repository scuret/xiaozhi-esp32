// Claude Charm: draws the taco character in place of the stock emoji.
// The decoding and the faces live in components/taco (copied from the minitaco repo; do not edit it here).
// Status: builds. Never run on the board.
#ifndef TACO_CHARACTER_H
#define TACO_CHARACTER_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <lvgl.h>

#include "taco_face.h"
#include "taco_motion.h"
#include "taco_pack.h"

class TacoCharacter {
public:
    // Call with the display lock held. hide1 and hide2 are the stock emoji objects, hidden once the taco shows.
    // The taco appears when the pack ("taco_pack.bin") is found in the assets partition.
    void Begin(lv_obj_t* parent, lv_obj_t* hide1, lv_obj_t* hide2);

    // Any thread. Takes the base firmware's emotion names and the taco's own mood names.
    // Returns true when the name is known and the taco is on screen.
    bool SetEmotion(const char* emotion);

    // Any thread. Give it the audio on its way to the speaker: the speaking mouth follows its loudness.
    static void HearOutput(const int16_t* pcm, size_t samples);

private:
    static constexpr uint32_t kTickMs = 33;
    static constexpr char kPackName[] = "taco_pack.bin";

    void Tick();
    void OnTouch(lv_event_t* e);
    bool Load();
    void Fail(const char* why, int code);

    lv_obj_t* image_ = nullptr;
    lv_obj_t* hide_[2] = {nullptr, nullptr};
    lv_image_dsc_t dsc_ = {};
    taco_pack_t* pack_ = nullptr;
    taco_view_t view_ = {};
    uint16_t* pixels_ = nullptr;

    std::atomic<bool> ready_{false};
    std::atomic<int> mood_{TACO_MOOD_idle};
    bool failed_ = false;
    bool spicy_ = false;
    int shown_ = -1;
    int hot_ = -1;
    uint32_t mood_start_ = 0;
    uint32_t last_try_ = 0;

    // Head turning: a sideways drag on him, then he eases back and sways on his own. LVGL task only.
    taco_head_t head_ = {};
    lv_point_t press_ = {0, 0};

    // The loudness of the last audio block and when it was measured (milliseconds since boot).
    static std::atomic<uint8_t> loud_;
    static std::atomic<uint32_t> loud_ms_;
};

#endif
