// Mini Taco: pick up to wake. When the screen is dim or dark, lifting the Mini lights it, as a side button does.
// This file decides what a lift is from the motion chip's readings, and needs no hardware.
// firmware/test/mini_logic_test.cc in the minitaco repo checks it on a computer.
//
// A lift is all of these, in order:
//   1. The Mini lay or stood still for kLiftStillMs. That is "rest", and how it was tipped then is remembered.
//   2. A push: the pull on the chip leaves 1 g by kLiftPush, as a hand speeds it up.
//   3. A tilt: it comes to be tipped at least kLiftTiltDeg away from how it rested, stays so for kLiftHoldMs,
//      and the pull is back near 1 g. A real tilt keeps the pull at 1 g. A car that turns or brakes pushes
//      sideways instead, which looks like a tilt but makes the pull larger than 1 g, so it does not count.
//   4. All of it within kLiftGestureMs of the first movement after the rest.
// After a lift, or after kLiftGestureMs of movement with no lift, nothing counts until the Mini has been still
// again. So:
//   - A bump on the table is a push with no tilt: nothing.
//   - A car's steady shaking is never still: nothing.
//   - A pocket on a walk is never still: nothing. It can count once each time the walker stops and starts, so
//     the board also stops waking after kLiftUnusedMax lifts in a row that nobody followed with a touch or a
//     button (LiftMayWake).
//   - Turning it over slowly with no push is not a lift.
// Every number is a starting value. None has been tried on a board.
#ifndef MINI_LIFT_LOGIC_H
#define MINI_LIFT_LOGIC_H

#include <cmath>
#include <cstdint>

namespace mini {

constexpr int64_t kLiftStillMs = 1500;
constexpr float kLiftStillJerk = 0.06f;   // g between two readings: under this is still
constexpr float kLiftStillBand = 0.10f;   // and the pull within this of 1 g
constexpr float kLiftPush = 0.12f;        // the pull this far from 1 g is a push
constexpr float kLiftTiltDeg = 25.f;
constexpr float kLiftSettleBand = 0.08f;  // the smoothed pull within this of 1 g at the tilt
constexpr int64_t kLiftHoldMs = 250;
constexpr int64_t kLiftGestureMs = 3000;
constexpr int kLiftUnusedMax = 2;

// May a lift light the screen now?
//   on: the setting (self.lift.set). off: "off" on the charger. bedtime: the wind-down look, which stays dark.
//   lit: the screen is already at full brightness. unused: lifts in a row that lit the screen and were followed
//   by no touch and no button.
inline bool LiftMayWake(bool on, bool off, bool bedtime, bool lit, int unused) {
    return on && !off && !bedtime && !lit && unused < kLiftUnusedMax;
}

class LiftWake {
public:
    // Feed it the motion chip's reading about 20 times a second, in g. True once for each lift.
    bool Feed(float x, float y, float z, int64_t now_ms) {
        if (!started_) {
            started_ = true;
            px_ = gx_ = x; py_ = gy_ = y; pz_ = gz_ = z;
            still_since_ms_ = now_ms;
            still_ = true;
        }
        const float jerk = std::sqrt((x - px_) * (x - px_) + (y - py_) * (y - py_) + (z - pz_) * (z - pz_));
        px_ = x; py_ = y; pz_ = z;
        gx_ += (x - gx_) * 0.3f; gy_ += (y - gy_) * 0.3f; gz_ += (z - gz_) * 0.3f;
        const float pull = std::sqrt(x * x + y * y + z * z);
        const float smooth = std::sqrt(gx_ * gx_ + gy_ * gy_ + gz_ * gz_);
        const bool still_now = jerk < kLiftStillJerk && std::fabs(pull - 1.f) < kLiftStillBand;

        if (still_now) {
            if (!still_ || now_ms < still_since_ms_) {
                still_ = true;
                still_since_ms_ = now_ms;
            }
            if (now_ms - still_since_ms_ >= kLiftStillMs && smooth > 0.5f) {
                // At rest. Remember how it is tipped, and be ready for the next lift.
                armed_ = true;
                moving_ = pushed_ = tilting_ = false;
                rx_ = gx_ / smooth; ry_ = gy_ / smooth; rz_ = gz_ / smooth;
                return false;
            }
        } else {
            still_ = false;
        }
        if (!armed_) return false;

        if (!still_now && !moving_) {
            moving_ = true;
            moving_since_ms_ = now_ms;
        }
        if (!moving_) return false;
        if (now_ms - moving_since_ms_ > kLiftGestureMs || now_ms < moving_since_ms_) {
            armed_ = false;  // it has been moving too long to be a lift: a car, a pocket, a bag
            return false;
        }
        if (std::fabs(pull - 1.f) >= kLiftPush) pushed_ = true;

        bool tilted = false;
        if (smooth > 0.5f && std::fabs(smooth - 1.f) <= kLiftSettleBand) {
            const float cos_angle = (gx_ * rx_ + gy_ * ry_ + gz_ * rz_) / smooth;
            tilted = cos_angle <= std::cos(kLiftTiltDeg * 3.14159265f / 180.f);
        }
        if (!tilted) {
            tilting_ = false;
            return false;
        }
        if (!tilting_) {
            tilting_ = true;
            tilt_since_ms_ = now_ms;
        }
        if (pushed_ && now_ms - tilt_since_ms_ >= kLiftHoldMs) {
            armed_ = false;  // nothing more until it has been still again
            return true;
        }
        return false;
    }

    // Ready for a lift: it has been still since the last one.
    bool armed() const { return armed_; }

private:
    bool started_ = false;
    float px_ = 0, py_ = 0, pz_ = 0;  // the reading before this one
    float gx_ = 0, gy_ = 0, gz_ = 0;  // smoothed
    float rx_ = 0, ry_ = 0, rz_ = 1;  // how it was tipped at rest, length 1
    bool still_ = false;
    int64_t still_since_ms_ = 0;
    bool armed_ = false;
    bool moving_ = false;
    int64_t moving_since_ms_ = 0;
    bool pushed_ = false;
    bool tilting_ = false;
    int64_t tilt_since_ms_ = 0;
};

}  // namespace mini

#endif  // MINI_LIFT_LOGIC_H
