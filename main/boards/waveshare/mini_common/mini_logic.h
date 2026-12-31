// Mini Taco: the thinking behind shake and tilt play, the wake-up alarm, the screen's dimming and sleep, the volume
// bars, the build's name, and pictures over the air, kept apart from the chips and the screen so it can be tested on a computer. Nothing in this
// file touches hardware.
// Status: tested on a computer. Never run on the board, and every threshold is a starting value.
#ifndef MINI_LOGIC_H
#define MINI_LOGIC_H

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>

namespace mini {

// ---------- Shake, tilt, pick-up, and face down ----------
// Feed it the motion chip's reading about 20 times a second, in g. Face down and leaning need to know which way
// the chip sits. The board says so once with Restore (the board's mini_layout.h holds it; on the 2.16: +Z out of the screen and +X to
// the top, seen on the real board on 2026-12-30), and then feeds touched as false. Shake and pick-up need neither.
// It can also learn the mounting from touches: a touch while the Mini lies flat says which side is the screen, and
// a touch while it stands upright says which way is up. The Mini did that at first and learned the wrong axis on
// the real board, so it no longer does. The learning stays here, tested, for a board whose mounting is not known.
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
        if (l.screen != 0 && l.up != 0) {
            float roll;
            TiltAngles(l, gx_, gy_, gz_, &roll, &pitch_deg_);  // keeps the last good pitch for Tilt
        }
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

    // For the tilt games: how the Mini is tipped, as two angles in degrees, from the same smoothed reading.
    // roll: how far the right edge is lowered, -90 to 90. It is 0 when the left and right edges are level, however
    //   far the Mini is stood up.
    // pitch: how far the Mini is stood up. 0 lying on its back, 45 halfway, 90 standing upright, more than 90 once
    //   the screen starts to face the floor, and 180 (or -180) on its screen. Under 0 the top edge is the low one.
    //   It grows as the top edge comes toward a child who holds it, which is "toward me" in the games.
    // Angles, and not the pull along each edge, because a pull is a sine: near upright it hardly changes when the
    // Mini is tipped toward or away, and the first games went dead there. An angle changes by a degree for a
    // degree, lying flat, halfway, or upright. The game compares these with the angles it took as "level"
    // (mini::TiltFromLevel in mini_game_logic.h), which also handles the step from 180 to -180.
    // On its side edge (roll past about 75 degrees) the pitch means nothing, so the last good one is given.
    // False until a reading has come and the board has said which way the chip sits.
    bool Tilt(float* roll, float* pitch) const {
        Learned l = learned();
        if (!started_ || l.screen == 0 || l.up == 0) {
            return false;
        }
        float p = pitch_deg_;
        TiltAngles(l, gx_, gy_, gz_, roll, &p);
        *pitch = p;
        return true;
    }

    // For the health report: the smoothed pull on the chip's own axes, in g. Zero until a reading has come.
    float gx() const { return gx_; }
    float gy() const { return gy_; }
    float gz() const { return gz_; }

    // The two angles for one reading (x, y, z as the chip gives them, any length). Returns false, and leaves
    // *pitch alone, when the pitch cannot be told: on its side edge, or with no pull at all.
    static bool TiltAngles(Learned l, float x, float y, float z, float* roll, float* pitch) {
        const float ux = l.up == 1 ? 1.f : l.up == 2 ? -1.f : 0.f;
        const float uy = l.up == 3 ? 1.f : l.up == 4 ? -1.f : 0.f;
        // right = up x out-of-screen, with out-of-screen = (0, 0, screen)
        const float rx = uy * l.screen, ry = -ux * l.screen;
        // What the chip reads points up, so the low edge is the one the reading leans away from.
        const float right_low = -(x * rx + y * ry);
        const float up = x * ux + y * uy;
        const float out = z * l.screen;
        const float rest = std::sqrt(up * up + out * out);
        *roll = (right_low == 0 && rest == 0) ? 0.f : std::atan2(right_low, rest) * 57.29578f;
        const float len = std::sqrt(right_low * right_low + rest * rest);
        if (len <= 0 || rest < kPitchMin * len) {
            return false;
        }
        *pitch = std::atan2(up, out) * 57.29578f;
        return true;
    }

private:
    static constexpr float kShakeJerk = 1.2f;   // g between two readings
    static constexpr int kShakeJolts = 4;
    static constexpr uint32_t kShakeWindowMs = 800;
    static constexpr uint32_t kShakeRestMs = 3000;
    static constexpr float kMoveJerk = 0.12f;
    static constexpr uint32_t kFaceDownMs = 2000;
    static constexpr float kLeanDeadDeg = 8.f;
    static constexpr float kPitchMin = 0.26f;   // of the pull must lie off the left-right line, or the pitch is not known
    static constexpr int kKnown = 3, kMaxVotes = 8;

