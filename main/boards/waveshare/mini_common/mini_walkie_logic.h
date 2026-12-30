// Mini Taco: the walkie-talkie's rules. Two Tacos talk through the server, one side at a time. Nothing here needs
// hardware. mini_walkie.cc draws it, and firmware/test/run_mini_logic.sh in the minitaco repo checks this file on a
// computer.
//
// The server decides who may call whom and when. The Mini is only a screen, a button, and a microphone: it shows
// what the server says (ring, calling, open, floor, close), and tells the server what the child did (answer,
// decline, cancel, hangup, talk_start, talk_stop). Nothing about a call is kept across a restart.
//
// Every time here is from a clock that only goes forward (milliseconds since the Mini started).
#ifndef MINI_WALKIE_LOGIC_H
#define MINI_WALKIE_LOGIC_H

#include <cstddef>
#include <cstdint>
#include <string>

namespace mini {

// ---------- The numbers ----------
constexpr size_t kWalkieNameMax = 24;
// An incoming call chimes this often, for this long.
constexpr int64_t kWalkieRingMs = 30 * 1000;
constexpr int64_t kWalkieRingEveryMs = 2500;
// The server ends an unanswered call at 30 seconds. If its word never comes, the Mini stops by itself this much later.
constexpr int64_t kWalkieRingGraceMs = 3000;
// After Answer is pressed the server opens the call. If it does not within this long, the Mini hangs up.
constexpr int64_t kWalkieAnswerWaitMs = 8000;
// "Calling ..." gives up by itself after this long, if the server never says how it went.
constexpr int64_t kWalkieCallingMaxMs = 45 * 1000;
// The kind line at the end stays this long.
constexpr int64_t kWalkieCloseMs = 2000;
// "Wait for ..." stays this long after a press while the friend has the floor.
constexpr int64_t kWalkieHintMs = 1500;
// The red End button is held this long. A tap or a brush never ends a call, and it is not a double tap.
constexpr int64_t kWalkieEndHoldMs = 400;

// ---------- Words the server and the Mini share ----------
enum class WalkieState { kIdle, kCalling, kRinging, kOpen, kClosing };
enum class WalkieFloor { kNone, kMe, kThem };
enum class WalkieEvent { kNone, kAnswer, kDecline, kCancel, kHangup, kTalkStart, kTalkStop };
enum class WalkieWhy { kEnded, kDeclined, kNoAnswer, kBusy, kUnavailable, kTimeUp, kLimit };
// What the call screen shows: who has the floor. kThem also while a friend's voice is still playing.
enum class WalkiePicture { kNone, kMe, kThem };

inline const char* WalkieEventName(WalkieEvent event) {
    switch (event) {
        case WalkieEvent::kAnswer: return "answer";
        case WalkieEvent::kDecline: return "decline";
        case WalkieEvent::kCancel: return "cancel";
        case WalkieEvent::kHangup: return "hangup";
        case WalkieEvent::kTalkStart: return "talk_start";
        case WalkieEvent::kTalkStop: return "talk_stop";
        default: return "";
    }
}
// The state as the status report names it. Empty when there is no call to report (idle, and the kind line).
inline const char* WalkieStateName(WalkieState state) {
    switch (state) {
        case WalkieState::kCalling: return "calling";
        case WalkieState::kRinging: return "ringing";
        case WalkieState::kOpen: return "open";
        default: return "";
    }
}
inline const char* WalkieWhyName(WalkieWhy why) {
    switch (why) {
        case WalkieWhy::kDeclined: return "declined";
        case WalkieWhy::kNoAnswer: return "no_answer";
        case WalkieWhy::kBusy: return "busy";
        case WalkieWhy::kUnavailable: return "unavailable";
        case WalkieWhy::kTimeUp: return "time_up";
        case WalkieWhy::kLimit: return "limit";
        default: return "ended";
    }
}
// A why the Mini does not know is shown as a plain "ended".
inline WalkieWhy WalkieWhyFromName(const std::string& text) {
    for (WalkieWhy why : {WalkieWhy::kDeclined, WalkieWhy::kNoAnswer, WalkieWhy::kBusy, WalkieWhy::kUnavailable,
                          WalkieWhy::kTimeUp, WalkieWhy::kLimit}) {
        if (text == WalkieWhyName(why)) return why;
    }
    return WalkieWhy::kEnded;
}
inline bool WalkieFloorFromName(const std::string& text, WalkieFloor* out) {
    if (text == "me") *out = WalkieFloor::kMe;
    else if (text == "them") *out = WalkieFloor::kThem;
    else if (text == "none") *out = WalkieFloor::kNone;
    else return false;
    return true;
}

// A call's id is "w" and 12 hex characters.
inline bool WalkieIdOk(const std::string& id) {
    if (id.size() != 13 || id[0] != 'w') {
        return false;
    }
    for (size_t i = 1; i < id.size(); i++) {
        char ch = id[i];
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F'))) {
            return false;
        }
    }
    return true;
}

