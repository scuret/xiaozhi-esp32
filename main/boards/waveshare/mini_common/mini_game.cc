#include "mini_game.h"

#include <cstdio>

#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>

#include "mini_layout.h"
#include "mini_touch.h"

#define TAG "MiniGame"

namespace {

// Taco colors. Tiles and the snake are drawn from rounded boxes in these.
constexpr uint32_t kFieldColor = 0x161616, kFieldEdge = 0x3A3A3A;
constexpr uint32_t kSnakeBody = 0x6CBF4B, kSnakeHead = 0x9BE36B, kSnakeEye = 0x10240A;
constexpr uint32_t kFoodShell = 0xF5C542, kFoodFill = 0xD9432F;
// Bean, Churro, Chip, Shell, Taco, Pepper.
constexpr uint32_t kTile[mini::StackGame::kShapes] = {0x9A6233, 0xE0A030, 0xF5D547, 0xF29E4C, 0x6CBF4B, 0xE0452F};
// What a field cell holds, for drawing. Taco Stack uses 1 to 6, the piece's number plus one.
constexpr uint8_t kEmpty = 0, kBody = 1, kHead = 2, kFood = 3;

int64_t NowMs() { return esp_timer_get_time() / 1000; }

lv_color_t Lighter(uint32_t rgb) { return lv_color_mix(lv_color_white(), lv_color_hex(rgb), LV_OPA_40); }

void Box(lv_layer_t* layer, int x1, int y1, int x2, int y2, int radius, lv_color_t color) {
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = color;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.radius = radius;
    lv_area_t area = {x1, y1, x2, y2};
    lv_draw_rect(layer, &dsc, &area);
}

}  // namespace

void MiniGame::Begin(Display* display, Hooks hooks) {
    display_ = display;
    hooks_ = std::move(hooks);
    DisplayLockGuard lock(display_);
    Build();
    timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<MiniGame*>(lv_timer_get_user_data(t))->Tick(); }, kTickMs, this);
    lv_timer_pause(timer_);
}

