// Mini Taco: the follow-up window. After Taco finishes an answer that ends by asking the child a question, the
// Mini opens its microphone by itself for a few seconds, so the child can reply without tapping again. When he
// is done talking and asked nothing, no window opens and the child taps to speak. This file holds every decision
// about it and needs no hardware. firmware/test/mini_logic_test.cc in the minitaco repo checks it on a computer.
//
// The rules:
//   - The server sets the length with self.followup.set: 0 is off, 3 to 8 seconds is on. It starts at 0.
//   - A window opens only after a spoken answer that asked a question: a "tts start" that did not say
//     "followup": false, with sound in it, ended by a "tts stop" that did not say "followup": false either, and
//     not by the child's tap. The server reads the answer's last sentence and says so on the "tts stop". Each
//     answer opens one window at most, so two windows never open in a row with nothing said between them.
//   - The listening mark (the green ring) follows the microphone, not the intent: it lights only once
//     kFollowRingAfterFrames frames of sound have really been captured after the speaker finished, and it goes
//     out the moment the listening ends, whoever ended it. What is said while it is lit is being recorded.
//   - It opens only when the Mini is back at rest with nothing else on the screen, the ears are on, and the line
//     to the server is open.
//   - It closes after the set seconds with no voice. Once a voice is heard, the server ends the question at a
//     pause as it does after a tap, and the Mini only closes it after a longer quiet, as a backstop.
//   - A tap or a button press during an empty window makes it an ordinary question.
//   - After kFollowChainMax windows in a row with no tap or button, no more open until one is pressed. A voice on
//     a television must not be able to keep a conversation going all night.
#ifndef MINI_FOLLOW_LOGIC_H
#define MINI_FOLLOW_LOGIC_H

#include <cstdint>