// A name for the screen: plain ASCII, one space between words, at most 24 bytes. Control characters count as
// spaces, and anything that is not ASCII is left out. A name with nothing left is "A friend".
inline std::string WalkieCleanName(const std::string& name) {
    std::string out;
    for (unsigned char ch : name) {
        if (ch >= 0x80) {
            continue;
        }
        if (ch <= 0x20 || ch == 0x7f) {
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
            continue;
        }
        out.push_back(static_cast<char>(ch));
    }
    if (out.size() > kWalkieNameMax) out.resize(kWalkieNameMax);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? std::string("A friend") : out;
}

// ---------- What stops a call from showing ----------
// The server checks all of this before it rings. The Mini checks again, because only it knows what is on its
// screen this moment. The first that applies is the answer the server gets.
enum class WalkieAsk { kRing, kCalling, kOpen };
struct WalkieBlock {
    bool off = false, muted = false, not_ready = false, alarm = false, game = false, wifi_open = false;
};
inline const char* WhyNoWalkie(WalkieAsk ask, const WalkieBlock& b) {
    if (b.off) return "The Mini is switched off.";
    // Ears off: this Mini cannot be rung. A call it started itself still shows, and its microphone stays shut.
    if (b.muted && ask == WalkieAsk::kRing) return "The ears are off.";
    if (b.not_ready) return "The Mini is not ready.";
    if (b.alarm) return "The wake-up alarm is showing.";
    if (b.game) return "A game is running.";
    if (b.wifi_open) return "The Wi-Fi screen is open.";
    return nullptr;
}

// ---------- The words on the screen ----------
// One short kind line for each way a call ends.
inline std::string WalkieCloseLine(WalkieWhy why, const std::string& name) {
    switch (why) {
        case WalkieWhy::kDeclined: return name + " can't talk right now.";
        case WalkieWhy::kNoAnswer: return "No answer. Try again later!";
        case WalkieWhy::kBusy: return name + " is busy right now.";
        case WalkieWhy::kUnavailable: return "Can't call right now.";
        case WalkieWhy::kTimeUp: return "Time's up. Bye for now!";
        case WalkieWhy::kLimit: return "That's all the talking for today.";
        default: return "Bye for now!";
    }
}

// ---------- A button that is held ----------
// The red End button: a finger held on it for hold_ms presses it, once. A tap or a brush does not.
class HoldPress {
public:
    explicit HoldPress(int64_t hold_ms) : hold_ms_(hold_ms) {}
    void Down(int64_t now_ms) {
        held_ = true;
        fired_ = false;
        down_ms_ = now_ms;
    }
    // The finger lifted. True when it lifted too soon: the screen then says to hold.
    bool Up() {
        bool early = held_ && !fired_;
        held_ = false;
        return early;
    }
    // Call often while the finger is down. True once, when the hold is long enough.
    bool Tick(int64_t now_ms) {
        if (!held_ || fired_ || now_ms - down_ms_ < hold_ms_) {
            return false;
        }
        fired_ = true;
        return true;
    }
    // How far the hold has come, in thousandths, for the bar that fills the button.
    int permille(int64_t now_ms) const {
        if (!held_ || fired_) return 0;
        int64_t held = now_ms - down_ms_;
        return held <= 0 ? 0 : held >= hold_ms_ ? 1000 : static_cast<int>(held * 1000 / hold_ms_);
    }
    bool held() const { return held_; }

private:
    int64_t hold_ms_;
    bool held_ = false, fired_ = false;
    int64_t down_ms_ = 0;
};

