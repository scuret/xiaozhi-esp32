// Mini Taco: the hop counter. Taco says "Hop ten times! Ready, go!", and the Mini counts the child's hops from its
// motion chip while the child holds or carries it. This file holds the counting rule and every other decision, and
// needs no hardware. mini_hop.cc draws the screen. firmware/test/mini_logic_test.cc in the minitaco repo checks this
// file on a computer with made-up readings. No reading from a real hop has been seen yet.
//
// What the chip feels. Only the size of the pull is used, in g, so it does not matter how the Mini is held.
//   Standing still it reads 1.
//   A hop is three things in a row:
//     1. the push: the legs drive up, and the pull reads more than 1 for a moment;
//     2. the air: child and Mini fall together, and the pull reads close to 0;
//     3. the landing: a spike well over 1.
//   The landing of one hop is the push of the next, so hops in a row count one each.
//
// What must not count, and why it does not:
//   walking            the pull stays between about 0.6 and 1.5: there is no air
//   tilting, turning   the pull stays at 1
//   setting it down    one small spike, no air
//   shaking it fast    the dips are far shorter than kHopAirMinMs
//   dropping it        air and a spike, but no push first
//   a long fall        air longer than kHopAirMaxMs
// What does count, and is not a hop (said plainly, because the chip cannot tell them apart):
//   tossing the Mini up and catching it;
//   pumping it up and down slowly and hard, about twice a second, by a hand's width or more;
//   running, which is a row of small leaps. Some of its steps count.
// A soft landing (the arm gives) can read under kHopLandG and be missed.
//
// Every number below is a starting value worked out from how bodies move. None has been tried on a board.
#ifndef MINI_HOP_LOGIC_H
#define MINI_HOP_LOGIC_H

#include <cstdint>
#include <cstdio>
#include <string>

namespace mini {

// ---------- What the server may ask for ----------
constexpr int kHopMinTarget = 1, kHopMaxTarget = 50;
constexpr int kHopMinSeconds = 5, kHopMaxSeconds = 120;
inline int ClampHopTarget(int t) { return t < kHopMinTarget ? kHopMinTarget : t > kHopMaxTarget ? kHopMaxTarget : t; }
inline int ClampHopSeconds(int s) { return s < kHopMinSeconds ? kHopMinSeconds : s > kHopMaxSeconds ? kHopMaxSeconds : s; }

// ---------- The counting rule ----------
constexpr float kHopPushG = 1.25f;          // the push reads at least this
constexpr float kHopAirG = 0.55f;           // in the air the pull reads under this
constexpr float kHopLandG = 1.60f;          // the landing reads at least this
constexpr int64_t kHopPushWindowMs = 450;   // the push comes at most this long before the air begins
constexpr int64_t kHopAirMinMs = 90;        // the air lasts at least this long (a 1 cm hop is about 90 ms)
constexpr int64_t kHopAirMaxMs = 700;       // and at most this long (a 60 cm jump is about 700 ms)
constexpr int64_t kHopLandWindowMs = 250;   // the landing comes at most this long after the air ends
constexpr int64_t kHopRefractoryMs = 250;   // after a counted hop nothing counts for this long: four a second at most
constexpr int64_t kHopGapMs = 200;          // readings further apart than this forget a hop that was under way
// How often the chip is read while hops are counted. The landing spike is short, so this is faster than the
// 50 ms the tilt games and the lean use. The chip itself makes about 60 readings a second.
constexpr uint32_t kHopReadMs = 20;
// When the count ends, the last number stays on the screen this long, unless Taco starts talking first.
constexpr int64_t kHopEndShowMs = 2500;
// A result that could not be sent (the line had closed) is kept this long and then dropped: Taco must not
// speak about a hop count minutes after it ended.
constexpr int64_t kHopNoteKeepMs = 30000;
inline bool HopNoteFresh(int64_t age_ms) { return age_ms >= 0 && age_ms <= kHopNoteKeepMs; }

class HopCounter {
public:
    void Reset() { *this = HopCounter(); }
    int count() const { return count_; }