    bool started_ = false;
    float gx_ = 0, gy_ = 0, gz_ = 0, px_ = 0, py_ = 0, pz_ = 0;
    float pitch_deg_ = 0;  // the last pitch that could be told
    int hard_ = 0, moving_ = 0;
    uint32_t first_hard_ms_ = 0, last_shake_ms_ = 0, last_move_ms_ = 0, last_touch_vote_ms_ = 0, down_since_ms_ = 0;
    bool face_down_ = false;
    int screen_votes_ = 0;
    int up_votes_[4] = {0, 0, 0, 0};
};

// ---------- The motion reading in the health report ----------
// What the Mini says about its motion chip, so a wrong mounting can be seen from the admin page without a cable.
// The contract (2026-12-30): ok, errors 0..20, x y z in g with 2 decimals and each within -4..4, roll (-90..90)
// and pitch (-180..180) in degrees with 1 decimal, lean in whole degrees, face_down, and the build's two
// mounting numbers.
struct MotionHealth {
    bool ok = false;         // the chip answers
    int errors = 0;          // read errors in a row right now
    float x = 0, y = 0, z = 0;
    float roll = 0, pitch = 0;
    int lean = 0;            // what the taco leans by
    bool face_down = false;
    int up_axis = 0, sign = 0;
};
// A number for the report: inside its limits, and never "nan" or "inf", which are not JSON.
inline float HealthNumber(float v, float low, float high) {
    if (!(v == v)) return 0;
    return v < low ? low : v > high ? high : v;
}
// The object as JSON text, exactly as the contract has it. size is the room in out; 256 is plenty.
inline int MotionHealthJson(const MotionHealth& m, char* out, size_t size) {
    int errors = m.errors < 0 ? 0 : m.errors > 20 ? 20 : m.errors;
    int lean = m.lean < -90 ? -90 : m.lean > 90 ? 90 : m.lean;
    // Adding 0 turns a "-0.00" that rounding made into "0.00".
    auto tidy = [](float v, float low, float high, float step) {
        float r = std::round(HealthNumber(v, low, high) / step) * step;
        return static_cast<double>(r == 0 ? 0.f : r);
    };
    return std::snprintf(out, size,
        "{\"ok\":%s,\"errors\":%d,\"x\":%.2f,\"y\":%.2f,\"z\":%.2f,\"roll\":%.1f,\"pitch\":%.1f,\"lean\":%d,"
        "\"face_down\":%s,\"up_axis\":%d,\"sign\":%d}",
        m.ok ? "true" : "false", errors, tidy(m.x, -4, 4, 0.01f), tidy(m.y, -4, 4, 0.01f), tidy(m.z, -4, 4, 0.01f),
        tidy(m.roll, -90, 90, 0.1f), tidy(m.pitch, -180, 180, 0.1f), lean, m.face_down ? "true" : "false",
        m.up_axis, m.sign);
}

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

// ---------- The screen: lit, dim, and dark ----------
// After a minute with nothing happening the screen dims: the taco still shows, at a low brightness, to save the
// battery. After thirty minutes with no use it goes dark. The Mini stays on and connected: dark is not "off".
//
// A dim screen comes back to full at a touch or a side button. The touch that brightens it does nothing else, so a
// finger reaching for a dim screen never starts a question or presses what is under it. That touch restarts the
// minute but does not count as use until something follows it, so a stray brush in a pocket does not keep the Mini
// switched on. A side button on a dim screen brightens it and does its usual job as well.
//
// A dark screen ignores every touch, because the Mini may be in a pocket. Only a side button lights it again, and
// that press does nothing else. Things that need the child light the screen by themselves: the alarm, a new card,
// Taco starting to speak. Times are milliseconds since the Mini started.
constexpr int64_t kScreenDimMs = 60 * 1000;         // quiet for this long, the screen dims
constexpr int64_t kScreenSleepMs = 30 * 60 * 1000;  // unused for this long, the screen goes dark
constexpr int64_t kScreenReadMs = 5 * 60 * 1000;    // quiet for this long before it dims, while something waits to be read
constexpr int64_t kWakeTouchMs = 1000;              // the touch that brightens a dim screen lasts no longer than this
constexpr int kScreenDimBrightness = 12;            // percent of the full range, never more than half the usual brightness

// How bright a dim screen is, given the brightness the child or the grown-up chose (1 to 100).
inline int DimBrightness(int usual) {
    if (usual <= 0) return 0;
    if (usual > 100) usual = 100;
    int dim = usual / 2 < kScreenDimBrightness ? usual / 2 : kScreenDimBrightness;
    return dim < 1 ? 1 : dim;
}

