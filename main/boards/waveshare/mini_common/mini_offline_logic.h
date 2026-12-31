// Mini Taco: what the Mini does with no Wi-Fi, or with Wi-Fi and no server. It stays useful: the clock shows, the
// wake-up alarm rings, and a tap on the taco opens a small menu (a timer, the two tilt games, and the Wi-Fi screen)
// where it used to do nothing or show an error. This file holds every decision about it and needs no hardware.
// mini_offline.cc draws the menu and the mark. firmware/test/mini_logic_test.cc in the minitaco repo checks this
// file on a computer.
//
// How the Mini tells that it is offline:
//   - It has not been online since it started (the firmware's "starting" state) and either no network it knows
//     is near, or kOfflineStartGraceMs has passed. A usual start joins Wi-Fi in a few seconds, and nothing about
//     offline shows during those.
//   - It joined Wi-Fi but its first call to the server failed (the "activating" state, with the version check
//     failing).
//   - It was online and the Wi-Fi has gone.
//   - It is on Wi-Fi and its tries to open the line to the server keep failing (the firmware's own count: two
//     tries in a row, about 20 to 30 seconds).
// While Taco is listening, talking, or connecting, the Mini is never called offline: a failure then shows the
// error it always has.
//
// When it is online again the menu closes by itself. A game or a timer that is running is its own screen and is
// not touched.
#ifndef MINI_OFFLINE_LOGIC_H
#define MINI_OFFLINE_LOGIC_H

#include <cstdint>

