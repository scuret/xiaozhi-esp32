// Mini Taco: the rules of the two tilt games, kept apart from the screen and the motion chip so they can be tested
// on a computer (firmware/test/run_mini_logic.sh in the minitaco repo). Nothing in this file touches hardware.
//   "snake":  a snake that keeps moving. Tilt picks the way. Food grows it. A wall or itself ends the game.
//   "blocks": Taco Stack, our own falling-piece puzzle. Six pieces of two, three, and four tiles on a board 8 wide and
//             12 tall. Tilt slides the piece, tilt toward you drops it faster, a tap turns it, and full rows clear.
// Status: tested on a computer. On the real 2.16 the first tilt steering (in g, not degrees) did not work held
// upright, and the snake died before a child could steer. Both were changed on 2026-12-30 and are not yet tried on
// the board. Every speed and threshold is a starting value.
#ifndef MINI_GAME_LOGIC_H
#define MINI_GAME_LOGIC_H

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace mini {

// ---------- Shared ----------
enum class GameKind { kNone, kSnake, kStack };
inline const char* GameName(GameKind g) { return g == GameKind::kSnake ? "snake" : g == GameKind::kStack ? "blocks" : ""; }
inline GameKind GameFromName(const std::string& s) {
    return s == "snake" ? GameKind::kSnake : s == "blocks" ? GameKind::kStack : GameKind::kNone;
}

// Why a game ended, in the server's words.
enum class GameWhy { kOver, kQuit, kTime, kStopped, kInterrupted };
inline const char* GameWhyName(GameWhy w) {
    switch (w) {
        case GameWhy::kOver: return "over";
        case GameWhy::kQuit: return "quit";
        case GameWhy::kTime: return "time";
        case GameWhy::kStopped: return "stopped";
        default: return "interrupted";
    }
}
// The end screen shows when the child lost, ran out of time, or left. The server's stop and an interruption
// (an alarm, a card, bedtime, face down, "off") take the game away at once.
inline bool GameEndScreen(GameWhy w) { return w == GameWhy::kOver || w == GameWhy::kTime || w == GameWhy::kQuit; }
inline bool NewBest(int score, int best) { return score > 0 && score > best; }

constexpr int kGameMinSeconds = 30, kGameMaxSeconds = 1800;
inline int ClampGameSeconds(int s) { return s < kGameMinSeconds ? kGameMinSeconds : s > kGameMaxSeconds ? kGameMaxSeconds : s; }

// One finished game, as the server is told. Kept as a short text so it survives a restart.
struct GameResult {
    GameKind game = GameKind::kNone;
    int score = 0;
    int seconds = 0;
    GameWhy why = GameWhy::kOver;
    bool operator==(const GameResult& o) const { return game == o.game && score == o.score && seconds == o.seconds && why == o.why; }
};
inline std::string PackGameResult(const GameResult& r) {
    char text[48];
    std::snprintf(text, sizeof(text), "%s,%d,%d,%s", GameName(r.game), r.score, r.seconds, GameWhyName(r.why));
    return text;
}
inline bool UnpackGameResult(const std::string& text, GameResult* out) {
    char game[12] = "", why[16] = "";
    int score = 0, seconds = 0;
    if (std::sscanf(text.c_str(), "%11[a-z],%d,%d,%15[a-z]", game, &score, &seconds, why) != 4) {
        return false;
    }
    GameResult r;
    r.game = GameFromName(game);
    r.score = score;
    r.seconds = seconds;
    bool known = false;
    for (GameWhy w : {GameWhy::kOver, GameWhy::kQuit, GameWhy::kTime, GameWhy::kStopped, GameWhy::kInterrupted}) {
        if (std::strcmp(why, GameWhyName(w)) == 0) {
            r.why = w;
            known = true;
        }
    }
    if (r.game == GameKind::kNone || !known || score < 0 || seconds < 0) {
        return false;
    }
    *out = r;
    return true;
}

// What stops a game from starting. The first that applies is the answer the server gets.
struct GameBlock {
    bool off = false, alarm = false, wifi_open = false, card = false, not_ready = false, no_motion = false, bad_game = false;
};
inline const char* WhyNoGame(const GameBlock& b) {
    if (b.bad_game) return "That is not a game this Mini has.";
    if (b.off) return "The Mini is switched off.";
    if (b.alarm) return "The wake-up alarm is showing.";
    if (b.wifi_open) return "The Wi-Fi screen is open.";
    if (b.card) return "A card is waiting for an answer.";
    if (b.not_ready) return "The Mini is not ready yet.";
    if (b.no_motion) return "The motion chip is not answering, so tilt games cannot run.";
    return nullptr;
}

// A small random number maker, so a test can replay a game.
class GameRng {
public:
    explicit GameRng(uint32_t seed = 1) : s_(seed ? seed : 0x9E3779B9u) {}
    uint32_t Next() {
        s_ ^= s_ << 13;
        s_ ^= s_ >> 17;
        s_ ^= s_ << 5;
        return s_;
    }
    uint32_t Below(uint32_t n) { return n ? Next() % n : 0; }

private:
    uint32_t s_;
};

// ---------- Time: play seconds, the pause, and the limits ----------
constexpr int64_t kGameIdlePauseMs = 60 * 1000;       // no tilt change and no touch for this long: pause
constexpr int64_t kGamePausedEndMs = 3 * 60 * 1000;   // paused this long: the game ends, "interrupted"

// ---------- Tilt, measured from how the child holds the Mini ----------
// The motion chip gives two angles in degrees (mini::MotionSense::Tilt in mini_logic.h): roll, how far the right
// edge is lowered, and pitch, how far the Mini is stood up (0 on its back, 90 upright, 180 or -180 on its screen).
// The game takes both when the countdown ends, as "level", and steers by how far they have changed since:
//   right: the right edge is this many degrees lower than it was. Negative is the left edge.
//   down:  the top edge has come this many degrees toward the child. Negative is tipped away.
// Because these are angles, 20 degrees is 20 degrees whether the child plays with the Mini lying flat, halfway
// up, or upright. The first games used the pull along each edge instead, in g, and went dead near upright.
// An angle that steps over the join at 180 is brought back into -180 to 180.
inline float WrapDeg(float deg) {
    if (!(deg > -100000.f && deg < 100000.f)) {
        return 0;  // not a number, or nonsense: no tilt
    }
    while (deg > 180.f) deg -= 360.f;
    while (deg < -180.f) deg += 360.f;
    return deg;
}
inline void TiltFromLevel(float roll, float pitch, float level_roll, float level_pitch, float* right, float* down) {
    *right = WrapDeg(roll - level_roll);
    *down = WrapDeg(pitch - level_pitch);
}

// Feed it the two angles a few times a second. True when the Mini has been moved since the last time it said so.
class TiltWatch {
public:
    static constexpr float kMoved = 3.5f;  // degrees
    bool Feed(float roll, float pitch) {
        if (!has_) {
            has_ = true;
            r_ = roll;
            d_ = pitch;
            return false;
        }
        if (std::fabs(WrapDeg(roll - r_)) + std::fabs(WrapDeg(pitch - d_)) <= kMoved) {
            return false;
        }
        r_ = roll;
        d_ = pitch;
        return true;
    }

private:
    bool has_ = false;
    float r_ = 0, d_ = 0;
};

// Counts the seconds a game was really played. Paused time does not count toward the day's minutes.
class GameClock {
public:
    enum class Do { kNothing, kPause, kResume, kEndTime, kEndIdle };
    void Start(int64_t now_ms, int max_seconds) {
        last_ = moved_ = now_ms;
        active_ms_ = 0;
        paused_ = false;
        max_ms_ = static_cast<int64_t>(ClampGameSeconds(max_seconds)) * 1000;
    }
    // moved: the tilt changed or a finger touched the screen since the last tick.
    Do Tick(int64_t now_ms, bool moved) {
        int64_t dt = now_ms - last_;
        last_ = now_ms;
        if (dt < 0) dt = 0;
        if (paused_) {
            if (moved) {
                paused_ = false;
                moved_ = now_ms;
                return Do::kResume;
            }
            return now_ms - paused_at_ >= kGamePausedEndMs ? Do::kEndIdle : Do::kNothing;
        }
        active_ms_ += dt;
        if (moved) moved_ = now_ms;
        if (active_ms_ >= max_ms_) return Do::kEndTime;
        if (now_ms - moved_ >= kGameIdlePauseMs) {
            paused_ = true;
            paused_at_ = now_ms;
            return Do::kPause;
        }
        return Do::kNothing;
    }
    bool paused() const { return paused_; }
    int seconds() const { return static_cast<int>(active_ms_ / 1000); }

private:
    int64_t last_ = 0, moved_ = 0, paused_at_ = 0, active_ms_ = 0, max_ms_ = 0;
    bool paused_ = false;
};

// ---------- Where the playfield sits on a screen ----------
struct GameGrid {
    int cell = 0, cols = 0, rows = 0, x = 0, y = 0;  // x, y: the field's top left corner on the screen
    bool operator==(const GameGrid& o) const { return cell == o.cell && cols == o.cols && rows == o.rows && x == o.x && y == o.y; }
};
constexpr int kGameCellMin = 28, kGameCellMax = 32;
constexpr int kSnakeMaxSide = 16;
// The snake's field: inside the corner inset left and right, under the score line, with cells of 28 to 32 px.
// The cell size that wastes the least width wins, and the larger one on a tie.
inline GameGrid FitSnakeGrid(int screen_w, int screen_h, int inset, int top, int bottom) {
    const int avail_w = screen_w - 2 * inset, avail_h = screen_h - top - bottom;
    GameGrid g;
    int best_left = 1 << 30;
    for (int cell = kGameCellMax; cell >= kGameCellMin; cell--) {
        int cols = avail_w / cell;
        if (cols > kSnakeMaxSide) cols = kSnakeMaxSide;
        int left = avail_w - cols * cell;
        if (cols > 0 && left < best_left) {
            best_left = left;
            g.cell = cell;
            g.cols = cols;
        }
    }
    if (g.cell == 0) {
        return g;
    }
    g.rows = avail_h / g.cell;
    if (g.rows > kSnakeMaxSide) g.rows = kSnakeMaxSide;
    g.x = (screen_w - g.cols * g.cell) / 2;
    g.y = top + (avail_h - g.rows * g.cell) / 2;
    return g;
}

// ---------- Tilt to a heading (snake) ----------
// right: how far the Mini's right edge is lowered. down: how far its top edge has come toward the child.
// Both in degrees, measured from how the child held the Mini when the game began (TiltFromLevel).
// Tipping the right edge down heads right. Tipping the top edge away heads up, and toward the child heads down.
enum class Heading : int8_t { kNone = -1, kUp = 0, kRight = 1, kDown = 2, kLeft = 3 };
inline bool Opposite(Heading a, Heading b) {
    return a != Heading::kNone && b != Heading::kNone && (static_cast<int>(a) ^ static_cast<int>(b)) == 2;
}
// The bigger of the two tilts picks the way. Inside the dead zone there is no heading, so a level Mini leaves the
// snake alone. Once a way is held, the other axis must be clearly bigger to take over, so a diagonal tilt does not
// flicker between two ways.
class TiltHeading {
public:
    static constexpr float kOn = 12.f;     // degrees: a tilt starts to count
    static constexpr float kOff = 7.f;     // a held tilt lets go
    static constexpr float kSwitch = 4.f;  // the other axis takes over only when this much bigger
    Heading Feed(float right, float down) {
        const float ax = std::fabs(right), ay = std::fabs(down);
        bool horizontal;
        if (held_ == Heading::kNone) {
            if (ax < kOn && ay < kOn) {
                return Heading::kNone;
            }
            horizontal = ax >= ay;
        } else {
            const bool was = held_ == Heading::kLeft || held_ == Heading::kRight;
            const float mine = was ? ax : ay, other = was ? ay : ax;
            if (other >= kOn && other > mine + kSwitch) {
                horizontal = !was;
            } else if (mine < kOff) {
                if (other < kOn) {
                    held_ = Heading::kNone;
                    return Heading::kNone;
                }
                horizontal = !was;
            } else {
                horizontal = was;
            }
        }
        held_ = horizontal ? (right > 0 ? Heading::kRight : Heading::kLeft) : (down > 0 ? Heading::kDown : Heading::kUp);
        return held_;
    }

private:
    Heading held_ = Heading::kNone;
};

// ---------- Snake ----------
class SnakeGame {
public:
    static constexpr int kMaxCells = kSnakeMaxSide * kSnakeMaxSide;
    enum class Stepped { kMoved, kAte, kOver, kFull };

    // The snake starts three long at the left end of the middle row, heading right, so it has the whole width
    // ahead of it. With the slow first steps (step_ms) an unsteered snake on the 2.16's 12 columns lasts about
    // 6 seconds, and on the 1.8's 10 columns about 5. It began in the middle at full pace, and lasted 2.5.
    void Start(int cols, int rows, uint32_t seed) {
        cols_ = cols < 4 ? 4 : cols > kSnakeMaxSide ? kSnakeMaxSide : cols;
        rows_ = rows < 1 ? 1 : rows > kSnakeMaxSide ? kSnakeMaxSide : rows;
        rng_ = GameRng(seed);
        std::memset(occupied_, 0, sizeof(occupied_));
        first_ = 0;
        length_ = 0;
        score_ = 0;
        steps_ = 0;
        over_ = false;
        heading_ = Heading::kRight;
        want_ = Heading::kNone;
        const int y = rows_ / 2, x = 2;
        for (int i = 2; i >= 0; i--) {
            Push(y * cols_ + x - i);
        }
        PlaceFood();
    }
    // The way to go at the next step. Turning straight back into itself is not allowed and is ignored.
    void Turn(Heading h) {
        if (h != Heading::kNone) want_ = h;
    }
    Stepped Step() {
        if (over_) {
            return Stepped::kOver;
        }
        if (want_ != Heading::kNone && !Opposite(want_, heading_)) {
            heading_ = want_;
        }
        want_ = Heading::kNone;
        static constexpr int kDx[4] = {0, 1, 0, -1}, kDy[4] = {-1, 0, 1, 0};
        const int at = head();
        const int nx = at % cols_ + kDx[static_cast<int>(heading_)], ny = at / cols_ + kDy[static_cast<int>(heading_)];
        if (nx < 0 || ny < 0 || nx >= cols_ || ny >= rows_) {
            over_ = true;
            return Stepped::kOver;
        }
        const int next = ny * cols_ + nx;
        const bool eats = next == food_;
        // The tail's cell is free to move into when the tail is about to leave it.
        if (occupied_[next] && (eats || next != tail())) {
            over_ = true;
            return Stepped::kOver;
        }
        if (!eats) {
            occupied_[tail()] = false;
            first_ = (first_ + 1) % kMaxCells;
            length_--;
        }
        Push(next);
        if (steps_ < kEaseSteps) steps_++;
        if (!eats) {
            return Stepped::kMoved;
        }
        score_++;
        if (!PlaceFood()) {
            over_ = true;  // the snake fills the field: nothing is left to eat
            return Stepped::kFull;
        }
        return Stepped::kAte;
    }
    // The time between two steps. Its pace starts at kStartMs and gets a little faster with each bite. The first
    // kEaseSteps steps of a game are slower than that, to give a child time to find the tilt: kEaseStartMs, then
    // kEaseMs less each step, until the pace takes over. A bite during them never makes a step shorter than the pace.
    uint32_t step_ms() const {
        int ms = kStartMs - kFasterMs * score_;
        if (ms < kFastestMs) ms = kFastestMs;
        const int ease = kEaseStartMs - kEaseMs * steps_;
        return static_cast<uint32_t>(steps_ < kEaseSteps && ease > ms ? ease : ms);
    }
    int cols() const { return cols_; }
    int rows() const { return rows_; }
    int score() const { return score_; }
    int length() const { return length_; }
    bool over() const { return over_; }
    int food() const { return food_; }
    Heading heading() const { return heading_; }
    // Cell numbers run along the rows: cell = y * cols + x. part(0) is the head.
    int part(int i) const { return body_[(first_ + length_ - 1 - i) % kMaxCells]; }
    int head() const { return part(0); }
    int tail() const { return body_[first_]; }
    bool occupied(int cell) const { return cell >= 0 && cell < cols_ * rows_ && occupied_[cell]; }
    // For tests: put the food on a chosen free cell.
    void SetFood(int cell) { food_ = cell; }

    static constexpr int kStartMs = 420, kFasterMs = 8, kFastestMs = 170;
    static constexpr int kEaseStartMs = 750, kEaseMs = 30, kEaseSteps = 11;  // 750, 720, ... 450, then the pace

private:
    void Push(int cell) {
        body_[(first_ + length_) % kMaxCells] = static_cast<uint8_t>(cell);
        length_++;
        occupied_[cell] = true;
    }
    // Food goes on a free cell picked evenly from all free cells, so it is never on the snake.
    bool PlaceFood() {
        const int free_cells = cols_ * rows_ - length_;
        food_ = -1;
        if (free_cells <= 0) {
            return false;
        }
        int skip = static_cast<int>(rng_.Below(static_cast<uint32_t>(free_cells)));
        for (int cell = 0; cell < cols_ * rows_; cell++) {
            if (!occupied_[cell] && skip-- == 0) {
                food_ = cell;
                return true;
            }
        }
        return false;
    }

    int cols_ = 4, rows_ = 1;
    uint8_t body_[kMaxCells] = {};  // a ring: the tail is at first_
    bool occupied_[kMaxCells] = {};
    int first_ = 0, length_ = 0, food_ = -1, score_ = 0;
    int steps_ = 0;  // steps taken, counted only up to kEaseSteps
    bool over_ = true;
    Heading heading_ = Heading::kRight, want_ = Heading::kNone;
    GameRng rng_;
};

// ---------- Tilt for Taco Stack ----------
// Both take degrees from level (TiltFromLevel), as the snake does.
// Sliding: one step when the tilt starts (10 degrees), a second after a longer wait, then steadily while it is held
// (it lets go under 6). A hard tilt (22 degrees) repeats faster. Returns -1, 0, or +1 columns to move now.
class TiltSlide {
public:
    static constexpr float kOn = 10.f, kOff = 6.f, kHard = 22.f;
    static constexpr uint32_t kFirstMs = 300, kRepeatMs = 150, kHardMs = 90;
    int Feed(float right, uint32_t now_ms) {
        const float a = std::fabs(right);
        const int side = right > 0 ? 1 : -1;
        if (dir_ != 0 && (a < kOff || side != dir_)) {
            dir_ = 0;
        }
        if (dir_ == 0) {
            if (a < kOn) {
                return 0;
            }
            dir_ = side;
            next_ = now_ms + kFirstMs;
            return dir_;
        }
        if (static_cast<int32_t>(now_ms - next_) >= 0) {
            next_ = now_ms + (a >= kHard ? kHardMs : kRepeatMs);
            return dir_;
        }
        return 0;
    }

private:
    int dir_ = 0;
    uint32_t next_ = 0;
};
// Tilted toward the child by 14 degrees: the piece drops fast. It lets go at 9, a little below where it starts, so
// it does not flutter.
class TiltFast {
public:
    static constexpr float kOn = 14.f, kOff = 9.f;
    bool Feed(float down) {
        on_ = down > (on_ ? kOff : kOn);
        return on_;
    }

private:
    bool on_ = false;
};

// ---------- Taco Stack ----------
// Our own pieces, each drawn in a square box and turned a quarter at a time inside it:
//   0 Bean    two tiles side by side          3 Shell   a two by two square
//   1 Churro  three tiles in a line           4 Taco    three in a line with one on top of the middle
//   2 Chip    three tiles in a corner         5 Pepper  three in a line with one on top of the right end
// Scoring is our own: 10 for every piece that lands, and 100, 250, or 450 for one, two, or three rows at once.
class StackGame {
public:
    static constexpr int kCols = 8, kRows = 12, kShapes = 6, kMaxTiles = 4;
    static constexpr int kPieceScore = 10;
    enum class Fell { kMoved, kLocked, kOver };
    struct Tile {
        int8_t x, y;
    };
    static int RowScore(int rows) { return rows <= 0 ? 0 : rows == 1 ? 100 : rows == 2 ? 250 : rows == 3 ? 450 : 700; }
    static int ShapeTiles(int shape) { return kShape[shape].n; }

    void Start(uint32_t seed) {
        rng_ = GameRng(seed);
        std::memset(board_, 0, sizeof(board_));
        score_ = rows_done_ = pieces_ = 0;
        bag_left_ = 0;
        over_ = false;
        Spawn();
    }
    // One column left (-1) or right (+1). False when a wall or a tile is in the way.
    bool Slide(int dx) {
        if (over_ || !Fits(shape_, turn_, px_ + dx, py_)) {
            return false;
        }
        px_ += dx;
        return true;
    }
    // A quarter turn clockwise. Against a wall or a tile it tries one column left, then one right, and otherwise
    // does not turn.
    bool Turn() {
        if (over_) {
            return false;
        }
        const int next = (turn_ + 1) % 4;
        for (int dx : {0, -1, 1}) {
            if (Fits(shape_, next, px_ + dx, py_)) {
                turn_ = next;
                px_ += dx;
                return true;
            }
        }
        return false;
    }
    // One row down. When the piece cannot fall it lands: full rows clear, and the next piece comes.
    Fell Fall() {
        if (over_) {
            return Fell::kOver;
        }
        if (Fits(shape_, turn_, px_, py_ + 1)) {
            py_++;
            return Fell::kMoved;
        }
        Tile tiles[kMaxTiles];
        const int n = piece(tiles);
        for (int i = 0; i < n; i++) {
            if (tiles[i].y < 0) {
                over_ = true;  // it landed sticking out of the top
                continue;
            }
            board_[tiles[i].y][tiles[i].x] = static_cast<uint8_t>(shape_ + 1);
        }
        if (over_) {
            return Fell::kOver;
        }
        pieces_++;
        score_ += kPieceScore;
        int cleared = 0;
        for (int y = kRows - 1; y >= 0;) {
            bool full = true;
            for (int x = 0; x < kCols; x++) full &= board_[y][x] != 0;
            if (!full) {
                y--;
                continue;
            }
            for (int up = y; up > 0; up--) std::memcpy(board_[up], board_[up - 1], kCols);
            std::memset(board_[0], 0, kCols);
            cleared++;
        }
        last_cleared_ = cleared;
        rows_done_ += cleared;
        score_ += RowScore(cleared);
        Spawn();
        return over_ ? Fell::kOver : Fell::kLocked;
    }
    // The time between two falls. It gets a little shorter every three rows. Tilted toward the child it is short.
    uint32_t fall_ms(bool fast) const {
        if (fast) {
            return kFastMs;
        }
        const int ms = kStartMs - kFasterMs * (rows_done_ / 3);
        return static_cast<uint32_t>(ms < kFastestMs ? kFastestMs : ms);
    }
    // A landed tile: 0 is empty, otherwise the shape's number plus one (its color).
    uint8_t at(int x, int y) const { return board_[y][x]; }
    // The falling piece's tiles on the board. Returns how many. A tile above the top edge has y under 0.
    int piece(Tile out[kMaxTiles]) const { return Place(shape_, turn_, px_, py_, out); }
    int shape() const { return shape_; }
    int turn() const { return turn_; }
    int score() const { return score_; }
    int rows_done() const { return rows_done_; }
    int last_cleared() const { return last_cleared_; }
    int pieces() const { return pieces_; }
    bool over() const { return over_; }

    // For tests: put a landed tile on the board, and swap the falling piece for a chosen one at the top.
    void SetTile(int x, int y, uint8_t v) { board_[y][x] = v; }
    bool Drop(int shape) {
        shape_ = shape;
        return Enter();
    }

    static constexpr int kStartMs = 720, kFasterMs = 40, kFastestMs = 220, kFastMs = 60;

private:
    struct Shape {
        int8_t box, n;
        Tile tiles[kMaxTiles];
    };
    static constexpr Shape kShape[kShapes] = {
        {2, 2, {{0, 0}, {1, 0}, {0, 0}, {0, 0}}},
        {3, 3, {{0, 1}, {1, 1}, {2, 1}, {0, 0}}},
        {2, 3, {{0, 0}, {0, 1}, {1, 1}, {0, 0}}},
        {2, 4, {{0, 0}, {1, 0}, {0, 1}, {1, 1}}},
        {3, 4, {{0, 1}, {1, 1}, {2, 1}, {1, 0}}},
        {3, 4, {{0, 1}, {1, 1}, {2, 1}, {2, 0}}},
    };
    static int Place(int shape, int turn, int px, int py, Tile out[kMaxTiles]) {
        const Shape& s = kShape[shape];
        for (int i = 0; i < s.n; i++) {
            int x = s.tiles[i].x, y = s.tiles[i].y;
            for (int t = 0; t < turn; t++) {
                const int nx = s.box - 1 - y;
                y = x;
                x = nx;
            }
            out[i] = {static_cast<int8_t>(px + x), static_cast<int8_t>(py + y)};
        }
        return s.n;
    }
    bool Fits(int shape, int turn, int px, int py) const {
        Tile tiles[kMaxTiles];
        const int n = Place(shape, turn, px, py, tiles);
        for (int i = 0; i < n; i++) {
            if (tiles[i].x < 0 || tiles[i].x >= kCols || tiles[i].y >= kRows) {
                return false;
            }
            // Above the top edge there is only air, so a piece can turn the moment it appears.
            if (tiles[i].y >= 0 && board_[tiles[i].y][tiles[i].x]) {
                return false;
            }
        }
        return true;
    }
    // The next piece comes from a shuffled bag of all six, so no piece stays away for long.
    void Spawn() {
        if (bag_left_ == 0) {
            for (int i = 0; i < kShapes; i++) bag_[i] = static_cast<uint8_t>(i);
            for (int i = kShapes - 1; i > 0; i--) {
                const int j = static_cast<int>(rng_.Below(static_cast<uint32_t>(i + 1)));
                const uint8_t t = bag_[i];
                bag_[i] = bag_[j];
                bag_[j] = t;
            }
            bag_left_ = kShapes;
        }
        shape_ = bag_[--bag_left_];
        Enter();
    }
    // The piece enters at the top, in the middle, lying flat. No room there ends the game.
    bool Enter() {
        const Shape& s = kShape[shape_];
        int top = s.box;
        for (int i = 0; i < s.n; i++) {
            if (s.tiles[i].y < top) top = s.tiles[i].y;
        }
        turn_ = 0;
        px_ = (kCols - s.box) / 2;
        py_ = -top;
        over_ = !Fits(shape_, turn_, px_, py_);
        return !over_;
    }

    uint8_t board_[kRows][kCols] = {};
    uint8_t bag_[kShapes] = {};
    int bag_left_ = 0;
    int shape_ = 0, turn_ = 0, px_ = 0, py_ = 0;
    int score_ = 0, rows_done_ = 0, last_cleared_ = 0, pieces_ = 0;
    bool over_ = true;
    GameRng rng_;
};
// Taco Stack's field: 8 by 12 tiles as large as fit, up to 32 px, centered under the score line.
inline GameGrid FitStackGrid(int screen_w, int screen_h, int inset, int top, int bottom) {
    const int avail_w = screen_w - 2 * inset, avail_h = screen_h - top - bottom;
    GameGrid g;
    g.cols = StackGame::kCols;
    g.rows = StackGame::kRows;
    g.cell = avail_h / g.rows;
    if (avail_w / g.cols < g.cell) g.cell = avail_w / g.cols;
    if (g.cell > kGameCellMax) g.cell = kGameCellMax;
    g.x = (screen_w - g.cols * g.cell) / 2;
    g.y = top + (avail_h - g.rows * g.cell) / 2;
    return g;
}

}  // namespace mini

#endif