class ScreenSleep {
public:
    enum class Do { kNothing, kDim, kSleep, kWake };
    enum class Level { kLit, kDim, kDark };
    enum class Touched {
        kIgnored,  // the screen is dark: the touch counts for nothing
        kWoke,     // the screen was dim: the touch brightened it, and must do nothing else
        kUsed,     // the screen is lit: an ordinary touch
    };
    struct Now {
        bool busy = false;     // listening, speaking, connecting, the alarm, a pairing code, an update: stay lit
        bool reading = false;  // a card or the Wi-Fi screen is waiting: dim later
    };

    // The Mini started, or came back from "off": lit, with the minute starting now.
    void Start(int64_t now_ms) {
        level_ = Level::kLit;
        used_ms_ = seen_ms_ = now_ms;
        woke_ = false;
    }
    Level level() const { return level_; }
    bool lit() const { return level_ == Level::kLit; }
    bool dim() const { return level_ == Level::kDim; }
    bool asleep() const { return level_ == Level::kDark; }
    // How long since the Mini was used. The line to the server and the stock power timer go by this.
    int64_t idle_ms(int64_t now_ms) const { return now_ms - used_ms_; }

    // A finger on the screen.
    Touched Touch(int64_t now_ms) {
        if (level_ == Level::kDark) return Touched::kIgnored;
        seen_ms_ = now_ms;
        if (level_ == Level::kDim) {
            level_ = Level::kLit;
            woke_ = true;
            woke_ms_ = now_ms;
            return Touched::kWoke;
        }
        // The rest of the touch that brightened the screen is still that touch.
        if (woke_ && now_ms - woke_ms_ < kWakeTouchMs) return Touched::kUsed;
        woke_ = false;
        used_ms_ = now_ms;
        return Touched::kUsed;
    }
    // A side button. Says what the screen was: from dark the press lit it and the caller must do nothing else with
    // it; from dim the press brightened it and is an ordinary press as well.
    Level Button(int64_t now_ms) {
        Level was = level_;
        level_ = Level::kLit;
        used_ms_ = seen_ms_ = now_ms;
        woke_ = false;
        return was;
    }
    // Something that needs the child arrived (a new card, the alarm). True when the screen was dim or dark.
    bool Attention(int64_t now_ms) { return Button(now_ms) != Level::kLit; }
    // The Mini was picked up (mini_lift_logic.h). A dim or dark screen lights, and the minute before it dims starts
    // again. It is not counted as use: a Mini that rides in a pocket must not keep its line open or stay switched
    // on, and a screen that had gone dark goes dark again after the minute. Says what the screen was.
    Level Lift(int64_t now_ms) {
        Level was = level_;
        if (was != Level::kLit) {
            level_ = Level::kLit;
            seen_ms_ = now_ms;
            woke_ = false;
        }
        return was;
    }
    // Use that is not a touch or a button (a tap that reached the taco, a picture from the server). It counts as
    // use and restarts the minute, but never brightens a dim screen or lights a dark one.
    void Activity(int64_t now_ms) {
        used_ms_ = seen_ms_ = now_ms;
        woke_ = false;
    }

