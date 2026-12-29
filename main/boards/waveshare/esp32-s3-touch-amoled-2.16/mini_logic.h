// Mini Taco: the thinking behind shake and tilt play, the wake-up alarm, the screen's sleep, and the volume bars,
// kept apart from the chips and the screen so it can be tested on a computer. Nothing in this file touches hardware.
// Status: tested on a computer. Never run on the board, and every threshold is a starting value.
#ifndef MINI_LOGIC_H
#define MINI_LOGIC_H

#include <cmath>
#include <cstdint>
#include <ctime>
#include <string>

namespace mini {

// ---------- Shake, tilt, pick-up, and face down ----------
// Feed it the motion chip's reading about 20 times a second, in g. Nobody has checked which way the chip sits on
// the board, so it learns that from use: a touch on the screen while the Mini lies flat says which side is the
// screen, and a touch while it stands upright says which way is up. Until it has seen each a few times, the
// plays that need it (face down, leaning) stay off. Shake and pick-up need neither.
class MotionSense {
public:
    struct Out {
        bool shake = false;      // shaken hard, just now
        bool pickup = false;     // moved after lying still
        bool face_down = false;  // lying on its screen for a couple of seconds
        bool lean_known = false; // lean_deg means something
        int lean_deg = 0;        // tilted to the right is positive; 0 inside the dead band
    };
    // What it has learned, to keep across restarts. screen: +1 or -1 is the sign of the chip's Z that points out of
    // the screen, 0 is not known. up: 1 is +X, 2 is -X, 3 is +Y, 4 is -Y, 0 is not known.
    struct Learned {
        int8_t screen = 0;
        int8_t up = 0;
        bool operator==(const Learned& o) const { return screen == o.screen && up == o.up; }
    };

    void Restore(Learned l) {
        screen_votes_ = l.screen > 0 ? kKnown : l.screen < 0 ? -kKnown : 0;
        for (int i = 0; i < 4; i++) up_votes_[i] = (l.up == i + 1) ? kKnown : 0;
    }
    Learned learned() const {
        Learned l;
        l.screen = screen_votes_ >= kKnown ? 1 : screen_votes_ <= -kKnown ? -1 : 0;
        int best = 0;
        for (int i = 1; i < 4; i++) if (up_votes_[i] > up_votes_[best]) best = i;
        l.up = up_votes_[best] >= kKnown ? static_cast<int8_t>(best + 1) : 0;
        return l;
    }

