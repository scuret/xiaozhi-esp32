// Mini Taco: the child can stop Taco by talking. Nothing here needs hardware, and firmware/test/run_mini_logic.sh
// in the minitaco repo checks this file on a computer.
//
// Only a board with an echo reference can do this (the 2.16: its second codec chip records what the speaker is
// sent, and Espressif's echo canceller takes Taco's own voice out of the microphone). While Taco talks, the
// microphone is open, the cleaned sound is looked at here and sent nowhere, and when this file says a child is
// talking, Taco stops and the Mini listens as after a tap.
//
// The rule is "rather miss an interrupt than stop him for nothing":
//   - the canceller's own voice detector must say "speech",
//   - the cleaned sound must be loud enough by itself (kBargeMinDb),
//   - and it must stand well above what is left of Taco's own voice. How much of him is left is learned while he
//     talks: the cleaned level against the level he is played at, on every frame that did not count as a child.
//   - All of that for kBargeSustainMs with no gap longer than kBargeGapMs. A cough or a door is shorter.
//   - Nothing counts in the first kBargeSettleMs of an answer, while the canceller settles. Whatever is heard
//     then is taken for his own voice, and teaches how much of it is left.
//   - Two interrupts in a row that held no words switch it off until the Mini is touched (BargeGuard): a
//     television must not keep cutting him off.
//
// Every number is a starting value. Nobody has tuned them on a board.
#ifndef MINI_BARGE_LOGIC_H
#define MINI_BARGE_LOGIC_H

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace mini {

// ---------- The numbers ----------
// Nothing counts this long after an answer starts.
constexpr int64_t kBargeSettleMs = 500;
// The cleaned microphone must be at least this loud, in dB below full scale (RMS of a frame).
constexpr float kBargeMinDb = -32.f;
// ... and this far above what is left of Taco's own voice.
constexpr float kBargeOverLeakDb = 10.f;
// What is left of his voice, as cleaned level minus played level, before anything is learned: assume the
// canceller is poor. It is learned downward at kBargeLeakFallDbPerS and upward at once, and never under the floor.
constexpr float kBargeLeakStartDb = -20.f;
constexpr float kBargeLeakFloorDb = -50.f;
constexpr float kBargeLeakFallDbPerS = 3.f;
// Below this played level there is nothing of him to leak, and only kBargeMinDb counts.
constexpr float kBargePlayQuietDb = -60.f;
// This much speech, with no gap longer than this, is a child talking.
constexpr int64_t kBargeSustainMs = 360;
constexpr int64_t kBargeGapMs = 150;
// How long a played level counts as "being played": the echo arrives late and rings on in the case.
constexpr int64_t kBargePlayHoldMs = 300;
// This many interrupts in a row with no words, and it is off until a touch or a button.
constexpr int kBargeMisses = 2;
// The sound sent to the server begins this many 60 ms packets before the decision, so the first word is whole.
constexpr int kBargeKeepPackets = 10;
constexpr float kSilentDb = -96.f;

// The RMS of a frame of 16-bit sound, in dB below full scale. Silence is kSilentDb.
inline float LevelDb(const int16_t* pcm, size_t count, size_t step = 1) {
    if (pcm == nullptr || count == 0 || step == 0) {
        return kSilentDb;
    }
    double sum = 0;
    size_t n = 0;
    for (size_t i = 0; i < count; i += step, n++) {
        sum += static_cast<double>(pcm[i]) * pcm[i];
    }
    if (n == 0 || sum <= 0) {
        return kSilentDb;
    }
    float db = 10.f * std::log10(static_cast<float>(sum / n) / (32768.f * 32768.f));
    return db < kSilentDb ? kSilentDb : db;
}

// The loudest level in the last hold_ms: what Taco is being played at "now", as the microphone will hear it.
class LevelHold {
public:
    explicit LevelHold(int64_t hold_ms = kBargePlayHoldMs) : hold_ms_(hold_ms) {}
    void Feed(float db, int64_t now_ms) {
        if (db >= Now(now_ms)) {
            db_ = db;
            at_ms_ = now_ms;
        }
    }
    float Now(int64_t now_ms) const { return now_ms - at_ms_ <= hold_ms_ ? db_ : kSilentDb; }

private:
    int64_t hold_ms_;
    float db_ = kSilentDb;
    int64_t at_ms_ = -1000000;
};

// ---------- May this speech be stopped by voice at all? ----------
// The first that applies is the reason, for the log.
struct BargeBlock {
    bool no_echo_cancel = false;  // the board has no echo reference (the 1.8)
    bool setting_off = false;     // the grown-up's switch
    bool marked = false;          // the server said this speech is not an answer ("followup": false or "interrupt": false)
    bool ears_off = false;
    bool off = false;
    bool alarm = false;
    bool timer_up = false;        // "Time's up!" is chiming or showing
    bool game = false;
    bool call = false;            // any walkie-talkie call: ringing, being made, or open
    bool bedtime = false;         // the bedtime look is on
    bool card = false;            // a card waits for a tap
    bool wifi = false;            // the Wi-Fi screen
    bool chirp = false;           // Find my Taco
    bool face_down = false;
    bool locked = false;          // two interrupts in a row held no words
};
inline const char* WhyNoBarge(const BargeBlock& b) {
    if (b.no_echo_cancel) return "no echo cancelling on this board";
    if (b.setting_off) return "switched off";
    if (b.ears_off) return "ears off";
    if (b.off) return "the Mini is off";
    if (b.marked) return "not an answer";
    if (b.alarm) return "the alarm";
    if (b.timer_up) return "a timer is up";
    if (b.game) return "a game";
    if (b.call) return "a call";
    if (b.bedtime) return "bedtime";
    if (b.card) return "a card";
    if (b.wifi) return "the Wi-Fi screen";
    if (b.chirp) return "Find my Taco";
    if (b.face_down) return "face down";
    if (b.locked) return "two interrupts held no words: waiting for a touch";
    return nullptr;
}
inline bool BargeAllowed(const BargeBlock& b) { return WhyNoBarge(b) == nullptr; }

// ---------- Is that a child talking? ----------
class BargeIn {
public:
    // An answer starts. Nothing is carried over from the last one except what was learned about the leak.
    void Start(int64_t now_ms) {
        start_ms_ = now_ms;
        voiced_ms_ = gap_ms_ = 0;
        armed_ = true;
        frames_ = voiced_frames_ = 0;
        loudest_db_ = kSilentDb;
    }
    void Stop() { armed_ = false; }
    bool armed() const { return armed_; }

    // One frame of the cleaned microphone, frame_ms long.
    //   mic_db:  its level (LevelDb)
    //   play_db: the level Taco is being played at now (LevelHold::Now), kSilentDb when nothing plays
    //   vad:     the canceller's voice detector says "speech"
    // True once for each answer: the child is talking, stop him.
    bool Feed(int64_t now_ms, int frame_ms, float mic_db, float play_db, bool vad) {
        if (!armed_ || frame_ms <= 0) {
            return false;
        }
        frames_++;
        if (mic_db > loudest_db_) loudest_db_ = mic_db;
        const bool playing = play_db > kBargePlayQuietDb;
        const float need = Need(play_db);
        // While the canceller settles nothing is a child: every frame teaches how much of him is left.
        const bool settling = now_ms - start_ms_ < kBargeSettleMs;
        const bool voiced = !settling && vad && mic_db >= need;
        if (!voiced) {
            // Not a child: so with him playing, this frame is what is left of his own voice. Up at once, down slowly.
            if (playing) {
                const float seen = mic_db - play_db;
                if (seen > leak_db_) {
                    leak_db_ = seen > 0 ? 0 : seen;
                } else {
                    leak_db_ -= kBargeLeakFallDbPerS * frame_ms / 1000.f;
                    if (leak_db_ < seen) leak_db_ = seen;
                    if (leak_db_ < kBargeLeakFloorDb) leak_db_ = kBargeLeakFloorDb;
                }
            }
            gap_ms_ += frame_ms;
            if (gap_ms_ > kBargeGapMs) {
                voiced_ms_ = 0;
            }
            return false;
        }
        voiced_frames_++;
        gap_ms_ = 0;
        voiced_ms_ += frame_ms;
        if (voiced_ms_ < kBargeSustainMs) {
            return false;
        }
        armed_ = false;
        return true;
    }

    // How loud the cleaned microphone must be right now to count.
    float Need(float play_db) const {
        float need = kBargeMinDb;
        if (play_db > kBargePlayQuietDb && play_db + leak_db_ + kBargeOverLeakDb > need) {
            need = play_db + leak_db_ + kBargeOverLeakDb;
        }
        return need;
    }
    // For the log, so the numbers can be tuned from a real board without keeping any sound.
    float leak_db() const { return leak_db_; }
    float loudest_db() const { return loudest_db_; }
    int frames() const { return frames_; }
    int voiced_frames() const { return voiced_frames_; }

private:
    bool armed_ = false;
    int64_t start_ms_ = 0, voiced_ms_ = 0, gap_ms_ = 0;
    float leak_db_ = kBargeLeakStartDb;
    float loudest_db_ = kSilentDb;
    int frames_ = 0, voiced_frames_ = 0;
};

// ---------- Interrupts that held no words ----------
class BargeGuard {
public:
    // The child was heard and Taco was stopped.
    void Fired() { pending_ = true; }
    // The next thing the server said after an interrupt has ended.
    //   answer:  it was an ordinary answer (its "tts start" was not marked)
    //   packets: how many packets of sound it held
    // An answer with sound means the interrupt held words. A marked line with no sound is the server's "nothing was
    // said". A marked line with sound (the short "hmm", a notice) says nothing either way.
    void SpeechEnded(bool answer, int packets) {
        if (!pending_) {
            return;
        }
        if (answer && packets >= 3) {
            pending_ = false;
            misses_ = 0;
        } else if (packets < 3) {
            pending_ = false;
            misses_++;
        }
    }
    // A tap or a button: someone is really there.
    void Touch() {
        misses_ = 0;
        pending_ = false;
    }
    bool locked() const { return misses_ >= kBargeMisses; }
    int misses() const { return misses_; }
    bool pending() const { return pending_; }

private:
    bool pending_ = false;
    int misses_ = 0;
};

}  // namespace mini

#endif  // MINI_BARGE_LOGIC_H