    // One reading: the size of the pull in g, and when. True when this reading completed a hop.
    bool Feed(float g, int64_t now_ms) {
        if (have_last_ && now_ms - last_ms_ > kHopGapMs) {
            state_ = State::kGround;  // readings were missed: whatever was under way is not trusted
            push_ms_ = kNever;
        }
        have_last_ = true;
        last_ms_ = now_ms;
        if (g != g || g < 0) {
            return false;  // not a number
        }
        switch (state_) {
            case State::kGround:
                if (g >= kHopPushG) {
                    push_ms_ = now_ms;
                } else if (g < kHopAirG) {
                    air_start_ms_ = now_ms;
                    pushed_ = push_ms_ != kNever && now_ms - push_ms_ <= kHopPushWindowMs;
                    state_ = State::kAir;
                }
                return false;
            case State::kAir:
                if (g < kHopAirG) {
                    if (now_ms - air_start_ms_ > kHopAirMaxMs) {
                        state_ = State::kFalling;  // too long for a hop: thrown, dropped, or carried in a lift
                    }
                    return false;
                }
                if (now_ms - air_start_ms_ < kHopAirMinMs || !pushed_) {
                    // A dip too short to be air (a shake), or air with no push before it (a drop).
                    state_ = State::kGround;
                    push_ms_ = g >= kHopPushG ? now_ms : kNever;
                    return false;
                }
                state_ = State::kLanding;
                land_by_ms_ = now_ms + kHopLandWindowMs;
                return Landing(g, now_ms);
            case State::kLanding:
                return Landing(g, now_ms);
            case State::kFalling:
                if (g >= kHopAirG) {
                    state_ = State::kGround;
                    push_ms_ = kNever;  // whatever ended the fall is not a push
                }
                return false;
        }
        return false;
    }

private:
    enum class State { kGround, kAir, kLanding, kFalling };
    static constexpr int64_t kNever = INT64_MIN;

    // In the air long enough, with a push before it: the spike that ends it is the hop.
    bool Landing(float g, int64_t now_ms) {
        if (g >= kHopLandG) {
            state_ = State::kGround;
            push_ms_ = now_ms;  // this landing is the push of the next hop
            if (quiet_until_ms_ != kNever && now_ms < quiet_until_ms_) {
                return false;
            }
            quiet_until_ms_ = now_ms + kHopRefractoryMs;
            count_++;
            return true;
        }
        if (g < kHopAirG) {
            // Back in the air with no landing: a bounce in the hand. It starts over as new air, and the push
            // that led here still stands if it is fresh.
            air_start_ms_ = now_ms;
            pushed_ = push_ms_ != kNever && now_ms - push_ms_ <= kHopPushWindowMs;
            state_ = State::kAir;
            return false;
        }
        if (now_ms > land_by_ms_) {
            state_ = State::kGround;  // no spike came: the Mini was caught softly, or was never in the air
            push_ms_ = kNever;
        }
        return false;
    }