    // touched: a finger was on the screen in the last moment.
    Out Feed(float x, float y, float z, uint32_t now_ms, bool touched) {
        Out out;
        if (!started_) {
            started_ = true;
            gx_ = px_ = x; gy_ = py_ = y; gz_ = pz_ = z;
            last_touch_vote_ms_ = now_ms;
        }
        float jerk = std::sqrt((x - px_) * (x - px_) + (y - py_) * (y - py_) + (z - pz_) * (z - pz_));
        px_ = x; py_ = y; pz_ = z;
        gx_ += (x - gx_) * 0.2f; gy_ += (y - gy_) * 0.2f; gz_ += (z - gz_) * 0.2f;

        // Shake: several hard jolts close together.
        if (jerk > kShakeJerk) {
            if (hard_ == 0 || now_ms - first_hard_ms_ > kShakeWindowMs) {
                hard_ = 0;
                first_hard_ms_ = now_ms;
            }
            hard_++;
            if (hard_ >= kShakeJolts && now_ms - last_shake_ms_ > kShakeRestMs) {
                out.shake = true;
                last_shake_ms_ = now_ms;
                hard_ = 0;
            }
        } else if (hard_ > 0 && now_ms - first_hard_ms_ > kShakeWindowMs) {
            hard_ = 0;
        }

        // Pick-up: two moving readings in a row after a second of lying still.
        if (jerk > kMoveJerk) {
            moving_++;
            if (moving_ == 2 && now_ms - last_move_ms_ > 1000) out.pickup = true;
            if (moving_ >= 2) last_move_ms_ = now_ms;
        } else {
            moving_ = 0;
        }

        float len = std::sqrt(gx_ * gx_ + gy_ * gy_ + gz_ * gz_);
        bool steady = jerk < 0.3f && len > 0.8f && len < 1.2f;

        // Learn which way the chip sits, from touches. One vote every half second at most.
        if (touched && steady && now_ms - last_touch_vote_ms_ >= 500) {
            last_touch_vote_ms_ = now_ms;
            if (std::fabs(gz_) > 0.8f) {
                screen_votes_ += gz_ > 0 ? 1 : -1;
                if (screen_votes_ > kMaxVotes) screen_votes_ = kMaxVotes;
                if (screen_votes_ < -kMaxVotes) screen_votes_ = -kMaxVotes;
            } else if (std::fabs(gz_) < 0.45f) {
                int pick = -1;
                if (std::fabs(gx_) > 0.75f) pick = gx_ > 0 ? 0 : 1;
                else if (std::fabs(gy_) > 0.75f) pick = gy_ > 0 ? 2 : 3;
                if (pick >= 0) {
                    for (int i = 0; i < 4; i++) {
                        if (i == pick) { if (up_votes_[i] < kMaxVotes) up_votes_[i]++; }
                        else if (up_votes_[i] > 0) up_votes_[i]--;
                    }
                }
            }
        }

        Learned l = learned();
        // Face down: gravity pulls out through the screen, and it stays that way.
        if (l.screen != 0 && steady) {
            float out_of_screen = gz_ * l.screen;  // +1 lying on its back, -1 lying on its screen
            if (out_of_screen < -0.8f) {
                if (down_since_ms_ == 0) down_since_ms_ = now_ms ? now_ms : 1;
                if (now_ms - down_since_ms_ >= kFaceDownMs) face_down_ = true;
            } else if (out_of_screen > -0.5f) {
                down_since_ms_ = 0;
                face_down_ = false;
            }
        } else if (!steady && jerk > kMoveJerk) {
            down_since_ms_ = 0;
            face_down_ = false;
        }
        out.face_down = face_down_;

        // Lean: how far the Mini is rolled to the right, seen from the front.
        if (l.screen != 0 && l.up != 0 && steady && !face_down_) {
            float ux = l.up == 1 ? 1.f : l.up == 2 ? -1.f : 0.f;
            float uy = l.up == 3 ? 1.f : l.up == 4 ? -1.f : 0.f;
            // right = up x out-of-screen, with out-of-screen = (0, 0, screen)
            float rx = uy * l.screen, ry = -ux * l.screen;
            float along_right = gx_ * rx + gy_ * ry;
            float along_up = gx_ * ux + gy_ * uy;
            float rest = std::sqrt(along_up * along_up + gz_ * gz_);
            // What the chip reads points up. Rolled to the right, up swings toward the Mini's left.
            float deg = std::atan2(-along_right, rest) * 57.29578f;
            out.lean_known = true;
            out.lean_deg = std::fabs(deg) < kLeanDeadDeg ? 0 : static_cast<int>(deg);
        }
        return out;
    }

private:
    static constexpr float kShakeJerk = 1.2f;   // g between two readings
    static constexpr int kShakeJolts = 4;
    static constexpr uint32_t kShakeWindowMs = 800;
    static constexpr uint32_t kShakeRestMs = 3000;
    static constexpr float kMoveJerk = 0.12f;
    static constexpr uint32_t kFaceDownMs = 2000;
    static constexpr float kLeanDeadDeg = 8.f;
    static constexpr int kKnown = 3, kMaxVotes = 8;

