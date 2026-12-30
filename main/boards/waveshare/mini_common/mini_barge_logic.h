// Mini Taco: the child can stop Taco by talking. Nothing here needs hardware, and firmware/test/run_mini_logic.sh
// in the minitaco repo checks this file on a computer.
//
// Only a board with an echo reference can do this (the 2.16: its second codec chip records what the speaker is
// sent, and Espressif's echo canceller takes Taco's own voice out of the microphone). While Taco talks, the
// microphone is open, the cleaned sound is looked at here and sent nowhere, and when this file says a child is
// talking, Taco stops and the Mini listens as after a tap.
//
// The rule:
//   - the cleaned sound must be loud enough by itself (min_db),
//   - and it must stand over_db above what is left of Taco's own voice. How much of him is left is the cleaned
//     level against the level he is played at. It is taken from the first settle_ms of each answer, when nothing
//     counts and everything heard is taken for him, and after that it follows what is heard slowly: up by
//     leak_rise dB a second at most, down by leak_fall.
//   - the canceller's own voice detector must say "speech", unless the server switched that test off,
//   - all of that for sustain_ms with no gap longer than gap_ms. A cough or a door is shorter.
//   - Two interrupts in a row that held no words switch it off until the Mini is touched (BargeGuard): a
//     television must not keep cutting him off.
//
// What was wrong before 2026-12-30 (evening): the estimate of his leftover voice jumped up at once to any frame
// that did not count, the child's own first syllable included. Each frame of a rising voice set the bar 10 dB
// above itself, so a voice with an ordinary onset could never clear it. And the fixed floor of -32 dB was above
// half of the questions real Minis had sent that day. The estimate now climbs slowly, and every number is the
// server's to set (BargeTuning, through self.interrupt.set), so tuning needs no new firmware.
//
// After every answer the Mini tells the server what it measured (BargeNoteJson): numbers only, never sound.
#ifndef MINI_BARGE_LOGIC_H
#define MINI_BARGE_LOGIC_H

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace mini {

// ---------- The numbers ----------
// Starting values. The server may send its own with self.interrupt.set, and BargeTuned keeps each inside its
// range, so a wrong number from anywhere cannot make the Mini deaf for ever or stop him at every breath.
struct BargeTuning {
    int min_db = -38;        // the cleaned microphone must be at least this loud (RMS of a frame, dB below full scale)
    int over_db = 8;         // ... and this far above what is left of Taco's own voice
    int sustain_ms = 300;    // this much speech,
    int gap_ms = 150;        // with no gap longer than this, is a child talking
    int settle_ms = 500;     // nothing counts this long after an answer starts: it teaches how much of him is left
    bool need_vad = true;    // the canceller's voice detector must say "speech" on a frame that counts
    int leak_start_db = -20; // what is left of his voice (cleaned minus played) before anything is learned
    int leak_rise = 6;       // after the settle the estimate climbs by this many dB a second at most,
    int leak_fall = 3;       // and falls by this many,
    int leak_floor_db = -50; // never under this
};
struct BargeRange { int lo, hi; };
constexpr BargeRange kBargeMinDbRange{-60, -10}, kBargeOverDbRange{3, 30}, kBargeSustainMsRange{120, 1500},
    kBargeGapMsRange{60, 500}, kBargeSettleMsRange{200, 3000}, kBargeLeakStartDbRange{-60, 0},
    kBargeLeakRiseRange{0, 60}, kBargeLeakFallRange{0, 30}, kBargeLeakFloorDbRange{-80, -10};
inline int BargeBound(int v, BargeRange r) { return v < r.lo ? r.lo : v > r.hi ? r.hi : v; }
// What the Mini uses for what it was asked: each number inside its range, the gap shorter than the speech it
// sits in, and the start not under the floor.
inline BargeTuning BargeTuned(BargeTuning t) {
    t.min_db = BargeBound(t.min_db, kBargeMinDbRange);
    t.over_db = BargeBound(t.over_db, kBargeOverDbRange);
    t.sustain_ms = BargeBound(t.sustain_ms, kBargeSustainMsRange);
    t.gap_ms = BargeBound(t.gap_ms, kBargeGapMsRange);
    if (t.gap_ms >= t.sustain_ms) t.gap_ms = t.sustain_ms / 2;
    t.settle_ms = BargeBound(t.settle_ms, kBargeSettleMsRange);
    t.leak_floor_db = BargeBound(t.leak_floor_db, kBargeLeakFloorDbRange);
    t.leak_start_db = BargeBound(t.leak_start_db, kBargeLeakStartDbRange);
    if (t.leak_start_db < t.leak_floor_db) t.leak_start_db = t.leak_floor_db;
    t.leak_rise = BargeBound(t.leak_rise, kBargeLeakRiseRange);
    t.leak_fall = BargeBound(t.leak_fall, kBargeLeakFallRange);
    return t;
}
// The settle may lower the estimate carried from the last answer by this much at most.
constexpr float kBargeSettleDropDb = 6.f;
// Below this played level there is nothing of him to leak, and only min_db counts.
constexpr float kBargePlayQuietDb = -60.f;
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
// The same reason as one word, for the note to the server. "" when nothing is in the way.
inline const char* WhyNoBargeWord(const BargeBlock& b) {
    if (b.no_echo_cancel) return "board";
    if (b.setting_off) return "off";
    if (b.ears_off) return "ears";
    if (b.off) return "asleep";
    if (b.marked) return "marked";
    if (b.alarm) return "alarm";
    if (b.timer_up) return "timer";
    if (b.game) return "game";
    if (b.call) return "call";
    if (b.bedtime) return "bedtime";
    if (b.card) return "card";
    if (b.wifi) return "wifi";
    if (b.chirp) return "find";
    if (b.face_down) return "facedown";
    if (b.locked) return "locked";
    return "";
}

// ---------- Is that a child talking? ----------
class BargeIn {
public:
    // The server's numbers, or the starting ones. Takes effect at the next frame.
    void Tune(const BargeTuning& asked) {
        const int start_was = tuning_.leak_start_db;
        tuning_ = BargeTuned(asked);
        if (!learned_ || tuning_.leak_start_db != start_was) {
            leak_db_ = static_cast<float>(tuning_.leak_start_db);
            learned_ = false;
        }
        if (leak_db_ < tuning_.leak_floor_db) leak_db_ = static_cast<float>(tuning_.leak_floor_db);
    }
    const BargeTuning& tuning() const { return tuning_; }

    // An answer starts. Nothing is carried over from the last one except what was learned about the leak.
    void Start(int64_t now_ms) {
        start_ms_ = now_ms;
        voiced_ms_ = gap_ms_ = 0;
        armed_ = true;
        fired_ = false;
        frames_ = voiced_frames_ = vad_frames_ = 0;
        run_ms_ = 0;
        loudest_db_ = played_db_ = kSilentDb;
        over_db_ = -99.f;
        settle_peak_ = kSilentDb;
        settled_ = false;
        mean_sum_ = 0;
        mean_frames_ = 0;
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
        if (vad) vad_frames_++;
        if (mic_db > loudest_db_) loudest_db_ = mic_db;
        if (play_db > played_db_) played_db_ = play_db;
        const bool playing = play_db > kBargePlayQuietDb;
        if (now_ms < start_ms_) start_ms_ = now_ms;  // a clock that stepped back
        // While the canceller settles nothing is a child: the loudest that is heard of him sets the estimate.
        if (now_ms - start_ms_ < tuning_.settle_ms) {
            if (playing && mic_db - play_db > settle_peak_) settle_peak_ = mic_db - play_db;
            return false;
        }
        if (!settled_) {
            settled_ = true;
            if (settle_peak_ > kSilentDb) {
                // Up at once. Down at once the first time, when the estimate is only the starting guess, and after
                // that by kBargeSettleDropDb at most: half a second may not have held his loudest.
                float to = settle_peak_ > 0 ? 0 : settle_peak_;
                if (learned_ && to < leak_db_ - kBargeSettleDropDb) to = leak_db_ - kBargeSettleDropDb;
                if (to < tuning_.leak_floor_db) to = static_cast<float>(tuning_.leak_floor_db);
                leak_db_ = to;
                learned_ = true;
            }
        }
        if (playing) {
            mean_sum_ += mic_db;
            mean_frames_++;
        }
        const float need = Need(play_db);
        if (mic_db - need > over_db_) over_db_ = mic_db - need;
        const bool voiced = (vad || !tuning_.need_vad) && mic_db >= need;
        if (!voiced) {
            // Not a child, so with him playing this frame is what is left of his own voice. The estimate follows
            // it slowly both ways: a child's first syllable, which does not count yet, must not raise the bar
            // for the rest of the word.
            if (playing) {
                const float seen = mic_db - play_db;
                if (seen > leak_db_) {
                    leak_db_ += tuning_.leak_rise * frame_ms / 1000.f;
                    if (leak_db_ > seen) leak_db_ = seen;
                    if (leak_db_ > 0) leak_db_ = 0;
                } else {
                    leak_db_ -= tuning_.leak_fall * frame_ms / 1000.f;
                    if (leak_db_ < seen) leak_db_ = seen;
                    if (leak_db_ < tuning_.leak_floor_db) leak_db_ = static_cast<float>(tuning_.leak_floor_db);
                }
                learned_ = true;
            }
            gap_ms_ += frame_ms;
            if (gap_ms_ > tuning_.gap_ms) {
                voiced_ms_ = 0;
            }
            return false;
        }
        voiced_frames_++;
        gap_ms_ = 0;
        voiced_ms_ += frame_ms;
        if (voiced_ms_ > run_ms_) run_ms_ = voiced_ms_;
        if (voiced_ms_ < tuning_.sustain_ms) {
            return false;
        }
        armed_ = false;
        fired_ = true;
        return true;
    }

    // How loud the cleaned microphone must be right now to count.
    float Need(float play_db) const {
        float need = static_cast<float>(tuning_.min_db);
        if (play_db > kBargePlayQuietDb && play_db + leak_db_ + tuning_.over_db > need) {
            need = play_db + leak_db_ + tuning_.over_db;
        }
        return need;
    }
    // For the note and the log, so the numbers can be tuned from a real board without keeping any sound.
    float leak_db() const { return leak_db_; }
    float loudest_db() const { return loudest_db_; }      // the loudest frame of the cleaned microphone
    float played_db() const { return played_db_; }        // the loudest he was played at
    float mean_db() const { return mean_frames_ > 0 ? static_cast<float>(mean_sum_ / mean_frames_) : kSilentDb; }  // the cleaned microphone while he played, after the settle
    float over_db() const { return over_db_; }            // the closest a frame came to the bar: 0 or more is over it
    int frames() const { return frames_; }
    int vad_frames() const { return vad_frames_; }        // frames the voice detector called speech
    int voiced_frames() const { return voiced_frames_; }  // frames that counted
    int64_t run_ms() const { return run_ms_; }            // the longest run of counted speech
    bool fired() const { return fired_; }

private:
    BargeTuning tuning_;
    bool armed_ = false, fired_ = false, settled_ = false, learned_ = false;
    int64_t start_ms_ = 0, voiced_ms_ = 0, gap_ms_ = 0, run_ms_ = 0;
    float leak_db_ = static_cast<float>(BargeTuning().leak_start_db);
    float settle_peak_ = kSilentDb;
    float loudest_db_ = kSilentDb, played_db_ = kSilentDb, over_db_ = -99.f;
    double mean_sum_ = 0;
    int mean_frames_ = 0;
    int frames_ = 0, voiced_frames_ = 0, vad_frames_ = 0;
};

// ---------- The note to the server after each answer ----------
// notifications/interrupt. Numbers and one fixed word only: never sound, never words.
//   armed: the microphone was looked at during this answer. why: the one word for why not ("" when armed).
//   fired: a voice stopped him. aec: the echo canceller was running. ms: how long he was looked at.
//   frames, vad, counted: 60 ms frames heard, called speech by the detector, and counted as a child.
//   run_ms: the longest run that counted. loudest, mean: the cleaned microphone, dB. played: his loudest, dB.
//   leak: what is left of him, cleaned minus played, dB. over: the closest a frame came to the bar, dB (0 or
//   more cleared it). t: the numbers in force.
inline int BargeRound(float v) { return static_cast<int>(v < 0 ? v - 0.5f : v + 0.5f); }
inline std::string BargeNoteJson(const BargeIn& b, bool armed, const char* why, bool aec_running) {
    const BargeTuning& t = b.tuning();
    std::string s = "{\"armed\":";
    s += armed ? "true" : "false";
    s += ",\"why\":\"";
    for (const char* c = why == nullptr ? "" : why; *c != 0 && s.size() < 64; c++) {
        if (*c >= 'a' && *c <= 'z') s += *c;  // one of the fixed words above, and nothing else can get in
    }
    s += "\",\"fired\":";
    s += armed && b.fired() ? "true" : "false";
    s += ",\"aec\":";
    s += aec_running ? "true" : "false";
    auto num = [&s](const char* key, int v) { s += ",\""; s += key; s += "\":"; s += std::to_string(v); };
    if (armed) {
        num("ms", b.frames() * 60);
        num("frames", b.frames());
        num("vad", b.vad_frames());
        num("counted", b.voiced_frames());
        num("run_ms", static_cast<int>(b.run_ms()));
        num("loudest", BargeRound(b.loudest_db()));
        num("mean", BargeRound(b.mean_db()));
        num("played", BargeRound(b.played_db()));
        num("leak", BargeRound(b.leak_db()));
        num("over", BargeRound(b.over_db()));
    }
    s += ",\"t\":{\"min\":" + std::to_string(t.min_db) + ",\"over\":" + std::to_string(t.over_db) +
         ",\"sustain\":" + std::to_string(t.sustain_ms) + ",\"gap\":" + std::to_string(t.gap_ms) +
         ",\"settle\":" + std::to_string(t.settle_ms) + ",\"vad\":" + (t.need_vad ? "1" : "0") +
         ",\"start\":" + std::to_string(t.leak_start_db) + ",\"rise\":" + std::to_string(t.leak_rise) +
         ",\"fall\":" + std::to_string(t.leak_fall) + ",\"floor\":" + std::to_string(t.leak_floor_db) + "}}";
    return s;
}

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
