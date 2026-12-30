// Mini Taco: the walkie-talkie. Two Tacos talk through the server, one side at a time: hold to talk, let go to
// listen. The server decides who may call whom. This file is the screens, and the rules are in
// mini_walkie_logic.h, which is tested on a computer.
//
// Four screens, all drawn from shapes with a few words as support, so no reading is needed:
//   Incoming: "<Name> is calling" over a small happy taco, a red "No thanks" on the left and a green "Answer" on
//             the right, far apart. The chime repeats until an answer or 30 seconds.
//   Calling:  "Calling <Name>..." over the taco, and one red Cancel.
//   Open:     the friend's name, one very large round button to hold (BOOT held does the same), a line of words
//             under it, and a red End that is held for a moment. The big button is the picture of who has the
//             floor: blue with a microphone (nobody: "Hold to talk"), green with a lit microphone and a beating
//             ring (me), dark with a gold speaker and moving waves (the friend).
//   Live:     when both Minis have echo cancelling the server makes the open call live: both talk and hear at
//             once. The big button is then green with the lit microphone and says "Live call. Hold to mute".
//             Held, it turns dark with the speaker, this side's sound is not sent, and the friend is still heard.
//             End is the same red button, held for a moment.
//   Closing:  one short kind line for about two seconds, then the taco.
// The call screen covers the taco, so his lips never move for a friend's voice.
// Status: builds. Never run on a board.
#ifndef MINI_WALKIE_H
#define MINI_WALKIE_H

#include <atomic>
#include <functional>
#include <string>

#include <lvgl.h>

#include "display/display.h"
#include "mini_walkie_logic.h"

class MiniWalkie {
public:
    // All of these run with the display lock held, on the LVGL task or the task that called in.
    struct Hooks {
        std::function<void(const std::string& id, mini::WalkieEvent event)> event;  // tell the server
        std::function<void(bool open)> mic;    // open or shut the call's microphone
        std::function<void(bool on)> live;     // a live call: the microphone open both ways, with echo cancelling
        std::function<void(bool muted)> live_mute;  // a live call: the big button is held, send no sound
        std::function<void()> chime;           // play the ring once
        std::function<void()> attention;       // light the screen
        std::function<void()> busy;            // a finger on the call counts as use
        std::function<bool()> ears_on;         // may the microphone open?
        std::function<void()> ears_nudge;      // the ears are off: show why nothing happened
        std::function<bool()> playing;         // a voice is playing now
        std::function<void()> check_line;      // about once a second in a call: is the line still open?
        // The display fills these in.
        std::function<void(int scale)> taco_scale;  // his size in 256ths while the call shows him. 0: no say.
        std::function<void(bool on)> happy;         // his happy face while it rings
        std::function<void(bool on)> covered;       // the call hides him: he need not be drawn
        std::function<bool()> window_ok;            // nothing else covers him, so he can show between the bands
    };
    // Call last, after everything else on the display's own screen is made, so a call covers all of it.
    void Begin(Display* display, Hooks hooks);

    // Any task: the server's tools. Each returns nullptr, or why not as text. Each is safe to call twice.
    const char* Ring(const std::string& id, const std::string& name, const mini::WalkieBlock& block);
    const char* Calling(const std::string& id, const std::string& name, const mini::WalkieBlock& block);
    const char* Open(const std::string& id, const std::string& name, const mini::WalkieBlock& block);
    const char* Floor(const std::string& id, const std::string& who);
    // The open call becomes live, both ways at once (on false: back to one side at a time). can_cancel: this board
    // has echo cancelling. An error changes nothing.
    const char* Live(const std::string& id, bool on, bool can_cancel);
    void Close(const std::string& id, const std::string& why);

    // Any task. BOOT went down or up during a call: the same as the big button.
    void TalkKey(bool down);
    // Any task. The alarm, a held PWR, "off", or ears off: the call ends now and the server is told.
    void Abort();
    // Any task. The line to the server closed: the call is over.
    void LineLost();
    // Any task. True while there is a call to report: fills in what the status report needs.
    bool Status(std::string* id, std::string* state);

    // Any task.
    bool active() const { return active_; }    // calling, ringing, or open
    bool showing() const { return showing_; }  // the call has the screen, which includes the kind line

private:
    static constexpr uint32_t kTickMs = 100;
    static constexpr int64_t kPulseMs = 450, kLineCheckMs = 1000;
    static constexpr uint32_t kGreen = 0x1E8E5A, kBlue = 0x2F6DB5, kDark = 0x2C2C2C;
    enum Icon { kIconAnswer = 1, kIconHangUp = 2 };

    static int64_t NowMs();
    void Act(const mini::Walkie::Do& what);
    void Refresh();
    void Tick();
    void TalkDown();
    void OnTalk(lv_event_t* e);
    void OnEnd(lv_event_t* e);
    void DrawTalk(lv_event_t* e);
    lv_obj_t* MakeBand(int y, int height);
    lv_obj_t* MakeButton(lv_obj_t* parent, int width, int height, uint32_t color, Icon icon, const char* text);
    static void DrawIcon(lv_event_t* e);
    // A telephone handset from one thick arc and two round ends. middle is where the arch's top points, in
    // degrees (270 is straight up, which is the handset lying down: "hang up").
    static void DrawHandset(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t size, lv_color_t color, int middle);
    static void DrawMic(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t size, lv_color_t color);
    // A loudspeaker with up to three waves coming out of it.
    static void DrawWaves(lv_layer_t* layer, int32_t cx, int32_t cy, int32_t size, lv_color_t color, int waves);

    Display* display_ = nullptr;
    Hooks hooks_;
    mini::Walkie call_;  // guarded by the display lock, like everything below
    mini::HoldPress end_hold_{mini::kWalkieEndHoldMs};
    std::atomic<bool> active_{false}, showing_{false};
    bool happy_on_ = false, covered_on_ = false, window_shown_ = false;
    int scale_shown_ = 0;
    int64_t end_hint_until_ms_ = 0, line_check_ms_ = 0;
    int pulse_shown_ = -1, end_fill_shown_ = -1;
    std::string title_shown_, line_shown_;

    lv_timer_t* timer_ = nullptr;
    lv_obj_t* panel_ = nullptr;     // the whole screen: clear, and it takes every touch
    lv_obj_t* top_ = nullptr;       // the black band over the taco, with the words
    lv_obj_t* mid_ = nullptr;       // black between the bands, when the taco cannot show there
    lv_obj_t* bottom_ = nullptr;    // the black band under him, with the buttons
    lv_obj_t* title_ = nullptr;
    lv_obj_t* answer_ = nullptr;
    lv_obj_t* decline_ = nullptr;
    lv_obj_t* cancel_ = nullptr;
    lv_obj_t* open_ = nullptr;      // the call screen: black, over the three bands
    lv_obj_t* name_ = nullptr;
    lv_obj_t* talk_ = nullptr;
    lv_obj_t* line_ = nullptr;
    lv_obj_t* end_ = nullptr;
};

#endif
