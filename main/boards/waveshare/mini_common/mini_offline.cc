#include "mini_offline.h"

#include <cstdio>

#include <esp_log.h>
#include <esp_timer.h>

#include "mini_layout.h"
#include "mini_timer_logic.h"
#include "mini_touch.h"

#define TAG "MiniOffline"

namespace {

constexpr uint32_t kTileColor = 0x242424, kTilePressed = 0x3A3A3A;
constexpr uint32_t kFanGrey = 0x9A9A9A, kSlashRed = 0xE8452C;
constexpr int kIcon = 64;  // a tile's picture is this wide and tall

lv_obj_t* Plain(lv_obj_t* parent) {
    lv_obj_t* obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

void Show(lv_obj_t* obj, bool on) {
    if (on) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

void Box(lv_layer_t* layer, int x1, int y1, int x2, int y2, int radius, uint32_t rgb) {
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = lv_color_hex(rgb);
    dsc.bg_opa = LV_OPA_COVER;
    dsc.radius = radius;
    lv_area_t area = {x1, y1, x2, y2};
    lv_draw_rect(layer, &dsc, &area);
}

// A Wi-Fi fan inside `a`: a dot at the bottom middle and three arcs opening upward.
void Fan(lv_layer_t* layer, const lv_area_t& a, uint32_t rgb) {
    const int w = lv_area_get_width(&a), h = lv_area_get_height(&a);
    const int cx = a.x1 + w / 2, cy = a.y2 - h / 8;
    const int reach = h - h / 8 - 1;  // the outer arc's radius
    const int band = reach / 7 < 2 ? 2 : reach / 7;
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center.x = cx;
    arc.center.y = cy;
    arc.width = band;
    arc.rounded = 1;
    arc.opa = LV_OPA_COVER;
    arc.color = lv_color_hex(rgb);
    arc.start_angle = 225;  // 270 is straight up
    arc.end_angle = 315;
    for (int i = 1; i <= 3; i++) {
        arc.radius = static_cast<uint16_t>(reach * i / 3);
        lv_draw_arc(layer, &arc);
    }
    Box(layer, cx - band, cy - band, cx + band, cy + band, LV_RADIUS_CIRCLE, rgb);
}

}  // namespace

int64_t MiniOffline::NowMs() { return esp_timer_get_time() / 1000; }

void MiniOffline::BeginMark(Display* display) {
    display_ = display;
    DisplayLockGuard lock(display_);
    mark_ = Plain(lv_screen_active());
    lv_obj_set_size(mark_, mini_layout::kOfflineMarkW, mini_layout::kOfflineMarkH);
    // Where the timer's small ring goes while Taco talks. Offline he never talks, so the two never meet.
    lv_obj_align(mark_, LV_ALIGN_TOP_LEFT, mini_layout::kTimerSmallX, mini_layout::kTimerSmallY);
    lv_obj_remove_flag(mark_, LV_OBJ_FLAG_CLICKABLE);  // the Wi-Fi corner behind it takes the tap
    lv_obj_add_event_cb(mark_, DrawMark, LV_EVENT_DRAW_MAIN, this);
    lv_obj_add_flag(mark_, LV_OBJ_FLAG_HIDDEN);
}

void MiniOffline::Begin(Display* display, Hooks hooks) {
    display_ = display;
    hooks_ = std::move(hooks);
    DisplayLockGuard lock(display_);
    Build();
}

// Display lock held. Everything is made once and hidden.
void MiniOffline::Build() {
    panel_ = Plain(lv_screen_active());
    lv_obj_set_size(panel_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(panel_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(panel_, lv_color_white(), 0);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);  // touches stop here, so none reaches the taco underneath
    lv_obj_add_event_cb(panel_, [](lv_event_t* e) { static_cast<MiniOffline*>(lv_event_get_user_data(e))->Touched(); },
                        LV_EVENT_PRESSED, this);

    // The mark again, larger, at the top: why this menu is here.
    panel_mark_ = Plain(panel_);
    lv_obj_set_size(panel_mark_, mini_layout::kOfflineMarkW * 3 / 2, mini_layout::kOfflineMarkH * 3 / 2);
    lv_obj_align(panel_mark_, LV_ALIGN_TOP_MID, 0, mini_layout::kOfflineTop);
    lv_obj_remove_flag(panel_mark_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(panel_mark_, DrawMark, LV_EVENT_DRAW_MAIN, this);

    auto round_button = [this](const char* text, lv_align_t align, int x) {
        lv_obj_t* button = lv_button_create(panel_);
        lv_obj_set_size(button, 52, 52);
        lv_obj_align(button, align, x, mini_layout::kCornerButton - 26);
        lv_obj_set_style_radius(button, 26, 0);
        lv_obj_set_style_bg_color(button, lv_color_hex(0x3A3A3A), 0);
        lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
        lv_obj_set_style_shadow_width(button, 0, 0);
        lv_obj_set_ext_click_area(button, 8 + mini_layout::kTouchSlop);
        lv_obj_t* label = lv_label_create(button);
        lv_label_set_text(label, text);
        lv_obj_set_style_text_color(label, lv_color_white(), 0);
        lv_obj_center(label);
        return button;
    };
    lv_obj_t* close = round_button("X", LV_ALIGN_TOP_RIGHT, -(mini_layout::kCornerButton - 26));
    lv_obj_add_event_cb(close, [](lv_event_t* e) {
        auto self = static_cast<MiniOffline*>(lv_event_get_user_data(e));
        self->Touched();
        self->Close();
    }, LV_EVENT_CLICKED, this);
    // On the timer page: back to the four tiles.
    back_ = round_button("<", LV_ALIGN_TOP_LEFT, mini_layout::kCornerButton - 26);
    lv_obj_add_event_cb(back_, [](lv_event_t* e) {
        auto self = static_cast<MiniOffline*>(lv_event_get_user_data(e));
        self->Touched();
        self->ShowPage(false);
    }, LV_EVENT_CLICKED, this);

    const int grid_w = mini_layout::kOfflineTileW * 2 + mini_layout::kOfflineTileGap;
    const int grid_h = mini_layout::kOfflineTileH * 2 + mini_layout::kOfflineTileGap;
    auto page = [&]() {
        lv_obj_t* box = Plain(panel_);
        lv_obj_set_size(box, grid_w, grid_h);
        lv_obj_align(box, LV_ALIGN_CENTER, 0, mini_layout::kOfflineGridDown);
        lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
        mini::ForgiveRow(box);
        return box;
    };
    home_ = page();
    static const char* const kWords[kTiles] = {"Timer", "Snake", "Blocks", "Wi-Fi"};
    for (int i = 0; i < kTiles; i++) {
        tiles_[i] = {this, i};
        tile_obj_[i] = MakeTile(home_, &tiles_[i], kWords[i], i % 2, i / 2);
        lv_obj_add_event_cb(tile_obj_[i], [](lv_event_t* e) {
            auto tile = static_cast<Tile*>(lv_event_get_user_data(e));
            tile->self->OnTile(tile->what);
        }, LV_EVENT_CLICKED, &tiles_[i]);
    }

    // The timer page: four lengths, each a number of minutes.
    times_page_ = page();
    for (int i = 0; i < mini::kOfflineTimerChoices; i++) {
        times_[i] = {this, i};
        lv_obj_t* tile = MakeTile(times_page_, nullptr, "min", i % 2, i / 2);
        lv_obj_t* number = lv_label_create(tile);
        lv_label_set_text_fmt(number, "%d", mini::kOfflineTimerMinutes[i]);
        lv_obj_set_style_text_color(number, lv_color_hex(mini::kTimerGold), 0);
        lv_obj_align(number, LV_ALIGN_CENTER, 0, -14);
        lv_obj_remove_flag(number, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(tile, [](lv_event_t* e) {
            auto tile = static_cast<Tile*>(lv_event_get_user_data(e));
            tile->self->OnTime(tile->what);
        }, LV_EVENT_CLICKED, &times_[i]);
    }
    ShowPage(false);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
}

// Display lock held. One tile: a rounded box with a picture (when `tile` is given) and one word under it.
lv_obj_t* MiniOffline::MakeTile(lv_obj_t* parent, Tile* tile, const char* word, int col, int row) {
    lv_obj_t* button = lv_button_create(parent);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, mini_layout::kOfflineTileW, mini_layout::kOfflineTileH);
    lv_obj_set_pos(button, col * (mini_layout::kOfflineTileW + mini_layout::kOfflineTileGap),
                   row * (mini_layout::kOfflineTileH + mini_layout::kOfflineTileGap));
    lv_obj_set_style_radius(button, 24, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(kTileColor), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(kTilePressed), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(button, LV_OPA_40, LV_STATE_DISABLED);
    mini::Forgive(button);
    if (tile != nullptr) {
        lv_obj_t* icon = Plain(button);
        lv_obj_set_size(icon, kIcon, kIcon);
        lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, (mini_layout::kOfflineTileH - kIcon) / 2 - 22);
        lv_obj_remove_flag(icon, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(icon, DrawIcon, LV_EVENT_DRAW_MAIN, tile);
    }
    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, word);
    lv_obj_set_style_text_color(label, tile != nullptr ? lv_color_white() : lv_color_hex(0xB8B8B8), 0);
    lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return button;
}

void MiniOffline::Open(mini::Link link) {
    if (panel_ == nullptr || link == mini::Link::kOnline) {
        return;
    }
    DisplayLockGuard lock(display_);
    link_ = static_cast<int>(link);
    touched_ms_ = NowMs();
    // The tilt games need the motion chip.
    const bool can_play = !hooks_.can_play || hooks_.can_play();
    for (int what : {kSnake, kBlocks}) {
        if (can_play) {
            lv_obj_remove_state(tile_obj_[what], LV_STATE_DISABLED);
        } else {
            lv_obj_add_state(tile_obj_[what], LV_STATE_DISABLED);
        }
    }
    ShowPage(false);
    lv_obj_invalidate(panel_mark_);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(panel_);
    if (!showing_.exchange(true)) {
        ESP_LOGI(TAG, "offline menu opened (%s)", mini::LinkName(link));
    }
}

bool MiniOffline::Close() {
    if (panel_ == nullptr || !showing_) {
        return false;
    }
    DisplayLockGuard lock(display_);
    if (!showing_.exchange(false)) {
        return false;
    }
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    // A finger still on the glass must not land on the taco.
    for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
        lv_indev_wait_release(indev);
    }
    ESP_LOGI(TAG, "offline menu closed");
    return true;
}

void MiniOffline::SetMark(mini::Link link) {
    if (mark_ == nullptr) {
        return;
    }
    const int was = link_.exchange(static_cast<int>(link));
    const bool show = link != mini::Link::kOnline;
    if (show == lv_obj_has_flag(mark_, LV_OBJ_FLAG_HIDDEN)) {
        Show(mark_, show);
    } else if (show && was != static_cast<int>(link)) {
        lv_obj_invalidate(mark_);
        if (panel_mark_ != nullptr) lv_obj_invalidate(panel_mark_);
    }
}

int64_t MiniOffline::untouched_ms() const { return NowMs() - touched_ms_; }

void MiniOffline::Touched() {
    touched_ms_ = NowMs();
    if (hooks_.busy) hooks_.busy();
}

// Display lock held.
void MiniOffline::ShowPage(bool times) {
    Show(home_, !times);
    Show(times_page_, times);
    Show(back_, times);
    Show(panel_mark_, !times);
}

// LVGL task. The menu closes before anything it starts takes the screen.
void MiniOffline::OnTile(int what) {
    Touched();
    switch (what) {
        case kTimer:
            ShowPage(true);
            break;
        case kSnake:
        case kBlocks:
            Close();
            if (hooks_.game) hooks_.game(what == kSnake ? mini::GameKind::kSnake : mini::GameKind::kStack);
            break;
        case kWifi:
            Close();
            if (hooks_.wifi) hooks_.wifi();
            break;
        default:
            break;
    }
}

void MiniOffline::OnTime(int index) {
    Touched();
    if (index < 0 || index >= mini::kOfflineTimerChoices) {
        return;
    }
    Close();
    if (hooks_.timer) hooks_.timer(mini::kOfflineTimerMinutes[index]);
}

// The mark. No Wi-Fi: a grey fan with a red slash. On Wi-Fi with no server: a white fan and a red "!".
void MiniOffline::DrawMark(lv_event_t* e) {
    auto self = static_cast<MiniOffline*>(lv_event_get_user_data(e));
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    const int w = lv_area_get_width(&a), h = lv_area_get_height(&a);
    const bool no_server = self->link_.load() == static_cast<int>(mini::Link::kNoServer);
    // The fan keeps to the left four fifths, so the "!" has room beside it.
    lv_area_t fan = {a.x1, a.y1, a.x1 + w * 4 / 5, a.y2};
    Fan(layer, fan, no_server ? 0xFFFFFF : kFanGrey);
    const int thick = h / 8 < 3 ? 3 : h / 8;
    if (no_server) {
        const int x = a.x2 - thick;
        Box(layer, x - thick / 2, a.y1 + h / 6, x + thick / 2, a.y1 + h * 5 / 8, thick / 2, kSlashRed);
        Box(layer, x - thick / 2, a.y2 - h / 8 - thick, x + thick / 2, a.y2 - h / 8, LV_RADIUS_CIRCLE, kSlashRed);
        return;
    }
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(kSlashRed);
    line.width = thick;
    line.opa = LV_OPA_COVER;
    line.round_start = 1;
    line.round_end = 1;
    line.p1.x = fan.x1 + thick;
    line.p1.y = a.y2 - thick;
    line.p2.x = fan.x2 - thick;
    line.p2.y = a.y1 + thick;
    lv_draw_line(layer, &line);
}

// A tile's picture, from plain shapes in the taco's colors.
void MiniOffline::DrawIcon(lv_event_t* e) {
    auto tile = static_cast<Tile*>(lv_event_get_user_data(e));
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    const int cell = kIcon / 4;  // the pictures are laid out on a 4 by 4 grid
    auto cell_box = [&](int col, int row, uint32_t rgb) {
        Box(layer, a.x1 + col * cell + 1, a.y1 + row * cell + 1, a.x1 + (col + 1) * cell - 2, a.y1 + (row + 1) * cell - 2, 4, rgb);
    };
    switch (tile->what) {
        case kTimer: {
            // The visual timer's ring, three quarters full.
            lv_draw_arc_dsc_t arc;
            lv_draw_arc_dsc_init(&arc);
            arc.center.x = a.x1 + kIcon / 2;
            arc.center.y = a.y1 + kIcon / 2;
            arc.radius = kIcon / 2;
            arc.width = 9;
            arc.rounded = 1;
            arc.opa = LV_OPA_COVER;
            arc.color = lv_color_hex(0x4A4A4A);
            arc.start_angle = 135;
            arc.end_angle = 45;
            lv_draw_arc(layer, &arc);
            arc.color = lv_color_hex(mini::kTimerLettuce);
            arc.start_angle = 200;
            lv_draw_arc(layer, &arc);
            break;
        }
        case kSnake:
            // A snake turning a corner, and its food.
            cell_box(0, 2, 0x6CBF4B);
            cell_box(1, 2, 0x6CBF4B);
            cell_box(2, 2, 0x6CBF4B);
            cell_box(2, 1, 0x9BE36B);
            cell_box(3, 0, 0xD9432F);
            break;
        case kBlocks:
            // Two pieces, one resting on the other.
            cell_box(0, 3, 0xF29E4C);
            cell_box(1, 3, 0xF29E4C);
            cell_box(2, 3, 0xF29E4C);
            cell_box(1, 2, 0xF29E4C);
            cell_box(2, 1, 0xF5D547);
            cell_box(3, 1, 0xF5D547);
            cell_box(3, 2, 0xF5D547);
            cell_box(3, 3, 0xF5D547);
            break;
        case kWifi: {
            lv_area_t fan = {a.x1 + 4, a.y1 + 8, a.x2 - 4, a.y2 - 4};
            Fan(layer, fan, 0xFFFFFF);
            break;
        }
        default:
            break;
    }
}
