// Mini Taco: the hop counter's screen. The server starts a count (self.hop.start), and the Mini counts the
// child's hops from the motion chip while the child holds or carries it.
//
// How it looks: a black screen with the count as one big number in the middle, drawn from rounded bars because
// the screen has no large font. A thick ring round it is the time left: it empties clockwise and turns from
// lettuce green to gold to tomato red, as the visual timer's does. Under the number is the goal ("of 10"). The
// taco is not shown: the number needs the room, and he is not drawn while this screen covers him.
//
// How it ends: the goal is reached, the time runs out, the X in the top right corner is tapped, a side button is
// pressed, or the board says so (a call, the alarm, "off", the server's stop). The last number stays for a
// moment, or until Taco starts talking. A touch anywhere else does nothing: a hand that holds the Mini while
// hopping is on the glass all the time.
// The rules are in mini_hop_logic.h, which is tested on a computer.
// Status: builds. Never run on a board.
#ifndef MINI_HOP_H
#define MINI_HOP_H

#include <atomic>
#include <functional>

#include <lvgl.h>

#include "display/display.h"
#include "mini_hop_logic.h"

class MiniHop {
public:
    // All of these run with the display lock held, on the LVGL task or the task that called in.
    struct Hooks {
        std::function<void(bool on)> showing;                 // the count took the screen, or gave it back
        std::function<void(bool on)> counting;                // read the motion chip fast, or stop
        std::function<void(const mini::HopResult&)> ended;    // exactly once for each count that began
        std::function<void()> hop;                            // a hop was counted: one small sound
        std::function<void()> busy;                           // the Mini is in use
    };
    // Call once after the display's own screen is built.
    void Begin(Display* display, Hooks hooks);
    // Any task. Starts a count at once. One already running ends first, as "interrupted".
    void Start(int target, int seconds);
    // Any task. Ends a running count for this reason, or takes the end screen away. True when one was running.
    bool Stop(mini::HopWhy why);
    // Display lock held, from the motion chip's reader: one reading.
    void Feed(float g, int64_t now_ms);
    // Display lock held. Taco started talking: the end screen gives way to him.
    void HideEnd();
    // Any task. True from the start of a count until it has ended.
    bool running() const { return running_; }
    // Any task. True while the count has the screen, which includes its last number.
    bool showing() const { return showing_; }

private:
    static constexpr uint32_t kTickMs = 100;
    static constexpr int kSpan = 270, kOpenAt = 45;  // the ring runs clockwise from 135 to 45 degrees (0 is right)
    static constexpr uint32_t kTrack = 0x2C2C2C;

    static int64_t NowMs();
    void Build();
    void Tick();
    void End(mini::HopWhy why);
    void Hide();
    void Refresh(bool force);
    void DrawRing(lv_event_t* e);
    void DrawNumber(lv_event_t* e);

    Display* display_ = nullptr;
    Hooks hooks_;
    mini::HopRun run_;  // guarded by the display lock, like everything below
    int64_t end_ms_ = 0, busy_ms_ = 0;
    int shown_count_ = -1, shown_sweep_ = -1;
    uint32_t shown_color_ = 0;
    std::atomic<bool> running_{false}, showing_{false};
    lv_timer_t* timer_ = nullptr;
    lv_obj_t* panel_ = nullptr;
    lv_obj_t* ring_ = nullptr;
    lv_obj_t* number_ = nullptr;
    lv_obj_t* goal_ = nullptr;
};

#endif