    bool started_ = false;
    float gx_ = 0, gy_ = 0, gz_ = 0, px_ = 0, py_ = 0, pz_ = 0;
    int hard_ = 0, moving_ = 0;
    uint32_t first_hard_ms_ = 0, last_shake_ms_ = 0, last_move_ms_ = 0, last_touch_vote_ms_ = 0, down_since_ms_ = 0;
    bool face_down_ = false;
    int screen_votes_ = 0;
    int up_votes_[4] = {0, 0, 0, 0};
};

// ---------- The wake-up alarm ----------
struct Alarm {
    bool on = false;
    int minute = 420;  // minutes after midnight
    int days = 0;      // one bit a day, Sunday is bit 0
    int light = 0;     // minutes of wake-up light before the alarm
    bool operator==(const Alarm& o) const { return on == o.on && minute == o.minute && days == o.days && light == o.light; }
};
enum class AlarmPhase { kNone, kLight, kRing };
struct AlarmNow {
    AlarmPhase phase = AlarmPhase::kNone;
    int progress = 0;  // the light: 0 to 100
    int which = -1;    // which alarm of the week this is, so one that was stopped stays stopped
};
constexpr int kRingSeconds = 300;
constexpr int kWeek = 7 * 24 * 3600;

// wday: 0 is Sunday. second_of_day: seconds after midnight, local time.
inline AlarmNow AlarmAt(const Alarm& a, int wday, int second_of_day) {
    AlarmNow best;
    if (!a.on || a.minute < 0 || a.minute >= 1440 || wday < 0 || wday > 6) return best;
    int light = a.light < 0 ? 0 : a.light > 30 ? 30 : a.light;
    int now = wday * 86400 + second_of_day;
    for (int day = 0; day < 7; day++) {
        if (!(a.days & (1 << day))) continue;
        int at = day * 86400 + a.minute * 60;
        int until = ((at - now) % kWeek + kWeek) % kWeek;   // seconds until it rings
        int since = ((now - at) % kWeek + kWeek) % kWeek;   // seconds since it rang
        if (since < kRingSeconds) {
            best.phase = AlarmPhase::kRing; best.progress = 100; best.which = day;
            return best;
        }
        if (until > 0 && until <= light * 60 && best.phase == AlarmPhase::kNone) {
            best.phase = AlarmPhase::kLight; best.which = day;
            best.progress = 100 - until * 100 / (light * 60);
        }
    }
    return best;
}

// ---------- The screen's sleep ----------
// After a minute with nothing happening the screen goes dark. The Mini stays on and connected: this is not "off".
// A dark screen ignores every touch, because the Mini may be in a pocket. Only a side button lights it again, and
// that press does nothing else. Things that need the child light it by themselves: the alarm, a new card, Taco
// starting to speak. Times are milliseconds since the Mini started.
constexpr int64_t kScreenSleepMs = 60 * 1000;     // idle for this long, the screen sleeps
constexpr int64_t kScreenReadMs = 5 * 60 * 1000;  // the same, while something waits on the screen to be read

class ScreenSleep {
public:
    enum class Do { kNothing, kSleep, kWake };
    struct Now {
        bool busy = false;     // listening, speaking, connecting, the alarm, a pairing code, an update: never sleep
        bool reading = false;  // a card or the Wi-Fi screen is waiting: sleep later, but not never
    };

    // The Mini started, or came back from "off": awake, with the minute starting now.
    void Start(int64_t now_ms) {
        asleep_ = false;
        last_ms_ = now_ms;
    }
    bool asleep() const { return asleep_; }
    // How long since anything happened.
    int64_t idle_ms(int64_t now_ms) const { return now_ms - last_ms_; }

    // A finger on the screen. While the screen sleeps it counts for nothing, and this returns false.
    bool Touch(int64_t now_ms) {
        if (asleep_) return false;
        last_ms_ = now_ms;
        return true;
    }
    // A side button. True when the screen was asleep: the press woke it, and the caller must do nothing else with it.
    bool Button(int64_t now_ms) {
        bool woke = asleep_;
        asleep_ = false;
        last_ms_ = now_ms;
        return woke;
    }
    // Something that needs the child arrived (a new card, the alarm). True when it woke the screen.
    bool Attention(int64_t now_ms) { return Button(now_ms); }
    // Use that is not a touch or a button (a shake, a picture from the server). It restarts the minute but never
    // lights a dark screen.
    void Activity(int64_t now_ms) { last_ms_ = now_ms; }

