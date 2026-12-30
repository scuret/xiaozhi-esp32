// Mini Taco: two tilt games on the screen, started by the server (self.game.start).
//   Salsa Snake ("snake"): tilt the Mini and the snake goes that way.
//   Taco Stack ("blocks"): our own falling-piece puzzle. Tilt slides, tilt toward you drops, a tap or BOOT turns.
// The rules are in mini_game_logic.h, which is tested on a computer. This file draws them with plain LVGL shapes
// (no pictures, no canvas, no large memory) and steps them from one 40 ms timer on the LVGL task.
// A game covers the taco. It ends when it is lost, when its time is up, when the child taps the X, and when the
// board says so (PWR held, the server's stop, an alarm, a card, bedtime, face down, "off").
// Status: builds. On the real 2.16 the first version could not be steered (2026-12-30): the chip's axes were set
// a quarter turn off, and tilt was measured in g, which goes dead when the Mini is held upright. It now steers by
// degrees from how the child holds it. That fix has not yet run on a board.
#ifndef MINI_GAME_H
#define MINI_GAME_H

#include <atomic>
#include <functional>

#include <lvgl.h>

#include "display/display.h"
#include "mini_game_logic.h"

class MiniGame {
public:
    struct Hooks {
        // LVGL task. How the Mini is tipped, as two angles in degrees: right is the roll and down is the pitch
        // (MiniMotion::Tilt, mini::MotionSense::Tilt). False when not known.
        std::function<bool(float* right, float* down)> tilt;
        // Display lock held. The game took the screen (true) or gave it back (false).
        std::function<void(bool on)> showing;
        // LVGL task, about once a second while the game is played: the Mini is in use.
        std::function<void()> busy;
        // Display lock held. A game began.
        std::function<void(mini::GameKind game)> started;
        // Display lock held. Exactly once for each game that began.
        std::function<void(const mini::GameResult& result)> ended;
        // LVGL task. The game was lost or its time ran out: one short sound. best: a new best score.
        std::function<void(bool best)> chime;
    };
    // Call once after the display's own screen and the cards are built.
    void Begin(Display* display, Hooks hooks);
    // Any thread. Starts a game at once. A game already running is ended first, as "stopped".
    void Start(mini::GameKind game, int max_seconds, int best);
    // Any thread. Ends a running game for this reason. With "stopped" and "interrupted" the screen goes straight
    // back to the taco, and an end screen that is showing is taken away too. Does nothing when no game shows.
    void Stop(mini::GameWhy why);
    // Any thread. The BOOT button: turns the piece in Taco Stack.
    void TurnKey() { turn_key_ = true; }
    // Any thread. True from the start of a game until it has ended.
    bool running() const { return running_; }
    // Any thread. True while the game has the screen, which includes the end screen.
    bool showing() const { return showing_; }

    static constexpr uint32_t kTickMs = 40;

private:
    enum class Phase { kIdle, kCountdown, kPlay, kPaused, kEnd };
    static constexpr uint32_t kCountdownMs = 3000, kEndMs = 3000, kEndTapMs = 600, kBusyMs = 1000;
    static constexpr int kTop = 72, kBottom = 24;  // the score line above the field, and the room under it
    static constexpr int kMaxCells = mini::SnakeGame::kMaxCells;

    void Build();
    void Tick();
    void TickSnake(uint32_t now, float right, float down);
    void TickStack(uint32_t now, float right, float down);
    void End(mini::GameWhy why);
    void Hide();
    void Overlay(const char* text);
    void Sync(bool all = false);
    void ShowScore();
    int Score() const;
    uint8_t CellNow(int cell) const;
    void DrawField(lv_event_t* e);
    void OnPress(lv_event_t* e);

    Display* display_ = nullptr;
    Hooks hooks_;
    std::atomic<bool> running_{false};
    std::atomic<bool> showing_{false};
    std::atomic<bool> turn_key_{false};

    // Everything below is guarded by the display lock.
    Phase phase_ = Phase::kIdle;
    mini::GameKind kind_ = mini::GameKind::kNone;
    mini::GameGrid grid_;
    mini::GameClock clock_;
    mini::TiltWatch watch_;
    mini::SnakeGame snake_;
    mini::TiltHeading heading_;
    mini::StackGame stack_;
    mini::TiltSlide slide_;
    mini::TiltFast fast_;
    bool fast_blocked_ = false;  // after a piece lands, the fast drop waits until the Mini is tilted back
    bool turn_touch_ = false;
    float level_right_ = 0, level_down_ = 0;  // the roll and pitch, in degrees, when play began
    uint32_t phase_ms_ = 0, next_step_ms_ = 0, busy_ms_ = 0;
    int best_ = 0, score_shown_ = -1, count_shown_ = -1;
    uint8_t shown_[kMaxCells] = {};  // what the field last drew in each cell

    lv_obj_t* panel_ = nullptr;
    lv_obj_t* field_ = nullptr;
    lv_obj_t* score_ = nullptr;
    lv_obj_t* best_label_ = nullptr;
    lv_obj_t* close_ = nullptr;
    lv_obj_t* box_ = nullptr;
    lv_obj_t* box_label_ = nullptr;
    lv_timer_t* timer_ = nullptr;
};

#endif
