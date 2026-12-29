// Mini Taco: the visual timer's rules, and the hold that works the "ears off" switch. Nothing here needs hardware.
// mini_timer.cc draws the timer and mini_mute.cc draws the switch. firmware/test/run_mini_logic.sh in the minitaco
// repo checks this file on a computer.
//
// The timer counts by a clock that only goes forward (milliseconds since the Mini started), never by the time of
// day, so a clock set from the server in the middle of a countdown changes nothing.
#ifndef MINI_TIMER_LOGIC_H
#define MINI_TIMER_LOGIC_H

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace mini {

// ---------- What the server may ask for ----------
constexpr int kTimerMinSeconds = 5, kTimerMaxSeconds = 3600;
constexpr size_t kTimerIdMax = 24, kTimerLabelMax = 24;
// At zero the chime repeats this often, for this long. "Time's up!" stays until a tap or a button.
constexpr int64_t kTimerChimeMs = 20 * 1000;
constexpr int64_t kTimerChimeEveryMs = 2500;
// A tap on the X asks "Stop?". A second tap within this long stops the timer.
constexpr int64_t kTimerConfirmMs = 3000;

inline int ClampTimerSeconds(int s) { return s < kTimerMinSeconds ? kTimerMinSeconds : s > kTimerMaxSeconds ? kTimerMaxSeconds : s; }

// An id is 1 to 24 characters with no control characters, so it can be kept as one line of text.
inline bool TimerIdOk(const std::string& id) {
    if (id.empty() || id.size() > kTimerIdMax) {
        return false;
    }
    for (unsigned char ch : id) {
        if (ch < 0x20 || ch == 0x7f) {
            return false;
        }
    }
    return true;
}

// A label for the screen: control characters become spaces, and it is cut to 24 bytes without splitting a
// character. It may be empty.
inline std::string TimerCleanLabel(const std::string& label) {
    std::string out;
    for (unsigned char ch : label) {
        out.push_back(ch < 0x20 || ch == 0x7f ? ' ' : static_cast<char>(ch));
    }
    if (out.size() > kTimerLabelMax) {
        size_t cut = kTimerLabelMax;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) {
            cut--;  // never end in the middle of a UTF-8 character
        }
        out.resize(cut);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    size_t first = out.find_first_not_of(' ');
    return first == std::string::npos ? std::string() : out.substr(first);
}

// What stops a timer from starting. The first that applies is the answer the server gets.
struct TimerBlock {
    bool bad_id = false, off = false, alarm = false, game = false, wifi_open = false;
};
inline const char* WhyNoTimer(const TimerBlock& b) {
    if (b.bad_id) return "A timer id is 1 to 24 characters.";
    if (b.off) return "The Mini is switched off.";
    if (b.alarm) return "The wake-up alarm is showing.";
    if (b.game) return "A game is running.";
    if (b.wifi_open) return "The Wi-Fi screen is open.";
    return nullptr;
}

// ---------- What the server is told ----------
enum class TimerWhy { kNone, kTap, kReplaced, kCleared, kInterrupted };
inline const char* TimerWhyName(TimerWhy why) {
    switch (why) {
        case TimerWhy::kTap: return "tap";
        case TimerWhy::kReplaced: return "replaced";
        case TimerWhy::kCleared: return "cleared";
        case TimerWhy::kInterrupted: return "interrupted";
        default: return "";
    }
}
// One timer's end: "done" at zero, or "cancelled" with why.
struct TimerResult {
    std::string id;
    bool done = false;
    TimerWhy why = TimerWhy::kNone;
    bool operator==(const TimerResult& o) const { return id == o.id && done == o.done && why == o.why; }
};
inline const char* TimerStateName(const TimerResult& r) { return r.done ? "done" : "cancelled"; }

// A result as one line, for the settings store: it is still owed to the server after a restart.
inline std::string PackTimerResult(const TimerResult& r) {
    return std::string(TimerStateName(r)) + "\t" + TimerWhyName(r.why) + "\t" + r.id;
}
inline bool UnpackTimerResult(const std::string& text, TimerResult* out) {
    size_t a = text.find('\t');
    size_t b = a == std::string::npos ? a : text.find('\t', a + 1);
    if (b == std::string::npos) {
        return false;
    }
    std::string state = text.substr(0, a), why = text.substr(a + 1, b - a - 1);
    TimerResult r;
    r.id = text.substr(b + 1);
    if (!TimerIdOk(r.id)) {
        return false;
    }
    if (state == "done") {
        r.done = true;
        if (!why.empty()) return false;
    } else if (state == "cancelled") {
        bool known = false;
        for (TimerWhy w : {TimerWhy::kTap, TimerWhy::kReplaced, TimerWhy::kCleared, TimerWhy::kInterrupted}) {
            if (why == TimerWhyName(w)) {
                r.why = w;
                known = true;
            }
        }
        if (!known) return false;
    } else {
        return false;
    }
    *out = r;
    return true;
}

// At the start of the Mini: what the server is still owed. `kept` is a result that was never sent. `counting` is
// the id of a timer that was still counting when the Mini restarted or lost power: that timer is over, it is
// the newer of the two, and the server hears "cancelled", "interrupted".
inline bool TimerOwedAtStart(const std::string& kept, const std::string& counting, TimerResult* out) {
    if (TimerIdOk(counting)) {
        *out = TimerResult{counting, false, TimerWhy::kInterrupted};
        return true;
    }
    return UnpackTimerResult(kept, out);
}

// ---------- The countdown ----------
class Countdown {
public:
    enum class Phase { kIdle, kRunning, kDone };  // kDone: "Time's up!" is showing
    enum class Do { kNothing, kDone, kChime, kQuiet };

    // Starts a countdown now. True when a running one was replaced: *replaced is then its result, to send.
    // One that had already reached zero was reported then, so replacing it reports nothing.
    bool Start(const std::string& id, const std::string& label, int seconds, int64_t now_ms, TimerResult* replaced) {
        bool was_running = phase_ == Phase::kRunning;
        if (was_running && replaced != nullptr) {
            *replaced = TimerResult{id_, false, TimerWhy::kReplaced};
        }
        id_ = id;
        label_ = TimerCleanLabel(label);
        total_ms_ = static_cast<int64_t>(ClampTimerSeconds(seconds)) * 1000;
        end_ms_ = now_ms + total_ms_;
        phase_ = Phase::kRunning;
        chiming_ = false;
        return was_running;
    }

    // Call a few times a second. kDone is returned once, when zero is reached: chime, show "Time's up!", and send
    // the result. kChime is returned once for each later chime, and kQuiet once when the chimes are over.
    Do Tick(int64_t now_ms) {
        if (phase_ == Phase::kRunning) {
            if (now_ms < end_ms_) {
                return Do::kNothing;
            }
            phase_ = Phase::kDone;
            done_ms_ = now_ms;
            next_chime_ms_ = now_ms + kTimerChimeEveryMs;
            chiming_ = true;
            return Do::kDone;
        }
        if (phase_ == Phase::kDone && chiming_) {
            if (now_ms - done_ms_ >= kTimerChimeMs) {
                chiming_ = false;
                return Do::kQuiet;
            }
            if (now_ms >= next_chime_ms_) {
                next_chime_ms_ += kTimerChimeEveryMs;
                if (next_chime_ms_ <= now_ms) {
                    next_chime_ms_ = now_ms + kTimerChimeEveryMs;  // a long stall is one chime, not a burst
                }
                return Do::kChime;
            }
        }
        return Do::kNothing;
    }

    // Ends it. True when a countdown was still running: *out is then its result, to send. A timer already at
    // zero was reported as done, so ending it only takes "Time's up!" away.
    bool Cancel(TimerWhy why, TimerResult* out) {
        bool was_running = phase_ == Phase::kRunning;
        if (was_running && out != nullptr) {
            *out = TimerResult{id_, false, why};
        }
        phase_ = Phase::kIdle;
        chiming_ = false;
        return was_running;
    }
    // A tap or a button on "Time's up!". True when it was showing.
    bool Dismiss() {
        if (phase_ != Phase::kDone) {
            return false;
        }
        phase_ = Phase::kIdle;
        chiming_ = false;
        return true;
    }
    // The result to send when zero is reached.
    TimerResult DoneResult() const { return TimerResult{id_, true, TimerWhy::kNone}; }

    Phase phase() const { return phase_; }
    bool running() const { return phase_ == Phase::kRunning; }
    bool done() const { return phase_ == Phase::kDone; }
    bool chiming() const { return chiming_; }
    const std::string& id() const { return id_; }
    const std::string& label() const { return label_; }
    // Whole seconds left, rounded up, so the last second reads 0:01 and zero is only ever "Time's up!".
    int left_s(int64_t now_ms) const {
        if (phase_ != Phase::kRunning || now_ms >= end_ms_) {
            return 0;
        }
        return static_cast<int>((end_ms_ - now_ms + 999) / 1000);
    }
    // How much is left, in thousandths of the whole: 1000 at the start, 0 at zero.
    int permille(int64_t now_ms) const {
        if (phase_ != Phase::kRunning || now_ms >= end_ms_ || total_ms_ <= 0) {
            return 0;
        }
        int64_t left = end_ms_ - now_ms;
        return left >= total_ms_ ? 1000 : static_cast<int>(left * 1000 / total_ms_);
    }

private:
    Phase phase_ = Phase::kIdle;
    std::string id_, label_;
    int64_t total_ms_ = 0, end_ms_ = 0, done_ms_ = 0, next_chime_ms_ = 0;
    bool chiming_ = false;
};

// ---------- How it looks ----------
// The big ring with a smaller taco inside it, or a small ring in a corner while Taco listens and talks, so
// he has the screen to himself for the conversation.
enum class TimerView { kHidden, kFull, kSmall };
inline TimerView TimerViewFor(Countdown::Phase phase, bool talking) {
    if (phase == Countdown::Phase::kIdle) {
        return TimerView::kHidden;
    }
    return talking ? TimerView::kSmall : TimerView::kFull;
}

// The ring's color tells the time left without a number: lettuce green for the first half, turning to the
// shell's gold by one fifth left, then to tomato red at zero.
constexpr uint32_t kTimerLettuce = 0x7AC143, kTimerGold = 0xF2B84B, kTimerTomato = 0xE8452C;
inline uint32_t MixRgb(uint32_t from, uint32_t to, int num, int den) {
    if (den <= 0 || num <= 0) return from;
    if (num >= den) return to;
    uint32_t out = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        int a = static_cast<int>((from >> shift) & 0xFF), b = static_cast<int>((to >> shift) & 0xFF);
        out |= static_cast<uint32_t>(a + (b - a) * num / den) << shift;
    }
    return out;
}
inline uint32_t TimerColor(int permille) {
    if (permille >= 500) return kTimerLettuce;
    if (permille >= 200) return MixRgb(kTimerLettuce, kTimerGold, 500 - permille, 300);
    if (permille <= 0) return kTimerTomato;
    return MixRgb(kTimerGold, kTimerTomato, 200 - permille, 200);
}