// ---------- The call ----------
class Walkie {
public:
    // What the caller must now do, in this order: shut the microphone, send the events, open the microphone.
    // So "talk_start" always goes out before the microphone opens, and the microphone is always shut before
    // "talk_stop" or "hangup" goes out.
    struct Do {
        const char* error = nullptr;  // a tool's answer to the server. Nothing changed.
        WalkieEvent event = WalkieEvent::kNone;  // tell the server
        bool mic_close = false;
        bool mic_open = false;
        bool chime = false;    // play the ring once
        bool wake = false;     // light the screen
        bool nudge = false;    // the ears are off: show why nothing happened
        bool changed = false;  // the screen is out of date
        // A live call (both ways at once). live_on: open the microphone with echo cancelling, and keep it open.
        // live_off: shut it. mute: 1 stops this side's sound going out while the button is held, 0 lets it go again.
        bool live_on = false, live_off = false;
        int mute = -1;
    };

    // ---- The server's five tools. Each is safe to call twice. ----

    // Someone is calling this Mini.
    Do Ring(const std::string& id, const std::string& name, int64_t now_ms, const WalkieBlock& block) {
        Do out;
        if (const char* why = Start(WalkieAsk::kRing, id, block)) {
            if (why != kSame) out.error = why;
            return out;
        }
        Begin(WalkieState::kRinging, id, name, now_ms);
        next_chime_ms_ = now_ms + kWalkieRingEveryMs;
        out.chime = out.wake = out.changed = true;
        return out;
    }
    // This Mini is calling someone.
    Do Calling(const std::string& id, const std::string& name, int64_t now_ms, const WalkieBlock& block) {
        Do out;
        if (const char* why = Start(WalkieAsk::kCalling, id, block)) {
            if (why != kSame) out.error = why;
            return out;
        }
        Begin(WalkieState::kCalling, id, name, now_ms);
        out.wake = out.changed = true;
        return out;
    }
    // The call is answered: both sides get this. Only a call that is ringing or being made here can open.
    Do Open(const std::string& id, const std::string& name, int64_t now_ms, const WalkieBlock& block) {
        Do out;
        if (!WalkieIdOk(id)) {
            out.error = kBadId;
        } else if (const char* why = WhyNoWalkie(WalkieAsk::kOpen, block)) {
            out.error = why;
        } else if (!active() || id != id_) {
            out.error = id == ended_id_ ? kOver : kNoCall;
        } else if (state_ != WalkieState::kOpen) {
            state_ = WalkieState::kOpen;
            name_ = WalkieCleanName(name);
            start_ms_ = now_ms;
            floor_ = WalkieFloor::kNone;
            talking_ = answered_ = false;
            live_ = muted_ = false;
            hint_until_ms_ = 0;
            out.wake = out.changed = true;
        }
        return out;
    }
    // The open call becomes live: both microphones open and both speakers playing, with echo cancelling on each
    // Mini. Only the server asks, and only when both Minis can. on false takes it back to one side at a time.
    //   can_cancel: this board has an echo reference.   ears_on: the "ears off" switch allows the microphone.
    // An error changes nothing, and the server then keeps the call one side at a time. Safe to call twice.
    Do Live(const std::string& id, bool on, bool can_cancel, bool ears_on) {
        Do out;
        if (state_ != WalkieState::kOpen || id != id_) {
            out.error = id == ended_id_ ? kOver : kNoCall;
        } else if (on && !can_cancel) {
            out.error = "This Mini has no echo cancelling.";
        } else if (on && !ears_on) {
            out.error = "The ears are off.";
        } else if (on != live_) {
            if (talking_) {
                StopTalking(&out);  // a held talk ends first, so the server hears "talk_stop" before the live sound
            }
            live_ = on;
            muted_ = false;
            floor_ = WalkieFloor::kNone;
            hint_until_ms_ = 0;
            out.live_on = on;
            out.live_off = !on;
            out.changed = true;
        }
        return out;
    }
    // Who has the floor. While it is "them" the microphone stays shut, and one that is open is shut at once.
    Do Floor(const std::string& id, const std::string& who, int64_t now_ms) {
        Do out;
        WalkieFloor floor;
        if (!WalkieFloorFromName(who, &floor)) {
            out.error = "who is me, them, or none.";
            return out;
        }
        if (state_ != WalkieState::kOpen || id != id_) {
            out.error = id == ended_id_ ? kOver : kNoCall;
            return out;
        }
        if (live_) {
            return out;  // a live call has no floor: both talk
        }
        out.changed = floor != floor_;
        floor_ = floor;
        if (floor == WalkieFloor::kThem && talking_) {
            StopTalking(&out);
            hint_until_ms_ = now_ms + kWalkieHintMs;  // the finger is still down: say why it went quiet
        }
        return out;
    }
    // The call is over. An id that is not this call's, and a call already over, change nothing and are not errors.
    Do Close(const std::string& id, const std::string& why, int64_t now_ms) {
        Do out;
        if (active() && id == id_) {
            Finish(WalkieWhyFromName(why), now_ms, &out);
        }
        return out;
    }

