// A weak sender, healed: the decision, with no hardware in it, so it is checked on a computer.
//
// Some boards hear the Wi-Fi well and are not heard back at full sending power. The access point never answers the
// request to join (the driver reports "auth expired", reason 2), on every network, however strong the signal. Sending
// at lower power cures it on those boards. One real Mini 2.16 did this on 2026-12-30: two joins unanswered at full
// power, then joined on the first try at 13 dBm.
//
// The rule: while nothing has joined since the start, every `kRadioUnanswered` unanswered joins in a row move to the
// next power in a ring: the default, 13 dBm, 8.5 dBm, and round to the default again. A join at a power this start
// moved to is kept for the next start. The ring is the way back: a Mini whose kept power stops working (it was moved
// farther from the router, say) goes round to full power by itself and keeps that.
#pragma once
#include <cstdint>

namespace mini {

// Sending power in the driver's units, a quarter of a dBm each. 0 means the driver's own default (full power).
constexpr int8_t kRadioRing[] = {0, 52, 34};   // default, 13 dBm, 8.5 dBm
constexpr int kRadioRingSize = 3;
constexpr int kRadioUnanswered = 2;
constexpr int kRadioReasonUnanswered = 2;      // WIFI_REASON_AUTH_EXPIRE

/** The power after `now` in the ring. A power that is not in the ring (set some other way) goes to the default. */
inline int8_t RadioNext(int8_t now) {
    for (int i = 0; i < kRadioRingSize; i++) if (kRadioRing[i] == now) return kRadioRing[(i + 1) % kRadioRingSize];
    return 0;
}

struct RadioWatch {
    int8_t power = 0;       // what is being sent at now
    int unanswered = 0;     // joins in a row with no answer
    bool joined = false;    // true once anything joined since the start
    bool moved = false;     // true while `power` is one this start moved to and has not yet joined at

    /** A join ended with this reason. Returns true when the power should change: `power` is then the new one. */
    bool OnDropped(int reason) {
        if (reason != kRadioReasonUnanswered) { unanswered = 0; return false; }
        if (joined || ++unanswered < kRadioUnanswered) return false;
        unanswered = 0;
        power = RadioNext(power);
        moved = true;
        return true;
    }
    /** A join worked. Returns true when `power` should be kept for the next start. */
    bool OnJoined() {
        unanswered = 0;
        joined = true;
        bool keep = moved;
        moved = false;
        return keep;
    }
};

}  // namespace mini