namespace mini {

constexpr int kFollowMinSeconds = 3, kFollowMaxSeconds = 8;
// An answer needs at least this many packets of sound (60 ms each) to count as spoken. The empty "tts start",
// "tts stop" pair the server sends to end the listening look has none.
constexpr int kFollowMinPackets = 3;
// Starting values. None has been tried on a board.
constexpr int64_t kFollowDeafMs = 400;          // the voice detector is not believed this soon after the microphone opens: the speaker's tail
constexpr int64_t kFollowHeardQuietMs = 8000;   // after a voice was heard, the Mini closes the window itself only after this much quiet
constexpr int64_t kFollowLongestMs = 30000;     // and never keeps one open longer than this
constexpr int64_t kFollowDrainMs = 3000;        // waiting for the speaker to finish before the microphone opens: give up after this
constexpr int kFollowChainMax = 6;              // windows in a row with no tap or button between them
// The ring lights once this many 60 ms frames of microphone sound have been captured since the listening
// started. They are sent to the server like the rest, so a word begun as the ring appears is whole.
constexpr uint32_t kFollowRingAfterFrames = 2;

// Is the microphone really recording for this window? listen_sent: "listen start" has gone to the server and the
// microphone was opened. frames_now, frames_at_open: the count of captured frames now, and when it was opened.
inline bool FollowCapturing(bool listen_sent, uint32_t frames_now, uint32_t frames_at_open) {
    return listen_sent && frames_now - frames_at_open >= kFollowRingAfterFrames;
}

// What self.followup.set stores: 0, or 3 to 8.
inline int FollowSeconds(int asked) {
    if (asked <= 0) return 0;
    if (asked < kFollowMinSeconds) return kFollowMinSeconds;
    if (asked > kFollowMaxSeconds) return kFollowMaxSeconds;
    return asked;
}

// What is on the screen and how the Mini stands, when a window would open and while one is open.
struct FollowScreen {
    bool not_idle = false;      // the Mini is not at rest (asked only when a window would open)
    bool ears_off = false;
    bool off = false;           // "off" on the charger
    bool line_closed = false;   // no line to the server
    bool card = false;
    bool timer = false;         // a timer counting, chiming, or showing "Time's up!"
    bool game = false;
    bool call = false;          // the walkie-talkie, from the first ring
    bool story_choice = false;  // a story picture with two choices to tap
    bool wifi = false;          // the Wi-Fi screen
    bool alarm = false;
    bool dim = false;
    bool dark = false;
    bool face_down = false;     // lying on its screen
    bool chirp = false;         // Find my Taco
};

enum class FollowBlock {
    kNone, kSwitchedOff, kNotAllowed, kNoQuestion, kNoAnswer, kStopped, kChain,
    kNotIdle, kEarsOff, kOff, kLineClosed, kCard, kTimer, kGame, kCall, kStory, kWifi, kAlarm, kDim, kDark,
    kFaceDown, kChirp,
};

inline const char* FollowBlockName(FollowBlock b) {
    switch (b) {
        case FollowBlock::kNone: return "none";
        case FollowBlock::kSwitchedOff: return "switched off";
        case FollowBlock::kNotAllowed: return "the server said no";
        case FollowBlock::kNoQuestion: return "he did not ask a question";
        case FollowBlock::kNoAnswer: return "nothing was spoken";
        case FollowBlock::kStopped: return "the child stopped him";
        case FollowBlock::kChain: return "too many in a row";
        case FollowBlock::kNotIdle: return "not at rest";
        case FollowBlock::kEarsOff: return "ears off";
        case FollowBlock::kOff: return "off";
        case FollowBlock::kLineClosed: return "no line";
        case FollowBlock::kCard: return "a card";
        case FollowBlock::kTimer: return "a timer";
        case FollowBlock::kGame: return "a game";
        case FollowBlock::kCall: return "a call";
        case FollowBlock::kStory: return "a story choice";
        case FollowBlock::kWifi: return "the Wi-Fi screen";
        case FollowBlock::kAlarm: return "the alarm";
        case FollowBlock::kDim: return "a dim screen";
        case FollowBlock::kDark: return "a dark screen";
        case FollowBlock::kFaceDown: return "face down";
        case FollowBlock::kChirp: return "Find my Taco";
    }
    return "?";
}

// Why the screen as it stands does not allow a window, or kNone.
inline FollowBlock FollowBlocked(const FollowScreen& s) {
    if (s.off) return FollowBlock::kOff;
    if (s.ears_off) return FollowBlock::kEarsOff;
    if (s.not_idle) return FollowBlock::kNotIdle;
    if (s.line_closed) return FollowBlock::kLineClosed;
    if (s.alarm) return FollowBlock::kAlarm;
    if (s.call) return FollowBlock::kCall;
    if (s.game) return FollowBlock::kGame;
    if (s.card) return FollowBlock::kCard;
    if (s.wifi) return FollowBlock::kWifi;
    if (s.timer) return FollowBlock::kTimer;
    if (s.story_choice) return FollowBlock::kStory;
    if (s.dark) return FollowBlock::kDark;
    if (s.dim) return FollowBlock::kDim;
    if (s.face_down) return FollowBlock::kFaceDown;
    if (s.chirp) return FollowBlock::kChirp;
    return FollowBlock::kNone;
}

class FollowUp {
public:
    enum class Do { kNothing, kClose };
    enum class Tap {
        kOrdinary,  // no window is up: the tap is whatever a tap is
        kPromote,   // an empty window: it becomes an ordinary question
        kSendNow,   // a voice was heard in the window: the tap sends the question now, as while listening
    };

    void SetSeconds(int seconds) { seconds_ = FollowSeconds(seconds); }
    int seconds() const { return seconds_; }

    // "tts start". allowed is false when the line said "followup": false.
    void SpeechStart(bool allowed) { armed_ = allowed; }

    // "tts stop", with the Mini back at rest. packets: how many packets of sound the answer held. aborted: the
    // child stopped him. asked: the answer ended with a question (false when the "tts stop" said
    // "followup": false). True: open the microphone now, then call Started (or Cancel if that fails).
    bool SpeechEnd(int packets, bool aborted, bool asked, const FollowScreen& screen, int64_t now_ms, FollowBlock* why = nullptr) {
        const bool armed = armed_;
        armed_ = false;  // one answer, one window at most
        FollowBlock block = FollowBlock::kNone;
        if (seconds_ == 0) block = FollowBlock::kSwitchedOff;
        else if (state_ != State::kNone) block = FollowBlock::kNotIdle;
        else if (!armed) block = FollowBlock::kNotAllowed;
        else if (!asked) block = FollowBlock::kNoQuestion;
        else if (packets < kFollowMinPackets) block = FollowBlock::kNoAnswer;
        else if (aborted) block = FollowBlock::kStopped;
        else if (chain_ >= kFollowChainMax) block = FollowBlock::kChain;
        else block = FollowBlocked(screen);
        if (why != nullptr) *why = block;
        if (block != FollowBlock::kNone) return false;
        state_ = State::kWaiting;
        started_ = false;
        start_ms_ = now_ms;
        heard_ = false;
        chain_++;
        return true;
    }
    // The application has this follow-up in hand: its listening has started. Until this is called Tick does not
    // believe "following". Tick runs on another task, and between SpeechEnd and the listening's start it would
    // read "not following", take the window for ended, and forget it. The microphone would then open with
    // nothing left to close it.
    void Started() {
        if (state_ != State::kNone) started_ = true;
    }