// Display lock held. Everything is made once and hidden, so starting a game allocates nothing.
void MiniGame::Build() {
    panel_ = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(panel_);
    lv_obj_set_size(panel_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(panel_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(panel_, lv_color_white(), 0);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);  // touches stop here, so none reaches the taco underneath
    lv_obj_add_event_cb(panel_, [](lv_event_t* e) { static_cast<MiniGame*>(lv_event_get_user_data(e))->OnPress(e); },
                        LV_EVENT_PRESSED, this);

    // The score line: two small captions with their numbers, and the X.
    auto caption = [this](const char* text, lv_align_t align, int x) {
        lv_obj_t* label = lv_label_create(panel_);
        lv_label_set_text(label, text);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(label, lv_color_hex(0xA0A0A0), 0);
        lv_obj_align(label, align, x, 10);
        lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    };
    caption("SCORE", LV_ALIGN_TOP_LEFT, DISPLAY_CORNER_INSET);
    caption("BEST", LV_ALIGN_TOP_MID, 0);
    score_ = lv_label_create(panel_);
    lv_label_set_text(score_, "0");
    lv_obj_align(score_, LV_ALIGN_TOP_LEFT, DISPLAY_CORNER_INSET, 28);
    best_label_ = lv_label_create(panel_);
    lv_label_set_text(best_label_, "0");
    lv_obj_align(best_label_, LV_ALIGN_TOP_MID, 0, 28);

    close_ = lv_button_create(panel_);
    lv_obj_set_size(close_, 52, 52);
    lv_obj_align(close_, LV_ALIGN_TOP_RIGHT, -DISPLAY_CORNER_INSET, 10);
    lv_obj_set_style_radius(close_, 26, 0);
    lv_obj_set_style_bg_color(close_, lv_color_hex(0x3A3A3A), 0);
    lv_obj_set_style_bg_opa(close_, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(close_, 0, 0);
    lv_obj_set_ext_click_area(close_, 8 + mini_layout::kTouchSlop);
    lv_obj_t* x = lv_label_create(close_);
    lv_label_set_text(x, "X");
    lv_obj_set_style_text_color(x, lv_color_white(), 0);
    lv_obj_center(x);
    lv_obj_add_event_cb(close_, [](lv_event_t* e) {
        auto self = static_cast<MiniGame*>(lv_event_get_user_data(e));
        if (self->running_) {
            self->End(mini::GameWhy::kQuit);
        } else {
            self->Hide();  // on the end screen the X just closes it
        }
    }, LV_EVENT_CLICKED, this);

    // The field. Its own style draws the floor, and DrawField draws what is on it.
    field_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(field_);
    lv_obj_set_style_bg_color(field_, lv_color_hex(kFieldColor), 0);
    lv_obj_set_style_bg_opa(field_, LV_OPA_COVER, 0);
    lv_obj_set_style_outline_color(field_, lv_color_hex(kFieldEdge), 0);
    lv_obj_set_style_outline_width(field_, 2, 0);
    lv_obj_set_style_outline_opa(field_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(field_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(field_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(field_, [](lv_event_t* e) { static_cast<MiniGame*>(lv_event_get_user_data(e))->DrawField(e); },
                        LV_EVENT_DRAW_MAIN, this);

    // The words over the field: the name and the count before play, "Paused", and the end.
    box_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(box_);
    lv_obj_set_size(box_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(box_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(box_, LV_OPA_90, 0);
    lv_obj_set_style_radius(box_, 24, 0);
    lv_obj_set_style_border_color(box_, lv_color_white(), 0);
    lv_obj_set_style_border_width(box_, 2, 0);
    lv_obj_set_style_border_opa(box_, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(box_, 26, 0);
    lv_obj_set_style_pad_ver(box_, 18, 0);
    lv_obj_remove_flag(box_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(box_, LV_OBJ_FLAG_SCROLLABLE);
    box_label_ = lv_label_create(box_);
    lv_obj_set_style_text_align(box_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(box_label_, "");
    lv_obj_center(box_label_);
    // Over the middle of the field, which sits kTop lower than the screen's middle on both games.
    lv_obj_align(box_, LV_ALIGN_CENTER, 0, (kTop - kBottom) / 2);

    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
}

void MiniGame::Start(mini::GameKind game, int max_seconds, int best) {
    if (game == mini::GameKind::kNone || panel_ == nullptr) {
        return;
    }
    DisplayLockGuard lock(display_);
    if (running_) {
        End(mini::GameWhy::kStopped);
    }
    kind_ = game;
    best_ = best < 0 ? 0 : best;
    const uint32_t seed = esp_random();
    if (kind_ == mini::GameKind::kSnake) {
        grid_ = mini::FitSnakeGrid(DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_CORNER_INSET, kTop, kBottom);
        snake_.Start(grid_.cols, grid_.rows, seed);
        heading_ = mini::TiltHeading();
    } else {
        grid_ = mini::FitStackGrid(DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_CORNER_INSET, kTop, kBottom);
        stack_.Start(seed);
        slide_ = mini::TiltSlide();
        fast_ = mini::TiltFast();
        fast_blocked_ = false;
    }
    watch_ = mini::TiltWatch();
    clock_.Start(NowMs(), max_seconds);
    turn_key_ = false;
    turn_touch_ = false;
    level_right_ = level_down_ = 0;
    phase_ = Phase::kCountdown;
    phase_ms_ = busy_ms_ = lv_tick_get();
    score_shown_ = count_shown_ = -1;

    lv_obj_set_pos(field_, grid_.x, grid_.y);
    lv_obj_set_size(field_, grid_.cols * grid_.cell, grid_.rows * grid_.cell);
    lv_label_set_text_fmt(best_label_, "%d", best_);
    ShowScore();
    Sync(true);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(panel_);
    running_ = true;
    showing_ = true;
    lv_timer_resume(timer_);
    if (hooks_.showing) hooks_.showing(true);
    if (hooks_.started) hooks_.started(kind_);
    ESP_LOGI(TAG, "%s started: %d by %d cells of %d px, %d s at most, best %d", mini::GameName(kind_), grid_.cols,
             grid_.rows, grid_.cell, mini::ClampGameSeconds(max_seconds), best_);
    Tick();  // puts the name and the first count on the screen now
}

void MiniGame::Stop(mini::GameWhy why) {
    if (!showing_ || panel_ == nullptr) {
        return;
    }
    DisplayLockGuard lock(display_);
    if (running_) {
        End(why);
    } else if (showing_ && !mini::GameEndScreen(why)) {
        Hide();  // the end screen was up: whatever stopped the game wants the screen now
    }
}

int MiniGame::Score() const { return kind_ == mini::GameKind::kSnake ? snake_.score() : stack_.score(); }

// Display lock held. The one place a game ends.
void MiniGame::End(mini::GameWhy why) {
    if (!running_) {
        return;
    }
    running_ = false;
    mini::GameResult result;
    result.game = kind_;
    result.score = Score();
    result.seconds = clock_.seconds();
    result.why = why;
    ESP_LOGI(TAG, "%s ended: %s, score %d, %d s", mini::GameName(kind_), mini::GameWhyName(why), result.score, result.seconds);
    if (hooks_.ended) hooks_.ended(result);
    if (!mini::GameEndScreen(why)) {
        Hide();
        return;
    }
    phase_ = Phase::kEnd;
    phase_ms_ = lv_tick_get();
    const bool best = mini::NewBest(result.score, best_);
    const char* title = why == mini::GameWhy::kTime ? "Time is up!" : why == mini::GameWhy::kQuit ? "Bye for now!" : "Game over";
    char text[64];
    std::snprintf(text, sizeof(text), "%s\nScore %d%s", title, result.score, best ? "\nNew best!" : "");
    Overlay(text);
    if (why != mini::GameWhy::kQuit && hooks_.chime) hooks_.chime(best);
}

// Display lock held. Back to the taco.
void MiniGame::Hide() {
    phase_ = Phase::kIdle;
    running_ = false;
    showing_ = false;
    lv_timer_pause(timer_);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    // A finger still on the glass must not land on the taco and start him listening.
    for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
        lv_indev_wait_release(indev);
    }
    if (hooks_.showing) hooks_.showing(false);
}

void MiniGame::Overlay(const char* text) {
    if (text == nullptr) {
        lv_obj_add_flag(box_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_label_set_text(box_label_, text);
    lv_obj_remove_flag(box_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(box_);
}

void MiniGame::ShowScore() {
    const int score = Score();
    if (score != score_shown_) {
        score_shown_ = score;
        lv_label_set_text_fmt(score_, "%d", score);
    }
}

// LVGL task. A finger landed on the game, anywhere but the X.
void MiniGame::OnPress(lv_event_t* e) {
    (void)e;
    if (phase_ == Phase::kEnd) {
        if (lv_tick_get() - phase_ms_ >= kEndTapMs) {
            Hide();  // a tap skips the rest of the end screen
        }
    } else if (phase_ == Phase::kPlay && kind_ == mini::GameKind::kStack) {
        turn_touch_ = true;
    }
}

// Every 40 ms on the LVGL task, with the display lock held. The rules are stepped by the time that has passed, so
// a late tick changes nothing about how fast the game runs.
void MiniGame::Tick() {
    const uint32_t now = lv_tick_get();
    if (phase_ == Phase::kIdle) {
        return;
    }
    if (phase_ == Phase::kEnd) {
        if (now - phase_ms_ >= kEndMs) {
            Hide();
        }
        return;
    }
    float right = 0, down = 0;
    const bool tilted = hooks_.tilt && hooks_.tilt(&right, &down);
    const bool touched = lv_display_get_inactive_time(nullptr) < 3 * kTickMs;
    const bool moved = touched || (tilted && watch_.Feed(right, down));
    switch (clock_.Tick(NowMs(), moved)) {
        case mini::GameClock::Do::kEndTime:
            End(mini::GameWhy::kTime);
            return;
        case mini::GameClock::Do::kEndIdle:
            End(mini::GameWhy::kInterrupted);
            return;
        case mini::GameClock::Do::kPause:
            phase_ = Phase::kPaused;
            Overlay("Paused\nTilt to play");
            return;
        case mini::GameClock::Do::kResume:
            phase_ = Phase::kPlay;
            next_step_ms_ = now + 400;  // a breath before it moves again
            turn_touch_ = false;        // the touch that woke the game does not also turn the piece
            turn_key_ = false;
            Overlay(nullptr);
            break;
        default:
            break;
    }
    if (phase_ == Phase::kPaused) {
        return;
    }
    if (now - busy_ms_ >= kBusyMs) {
        busy_ms_ = now;
        if (hooks_.busy) hooks_.busy();
    }
    if (phase_ == Phase::kCountdown) {
        const uint32_t gone = now - phase_ms_;
        if (gone < kCountdownMs) {
            const int count = 3 - static_cast<int>(gone / 1000);
            if (count != count_shown_) {
                count_shown_ = count;
                char text[48];
                std::snprintf(text, sizeof(text), "%s\nHold me level\n%d", kind_ == mini::GameKind::kSnake ? "Salsa Snake" : "Taco Stack", count);
                Overlay(text);
            }
            return;
        }
        // However the child holds the Mini now is "level": lying flat, halfway up, or upright. Tilt is measured
        // from here, in degrees (mini::TiltFromLevel).
        if (tilted) {
            level_right_ = right;
            level_down_ = down;
        }
        phase_ = Phase::kPlay;
        next_step_ms_ = now + (kind_ == mini::GameKind::kSnake ? snake_.step_ms() : stack_.fall_ms(false));
        turn_touch_ = false;
        turn_key_ = false;
        Overlay(nullptr);
        return;
    }
    // From here on: degrees from level. Right edge lower is right, top edge toward the child is down.
    if (tilted) {
        mini::TiltFromLevel(right, down, level_right_, level_down_, &right, &down);
    } else {
        right = down = 0;  // the chip did not answer: steer nowhere
    }
    if (kind_ == mini::GameKind::kSnake) {
        TickSnake(now, right, down);
    } else {
        TickStack(now, right, down);
    }
    if (running_) {
        Sync();
        ShowScore();
    }
}

void MiniGame::TickSnake(uint32_t now, float right, float down) {
    snake_.Turn(heading_.Feed(right, down));
    // After a long stall, do not run the missed steps all at once.
    if (static_cast<int32_t>(now - next_step_ms_) > 600) {
        next_step_ms_ = now;
    }
    for (int steps = 0; steps < 2 && static_cast<int32_t>(now - next_step_ms_) >= 0; steps++) {
        auto stepped = snake_.Step();
        if (stepped == mini::SnakeGame::Stepped::kOver || stepped == mini::SnakeGame::Stepped::kFull) {
            Sync();
            ShowScore();
            End(mini::GameWhy::kOver);
            return;
        }
        next_step_ms_ += snake_.step_ms();
    }
}

void MiniGame::TickStack(uint32_t now, float right, float down) {
    const int dx = slide_.Feed(right, now);
    if (dx != 0) {
        stack_.Slide(dx);
    }
    const bool key = turn_key_.exchange(false);
    if (key || turn_touch_) {
        turn_touch_ = false;
        stack_.Turn();
    }
    bool fast = fast_.Feed(down);
    if (!fast) {
        fast_blocked_ = false;
    }
    fast = fast && !fast_blocked_;
    // Tilting toward you takes effect at once, not after the slow wait that was already running.
    const uint32_t wait = stack_.fall_ms(fast);
    if (fast && static_cast<int32_t>(next_step_ms_ - now) > static_cast<int32_t>(wait)) {
        next_step_ms_ = now + wait;
    }
    if (static_cast<int32_t>(now - next_step_ms_) < 0) {
        return;
    }
    auto fell = stack_.Fall();
    next_step_ms_ = now + stack_.fall_ms(fast);
    if (fell == mini::StackGame::Fell::kOver) {
        Sync();
        ShowScore();
        End(mini::GameWhy::kOver);
    } else if (fell == mini::StackGame::Fell::kLocked) {
        fast_blocked_ = true;  // the next piece starts at its own pace
        next_step_ms_ = now + stack_.fall_ms(false);
    }
}

uint8_t MiniGame::CellNow(int cell) const {
    if (kind_ == mini::GameKind::kSnake) {
        if (cell == snake_.head()) return kHead;
        if (snake_.occupied(cell)) return kBody;
        return cell == snake_.food() ? kFood : kEmpty;
    }
    return stack_.at(cell % grid_.cols, cell / grid_.cols);
}

// Display lock held. Redraws only the cells that changed since the last look.
void MiniGame::Sync(bool all) {
    const int cells = grid_.cols * grid_.rows;
    uint8_t piece[kMaxCells / 8 + 1] = {};
    if (kind_ == mini::GameKind::kStack && !stack_.over()) {
        mini::StackGame::Tile tiles[mini::StackGame::kMaxTiles];
        const int n = stack_.piece(tiles);
        for (int i = 0; i < n; i++) {
            if (tiles[i].y < 0) {
                continue;  // above the top edge: not on the field yet
            }
            const int cell = tiles[i].y * grid_.cols + tiles[i].x;
            piece[cell / 8] |= static_cast<uint8_t>(1 << (cell % 8));
        }
    }
    if (all) {
        lv_obj_invalidate(field_);
    }
    lv_area_t at;
    lv_obj_get_coords(field_, &at);
    for (int cell = 0; cell < cells && cell < kMaxCells; cell++) {
        uint8_t now = CellNow(cell);
        if (piece[cell / 8] & (1 << (cell % 8))) {
            now = static_cast<uint8_t>(stack_.shape() + 1);
        }
        if (now == shown_[cell]) {
            continue;
        }
        shown_[cell] = now;
        if (!all) {
            const int x = at.x1 + (cell % grid_.cols) * grid_.cell, y = at.y1 + (cell / grid_.cols) * grid_.cell;
            lv_area_t area = {x, y, x + grid_.cell - 1, y + grid_.cell - 1};
            lv_obj_invalidate_area(field_, &area);
        }
    }
}

// LVGL task. Draws the cells that fall inside the part of the screen being redrawn.
void MiniGame::DrawField(lv_event_t* e) {
    lv_layer_t* layer = lv_event_get_layer(e);
    if (layer == nullptr || grid_.cell == 0) {
        return;
    }
    const lv_area_t clip = layer->_clip_area;
    lv_area_t at;
    lv_obj_get_coords(field_, &at);
    const int size = grid_.cell, cells = grid_.cols * grid_.rows;
    for (int cell = 0; cell < cells && cell < kMaxCells; cell++) {
        const uint8_t what = shown_[cell];
        if (what == kEmpty) {
            continue;
        }
        const int x = at.x1 + (cell % grid_.cols) * size, y = at.y1 + (cell / grid_.cols) * size;
        if (x > clip.x2 || y > clip.y2 || x + size - 1 < clip.x1 || y + size - 1 < clip.y1) {
            continue;
        }
        const int x2 = x + size - 1, y2 = y + size - 1;
        if (kind_ == mini::GameKind::kSnake) {
            if (what == kFood) {
                // A little taco: a round shell with a red filling.
                Box(layer, x + 4, y + 4, x2 - 4, y2 - 4, LV_RADIUS_CIRCLE, lv_color_hex(kFoodShell));
                Box(layer, x + size / 3, y + size / 3, x2 - size / 3, y2 - size / 3, LV_RADIUS_CIRCLE, lv_color_hex(kFoodFill));
            } else {
                Box(layer, x + 2, y + 2, x2 - 2, y2 - 2, size / 3, lv_color_hex(what == kHead ? kSnakeHead : kSnakeBody));
                if (what == kHead) {
                    const int eye = size / 6;
                    Box(layer, x + size / 4, y + size / 3, x + size / 4 + eye, y + size / 3 + eye, LV_RADIUS_CIRCLE, lv_color_hex(kSnakeEye));
                    Box(layer, x2 - size / 4 - eye, y + size / 3, x2 - size / 4, y + size / 3 + eye, LV_RADIUS_CIRCLE, lv_color_hex(kSnakeEye));
                }
            }
        } else {
            // A tile: a rounded box in its piece's color, with a lighter strip along the top like a folded edge.
            const uint32_t color = kTile[(what - 1) % mini::StackGame::kShapes];
            Box(layer, x + 1, y + 1, x2 - 1, y2 - 1, size / 4, lv_color_hex(color));
            Box(layer, x + 5, y + 4, x2 - 5, y + 4 + size / 6, size / 8, Lighter(color));
        }
    }
}