    // Call a few times a second. Says when to darken the screen and when to light it.
    Do Tick(int64_t now_ms, const Now& in) {
        if (in.busy) {
            last_ms_ = now_ms;
            if (asleep_) {
                asleep_ = false;
                return Do::kWake;
            }
            return Do::kNothing;
        }
        if (asleep_) return Do::kNothing;
        if (now_ms - last_ms_ >= (in.reading ? kScreenReadMs : kScreenSleepMs)) {
            asleep_ = true;
            return Do::kSleep;
        }
        return Do::kNothing;
    }

private:
    bool asleep_ = false;
    int64_t last_ms_ = 0;
};

// Cards the Mini has been sent before. The server sends every waiting card again each time the line reopens, and
// only a card that is new should light a sleeping screen.
class SeenIds {
public:
    // True the first time an id is given. Remembers the last kKeep.
    bool Add(const std::string& id) {
        for (const auto& known : ids_) {
            if (!known.empty() && known == id) return false;
        }
        ids_[next_] = id;
        next_ = (next_ + 1) % kKeep;
        return true;
    }

private:
    static constexpr int kKeep = 32;
    std::string ids_[kKeep];
    int next_ = 0;
};

// ---------- The volume bars ----------
constexpr int kVolumeBars = 5;
// The server says how many bars to light, because only it knows the loudest a grown-up allows. Until it has said,
// the bars are worked out from the volume number: 0 lights none, and each further fifth of the scale lights one more.
inline int BarsFromVolume(int volume, int count = kVolumeBars) {
    if (count < 1) count = 1;
    if (volume <= 0) return 0;
    if (volume > 100) volume = 100;
    return (volume * count + 99) / 100;
}
// What the server sent, made safe to draw: 1 to 5 bars, and no more lit than there are.
inline int ClampBarCount(int count) { return count < 1 ? 1 : count > kVolumeBars ? kVolumeBars : count; }
inline int ClampBarLevel(int level, int count) { return level < 0 ? 0 : level > ClampBarCount(count) ? ClampBarCount(count) : level; }

// ---------- The clock chip (PCF85063): seven bytes from register 4 ----------
inline uint8_t ToBcd(int v) { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }
inline int FromBcd(uint8_t b) { return (b >> 4) * 10 + (b & 0x0f); }

// False when the chip says its clock stopped (the battery ran flat), or a field makes no sense.
inline bool ClockDecode(const uint8_t r[7], struct tm* out) {
    if (r[0] & 0x80) return false;
    struct tm t = {};
    t.tm_sec = FromBcd(r[0] & 0x7f);
    t.tm_min = FromBcd(r[1] & 0x7f);
    t.tm_hour = FromBcd(r[2] & 0x3f);
    t.tm_mday = FromBcd(r[3] & 0x3f);
    t.tm_wday = r[4] & 0x07;
    t.tm_mon = FromBcd(r[5] & 0x1f) - 1;
    t.tm_year = FromBcd(r[6]) + 100;
    for (int i = 0; i < 7; i++) {
        if (i != 4 && ((r[i] & 0x0f) > 9)) return false;
    }
    if (t.tm_sec > 59 || t.tm_min > 59 || t.tm_hour > 23 || t.tm_mday < 1 || t.tm_mday > 31 || t.tm_wday > 6 ||
        t.tm_mon < 0 || t.tm_mon > 11 || t.tm_year < 125) {
        return false;  // before 2025: never set
    }
    *out = t;
    return true;
}
inline void ClockEncode(const struct tm& t, uint8_t r[7]) {
    r[0] = ToBcd(t.tm_sec);  // bit 7 clear: the clock is running and can be trusted
    r[1] = ToBcd(t.tm_min);
    r[2] = ToBcd(t.tm_hour);
    r[3] = ToBcd(t.tm_mday);
    r[4] = static_cast<uint8_t>(t.tm_wday);
    r[5] = ToBcd(t.tm_mon + 1);
    r[6] = ToBcd(t.tm_year % 100);
}

}  // namespace mini

#endif