    // A few times a second while a window is up.
    //   following: the application still has this follow-up in hand (it has not been answered, promoted, or shut).
    //   mic_open: the speaker has finished and the microphone is recording (FollowCapturing).
    //   voice: the firmware's voice detector hears a voice now.
    // kClose: stop listening now.
    Do Tick(int64_t now_ms, bool following, bool mic_open, bool voice, const FollowScreen& screen) {
        if (state_ == State::kNone) return Do::kNothing;
        if (started_ && !following) {
            state_ = State::kNone;  // ended somewhere else: Taco is answering, or the ears went off
            return Do::kNothing;
        }
        if (now_ms < start_ms_) start_ms_ = now_ms;  // a clock that stepped back
        FollowScreen s = screen;
        s.not_idle = false;  // the Mini is listening, which is the window itself
        if (seconds_ == 0 || FollowBlocked(s) != FollowBlock::kNone) return Close();
        if (state_ == State::kWaiting) {
            if (mic_open) {
                state_ = State::kOpen;
                start_ms_ = quiet_ms_ = now_ms;
                return Do::kNothing;
            }
            return now_ms - start_ms_ >= kFollowDrainMs ? Close() : Do::kNothing;
        }
        if (now_ms < quiet_ms_) quiet_ms_ = now_ms;
        if (voice && now_ms - start_ms_ >= kFollowDeafMs) {
            heard_ = true;
            quiet_ms_ = now_ms;
        }
        const int64_t limit = heard_ ? kFollowHeardQuietMs : static_cast<int64_t>(seconds_) * 1000;
        if (now_ms - quiet_ms_ >= limit || now_ms - start_ms_ >= kFollowLongestMs) return Close();
        return Do::kNothing;
    }

    // A tap on the taco.
    Tap OnTap() {
        chain_ = 0;
        if (state_ == State::kNone) return Tap::kOrdinary;
        const bool heard = heard_;
        state_ = State::kNone;
        return heard ? Tap::kSendNow : Tap::kPromote;
    }
    // A button held to talk. True: a window was up, and it becomes an ordinary held question.
    bool OnButton() {
        chain_ = 0;
        if (state_ == State::kNone) return false;
        state_ = State::kNone;
        return true;
    }
    // The microphone could not be opened after all.
    void Cancel() { state_ = State::kNone; }

    // A window is up: waiting for the speaker to finish, or open.
    bool up() const { return state_ != State::kNone; }
    // The microphone is recording in a window: the listening mark shows. Never before, and never after.
    bool open() const { return state_ == State::kOpen; }
    // A window is up and no voice has been heard in it. An empty window does not count as use: it does not
    // restart the minute before the screen dims, and does not keep the Mini switched on.
    bool empty() const { return state_ != State::kNone && !heard_; }
    int chain() const { return chain_; }

private:
    enum class State { kNone, kWaiting, kOpen };

    Do Close() {
        state_ = State::kNone;
        return Do::kClose;
    }

    int seconds_ = 0;
    bool armed_ = false;  // a "tts start" that allows a window, not yet used
    State state_ = State::kNone;
    bool started_ = false;  // the application's listening for this window has started
    bool heard_ = false;
    int chain_ = 0;
    int64_t start_ms_ = 0;  // waiting: since the answer ended. open: since the microphone opened
    int64_t quiet_ms_ = 0;  // the last voice, or the opening
};

}  // namespace mini

#endif  // MINI_FOLLOW_LOGIC_H
