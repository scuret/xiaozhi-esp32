// Mini Taco: the visual timer. A grown-up or Taco starts one ("five minutes to brush teeth"), and the Mini draws
// it and counts it down by itself, so it keeps going with Wi-Fi down.
//
// How it looks: a thick ring round a smaller taco, open at the bottom like a horseshoe. The lit part of the ring
// is the time left. It empties clockwise and turns from lettuce green to the shell's gold and then tomato red, so
// a child who cannot read numbers can still tell. The minutes and seconds sit in the ring's opening with the
// label under them. While Taco listens or talks he is his usual size again and the timer is a small ring in the
// top left corner. At zero a gold "Time's up!" banner shows over everything and a chime repeats for 20 seconds.
// A tap anywhere or a side button takes the banner away.
//
// Stopping it by hand takes two taps on the small X (the first asks "Tap X again to stop").
// The rules are in mini_timer_logic.h, which is tested on a computer.
// Status: builds. Never run on a board.
#ifndef MINI_TIMER_H
#define MINI_TIMER_H

#include <atomic>
#include <functional>
#include <string>

#include <lvgl.h>

#include "display/display.h"
#include "mini_timer_logic.h"

class MiniTimer {
public:
    // All of these run with the display lock held, on the LVGL task or the task that called in.
    struct Hooks {
        std::function<void(const mini::TimerResult&)> result;  // a timer ended: the server is owed this
        std::function<void()> chime;                           // play the chime once
        std::function<void()> attention;                       // zero: light the screen
        std::function<void()> busy;                            // a finger on the timer counts as use
        std::function<void(int scale)> taco_scale;             // the taco's size in 256ths (256: his usual size)
        std::function<void(bool on)> happy;                    // "Time's up!": his happy face, on and off
    };
    // Call once the taco is on the display's own screen, and before the things that cover him are made.
    void Begin(Display* display, Hooks hooks);
    // Call after the story picture is made and before the cards, so the small ring shows over a story.
    void BuildSmall();

    // Any task. Starts a countdown now, replacing a running one (which is reported as "replaced").
    void Start(const std::string& id, const std::string& label, int seconds);
    // Any task. Ends a countdown, or takes "Time's up!" away. True when there was one.
    bool Cancel(mini::TimerWhy why);
    // Any task. A tap or a button on "Time's up!". True when it was showing, and the press must do nothing else.
    bool Dismiss();
    // LVGL task. Taco is listening, talking, or connecting: the timer makes room for him.
    void SetTalking(bool talking);
    // Any task. True while a countdown runs: fills in what the status report needs.
    bool Status(std::string* id, int* left_s);

    // Any task.
    bool running() const { return running_; }   // counting down
    bool done() const { return done_; }         // "Time's up!" is showing
    bool chiming() const { return chiming_; }   // and still chiming

private:
    static constexpr uint32_t kTickMs = 200;
    static constexpr int kSpan = 270, kOpenAt = 45;  // the ring runs clockwise from 135 to 45 degrees (0 is right)
    static constexpr int kSmallSize = 68, kSmallWidth = 8;
    static constexpr uint32_t kTrack = 0x2C2C2C;
    static constexpr int64_t kPulseMs = 600;

    static int64_t NowMs();
    void Tick();
    void Apply();
    void Refresh(int64_t now, bool force);
    void DrawRing(lv_event_t* e, int width);
    void OnX();
    void ShowX(bool armed);

    Display* display_ = nullptr;
    Hooks hooks_;
    mini::Countdown count_;      // guarded by the display lock, like everything below
    mini::ConfirmTap confirm_;
    bool talking_ = false;
    bool x_armed_ = false;
    int shown_scale_ = 256;
    int shown_sweep_ = -1, shown_left_ = -1;
    uint32_t shown_color_ = 0;
    bool shown_pulse_ = false;
    std::atomic<bool> running_{false}, done_{false}, chiming_{false};
    lv_timer_t* timer_ = nullptr;
    lv_obj_t* ring_ = nullptr;
    lv_obj_t* time_ = nullptr;
    lv_obj_t* label_ = nullptr;
    lv_obj_t* x_ = nullptr;
    lv_obj_t* small_ = nullptr;
    lv_obj_t* small_time_ = nullptr;
    lv_obj_t* done_cover_ = nullptr;
    lv_obj_t* done_label_ = nullptr;
};

#endif
