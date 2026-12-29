// Mini Taco: the card screen. A card covers the taco until it is answered or the server takes it away.
// Two kinds: "confirm" asks Yes or No before Taco changes something; anything else is a note with OK (a reminder that came due).
// Yes only counts once the whole card has been on the screen: a long card scrolls, and Yes reads "More" until its end is reached.
// Cards live in memory only. The server keeps the real list and sends it again each time the Mini connects.
// Status: builds. Never run on the board.
#ifndef CHARM_CARDS_H
#define CHARM_CARDS_H

#include <functional>
#include <string>
#include <vector>

#include <lvgl.h>

#include "display/display.h"

class CharmCards {
public:
    struct Card {
        std::string id, kind, title, body;
    };
    // answer is "approve", "deny" or "done". read says the end of the card was on the screen when it was pressed.
    using AnswerFn = std::function<void(const std::string& id, const char* answer, bool read)>;

    // Call once after the display's own screen is built.
    void Begin(Display* display, AnswerFn on_answer);
    // Any thread. A card with an id already held replaces that card.
    void Show(const Card& card);
    // Any thread. "*" takes every card away.
    void Clear(const std::string& id);
    // LVGL task, or with the display lock held. True while a card is on the screen.
    bool Showing() const { return !cards_.empty(); }

private:
    static constexpr size_t kMaxCards = 25;
    static constexpr size_t kMaxTitle = 80;
    static constexpr size_t kMaxBody = 600;
    static constexpr uint32_t kWaitMs = 4000;

    void Draw();
    void Press(bool yes);
    void Label();
    bool ReadToEnd();
    bool IsConfirm() const { return !cards_.empty() && cards_.front().kind == "confirm"; }

    Display* display_ = nullptr;
    AnswerFn on_answer_;
    std::vector<Card> cards_;  // guarded by the display lock
    std::string waiting_;      // the id of a card whose answer was sent and is not yet taken away
    lv_obj_t* panel_ = nullptr;
    lv_obj_t* title_ = nullptr;
    lv_obj_t* box_ = nullptr;
    lv_obj_t* body_ = nullptr;
    lv_obj_t* count_ = nullptr;
    lv_obj_t* no_ = nullptr;
    lv_obj_t* yes_ = nullptr;
    lv_obj_t* yes_label_ = nullptr;
    lv_timer_t* wait_timer_ = nullptr;
    void StopWaiting();
};

#endif