namespace mini {

// Starting values. None has been tried on a board.
constexpr int64_t kOfflineStartGraceMs = 12000;  // a start that has not joined Wi-Fi after this long is offline
constexpr int64_t kOfflineMenuIdleMs = 45000;    // the menu closes itself after this long with no touch
// The timer lengths the menu offers, in minutes.
constexpr int kOfflineTimerMinutes[] = {1, 2, 5, 10};
constexpr int kOfflineTimerChoices = sizeof(kOfflineTimerMinutes) / sizeof(kOfflineTimerMinutes[0]);
// The longest a game started from the menu runs, like the server's own limit on one game.
constexpr int kOfflineGameSeconds = 300;
// The id of a timer started from the menu. The server never made it, so its end is not reported, and the status
// report does not show it. No server timer can have this id by accident: it starts with a space.
constexpr const char* kOfflineTimerId = " offline";

// Where the firmware stands, as far as this file cares.
enum class Stage {
    kStarting,    // not online since the start: looking for Wi-Fi, or the Wi-Fi screen
    kActivating,  // on Wi-Fi, making its first call to the server
    kIdle,        // at rest, with a server it has talked to since the start
    kTalking,     // connecting, listening, or speaking
    kOther,       // updating, or anything else
};

struct LinkNow {
    Stage stage = Stage::kOther;
    bool wifi = false;            // joined to a network now
    bool none_known = false;      // the start found no saved network near
    int64_t since_start_ms = 0;
    bool check_failing = false;   // the first call to the server has failed at least once and not yet worked
    bool line_failing = false;    // tries to open the line keep failing
};

enum class Link { kOnline, kNoWifi, kNoServer };
inline const char* LinkName(Link l) { return l == Link::kOnline ? "online" : l == Link::kNoWifi ? "no Wi-Fi" : "no server"; }

inline Link LinkFor(const LinkNow& n) {
    switch (n.stage) {
        case Stage::kStarting:
            if (n.wifi) {
                // Joined, and not yet let through to the server: a sign-in page, usually. Give it the same grace.
                return n.since_start_ms >= kOfflineStartGraceMs ? Link::kNoServer : Link::kOnline;
            }
            return n.none_known || n.since_start_ms >= kOfflineStartGraceMs ? Link::kNoWifi : Link::kOnline;
        case Stage::kActivating:
            if (!n.wifi) return Link::kNoWifi;
            return n.check_failing ? Link::kNoServer : Link::kOnline;
        case Stage::kIdle:
            if (!n.wifi) return Link::kNoWifi;
            return n.line_failing ? Link::kNoServer : Link::kOnline;
        case Stage::kTalking:
        case Stage::kOther:
            break;
    }
    return Link::kOnline;
}

// ---------- A tap on the taco ----------
enum class TacoTap {
    kUsual,  // whatever a tap is online: listen, send, or stop him
    kMenu,   // open the offline menu
};
inline TacoTap TacoTapFor(Link link) { return link == Link::kOnline ? TacoTap::kUsual : TacoTap::kMenu; }

// ---------- The menu ----------
// What else is on the screen while the menu is up, or would be.
struct MenuScreen {
    bool off = false, dark = false, alarm = false, card = false, game = false, timer_up = false, call = false,
         wifi_open = false, hop = false;
};
// May the menu open, and may it stay? Anything that needs the whole screen wins.
inline bool MenuMayShow(Link link, const MenuScreen& s) {
    if (link == Link::kOnline) return false;
    return !(s.off || s.dark || s.alarm || s.card || s.game || s.timer_up || s.call || s.wifi_open || s.hop);
}
// A few times a second while the menu is up. False: close it now.
inline bool MenuStays(Link link, const MenuScreen& s, int64_t untouched_ms) {
    return MenuMayShow(link, s) && untouched_ms < kOfflineMenuIdleMs;
}

// ---------- Sounds the Mini makes by itself ----------
// The alarm, the timer's chime, a game's chime, and the volume beep used to play only at rest, so they never
// sounded over Taco's voice or into an open microphone. A Mini that never got online is never "at rest" in the
// firmware's sense, so they were silent there. They may play in every stage where no voice is heard or made.
inline bool ChimeMay(Stage stage) { return stage == Stage::kIdle || stage == Stage::kStarting || stage == Stage::kActivating; }

// ---------- The screen's sleep and the power ----------
// Offline before the first server call, the firmware is "starting" or "activating" for as long as that lasts, and
// both used to count as use: the screen never dimmed and a Mini on battery never switched itself off. Offline,
// they count as rest.
inline bool OfflineRest(Link link, Stage stage) {
    return link != Link::kOnline && (stage == Stage::kStarting || stage == Stage::kActivating);
}

// ---------- The volume button with no server ----------
// Online the server keeps the volume, inside what a grown-up allows. Offline the Mini steps it by itself, and never
// above the cap: the volume it had when it was last set by the server, which is inside that allowance. Each press
// is one step louder, and from the cap it goes round to the quietest. There are kOfflineVolumeSteps steps.
constexpr int kOfflineVolumeSteps = 5;
// A cap this quiet is used as it is, with one step.
inline int OfflineVolumeCap(int cap) { return cap < 1 ? 1 : cap > 100 ? 100 : cap; }
// The volume of step 1..5 under a cap.
inline int OfflineVolumeAt(int step, int cap) {
    cap = OfflineVolumeCap(cap);
    if (step < 1) step = 1;
    if (step > kOfflineVolumeSteps) step = kOfflineVolumeSteps;
    int v = (cap * step + kOfflineVolumeSteps - 1) / kOfflineVolumeSteps;
    return v < 1 ? 1 : v > cap ? cap : v;
}
// Which step a volume is on: the lowest step that is at least as loud. 1 to 5.
inline int OfflineVolumeStep(int volume, int cap) {
    for (int step = 1; step < kOfflineVolumeSteps; step++) {
        if (volume <= OfflineVolumeAt(step, cap)) return step;
    }
    return kOfflineVolumeSteps;
}
// The volume after one press.
inline int OfflineVolumeNext(int volume, int cap) {
    // The next step that is really louder (under a small cap two steps can be the same volume). From the cap, or
    // anything louder, which should not happen, it goes round to the quietest.
    for (int step = OfflineVolumeStep(volume, cap) + 1; step <= kOfflineVolumeSteps; step++) {
        if (OfflineVolumeAt(step, cap) > volume) return OfflineVolumeAt(step, cap);
    }
    return OfflineVolumeAt(1, cap);
}

}  // namespace mini

#endif
