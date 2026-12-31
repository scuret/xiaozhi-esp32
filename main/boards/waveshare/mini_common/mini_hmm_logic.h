// Mini Taco: the stored "hmm". The moment a question ends, the Mini plays one short hum by itself, so the child
// knows he was heard before the answer has travelled back. The server used to send this as speech. The sound is
// stored in the program (sounds/hmm_1.ogg, hmm_2.ogg). It is made from sine waves by
// firmware/tools/gen_mini_sounds.py in the minitaco repo: it is not Taco's real voice.
//
// This file holds every decision about it and needs no hardware. firmware/test/mini_logic_test.cc in the minitaco
// repo checks it on a computer.
//
// The rules:
//   - The server switches it on with self.hmm.set. It is off at every start and is not kept.
//   - It plays after a question that had a voice in it, when the listening ends: the child let go of the button
//     or tapped, or the server ended the question at a pause (it then sends the thinking face, which is how the
//     Mini knows).
//   - A follow-up window that heard no voice never plays it: nobody asked anything. One that did hear a voice
//     is a question like any other.
//   - It waits kHmmDelayMs first. If Taco's speech has started by then, it is skipped.
//   - It never plays with the ears off, while "off" or dark, during a call, a game, a hop count, the alarm, the
//     Wi-Fi screen, bedtime, Find my Taco, or "Time's up!".
//   - Speech that arrives while it plays waits for it: the hum is never cut in the middle, so it cannot click, and
//     the two never sound together. The wait is at most the hum's own length.
#ifndef MINI_HMM_LOGIC_H
#define MINI_HMM_LOGIC_H

#include <cstdint>

namespace mini {

// How many hums are stored. They are played in turn.
constexpr int kHmmVariants = 2;
// Starting values. None has been tried on a board.
constexpr int64_t kHmmDelayMs = 150;  // from the end of the listening to the hum: speech that starts sooner wins
// The longest stored hum, with one packet to spare. Speech that starts inside this long after a hum began is
// queued behind it and not played over it. gen_mini_sounds.py keeps every hum under 0.6 s.
constexpr int kHmmKeepMs = 460;

// How the listening ended.
struct HmmEnd {
    bool heard = false;      // the Mini's voice detector heard a voice while it listened
    bool followup = false;   // it was a follow-up window
    bool by_server = false;  // the server ended it (the thinking face arrived), not the Mini
};

// What is on the screen and how the Mini stands when the hum would start.
struct HmmNow {
    bool on = false;         // self.hmm.set
    bool speaking = false;   // Taco's speech has started
    bool busy = false;       // not at rest and not listening: connecting, starting, updating
    bool ears_off = false;
    bool off = false;
    bool dark = false;
    bool call = false;
    bool game = false;
    bool hop = false;
    bool alarm = false;
    bool wifi = false;
    bool bedtime = false;
    bool chirp = false;
    bool timer_up = false;
};

enum class HmmBlock {
    kNone, kSwitchedOff, kNoVoice, kWindow, kSpeech, kBusy, kEarsOff, kOff, kDark, kCall, kGame, kHop, kAlarm, kWifi,
    kBedtime, kChirp, kTimerUp,
};

inline const char* HmmBlockName(HmmBlock b) {
    switch (b) {
        case HmmBlock::kNone: return "none";
        case HmmBlock::kSwitchedOff: return "switched off";
        case HmmBlock::kNoVoice: return "no voice was heard";
        case HmmBlock::kWindow: return "a follow-up window that heard nothing";
        case HmmBlock::kSpeech: return "his answer came first";
        case HmmBlock::kBusy: return "not at rest";
        case HmmBlock::kEarsOff: return "ears off";
        case HmmBlock::kOff: return "off";
        case HmmBlock::kDark: return "a dark screen";
        case HmmBlock::kCall: return "a call";
        case HmmBlock::kGame: return "a game";
        case HmmBlock::kHop: return "a hop count";
        case HmmBlock::kAlarm: return "the alarm";
        case HmmBlock::kWifi: return "the Wi-Fi screen";
        case HmmBlock::kBedtime: return "bedtime";
        case HmmBlock::kChirp: return "Find my Taco";
        case HmmBlock::kTimerUp: return "Time's up";
    }
    return "?";
}

// When the listening ends: is a hum wanted at all? kNone means wait kHmmDelayMs and then ask HmmBlocked.
inline HmmBlock HmmWanted(bool on, const HmmEnd& end) {
    if (!on) return HmmBlock::kSwitchedOff;
    if (end.followup && !end.heard) return HmmBlock::kWindow;
    if (!end.heard) return HmmBlock::kNoVoice;
    return HmmBlock::kNone;
}

// After the wait: may it play now? The first thing in the way is the answer.
inline HmmBlock HmmBlocked(const HmmNow& n) {
    if (!n.on) return HmmBlock::kSwitchedOff;
    if (n.speaking) return HmmBlock::kSpeech;
    if (n.off) return HmmBlock::kOff;
    if (n.ears_off) return HmmBlock::kEarsOff;
    if (n.dark) return HmmBlock::kDark;
    if (n.busy) return HmmBlock::kBusy;
    if (n.alarm) return HmmBlock::kAlarm;
    if (n.call) return HmmBlock::kCall;
    if (n.game) return HmmBlock::kGame;
    if (n.hop) return HmmBlock::kHop;
    if (n.wifi) return HmmBlock::kWifi;
    if (n.bedtime) return HmmBlock::kBedtime;
    if (n.chirp) return HmmBlock::kChirp;
    if (n.timer_up) return HmmBlock::kTimerUp;
    return HmmBlock::kNone;
}

// Which stored hum to play: each in turn.
class HmmTurn {
public:
    int Next() {
        int now = next_;
        next_ = (next_ + 1) % kHmmVariants;
        return now;
    }

private:
    int next_ = 0;
};

}  // namespace mini

#endif