    State state_ = State::kGround;
    bool have_last_ = false, pushed_ = false;
    int64_t last_ms_ = 0, push_ms_ = kNever, air_start_ms_ = 0, land_by_ms_ = 0, quiet_until_ms_ = kNever;
    int count_ = 0;
};

// ---------- One count, from "go" to its end ----------
enum class HopWhy { kNone, kTarget, kTime, kStopped, kInterrupted };
inline const char* HopWhyName(HopWhy why) {
    switch (why) {
        case HopWhy::kTarget: return "target";
        case HopWhy::kTime: return "time";
        case HopWhy::kStopped: return "stopped";
        case HopWhy::kInterrupted: return "interrupted";
        case HopWhy::kNone: break;
    }
    return "";
}

struct HopResult {
    int count = 0, target = 0;
    int64_t ms = 0;
    HopWhy why = HopWhy::kNone;
};

// What the server is told: numbers and one fixed word.
inline std::string HopNoteJson(const HopResult& r) {
    char out[112];
    int64_t ms = r.ms < 0 ? 0 : r.ms > kHopMaxSeconds * 1000 ? kHopMaxSeconds * 1000 : r.ms;
    std::snprintf(out, sizeof(out), "{\"count\":%d,\"target\":%d,\"ms\":%d,\"reason\":\"%s\"}",
                  r.count < 0 ? 0 : r.count > kHopMaxTarget ? kHopMaxTarget : r.count, ClampHopTarget(r.target),
                  static_cast<int>(ms), HopWhyName(r.why));
    return out;
}

class HopRun {
public:
    void Start(int target, int seconds, int64_t now_ms) {
        target_ = ClampHopTarget(target);
        total_ms_ = static_cast<int64_t>(ClampHopSeconds(seconds)) * 1000;
        start_ms_ = now_ms;
        running_ = true;
        counter_.Reset();
    }
    bool running() const { return running_; }
    int count() const { return counter_.count(); }
    int target() const { return target_; }
    int64_t left_ms(int64_t now_ms) const {
        int64_t left = total_ms_ - (now_ms - start_ms_);
        return !running_ || left < 0 ? 0 : left;
    }
    // The time left in thousandths of the whole, for the ring.
    int permille(int64_t now_ms) const { return total_ms_ <= 0 ? 0 : static_cast<int>(left_ms(now_ms) * 1000 / total_ms_); }

    // One reading. True when it counted a hop. Nothing counts once the target is reached or the time is up.
    bool Feed(float g, int64_t now_ms) {
        if (!running_ || counter_.count() >= target_ || now_ms - start_ms_ >= total_ms_) {
            return false;
        }
        return counter_.Feed(g, now_ms);
    }
    // A few times a second. kTarget or kTime when the count is over by itself: call End with it.
    HopWhy Tick(int64_t now_ms) const {
        if (!running_) return HopWhy::kNone;
        if (counter_.count() >= target_) return HopWhy::kTarget;
        if (now_ms - start_ms_ >= total_ms_) return HopWhy::kTime;
        return HopWhy::kNone;
    }
    // Ends it. False when none was running, and then nothing is owed.
    bool End(HopWhy why, int64_t now_ms, HopResult* out) {
        if (!running_) {
            return false;
        }
        running_ = false;
        out->count = counter_.count();
        out->target = target_;
        int64_t ms = now_ms - start_ms_;
        out->ms = ms < 0 ? 0 : ms > total_ms_ ? total_ms_ : ms;
        out->why = why;
        return true;
    }

private:
    HopCounter counter_;
    bool running_ = false;
    int target_ = 0;
    int64_t total_ms_ = 0, start_ms_ = 0;
};

// ---------- What stops a count from starting ----------
// The first that applies is the answer the server gets.
struct HopBlock {
    bool off = false, call = false, alarm = false, wifi_open = false, game = false, card = false, not_ready = false,
         no_motion = false;
};
inline const char* WhyNoHop(const HopBlock& b) {
    if (b.off) return "The Mini is switched off.";
    if (b.call) return "A call is on.";
    if (b.alarm) return "The wake-up alarm is showing.";
    if (b.wifi_open) return "The Wi-Fi screen is open.";
    if (b.game) return "A game is running.";
    if (b.card) return "A card is waiting for an answer.";
    if (b.not_ready) return "The Mini is not ready yet.";
    if (b.no_motion) return "The motion chip is not answering, so hops cannot be counted.";
    return nullptr;
}

// ---------- The big number ----------
// Which of a digit's seven bars are lit, as bits: 0 top, 1 top right, 2 bottom right, 3 bottom, 4 bottom left,
// 5 top left, 6 middle. The screen has no large font, so the count is drawn from rounded bars.
inline uint8_t HopDigitBars(int digit) {
    static constexpr uint8_t kBars[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    return digit < 0 || digit > 9 ? 0 : kBars[digit];
}

}  // namespace mini

#endif