    // ---- The child ----

    Do Answer(int64_t now_ms) {
        Do out;
        if (state_ == WalkieState::kRinging && !answered_) {
            answered_ = true;
            answered_ms_ = now_ms;
            out.event = WalkieEvent::kAnswer;
            out.changed = true;
        }
        return out;
    }
    // "No thanks": straight back to the taco.
    Do Decline() {
        Do out;
        if (state_ == WalkieState::kRinging && !answered_) {
            out.event = WalkieEvent::kDecline;
            Drop(&out);
        }
        return out;
    }
    Do Cancel() {
        Do out;
        if (state_ == WalkieState::kCalling) {
            out.event = WalkieEvent::kCancel;
            Drop(&out);
        }
        return out;
    }
    // The red End button, held long enough.
    Do End(int64_t now_ms) {
        Do out;
        if (state_ == WalkieState::kOpen) {
            out.event = WalkieEvent::kHangup;
            Finish(WalkieWhy::kEnded, now_ms, &out);
        }
        return out;
    }
    // The big button or BOOT went down. ears_on: the "ears off" switch allows the microphone.
    // The microphone opens without waiting for the server's "floor: me". If the server says "them", it shuts.
    Do TalkDown(int64_t now_ms, bool ears_on) {
        Do out;
        if (state_ != WalkieState::kOpen || talking_) {
            return out;
        }
        if (live_) {
            // In a live call the big button is the other way round: hold it to stop your own sound going out.
            if (!muted_) {
                muted_ = true;
                out.mute = 1;
                out.changed = true;
            }
            return out;
        }
        if (!ears_on) {
            out.nudge = true;
        } else if (picture() == WalkiePicture::kThem) {
            hint_until_ms_ = now_ms + kWalkieHintMs;  // a gentle "wait", and nothing else
            out.changed = true;
        } else {
            talking_ = true;
            hint_until_ms_ = 0;
            out.event = WalkieEvent::kTalkStart;
            out.mic_open = true;
            out.changed = true;
        }
        return out;
    }
    // The button was let go.
    Do TalkUp() {
        Do out;
        if (live_ && muted_) {
            muted_ = false;
            out.mute = 0;
            out.changed = true;
            return out;
        }
        if (talking_) {
            StopTalking(&out);
        }
        return out;
    }
    // A friend's voice started or stopped playing (the device is speaking). While it plays the microphone stays
    // shut, whatever the floor says, so a press can never cut the friend off.
    Do Playing(bool playing) {
        Do out;
        if (playing == playing_) {
            return out;
        }
        if (live_) {
            playing_ = playing;  // in a live call the friend's voice plays the whole time, and shuts nothing
            return out;
        }
        playing_ = playing;
        out.changed = state_ == WalkieState::kOpen;
        if (playing && talking_) {
            StopTalking(&out);
        }
        return out;
    }

