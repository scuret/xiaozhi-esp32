// Mini Taco: the offline mark and the offline menu. With no Wi-Fi, or with Wi-Fi and no server, the Mini cannot
// listen or answer. It says so with a small mark, and a tap on the taco opens a menu of what still works.
//
// The mark: a Wi-Fi fan with a red slash (no Wi-Fi), or a white fan with a red "!" (on Wi-Fi, no server). It sits
// under the left end of the status line, in the corner that opens the Wi-Fi screen when tapped, and takes no
// touches itself. No words.
//
// The menu: a black screen with the mark at the top and four big tiles, each a picture and one word:
//   Timer   four lengths to choose from (1, 2, 5, 10 minutes), on the visual timer's own screen
//   Snake   Salsa Snake
//   Blocks  Taco Stack
//   Wi-Fi   the Wi-Fi screen
// The X in the top right corner closes it. It also closes by itself when the Mini is online again, when something
// else needs the screen, and after a while with no touch (mini_offline_logic.h decides, and the board asks).
// Choosing something closes the menu first, so a game or a timer is never under it.
// Status: builds. Never run on a board.
#ifndef MINI_OFFLINE_H
#define MINI_OFFLINE_H

#include <atomic>
#include <functional>

#include <lvgl.h>

#include "display/display.h"
#include "mini_game_logic.h"
#include "mini_offline_logic.h"

class MiniOffline {
public:
    // All of these run on the LVGL task with the display lock held.
    struct Hooks {
        std::function<void()> busy;                      // a finger on the menu counts as use
        std::function<void(int minutes)> timer;          // a timer length was chosen
        std::function<void(mini::GameKind game)> game;   // a game was chosen
        std::function<void()> wifi;                      // open the Wi-Fi screen
        std::function<bool()> can_play;                  // the motion chip answers, so the tilt games can run
    };
    // Call once on the taco's own screen, before the things that cover him are made: the mark.
    void BeginMark(Display* display);
    // Call once after the cards and the Wi-Fi screen are made, and before the game: the menu.
    void Begin(Display* display, Hooks hooks);
    // Any task. Opens the menu on its first page.
    void Open(mini::Link link);
    // Any task. Closes it. True when it was open.
    bool Close();
    // Display lock held. Shows the mark for this link, or hides it when online.
    void SetMark(mini::Link link);
    // Any task.
    bool showing() const { return showing_; }
    // Display lock held. How long since the menu opened or was last touched.
    int64_t untouched_ms() const;

private:
    struct Tile {
        MiniOffline* self = nullptr;
        int what = 0;
    };
    enum { kTimer, kSnake, kBlocks, kWifi, kTiles };

    static int64_t NowMs();
    void Build();
    lv_obj_t* MakeTile(lv_obj_t* parent, Tile* tile, const char* word, int col, int row);
    void ShowPage(bool times);
    void OnTile(int what);
    void OnTime(int index);
    void Touched();
    static void DrawMark(lv_event_t* e);
    static void DrawIcon(lv_event_t* e);

    Display* display_ = nullptr;
    Hooks hooks_;
    std::atomic<bool> showing_{false};
    std::atomic<int> link_{0};  // a mini::Link, read when the marks are drawn
    int64_t touched_ms_ = 0;    // display lock
    Tile tiles_[kTiles];
    Tile times_[mini::kOfflineTimerChoices];
    lv_obj_t* mark_ = nullptr;
    lv_obj_t* panel_ = nullptr;
    lv_obj_t* panel_mark_ = nullptr;
    lv_obj_t* home_ = nullptr;
    lv_obj_t* times_page_ = nullptr;
    lv_obj_t* back_ = nullptr;
    lv_obj_t* tile_obj_[kTiles] = {};
};

#endif