// How many degrees of the ring are still lit, out of `span`. Rounded up, so the ring is never empty before zero.
inline int TimerSweep(int permille, int span) {
    if (permille <= 0 || span <= 0) return 0;
    if (permille >= 1000) return span;
    return (span * permille + 999) / 1000;
}

// Minutes and seconds: "4:05", "0:09", "60:00".
inline std::string TimerText(int left_s) {
    if (left_s < 0) left_s = 0;
    char text[16];
    std::snprintf(text, sizeof(text), "%d:%02d", left_s / 60, left_s % 60);
    return text;
}

// ---------- Deliberate gestures ----------
// The timer's X: the first tap asks, and a second tap within kTimerConfirmMs is the answer. One stray tap
// never stops a timer.
class ConfirmTap {
public:
    // True when this tap confirms.
    bool Tap(int64_t now_ms) {
        if (armed(now_ms)) {
            armed_ = false;
            return true;
        }
        armed_ = true;
        armed_ms_ = now_ms;
        return false;
    }
    bool armed(int64_t now_ms) const { return armed_ && now_ms - armed_ms_ < kTimerConfirmMs; }
    void Reset() { armed_ = false; }

private:
    bool armed_ = false;
    int64_t armed_ms_ = 0;
};

// The "ears off" switch: a finger held on the ear for kEarHoldMs flips it, once for each press. A tap, a brush,
// or a finger that slides away does nothing, so it is not flipped by accident. One second is short enough for a
// small child and long enough that a tap meant for the taco never counts.
constexpr int64_t kEarHoldMs = 1000;
class EarHold {
public:
    enum class Do { kNothing, kFlip };
    void Down(int64_t now_ms) {
        held_ = true;
        fired_ = false;
        down_ms_ = now_ms;
    }
    // The finger lifted, or slid off the ear.
    void Up() { held_ = false; }
    // Call often while the finger is down. Says kFlip once, when the hold is long enough.
    Do Tick(int64_t now_ms) {
        if (!held_ || fired_ || now_ms - down_ms_ < kEarHoldMs) {
            return Do::kNothing;
        }
        fired_ = true;
        return Do::kFlip;
    }
    // How far the hold has come, in thousandths, for the ring that fills round the ear. 0 once it has flipped.
    int permille(int64_t now_ms) const {
        if (!held_ || fired_) return 0;
        int64_t held = now_ms - down_ms_;
        return held <= 0 ? 0 : held >= kEarHoldMs ? 1000 : static_cast<int>(held * 1000 / kEarHoldMs);
    }
    bool held() const { return held_; }

private:
    bool held_ = false, fired_ = false;
    int64_t down_ms_ = 0;
};

// Ears off: may the microphone open? Never. Everything that could open it asks this first, and the audio service
// refuses again underneath (AudioService::BlockInput), so one missed caller cannot open it.
inline bool MicMayOpen(bool muted, bool off) { return !muted && !off; }

}  // namespace mini

#endif  // MINI_TIMER_LOGIC_H