    // ---- Everything else ----

    // Call a few times a second while a call shows.
    Do Tick(int64_t now_ms) {
        Do out;
        switch (state_) {
            case WalkieState::kRinging:
                if (answered_) {
                    if (now_ms - answered_ms_ >= kWalkieAnswerWaitMs) {
                        out.event = WalkieEvent::kHangup;  // the server never opened it
                        Finish(WalkieWhy::kEnded, now_ms, &out);
                    }
                } else if (now_ms - start_ms_ >= kWalkieRingMs + kWalkieRingGraceMs) {
                    Finish(WalkieWhy::kNoAnswer, now_ms, &out);  // the server has counted the same 30 seconds
                } else if (now_ms - start_ms_ < kWalkieRingMs && now_ms >= next_chime_ms_) {
                    next_chime_ms_ += kWalkieRingEveryMs;
                    if (next_chime_ms_ <= now_ms) {
                        next_chime_ms_ = now_ms + kWalkieRingEveryMs;  // a long stall is one chime, not a burst
                    }
                    out.chime = true;
                }
                break;
            case WalkieState::kCalling:
                if (now_ms - start_ms_ >= kWalkieCallingMaxMs) {
                    out.event = WalkieEvent::kCancel;
                    Finish(WalkieWhy::kNoAnswer, now_ms, &out);
                }
                break;
            case WalkieState::kOpen:
                if (hint_until_ms_ != 0 && now_ms >= hint_until_ms_) {
                    hint_until_ms_ = 0;
                    out.changed = true;
                }
                break;
            case WalkieState::kClosing:
                if (now_ms >= close_until_ms_) {
                    state_ = WalkieState::kIdle;
                    out.changed = true;
                }
                break;
            default:
                break;
        }
        return out;
    }
    // The line to the server closed. The call is over, and there is nobody to tell.
    Do LineLost(int64_t now_ms) {
        Do out;
        if (active()) {
            Finish(WalkieWhy::kEnded, now_ms, &out);
        }
        return out;
    }
    // The alarm, a held PWR, "off", or ears off: the call ends now, the server is told, and the screen goes
    // straight back to whatever took it. A kind line that is showing goes too.
    Do Abort() {
        Do out;
        switch (state_) {
            case WalkieState::kCalling: out.event = WalkieEvent::kCancel; break;
            case WalkieState::kRinging: out.event = answered_ ? WalkieEvent::kHangup : WalkieEvent::kDecline; break;
            case WalkieState::kOpen: out.event = WalkieEvent::kHangup; break;
            default: break;
        }
        if (state_ != WalkieState::kIdle) {
            Drop(&out);
        }
        return out;
    }

    WalkieState state() const { return state_; }
    // A call the server knows about: calling, ringing, or open.
    bool active() const { return state_ == WalkieState::kCalling || state_ == WalkieState::kRinging || state_ == WalkieState::kOpen; }
    // The call has the screen, which includes the kind line at the end.
    bool showing() const { return state_ != WalkieState::kIdle; }
    const std::string& id() const { return id_; }
    const std::string& name() const { return name_; }
    WalkieFloor floor() const { return floor_; }
    bool talking() const { return talking_; }
    // The open call is live: both ways at once. muted: the button is held, and this side's sound is not sent.
    bool live() const { return state_ == WalkieState::kOpen && live_; }
    bool muted() const { return live() && muted_; }
    bool answered() const { return answered_; }
    WalkieWhy why() const { return why_; }
    WalkiePicture picture() const {
        // Live: the lit microphone for as long as this side's microphone is open, and the speaker while it is held shut.
        if (live()) return muted_ ? WalkiePicture::kThem : WalkiePicture::kMe;
        if (floor_ == WalkieFloor::kThem || playing_) return WalkiePicture::kThem;
        return talking_ ? WalkiePicture::kMe : WalkiePicture::kNone;
    }
    // "Wait for ..." is showing.
    bool waiting(int64_t now_ms) const { return state_ == WalkieState::kOpen && hint_until_ms_ != 0 && now_ms < hint_until_ms_; }