    // Call a few times a second. Says when to dim the screen, when to darken it, and when to light it.
    Do Tick(int64_t now_ms, const Now& in) {
        if (in.busy) {
            used_ms_ = seen_ms_ = now_ms;
            woke_ = false;
            if (level_ != Level::kLit) {
                level_ = Level::kLit;
                return Do::kWake;
            }
            return Do::kNothing;
        }
        if (level_ == Level::kDark) return Do::kNothing;
        bool quiet = now_ms - seen_ms_ >= (in.reading ? kScreenReadMs : kScreenDimMs);
        if (quiet && now_ms - used_ms_ >= kScreenSleepMs) {
            level_ = Level::kDark;
            return Do::kSleep;
        }
        if (quiet && level_ == Level::kLit) {
            level_ = Level::kDim;
            return Do::kDim;
        }
        return Do::kNothing;
    }

private:
    Level level_ = Level::kLit;
    int64_t used_ms_ = 0;  // the last real use
    int64_t seen_ms_ = 0;  // the last time anything happened, the touch that brightens a dim screen included
    bool woke_ = false;    // a touch brightened the screen, and nothing has followed it yet
    int64_t woke_ms_ = 0;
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

// ---------- The build's name ----------
// Every Mini build carries the base firmware's version number, so "2.6.0" says nothing about which build it is. The
// admin page names a build "mini-2.6.0+facaa21": the number, a plus, and the first seven hex digits of the SHA-256
// of the program's ELF file. The Mini shows the same name without "mini-", so the two can be compared by eye.
// elf_sha256: the 32 bytes from the program's own description, or null.
inline std::string BuildName(const std::string& version, const uint8_t* elf_sha256) {
    if (elf_sha256 == nullptr) return version;
    char hex[9];
    std::snprintf(hex, sizeof(hex), "%02x%02x%02x%02x", elf_sha256[0], elf_sha256[1], elf_sha256[2], elf_sha256[3]);
    hex[7] = '\0';
    return version + "+" + hex;
}
// What the server may send as the name of the build it offers: short, and only letters, digits, dots, plus, and
// dash, so nothing odd reaches the screen. An older server sends none, and the plain number is shown.
inline bool IsBuildName(const std::string& s) {
    if (s.empty() || s.size() > 40) return false;
    for (char c : s) {
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '+' || c == '-';
        if (!ok) return false;
    }
    return true;
}

// ---------- Pictures over the air ----------
// The taco's pictures, the fonts, and the stock faces live in the assets partition, not in the program. The Mini
// tells the server which image it holds with a fingerprint, the server offers another when it has one, and the Mini
// downloads it, checks it, and restarts.
//
// An assets image starts with three little-endian numbers: how many files, a 16-bit sum, and how many bytes follow.
// Its fingerprint is "<that length in decimal>-<CRC-32 of those bytes as 8 lowercase hex digits>". The CRC-32 is
// zlib's, so Python's zlib.crc32 gives the same number.
constexpr size_t kAssetsHeaderSize = 12;
constexpr char kNoAssets[] = "none";  // what the Mini reports when the partition holds no valid image

// zlib's CRC-32. Start with 0, and feed the result back in to continue.
inline uint32_t Crc32(uint32_t crc, const uint8_t* data, size_t len) {
    static const struct Table {
        uint32_t v[256];
        constexpr Table() : v() {
            for (uint32_t i = 0; i < 256; i++) {
                uint32_t c = i;
                for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                v[i] = c;
            }
        }
    } table;
    crc = ~crc;
    for (size_t i = 0; i < len; i++) crc = table.v[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
    return ~crc;
}

struct AssetsHeader {
    uint32_t files = 0;
    uint32_t sum = 0;         // the low 16 bits of the sum of the bytes that follow
    uint32_t stored_len = 0;  // how many bytes follow the header
};
inline AssetsHeader ReadAssetsHeader(const uint8_t h[kAssetsHeaderSize]) {
    auto le = [](const uint8_t* p) {
        return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
               (static_cast<uint32_t>(p[3]) << 24);
    };
    AssetsHeader out;
    out.files = le(h);
    out.sum = le(h + 4);
    out.stored_len = le(h + 8);
    return out;
}
// A length that fits the partition. An erased partition reads as 0xFFFFFFFF, which does not.
inline bool AssetsLenFits(uint32_t stored_len, uint64_t partition_size) {
    return stored_len != 0 && partition_size > kAssetsHeaderSize && stored_len <= partition_size - kAssetsHeaderSize;
}
inline std::string AssetsFingerprint(uint32_t stored_len, uint32_t crc) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%lu-%08lx", static_cast<unsigned long>(stored_len), static_cast<unsigned long>(crc));
    return buf;
}
// The fingerprint of an image held in memory, or "none" when it is cut short, too large, or its sum is wrong.
inline std::string AssetsFingerprintOf(const uint8_t* image, size_t size, uint64_t partition_size) {
    if (image == nullptr || size < kAssetsHeaderSize) return kNoAssets;
    AssetsHeader h = ReadAssetsHeader(image);
    if (!AssetsLenFits(h.stored_len, partition_size) || h.stored_len > size - kAssetsHeaderSize) return kNoAssets;
    uint32_t sum = 0;
    for (uint32_t i = 0; i < h.stored_len; i++) sum += image[kAssetsHeaderSize + i];
    if ((sum & 0xffff) != h.sum) return kNoAssets;
    return AssetsFingerprint(h.stored_len, Crc32(0, image + kAssetsHeaderSize, h.stored_len));
}
// What a fingerprint from the server must look like: digits, a dash, eight lowercase hex digits.
inline bool IsAssetsFingerprint(const std::string& s) {
    size_t dash = s.find('-');
    if (dash == std::string::npos || dash == 0 || dash > 10 || s.size() != dash + 9) return false;
    for (size_t i = 0; i < dash; i++) if (s[i] < '0' || s[i] > '9') return false;
    for (size_t i = dash + 1; i < s.size(); i++) {
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
    }
    return true;
}

inline bool StartsWithNoCase(const std::string& s, const char* prefix) {
    size_t i = 0;
    for (; prefix[i] != '\0'; i++) {
        if (i >= s.size()) return false;
        char a = s[i], b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}
// Pictures come over https. Plain http is taken only by a build whose own server address is plain http: a test
// server on the home network (SERVER=http://... ./firmware/build_mini.sh). The real build never takes it.
inline bool AssetsUrlAllowed(const std::string& url, const std::string& build_server_url) {
    if (url.size() > 255) return false;
    if (StartsWithNoCase(url, "https://")) return url.size() > 8;
    if (StartsWithNoCase(url, "http://")) return url.size() > 7 && StartsWithNoCase(build_server_url, "http://");
    return false;
}

// The answer to "the server offered an image: fetch it?"
struct AssetsOffer {
    std::string version;  // the fingerprint the server wants the Mini to hold
    std::string url;
};
enum class AssetsDo {
    kNothing,   // the Mini already holds it
    kFetch,
    kNotNow,    // a program update comes first, or this start already tried once
    kRefused,   // the offer makes no sense, or the address is not allowed
};
// have: the fingerprint of what the partition holds now, or "none".
inline AssetsDo DecideAssets(const std::string& have, const AssetsOffer& offer, bool program_update_offered,
                             bool tried_this_start, const std::string& build_server_url) {
    if (!IsAssetsFingerprint(offer.version) || !AssetsUrlAllowed(offer.url, build_server_url)) return AssetsDo::kRefused;
    if (offer.version == have) return AssetsDo::kNothing;
    if (program_update_offered || tried_this_start) return AssetsDo::kNotNow;
    return AssetsDo::kFetch;
}

// What to do with what a download left in the partition.
enum class AssetsAfter {
    kRestart,  // it is the image the server named: restart and use it
    kKeep,     // a whole image, but not the one named: use it, and the server will offer again at the next start
    kBad,      // no valid image: the Mini runs with its built-in faces and reports "none" at the next start
};
// now_have: the fingerprint read back from the partition after writing. expected: what the server named, or empty
// when nothing was named (the address was set by hand).
inline AssetsAfter JudgeAssets(const std::string& now_have, const std::string& expected) {
    if (now_have == kNoAssets || !IsAssetsFingerprint(now_have)) return AssetsAfter::kBad;
    if (expected.empty() || now_have == expected) return AssetsAfter::kRestart;
    return AssetsAfter::kKeep;
}

// When to give up on a download, for the pictures and for the program. Times are milliseconds since the Mini started.
constexpr int64_t kDownloadStallMs = 20 * 1000;     // nothing arrived for this long
constexpr int64_t kDownloadMaxMs = 10 * 60 * 1000;  // the whole download took this long
constexpr int64_t kDownloadPaceMs = 60 * 1000;      // from here on, a pace that cannot finish in time also ends it

class DownloadWatch {
public:
    enum class Why { kFine, kStalled, kTooLong, kTooSlow };

    // total_bytes: the Content-Length, or 0 when it is not known.
    void Start(int64_t now_ms, uint64_t total_bytes) {
        start_ms_ = last_ms_ = now_ms;
        total_ = total_bytes;
        got_ = 0;
    }
    void Got(size_t bytes, int64_t now_ms) {
        if (bytes == 0) return;
        got_ += bytes;
        last_ms_ = now_ms;
    }
    uint64_t got() const { return got_; }
    // How long one read may wait, so that a silent line is noticed on time and a busy one never runs past the limit.
    int ReadWaitMs(int64_t now_ms) const {
        int64_t stall = kDownloadStallMs - (now_ms - last_ms_);
        int64_t whole = kDownloadMaxMs - (now_ms - start_ms_);
        int64_t wait = stall < whole ? stall : whole;
        return wait < 1 ? 1 : static_cast<int>(wait);
    }
    Why Check(int64_t now_ms) const {
        int64_t whole = now_ms - start_ms_;
        if (total_ != 0 && got_ >= total_) return Why::kFine;  // everything is here
        if (whole >= kDownloadMaxMs) return Why::kTooLong;
        if (now_ms - last_ms_ >= kDownloadStallMs) return Why::kStalled;
        // At this pace the rest would not arrive inside the limit. got / whole < total / max, without dividing.
        if (total_ != 0 && whole >= kDownloadPaceMs &&
            got_ * static_cast<uint64_t>(kDownloadMaxMs) < total_ * static_cast<uint64_t>(whole)) {
            return Why::kTooSlow;
        }
        return Why::kFine;
    }
    static const char* Say(Why why) {
        switch (why) {
            case Why::kStalled: return "nothing arrived for 20 seconds";
            case Why::kTooLong: return "it took more than 10 minutes";
            case Why::kTooSlow: return "too slow to finish inside 10 minutes";
            default: return "fine";
        }
    }

private:
    int64_t start_ms_ = 0, last_ms_ = 0;
    uint64_t total_ = 0, got_ = 0;
};

// ---------- The speaker's volume scale ----------
// What the codec is given (0 to 100) for the Mini's volume (0 to 100). The codec library turns its number into
// decibels in half steps, with 100 as 0 dB: the DAC's digital full scale, where the ES8311's volume register is 0xBF.
// That holds only when the board tells the library the amplifier's true supply (3.3 V on both boards, so the library
// adds nothing and takes nothing away). Above 0 dB the chip would multiply the samples and clip the loud ones, so
// the scale stops there.
// The server's volume button has five levels, evenly spread from 25 to the grown-up's limit, and the limit is 80
// unless the grown-up moves it. So the scale has three parts:
//   1 to 25     30 dB down to 18 dB down. Bedtime's softer sound lands here, and a limit set under 25.
//   25 to 80    18 dB down to 2 dB down. With the limit at 80 the five levels are 18, 14, 10, 6, and 2 dB down:
//               4 dB a step, which the ear hears as a clear step each time.
//   80 to 100   2 dB down to full. A limit above 80 buys the last 2 dB.
// Before 2026-12-29 the scale was one line from 30 dB down to full, so the loudest of the five levels played 6 dB
// down on the 2.16. The numbers are still starting values: nobody has measured either speaker.
inline int ChipVolume(int volume) {
    if (volume <= 0) {
        return 0;
    }
    if (volume > 100) {
        volume = 100;
    }
    if (volume >= 80) {
        return 96 + (volume - 80) / 5;
    }
    if (volume >= 25) {
        return 64 + ((volume - 25) * 32 + 27) / 55;
    }
    return 39 + volume;
}
// How far below the DAC's full scale a volume plays, in dB (0 is full, and it is never above 0). Silence is -96.
inline float SpeakerDb(int volume) {
    int chip = ChipVolume(volume);
    return chip <= 0 ? -96.0f : (chip - 100) * 0.5f;
}

// ---------- The speaker's high-pass ----------
// Takes the bass out of everything on its way to the speaker. Both boards drive a tiny speaker (12 by 10 mm on the
// 1.8) from a small amplifier on the 3.3 V supply. A speaker that size makes almost no sound below several hundred hertz, but
// the amplifier still pushes the cone and still draws the current: bass is where a small speaker buzzes, where it
// can be damaged at full volume, and where the supply sags. With the bass gone the rest can play at full scale.
// A second-order Butterworth high-pass at 350 Hz: 3 dB down at 350 Hz, 1 dB down at 490 Hz, a quarter of a dB down
// at 700 Hz, 12 dB down at 175 Hz, and 22 dB down at 100 Hz. A voice keeps its words (they live above 300 Hz) and
// loses only the part of its pitch that this speaker could not play.
// A high-pass can lift a peak that was already at full scale by a little, so the result is held inside 16 bits
// and never wraps round.
// The corner is a starting value: nobody has measured either speaker.
constexpr float kSpeakerCornerHz = 350.0f;
class SpeakerHighPass {
public:
    explicit SpeakerHighPass(int sample_rate = 24000, float corner_hz = kSpeakerCornerHz) { Set(sample_rate, corner_hz); }
    // Chooses the corner. A corner of 0 or less, or one the sample rate cannot carry, switches the filter off.
    void Set(int sample_rate, float corner_hz) {
        Reset();
        on_ = sample_rate > 0 && corner_hz > 0 && corner_hz < sample_rate * 0.45f;
        if (!on_) {
            return;
        }
        const double w = 2.0 * 3.14159265358979323846 * corner_hz / sample_rate;
        const double c = std::cos(w), alpha = std::sin(w) / 1.4142135623730951;  // Q of 0.7071: Butterworth
        const double a0 = 1.0 + alpha;
        b0_ = static_cast<float>((1.0 + c) / 2.0 / a0);
        b1_ = static_cast<float>(-(1.0 + c) / a0);
        a1_ = static_cast<float>(-2.0 * c / a0);
        a2_ = static_cast<float>((1.0 - alpha) / a0);
    }
    bool on() const { return on_; }
    void Reset() { z1_ = z2_ = 0.0f; }
    // Filters n samples where they lie. One task only: it remembers the samples before.
    void Process(int16_t* data, size_t n) {
        if (!on_ || data == nullptr) {
            return;
        }
        float z1 = z1_, z2 = z2_;
        for (size_t i = 0; i < n; i++) {
            const float x = data[i];
            const float y = b0_ * x + z1;
            z1 = b1_ * x - a1_ * y + z2;
            z2 = b0_ * x - a2_ * y;
            // Rounded by hand: a cast is one instruction on the chip's own float unit, and a library call is not.
            data[i] = y >= 32767.0f ? 32767 : y <= -32768.0f ? -32768 : static_cast<int16_t>(y >= 0.0f ? y + 0.5f : y - 0.5f);
        }
        // After a long silence the memory shrinks toward numbers too small to be worth carrying.
        z1_ = std::fabs(z1) < 1e-12f ? 0.0f : z1;
        z2_ = std::fabs(z2) < 1e-12f ? 0.0f : z2;
    }

private:
    bool on_ = false;
    float b0_ = 1.0f, b1_ = 0.0f, a1_ = 0.0f, a2_ = 0.0f;  // b2 is b0
    float z1_ = 0.0f, z2_ = 0.0f;
};

// ---------- One button for talking and for the volume ----------
// A board with no volume button uses BOOT for both. Held for kBootHoldMs it starts a question, and letting go sends
// it. Let go sooner and the press was a click: one step of the volume. The cost is that a held question starts
// kBootHoldMs after the button goes down, so the very first sound of a word spoken at once may be lost.
constexpr int64_t kBootHoldMs = 300;
class BootKey {
public:
    enum class Do { kNothing, kTalkStart, kTalkStop, kVolume };
    // The button went down.
    void Down(int64_t now_ms) {
        down_ = true;
        talking_ = false;
        down_ms_ = now_ms;
    }
    // Call when kBootHoldMs has passed since Down, or more often. Says once when the hold begins.
    Do Tick(int64_t now_ms) {
        if (!down_ || talking_ || now_ms - down_ms_ < kBootHoldMs) {
            return Do::kNothing;
        }
        talking_ = true;
        return Do::kTalkStart;
    }
    // The button came up. A release with no Down before it (a press that only lit the screen) is nothing.
    Do Up(int64_t now_ms) {
        (void)now_ms;
        if (!down_) {
            return Do::kNothing;
        }
        down_ = false;
        if (talking_) {
            talking_ = false;
            return Do::kTalkStop;
        }
        return Do::kVolume;  // let go before talking began, however late the timer was: a click
    }
    bool talking() const { return talking_; }

private:
    bool down_ = false, talking_ = false;
    int64_t down_ms_ = 0;
};

// ---------- Which 1.8 board this is ----------
// The Waveshare 1.8 was made twice with the same pins. The first has an SH8601 screen chip and an FT3168 touch chip
// that answers at I2C address 0x38. The second has a CO5300 screen chip, whose 368 visible columns start at column
// 16 of its memory, and a CST820 touch chip at 0x15. One build runs on both: at the start it asks which touch
// address answers, as Waveshare's own code does, and that settles the screen chip too.
constexpr uint8_t kTouchAddrFt3168 = 0x38, kTouchAddrCst820 = 0x15;
struct Amoled18 {
    enum class Rev { kNone, kV1, kV2 };
    Rev rev = Rev::kNone;
    int offset_x = 0;         // the panel's first visible column
    const char* name = "no touch chip answered";
};
// answers_15, answers_38: whether a chip answered at each address. If both do (it should not happen), the newer
// board wins, as in Waveshare's code, which asks 0x15 first.
inline Amoled18 PickAmoled18(bool answers_15, bool answers_38) {
    Amoled18 out;
    if (answers_15) {
        out.rev = Amoled18::Rev::kV2;
        out.offset_x = 16;
        out.name = "V2: CO5300 screen, CST820 touch at 0x15";
    } else if (answers_38) {
        out.rev = Amoled18::Rev::kV1;
        out.name = "V1: SH8601 screen, FT3168 touch at 0x38";
    }
    return out;
}

// ---------- Story pictures on a screen that is not 480 x 480 ----------
// The story scenes are drawn as shapes on a 480 x 480 canvas. On another screen the canvas is scaled by one number,
// so circles stay round, and centered. A plain rectangle that reaches an edge of the canvas (the ground, the sea) is
// stretched on to the edge of the screen, so no strip of sky shows under the ground. On a 480 x 480 screen every
// shape comes back exactly as it went in.
constexpr int kStoryCanvas = 480;
struct StoryBox {
    int x, y, w, h;
    bool operator==(const StoryBox& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};
inline StoryBox FitStoryShape(StoryBox s, bool round, int screen_w, int screen_h) {
    const int side = screen_w < screen_h ? screen_w : screen_h;  // the canvas becomes side x side
    const int off_x = (screen_w - side) / 2, off_y = (screen_h - side) / 2;
    auto scale = [side](int v) {  // rounds to nearest, also below zero
        int n = v * side;
        return n >= 0 ? (n + kStoryCanvas / 2) / kStoryCanvas : -((-n + kStoryCanvas / 2) / kStoryCanvas);
    };
    int x1 = off_x + scale(s.x), y1 = off_y + scale(s.y);
    int x2 = off_x + scale(s.x + s.w), y2 = off_y + scale(s.y + s.h);
    if (!round) {
        if (s.x <= 0) x1 = x1 < 0 ? x1 : 0;
        if (s.y <= 0) y1 = y1 < 0 ? y1 : 0;
        if (s.x + s.w >= kStoryCanvas) x2 = x2 > screen_w ? x2 : screen_w;
        if (s.y + s.h >= kStoryCanvas) y2 = y2 > screen_h ? y2 : screen_h;
    } else {
        // A circle must stay a circle: one size for both sides, never under 2.
        int w = x2 - x1, h = y2 - y1;
        if (s.w == s.h && w != h) {
            int d = w < h ? w : h;
            x2 = x1 + d;
            y2 = y1 + d;
        }
    }
    StoryBox out{x1, y1, x2 - x1, y2 - y1};
    if (out.w < 2) out.w = 2;
    if (out.h < 2) out.h = 2;
    return out;
}

// ---------- The battery, from the power chip (AXP2101) ----------
// The chip's own words: register 0x00 bit 3 says a battery is there and bit 5 says USB power is good; register 0x01
// bits 6 and 5 say which way the battery's current runs (1 is charging); 0xA4 is the gauge's percent; 0x34 and 0x35
// are the battery's voltage in millivolts, 14 bits. With no battery the gauge reads 0, and that is reported as it
// is: percent 0, charging false, present false.
struct PowerNow {
    bool present = false;   // a battery is attached
    int percent = 0;
    bool charging = false;
    bool usb = false;
    int millivolts = 0;
    bool operator==(const PowerNow& o) const {
        return present == o.present && percent == o.percent && charging == o.charging && usb == o.usb && millivolts == o.millivolts;
    }
};
inline PowerNow DecodePower(bool read_ok, uint8_t status1, uint8_t status2, uint8_t percent_reg, uint8_t vbat_high, uint8_t vbat_low) {
    PowerNow p;
    if (!read_ok) {
        return p;
    }
    p.present = (status1 & 0x08) != 0;
    p.usb = (status1 & 0x20) != 0;
    if (p.present) {
        p.percent = percent_reg > 100 ? 100 : percent_reg;
        p.charging = ((status2 >> 5) & 0x03) == 1;
        p.millivolts = ((vbat_high & 0x3F) << 8) | vbat_low;
    }
    return p;
}
constexpr int kLowBatteryPercent = 15;
// The sleepy face and the low-battery mark: a battery that is there, is not charging, and is under 15 percent.
// On USB with the gauge at 0 there is no battery to run down (or the chip cannot see one), so that is never "low".
inline bool LowBattery(const PowerNow& p) {
    return p.present && !p.charging && !(p.usb && p.percent == 0) && p.percent < kLowBatteryPercent;
}
inline bool ChargingMark(const PowerNow& p) { return p.present && p.charging; }

// ---------- Health ----------
// Why the Mini last started, in a short word for the server. The numbers are ESP-IDF's esp_reset_reason_t, and
// mini_board.h checks at build time that they still are.
inline const char* ResetReasonName(int reason) {
    switch (reason) {
        case 1: return "power_on";    // ESP_RST_POWERON
        case 3: return "software";    // ESP_RST_SW
        case 4: return "panic";       // ESP_RST_PANIC
        case 5:                       // ESP_RST_INT_WDT
        case 6:                       // ESP_RST_TASK_WDT
        case 7: return "watchdog";    // ESP_RST_WDT
        case 8: return "deep_sleep";  // ESP_RST_DEEPSLEEP
        case 9: return "brownout";    // ESP_RST_BROWNOUT
        default: return "other";      // unknown, the reset pin, SDIO, USB, JTAG, and the rest
    }
}

// ---------- What stops Taco while he talks ----------
// Only a hand does (2026-12-31): the talk button, or a tap on the taco. A voice never does. Until that day a 2.16
// kept its microphone open under the echo canceller while he answered and stopped him when a child talked over
// him. That is gone: outside a live call the microphone is shut for as long as he talks, so nothing is heard and
// nothing is sent.
enum class TalkingInput { kVoice, kTap, kButton };
enum class TalkingStop { kNothing, kStop, kStopAndListen };
// What each does while he talks. A tap only stops him: speaking again takes a second tap or the button (the owner's
// choice, 2026-12-31). With the ears off nothing may open the microphone: a tap still stops him, and the button does
// nothing but show the "ears off" nudge.
inline TalkingStop WhileTalking(TalkingInput input, bool ears_on) {
    switch (input) {
        case TalkingInput::kTap: return TalkingStop::kStop;
        case TalkingInput::kButton: return ears_on ? TalkingStop::kStopAndListen : TalkingStop::kNothing;
        default: return TalkingStop::kNothing;
    }
}
// Is the microphone open while sound plays ("tts start" to "tts stop")? Only in a live walkie-talkie call, where
// the sound is the friend's voice and the echo canceller takes it out of what is sent. Never for Taco's own voice.
inline bool MicOpenWhileSpeaking(bool live_call) { return live_call; }

// ---------- Find my Taco ----------
constexpr int kChirpMinSeconds = 3, kChirpMaxSeconds = 30;
constexpr uint32_t kChirpEveryMs = 1500;  // one chime this often
inline int ClampChirpSeconds(int s) { return s < kChirpMinSeconds ? kChirpMinSeconds : s > kChirpMaxSeconds ? kChirpMaxSeconds : s; }

}  // namespace mini

#endif