    // The big line of words for the state.
    std::string Title() const {
        switch (state_) {
            case WalkieState::kRinging: return name_ + " is calling";
            case WalkieState::kCalling: return "Calling " + name_ + "...";
            case WalkieState::kOpen: return name_;
            case WalkieState::kClosing: return WalkieCloseLine(why_, name_);
            default: return "";
        }
    }
    // The small line on the call screen, under the big button.
    std::string FloorLine(int64_t now_ms) const {
        if (state_ != WalkieState::kOpen) return "";
        if (live_) return muted_ ? "Muted. Let go to talk" : "Live call. Hold to mute";
        if (waiting(now_ms)) return "Wait for " + name_;
        switch (picture()) {
            case WalkiePicture::kThem: return name_ + " is talking";
            case WalkiePicture::kMe: return "Let go to listen";
            default: return "Hold to talk";
        }
    }

private:
    static constexpr const char* kSame = "";  // the same call again: nothing to do, and not an error
    static constexpr const char* kBadId = "A call id is w and 12 hex characters.";
    static constexpr const char* kNoCall = "No such call.";
    static constexpr const char* kOver = "That call has ended.";
    static constexpr const char* kBusy = "Another call is on.";

    // May a ring or a "calling" start a call here? nullptr: yes. kSame: it is this call again.
    const char* Start(WalkieAsk ask, const std::string& id, const WalkieBlock& block) const {
        if (!WalkieIdOk(id)) return kBadId;
        if (active()) return id == id_ ? kSame : kBusy;
        if (id == ended_id_) return kOver;  // a late word about a call that is over must not bring it back
        return WhyNoWalkie(ask, block);
    }
    void Begin(WalkieState state, const std::string& id, const std::string& name, int64_t now_ms) {
        state_ = state;
        id_ = id;
        name_ = WalkieCleanName(name);
        start_ms_ = now_ms;
        floor_ = WalkieFloor::kNone;
        talking_ = answered_ = playing_ = false;
        live_ = muted_ = false;
        hint_until_ms_ = 0;
    }
    void StopTalking(Do* out) {
        talking_ = false;
        out->mic_close = true;
        out->event = WalkieEvent::kTalkStop;
        out->changed = true;
    }
    // Ends the call and shows the kind line. An event already in *out is kept: "hangup" says "talk_stop" too.
    void Finish(WalkieWhy why, int64_t now_ms, Do* out) {
        if (talking_) {
            talking_ = false;
            out->mic_close = true;
        }
        EndLive(out);
        ended_id_ = id_;
        why_ = why;
        state_ = WalkieState::kClosing;
        close_until_ms_ = now_ms + kWalkieCloseMs;
        hint_until_ms_ = 0;
        out->changed = true;
    }
    // Ends the call with no kind line.
    void Drop(Do* out) {
        if (talking_) {
            talking_ = false;
            out->mic_close = true;
        }
        EndLive(out);
        if (active()) {
            ended_id_ = id_;
        }
        state_ = WalkieState::kIdle;
        hint_until_ms_ = 0;
        out->changed = true;
    }

    // The call is going: a live microphone is shut with it.
    void EndLive(Do* out) {
        if (live_) {
            live_ = muted_ = false;
            out->live_off = true;
        }
    }

    WalkieState state_ = WalkieState::kIdle;
    WalkieFloor floor_ = WalkieFloor::kNone;
    WalkieWhy why_ = WalkieWhy::kEnded;
    std::string id_, name_, ended_id_;
    bool talking_ = false, answered_ = false, playing_ = false, live_ = false, muted_ = false;
    int64_t start_ms_ = 0, answered_ms_ = 0, next_chime_ms_ = 0, close_until_ms_ = 0, hint_until_ms_ = 0;
};

}  // namespace mini

#endif  // MINI_WALKIE_LOGIC_H
