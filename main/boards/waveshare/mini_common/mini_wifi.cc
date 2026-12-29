#include "mini_wifi.h"

#include <algorithm>
#include <cstring>

#include <esp_log.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <material_symbols.h>
#include <ssid_manager.h>
#include <wifi_manager.h>

#include "mini_layout.h"
#include "mini_portal.h"
#include "mini_touch.h"

#define TAG "MiniWifi"

LV_FONT_DECLARE(BUILTIN_ICON_FONT);

namespace {

constexpr uint32_t kAmber = 0xFFB000, kGreen = 0x1E8E5A, kGray = 0x999999, kKey = 0x2E2E2E, kRow = 0x222222;
constexpr uint32_t kTickMs = 250;
constexpr uint32_t kLeftAloneMs = 120000;
constexpr lv_style_selector_t kPressedKey = static_cast<lv_style_selector_t>(LV_PART_ITEMS) | static_cast<lv_style_selector_t>(LV_STATE_PRESSED);
constexpr int64_t kScanEveryMs = 10000, kJoinTimeoutMs = 40000, kReadyTimeoutMs = 5000, kSpeakTimeoutMs = 45000,
                  kAnswerTimeoutMs = 15000, kDoneShowMs = 1800, kQuietTouchMs = 1200, kPromptWorkMs = 90000;

// The keyboard. Four pages, so every character a password may hold can be typed.
// Each row adds up to 20 units wide.
#define W(n) static_cast<lv_buttonmatrix_ctrl_t>((n) | LV_BUTTONMATRIX_CTRL_NO_REPEAT)
#define WR(n) static_cast<lv_buttonmatrix_ctrl_t>(n)  // held down, it repeats: the delete key
const char* const kLowerMap[] = {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
                                 "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
                                 "ABC", "z", "x", "c", "v", "b", "n", "m", "Del", "\n",
                                 "123", "space", "-", "_", ".", ""};
const char* const kUpperMap[] = {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
                                 "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
                                 "abc", "Z", "X", "C", "V", "B", "N", "M", "Del", "\n",
                                 "123", "space", "-", "_", ".", ""};
const lv_buttonmatrix_ctrl_t kLetterCtrl[] = {W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2),
                                              W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2),
                                              W(3), W(2), W(2), W(2), W(2), W(2), W(2), W(2), WR(3),
                                              W(3), W(8), W(3), W(3), W(3)};
const char* const kNumberMap[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
                                  "@", "#", "$", "%", "&", "*", "(", ")", "!", "?", "\n",
                                  "~[<", "'", "\"", ":", ";", "/", ",", "+", "Del", "\n",
                                  "abc", "space", "-", "_", ".", ""};
const char* const kSymbolMap[] = {"~", "`", "|", "\\", "^", "=", "<", ">", "{", "}", "\n",
                                  "[", "]", "(", ")", "+", "/", "*", "&", "#", "@", "\n",
                                  "123", "'", "\"", ":", ";", ",", "!", "?", "Del", "\n",
                                  "abc", "space", "-", "_", ".", ""};
const lv_buttonmatrix_ctrl_t kOtherCtrl[] = {W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2),
                                             W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2),
                                             W(3), W(2), W(2), W(2), W(2), W(2), W(2), W(2), WR(3),
                                             W(3), W(8), W(3), W(3), W(3)};

lv_obj_t* Plain(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t* Button(lv_obj_t* parent, const char* text, uint32_t color, lv_obj_t** label_out = nullptr) {
    lv_obj_t* button = lv_button_create(parent);
    lv_obj_set_height(button, 64);
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_style_radius(button, 32, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_40, LV_STATE_DISABLED);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_center(label);
    if (label_out != nullptr) {
        *label_out = label;
    }
    mini::Forgive(button);
    return button;
}

lv_obj_t* ButtonRow(lv_obj_t* parent) {
    lv_obj_t* row = Plain(parent);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 12, 0);
    lv_obj_set_style_pad_hor(row, mini_layout::kWifiRowPad, 0);  // the screen's corners are round
    mini::ForgiveRow(row);
    return row;
}

lv_obj_t* MakeView(lv_obj_t* parent, int pad_hor, int pad_top = 30) {
    lv_obj_t* view = Plain(parent);
    lv_obj_set_size(view, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_top(view, pad_top, 0);
    lv_obj_set_style_pad_bottom(view, 14, 0);
    lv_obj_set_style_pad_hor(view, pad_hor, 0);
    lv_obj_set_style_pad_row(view, 8, 0);
    lv_obj_set_flex_flow(view, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(view, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return view;
}

}  // namespace

int64_t MiniWifi::NowMs() const { return esp_timer_get_time() / 1000; }

void MiniWifi::Begin(Display* display, Hooks hooks) {
    display_ = display;
    hooks_ = std::move(hooks);
    DisplayLockGuard lock(display_);
    panel_ = Plain(lv_screen_active());
    lv_obj_set_size(panel_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(panel_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);  // touches stop here, so the taco underneath is not tapped

    // ---- The list ----
    list_view_ = MakeView(panel_, mini_layout::kWifiListPad);
    lv_obj_t* title = lv_label_create(list_view_);
    lv_label_set_text(title, "Wi-Fi");
    lv_obj_set_style_text_color(title, lv_color_hex(kAmber), 0);
    status_ = lv_label_create(list_view_);
    lv_obj_set_width(status_, mini_layout::kWifiStatusW);
    lv_label_set_long_mode(status_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(status_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(status_, lv_color_hex(kGray), 0);
    list_ = lv_obj_create(list_view_);
    lv_obj_remove_style_all(list_);
    lv_obj_set_width(list_, LV_PCT(100));
    lv_obj_set_flex_grow(list_, 1);
    lv_obj_set_flex_flow(list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list_, 8, 0);
    lv_obj_add_flag(list_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list_, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_t* row = ButtonRow(list_view_);
    lv_obj_t* close = Button(row, "Close", 0x555555);
    lv_obj_add_event_cb(close, [](lv_event_t* e) { static_cast<MiniWifi*>(lv_event_get_user_data(e))->DoClose(); },
                        LV_EVENT_CLICKED, this);

    // ---- The keyboard ----
    keys_view_ = MakeView(panel_, mini_layout::kWifiKeysPad, mini_layout::kWifiKeysTop);
    hint_ = lv_label_create(keys_view_);
    lv_obj_set_width(hint_, mini_layout::kWifiHintW);
    lv_label_set_long_mode(hint_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(hint_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(hint_, lv_color_hex(kAmber), 0);
    lv_obj_t* box = Plain(keys_view_);
    lv_obj_set_size(box, mini_layout::kWifiFieldW, 54);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x1C1C1C), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(box, 14, 0);
    field_ = lv_label_create(box);
    lv_label_set_long_mode(field_, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(field_, LV_PCT(100));
    lv_obj_align(field_, LV_ALIGN_LEFT_MID, 0, 0);
    matrix_ = lv_buttonmatrix_create(keys_view_);
    lv_obj_set_width(matrix_, mini_layout::kWifiKeysW);
    lv_obj_set_flex_grow(matrix_, 1);
    lv_obj_set_style_bg_opa(matrix_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(matrix_, 0, 0);
    lv_obj_set_style_pad_all(matrix_, 0, 0);
    lv_obj_set_style_pad_row(matrix_, mini_layout::kWifiKeyGapY, 0);
    lv_obj_set_style_pad_column(matrix_, mini_layout::kWifiKeyGapX, 0);
    lv_obj_set_style_bg_color(matrix_, lv_color_hex(kKey), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(matrix_, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_radius(matrix_, 10, LV_PART_ITEMS);
    lv_obj_set_style_border_width(matrix_, 0, LV_PART_ITEMS);
    lv_obj_set_style_shadow_width(matrix_, 0, LV_PART_ITEMS);
    lv_obj_set_style_text_color(matrix_, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(matrix_, lv_color_hex(kAmber), kPressedKey);
    lv_obj_set_style_text_color(matrix_, lv_color_black(), kPressedKey);
    lv_obj_add_event_cb(matrix_, [](lv_event_t* e) {
        auto self = static_cast<MiniWifi*>(lv_event_get_user_data(e));
        lv_obj_t* m = static_cast<lv_obj_t*>(lv_event_get_target(e));
        uint32_t id = lv_buttonmatrix_get_selected_button(m);
        if (id == LV_BUTTONMATRIX_BUTTON_NONE) {
            return;
        }
        const char* text = lv_buttonmatrix_get_button_text(m, id);
        if (text != nullptr) {
            self->OnKey(text);
        }
    }, LV_EVENT_VALUE_CHANGED, this);
    row = ButtonRow(keys_view_);
    lv_obj_t* back = Button(row, "Back", 0x555555);
    lv_obj_add_event_cb(back, [](lv_event_t* e) {
        auto self = static_cast<MiniWifi*>(lv_event_get_user_data(e));
        if (self->dictate_ != kNoDictate) {
            if (self->hooks_.listen_stop) self->hooks_.listen_stop();
            self->EndDictate("");
        }
        if (self->asking_) {
            return self->FinishPrompt(kAnswerNo);
        }
        self->password_.clear();
        self->Show(kList);
    }, LV_EVENT_CLICKED, this);
    mic_ = Button(row, "Say it", 0x2B5EA8, &mic_label_);
    lv_obj_add_event_cb(mic_, [](lv_event_t* e) { static_cast<MiniWifi*>(lv_event_get_user_data(e))->OnMic(); },
                        LV_EVENT_CLICKED, this);
    join_ = Button(row, "Join", kGreen, &join_label_);
    lv_obj_add_event_cb(join_, [](lv_event_t* e) {
        auto self = static_cast<MiniWifi*>(lv_event_get_user_data(e));
        if (self->asking_) {
            if (!self->password_.empty()) self->FinishPrompt(kAnswerYes);
            return;
        }
        if (self->password_.size() >= kMinPassword && self->dictate_ == kNoDictate) {
            self->Join(self->target_, self->password_);
        }
    }, LV_EVENT_CLICKED, this);

    // ---- A question, or a message ----
    ask_view_ = MakeView(panel_, mini_layout::kWifiAskPad);
    lv_obj_set_flex_align(ask_view_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(ask_view_, 30, 0);
    ask_text_ = lv_label_create(ask_view_);
    lv_obj_set_width(ask_text_, LV_PCT(100));
    lv_label_set_long_mode(ask_text_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(ask_text_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(ask_text_, lv_color_white(), 0);
    row = ButtonRow(ask_view_);
    lv_obj_set_style_pad_hor(row, 0, 0);
    ask_no_ = Button(row, "No", 0x555555);
    ask_yes_ = Button(row, "Yes", kGreen, &ask_yes_label_);
    lv_obj_add_event_cb(ask_no_, [](lv_event_t* e) { static_cast<MiniWifi*>(lv_event_get_user_data(e))->OnAsk(false); },
                        LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(ask_yes_, [](lv_event_t* e) { static_cast<MiniWifi*>(lv_event_get_user_data(e))->OnAsk(true); },
                        LV_EVENT_CLICKED, this);

    // ---- A prompt from another part of the Mini: words, a small line, a large line, and two buttons, one above
    // the other so that long words fit on the narrow screen too ----
    prompt_view_ = MakeView(panel_, mini_layout::kWifiAskPad);
    lv_obj_set_flex_align(prompt_view_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(prompt_view_, 12, 0);
    lv_obj_set_style_pad_bottom(prompt_view_, 24, 0);
    prompt_text_ = lv_label_create(prompt_view_);
    lv_obj_set_width(prompt_text_, LV_PCT(100));
    lv_label_set_long_mode(prompt_text_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(prompt_text_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(prompt_text_, lv_color_white(), 0);
    prompt_small_ = lv_label_create(prompt_view_);
    lv_obj_set_width(prompt_small_, LV_PCT(100));
    lv_label_set_long_mode(prompt_small_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(prompt_small_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(prompt_small_, lv_color_hex(kGray), 0);
    lv_obj_set_style_text_font(prompt_small_, &lv_font_montserrat_14, 0);
    prompt_big_ = lv_label_create(prompt_view_);  // the screen's own font is its largest
    lv_obj_set_style_text_color(prompt_big_, lv_color_hex(kAmber), 0);
    prompt_yes_ = Button(prompt_view_, "", kGreen, &prompt_yes_label_);
    prompt_no_ = Button(prompt_view_, "", 0x555555, &prompt_no_label_);
    for (lv_obj_t* b : {prompt_yes_, prompt_no_}) {
        lv_obj_set_flex_grow(b, 0);
        lv_obj_set_width(b, LV_PCT(100));
    }
    lv_obj_add_event_cb(prompt_yes_, [](lv_event_t* e) { static_cast<MiniWifi*>(lv_event_get_user_data(e))->FinishPrompt(kAnswerYes); },
                        LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(prompt_no_, [](lv_event_t* e) { static_cast<MiniWifi*>(lv_event_get_user_data(e))->FinishPrompt(kAnswerNo); },
                        LV_EVENT_CLICKED, this);

    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    timer_ = lv_timer_create([](lv_timer_t* t) { static_cast<MiniWifi*>(lv_timer_get_user_data(t))->Tick(); }, kTickMs, this);
}

// ---------- From any task ----------

void MiniWifi::Open(const std::string& note, bool by_itself) {
    std::lock_guard<std::mutex> lock(inbox_.mutex);
    inbox_.want_open = true;
    inbox_.want_close = false;
    inbox_.note = note;
    inbox_.by_itself = by_itself;
}

void MiniWifi::Close() {
    std::lock_guard<std::mutex> lock(inbox_.mutex);
    inbox_.want_close = true;
    inbox_.want_open = false;
}

void MiniWifi::OnConnected(const std::string& ssid) {
    std::lock_guard<std::mutex> lock(inbox_.mutex);
    inbox_.connected = true;
    inbox_.connected_ssid = ssid;
    inbox_.failed = false;
}

void MiniWifi::OnConnectFailed(const std::string& ssid, int reason, bool chosen) {
    std::lock_guard<std::mutex> lock(inbox_.mutex);
    inbox_.failed = true;
    inbox_.failed_ssid = ssid;
    inbox_.failed_reason = reason;
    inbox_.failed_chosen = chosen;
}

void MiniWifi::AskFor(const Prompt& prompt, PromptDone done) {
    std::lock_guard<std::mutex> lock(inbox_.mutex);
    inbox_.prompt = prompt;
    inbox_.prompt_done = std::move(done);
    inbox_.have_prompt = true;
    inbox_.end_prompt = false;
}

void MiniWifi::EndAsking() {
    std::lock_guard<std::mutex> lock(inbox_.mutex);
    inbox_.have_prompt = false;
    inbox_.prompt_done = nullptr;
    inbox_.end_prompt = true;
}

void MiniWifi::OnDictateReady() {
    std::lock_guard<std::mutex> lock(inbox_.mutex);
    inbox_.dictate_ready = true;
}

void MiniWifi::OnDictated(const std::string& text, const std::string& error) {
    std::lock_guard<std::mutex> lock(inbox_.mutex);
    inbox_.dictated = true;
    inbox_.dictated_text = text.substr(0, kMaxPassword);
    inbox_.dictated_error = error.substr(0, 80);
}

void MiniWifi::OnMuted() {
    std::lock_guard<std::mutex> lock(inbox_.mutex);
    inbox_.muted = true;
}

// ---------- On the LVGL task, with the display lock held ----------

void MiniWifi::Tick() {
    bool want_open, want_close, by_itself, have_scan, connected, failed, failed_chosen, dictate_ready, dictated;
    bool have_prompt, end_prompt, muted;
    Prompt prompt;
    PromptDone prompt_done;
    std::string note, connected_ssid, failed_ssid, dictated_text, dictated_error;
    int failed_reason;
    std::vector<WifiScanEntry> scan;
    {
        std::lock_guard<std::mutex> lock(inbox_.mutex);
        want_open = inbox_.want_open; want_close = inbox_.want_close; by_itself = inbox_.by_itself;
        note.swap(inbox_.note);
        have_scan = inbox_.have_scan; scan.swap(inbox_.scan);
        connected = inbox_.connected; connected_ssid.swap(inbox_.connected_ssid);
        failed = inbox_.failed; failed_chosen = inbox_.failed_chosen; failed_ssid.swap(inbox_.failed_ssid);
        failed_reason = inbox_.failed_reason;
        dictate_ready = inbox_.dictate_ready; dictated = inbox_.dictated;
        dictated_text.swap(inbox_.dictated_text); dictated_error.swap(inbox_.dictated_error);
        inbox_.want_open = inbox_.want_close = inbox_.have_scan = inbox_.connected = inbox_.failed = false;
        muted = inbox_.muted;
        inbox_.dictate_ready = inbox_.dictated = inbox_.muted = false;
        have_prompt = inbox_.have_prompt; end_prompt = inbox_.end_prompt;
        if (have_prompt) {
            prompt = inbox_.prompt;
            prompt_done = std::move(inbox_.prompt_done);
            inbox_.prompt_done = nullptr;
        }
        inbox_.have_prompt = inbox_.end_prompt = false;
    }
    if (end_prompt && asking_) {
        prompt_done_ = nullptr;  // whoever asked has ended it: no answer is wanted
        DoClose();
    }
    if (have_prompt) {
        if (dictate_ != kNoDictate) {
            if (hooks_.listen_stop) hooks_.listen_stop();
            EndDictate("");
        }
        if (!open_) {
            open_ = true;
            by_itself_ = false;
            close_at_ms_ = 0;
            lv_obj_remove_flag(panel_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(panel_);
        }
        close_at_ms_ = 0;
        asking_ = true;
        prompt_ = prompt;
        prompt_done_ = std::move(prompt_done);
        prompt_since_ms_ = NowMs();
        ShowPrompt();
        if (hooks_.busy) hooks_.busy();
    }
    (void)failed_chosen;
    if (want_close && open_) {
        DoClose();
    }
    if (want_open) {
        // Opening by itself never takes over a screen somebody is already using.
        if (asking_) {
            // a prompt has the screen: it stays
        } else if (!open_) {
            DoOpen(note, by_itself);
        } else if (!by_itself && view_ == kList) {
            list_note_ = note;
        }
    }
    if (!open_) {
        return;
    }
    int64_t now = NowMs();
    if (have_scan) {
        found_.swap(scan);
        rows_stale_ = true;
    }
    if (connected) {
        if (view_ == kJoining && connected_ssid == target_.ssid) {
            ShowAsk(kAskNone, "Connected to " + connected_ssid + ".", nullptr);
            close_at_ms_ = now + kDoneShowMs;
        } else if (by_itself_ && view_ == kList) {
            DoClose();  // it opened because no known network was near, and now one is
            return;
        } else {
            rows_stale_ = true;
        }
    }
    if (failed) {
        if (view_ == kJoining && failed_ssid == target_.ssid) {
            if (WifiStation::IsPasswordReason(failed_reason) && !target_.open) {
                ShowKeys(target_, "Wrong password");
            } else {
                list_note_ = (failed_reason == WIFI_REASON_NO_AP_FOUND ? "I could not find " : "I could not join ") + failed_ssid + ".";
                Show(kList);
            }
        } else {
            rows_stale_ = true;
        }
    }
    if (muted && dictate_ != kNoDictate) {
        // Ears went off while a password was being heard. The board has already shut the microphone.
        if (hooks_.listen_stop) hooks_.listen_stop();
        EndDictate("Taco's ears are off");
        dictate_ready = dictated = false;
    }
    if (dictate_ready && dictate_ == kDictateStarting) {
        dictate_ = kDictateListening;
        dictate_since_ms_ = now;
        lv_label_set_text(mic_label_, "Done");
        lv_obj_remove_state(mic_, LV_STATE_DISABLED);
        Hint("Spell it, then press Done");
    }
    if (dictated && dictate_ != kNoDictate) {
        if (dictate_ == kDictateListening && hooks_.listen_stop) {
            hooks_.listen_stop();  // the server ended it by itself
        }
        // Only characters a Wi-Fi password can hold are taken, whatever the server sent.
        std::erase_if(dictated_text, [](unsigned char ch) { return ch < 0x20 || ch > 0x7e; });
        if (!dictated_text.empty()) {
            password_ += dictated_text;
            if (password_.size() > kMaxPassword) {
                password_.resize(kMaxPassword);
            }
            DrawField();
            EndDictate("Check it, then press Join");
        } else {
            EndDictate(dictated_error.empty() ? "I did not catch that" : dictated_error);
        }
    }

    // Things that have waited too long.
    if (view_ == kJoining && close_at_ms_ == 0 && now - joining_since_ms_ > kJoinTimeoutMs) {
        list_note_ = "I could not join " + target_.ssid + ".";
        Show(kList);
    }
    if (close_at_ms_ != 0 && now >= close_at_ms_) {
        DoClose();
        return;
    }
    // Left alone, a screen someone opened closes by itself: a half-typed password is not left showing, and the
    // radio stops scanning. One that opened because there is no network stays, since it is the only way back online.
    // A prompt waiting for an answer closes the same way, and whoever asked hears that nobody answered. One that
    // has its answer ("One moment...") waits for the next word from whoever asked, but not for ever.
    if (asking_ && !prompt_done_) {
        if (now - prompt_since_ms_ > kPromptWorkMs) {
            DoClose();
            return;
        }
    } else if (!by_itself_ && dictate_ == kNoDictate && view_ != kJoining && lv_display_get_inactive_time(nullptr) > kLeftAloneMs) {
        DoClose();
        return;
    }
    if (dictate_ == kDictateStarting && now - dictate_since_ms_ > kReadyTimeoutMs) {
        if (hooks_.listen_stop) hooks_.listen_stop();
        EndDictate("Can't listen right now");
    } else if (dictate_ == kDictateListening && now - dictate_since_ms_ > kSpeakTimeoutMs) {
        if (hooks_.listen_stop) hooks_.listen_stop();
        dictate_ = kDictateWaiting;
        dictate_since_ms_ = now;
        Hint("Thinking...");
    } else if (dictate_ == kDictateWaiting && now - dictate_since_ms_ > kAnswerTimeoutMs) {
        EndDictate("I did not catch that");
    }

    if (view_ == kList) {
        if (now - last_scan_ms_ > kScanEveryMs) {
            RequestScan();
        }
        // The list is not redrawn under a finger: a row that moves as it is pressed joins the wrong network.
        if (rows_stale_ && lv_display_get_inactive_time(nullptr) > kQuietTouchMs) {
            DrawList();
        }
    }
}

void MiniWifi::DoOpen(const std::string& note, bool by_itself) {
    open_ = true;
    by_itself_ = by_itself;
    list_note_ = note;
    password_.clear();
    close_at_ms_ = 0;
    found_.clear();
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(panel_);
    Show(kList);
    RequestScan();
    if (hooks_.busy) hooks_.busy();
}

void MiniWifi::DoClose() {
    if (dictate_ != kNoDictate) {
        if (hooks_.listen_stop) hooks_.listen_stop();
        EndDictate("");
    }
    open_ = false;
    close_at_ms_ = 0;
    // The password goes with the screen. It lives on only where the network accepted it.
    std::fill(password_.begin(), password_.end(), '\0');
    password_.clear();
    target_ = Row();
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_HIDDEN);
    if (asking_) {
        asking_ = false;
        PromptDone done = std::move(prompt_done_);
        prompt_done_ = nullptr;
        if (done) done(kAnswerGone, "");
    }
}

// Puts the prompt on the screen.
void MiniWifi::ShowPrompt() {
    if (prompt_.kind == Prompt::kText) {
        target_ = Row();
        password_.clear();
        SetPage(kLower);
        lv_obj_add_flag(mic_, LV_OBJ_FLAG_HIDDEN);  // nothing typed for a sign-in page is ever sent to the server
        lv_label_set_text(join_label_, "OK");
        Show(kPromptKeys);
        DrawField();
        Hint("");
        return;
    }
    lv_label_set_text(prompt_text_, prompt_.message.c_str());
    lv_label_set_text(prompt_small_, prompt_.small.c_str());
    lv_label_set_text(prompt_big_, prompt_.big.c_str());
    lv_label_set_text(prompt_yes_label_, prompt_.yes.c_str());
    lv_label_set_text(prompt_no_label_, prompt_.no.c_str());
    auto show = [](lv_obj_t* o, bool on) {
        if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    };
    const bool choice = prompt_.kind == Prompt::kChoice;
    show(prompt_small_, choice && !prompt_.small.empty());
    show(prompt_big_, choice && !prompt_.big.empty());
    show(prompt_yes_, choice && !prompt_.yes.empty());
    show(prompt_no_, choice && !prompt_.no.empty());
    Show(kPrompt);
}

// An answer was given. The screen stays, saying "One moment...", until whoever asked says what comes next.
void MiniWifi::FinishPrompt(Answer answer) {
    if (hooks_.busy) hooks_.busy();
    PromptDone done = std::move(prompt_done_);
    prompt_done_ = nullptr;
    if (!done) {
        return;
    }
    std::string text = prompt_.kind == Prompt::kText && answer == kAnswerYes ? password_ : "";
    std::fill(password_.begin(), password_.end(), '\0');
    password_.clear();
    prompt_ = Prompt();
    prompt_.message = "One moment...";
    prompt_since_ms_ = NowMs();
    ShowPrompt();
    done(answer, text);
    std::fill(text.begin(), text.end(), '\0');
}

void MiniWifi::Show(View view) {
    view_ = view;
    for (lv_obj_t* v : {list_view_, keys_view_, ask_view_, prompt_view_}) {
        lv_obj_add_flag(v, LV_OBJ_FLAG_HIDDEN);
    }
    if (view == kList) {
        lv_obj_remove_flag(list_view_, LV_OBJ_FLAG_HIDDEN);
        DrawList();
    } else if (view == kKeys || view == kPromptKeys) {
        lv_obj_remove_flag(keys_view_, LV_OBJ_FLAG_HIDDEN);
    } else if (view == kPrompt) {
        lv_obj_remove_flag(prompt_view_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(ask_view_, LV_OBJ_FLAG_HIDDEN);
    }
}

void MiniWifi::RequestScan() {
    last_scan_ms_ = NowMs();
    WifiManager::GetInstance().ScanNetworks([this](const std::vector<WifiScanEntry>& entries) {
        std::lock_guard<std::mutex> lock(inbox_.mutex);
        inbox_.scan = entries;
        inbox_.have_scan = true;
    });
}

void MiniWifi::BuildRows() {
    auto& wifi = WifiManager::GetInstance();
    auto saved = SsidManager::GetInstance().GetSsidList();
    auto needs = wifi.GetAuthFailed();
    std::string current = wifi.IsConnected() ? wifi.GetSsid() : "";
    rows_.clear();
    auto fill = [&](Row& row) {
        row.saved = std::any_of(saved.begin(), saved.end(), [&](const SsidItem& s) { return s.ssid == row.ssid; });
        row.current = !current.empty() && row.ssid == current;
        row.needs_password = row.saved && std::find(needs.begin(), needs.end(), row.ssid) != needs.end();
    };
    for (const auto& f : found_) {
        if (rows_.size() >= 24) {
            break;
        }
        Row row;
        row.ssid = f.ssid; row.open = f.open; row.rssi = f.rssi; row.channel = f.channel; row.near = true;
        fill(row);
        rows_.push_back(row);
    }
    // The network in use, then the saved ones, then the rest. Each group keeps the strongest first.
    std::stable_sort(rows_.begin(), rows_.end(), [](const Row& a, const Row& b) {
        int ra = a.current ? 0 : a.saved ? 1 : 2, rb = b.current ? 0 : b.saved ? 1 : 2;
        return ra < rb;
    });
    // Saved networks that are not near are listed last, so they can still be forgotten.
    for (const auto& s : saved) {
        if (std::none_of(rows_.begin(), rows_.end(), [&](const Row& r) { return r.ssid == s.ssid; })) {
            Row row;
            row.ssid = s.ssid;
            fill(row);
            rows_.push_back(row);
        }
    }
}

void MiniWifi::DrawList() {
    rows_stale_ = false;
    BuildRows();
    auto& wifi = WifiManager::GetInstance();
    std::string status = list_note_;
    if (status.empty()) {
        auto it = std::find_if(rows_.begin(), rows_.end(), [](const Row& r) { return r.needs_password && r.near; });
        if (wifi.IsConnected()) {
            status = "On " + wifi.GetSsid();
        } else if (it != rows_.end()) {
            status = it->ssid + " needs its password";
        } else {
            status = rows_.empty() ? "Looking for networks..." : "Pick a network";
        }
    }
    lv_label_set_text(status_, status.c_str());

    int32_t scroll = lv_obj_get_scroll_y(list_);
    lv_obj_clean(list_);
    for (size_t i = 0; i < rows_.size(); i++) {
        const Row& r = rows_[i];
        lv_obj_t* b = lv_button_create(list_);
        lv_obj_set_size(b, LV_PCT(100), 64);
        lv_obj_set_style_radius(b, 14, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(kRow), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_set_style_pad_hor(b, 16, 0);
        lv_obj_set_style_border_width(b, r.saved ? 2 : 0, 0);
        lv_obj_set_style_border_color(b, lv_color_hex(r.needs_password ? kAmber : kGreen), 0);
        lv_obj_set_user_data(b, reinterpret_cast<void*>(i));
        lv_obj_t* name = lv_label_create(b);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_width(name, mini_layout::kWifiNameW);
        lv_label_set_text(name, r.ssid.c_str());
        lv_obj_set_style_text_color(name, r.near ? lv_color_white() : lv_color_hex(kGray), 0);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_t* icons = lv_label_create(b);
        lv_obj_set_style_text_font(icons, &BUILTIN_ICON_FONT, 0);
        lv_obj_set_style_text_color(icons, lv_color_hex(r.current ? kGreen : 0xCCCCCC), 0);
        std::string text;
        if (r.near) {
            if (r.current) text += MATERIAL_SYMBOLS_CHECK;
            if (!r.open) text += MATERIAL_SYMBOLS_LOCK;
            text += r.rssi >= -65 ? MATERIAL_SYMBOLS_WIFI : r.rssi >= -75 ? MATERIAL_SYMBOLS_WIFI_2_BAR : MATERIAL_SYMBOLS_WIFI_1_BAR;
        }
        lv_label_set_text(icons, text.c_str());
        lv_obj_align(icons, LV_ALIGN_RIGHT_MID, 0, 0);
        auto on = [](lv_event_t* e) {
            auto self = static_cast<MiniWifi*>(lv_event_get_user_data(e));
            auto index = reinterpret_cast<size_t>(lv_obj_get_user_data(static_cast<lv_obj_t*>(lv_event_get_target(e))));
            self->OnRow(index, lv_event_get_code(e) == LV_EVENT_LONG_PRESSED);
        };
        lv_obj_add_event_cb(b, on, LV_EVENT_SHORT_CLICKED, this);
        lv_obj_add_event_cb(b, on, LV_EVENT_LONG_PRESSED, this);
    }
    lv_obj_update_layout(list_);
    lv_obj_scroll_to_y(list_, scroll, LV_ANIM_OFF);
}

void MiniWifi::OnRow(size_t index, bool long_press) {
    if (index >= rows_.size()) {
        return;
    }
    if (hooks_.busy) hooks_.busy();
    Row row = rows_[index];
    list_note_.clear();
    if (long_press) {
        if (row.saved) {
            target_ = row;
            ShowAsk(kAskForget, "Forget " + row.ssid + "? The Mini will not join it again until its password is put in.", "Forget");
        }
        return;
    }
    if (row.current) {
        lv_label_set_text(status_, ("On " + row.ssid).c_str());
    } else if (!row.near) {
        lv_label_set_text(status_, (row.ssid + " is not near right now").c_str());
    } else if (row.saved && !row.needs_password) {
        std::string password;
        for (const auto& s : SsidManager::GetInstance().GetSsidList()) {
            if (s.ssid == row.ssid) {
                password = s.password;
            }
        }
        Join(row, password);
    } else if (row.open) {
        target_ = row;
        ShowAsk(kAskOpen, row.ssid + " has no password, so anyone near can use it. Join it?", "Join");
    } else {
        ShowKeys(row, row.needs_password ? "Saved password failed" : "");
    }
}

void MiniWifi::ShowKeys(const Row& row, const std::string& note) {
    if (target_.ssid != row.ssid) {
        password_.clear();
    }
    target_ = row;
    SetPage(kLower);
    lv_obj_remove_flag(mic_, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(join_label_, "Join");
    DrawField();
    Show(kKeys);
    Hint(note);
}

void MiniWifi::Hint(const std::string& text) {
    if (asking_) {
        lv_label_set_text(hint_, text.empty() ? prompt_.message.c_str() : text.c_str());
        return;
    }
    lv_label_set_text(hint_, text.empty() ? ("Password for " + target_.ssid).c_str() : text.c_str());
}

void MiniWifi::SetPage(Page page) {
    page_ = page;
    const char* const* map = page == kLower ? kLowerMap : page == kUpper ? kUpperMap : page == kNumbers ? kNumberMap : kSymbolMap;
    lv_buttonmatrix_set_map(matrix_, map);
    lv_buttonmatrix_set_ctrl_map(matrix_, page == kLower || page == kUpper ? kLetterCtrl : kOtherCtrl);
    if (mini_layout::kWifiKeysOnLift) {
        // Small keys: a key counts when the finger lifts, not when it lands, and sliding off it cancels. A
        // one-character key also grows upward while it is held, so its character shows above the finger.
        // Del stays as it was, so holding it still repeats without one more delete at the end.
        uint32_t key = 0;  // the map also holds the line breaks, which are not keys
        for (uint32_t i = 0; map[i][0] != '\0'; i++) {
            if (strcmp(map[i], "\n") == 0) {
                continue;
            }
            if (strcmp(map[i], "Del") != 0) {
                lv_buttonmatrix_set_button_ctrl(matrix_, key, map[i][1] == '\0' ? LV_BUTTONMATRIX_CTRL_POPOVER
                                                                                 : LV_BUTTONMATRIX_CTRL_CLICK_TRIG);
            }
            key++;
        }
    }
}

void MiniWifi::OnKey(const char* text) {
    if (hooks_.busy) hooks_.busy();
    if (dictate_ != kNoDictate) {
        return;  // the keys rest while the Mini listens
    }
    if (strcmp(text, "ABC") == 0) return SetPage(kUpper);
    if (strcmp(text, "abc") == 0) return SetPage(kLower);
    if (strcmp(text, "123") == 0) return SetPage(kNumbers);
    if (strcmp(text, "~[<") == 0) return SetPage(kSymbols);
    if (strcmp(text, "Del") == 0) {
        if (!password_.empty()) {
            password_.pop_back();
        }
    } else if (password_.size() < (asking_ ? prompt_.max : kMaxPassword)) {
        password_ += strcmp(text, "space") == 0 ? " " : text;
    }
    DrawField();
    Hint("");
    if (page_ == kUpper && strlen(text) == 1) {
        SetPage(kLower);  // one capital, then back, the way a phone does it
    }
}

void MiniWifi::DrawField() {
    // The password shows as it is typed: on keys this small that is the only way to get it right.
    // The end is what matters, so a long one shows its last part.
    constexpr size_t kShown = mini_layout::kWifiFieldChars;
    if (password_.empty()) {
        lv_label_set_text(field_, asking_ ? "Type here" : "Type the password");
        lv_obj_set_style_text_color(field_, lv_color_hex(0x666666), 0);
    } else {
        std::string shown = password_.size() > kShown ? "..." + password_.substr(password_.size() - (kShown - 3)) : password_;
        lv_label_set_text(field_, shown.c_str());
        lv_obj_set_style_text_color(field_, lv_color_white(), 0);
    }
    if (password_.size() >= (asking_ ? 1 : kMinPassword)) {
        lv_obj_remove_state(join_, LV_STATE_DISABLED);
    } else {
        lv_obj_add_state(join_, LV_STATE_DISABLED);
    }
}

void MiniWifi::Join(const Row& row, const std::string& password) {
    target_ = row;
    if (hooks_.busy) hooks_.busy();
    if (!WifiManager::GetInstance().ConnectTo(row.ssid, password, row.channel)) {
        list_note_ = "Wi-Fi is not ready";
        Show(kList);
        return;
    }
    ShowAsk(kAskNone, "Joining " + row.ssid + "...", nullptr);
    view_ = kJoining;
    joining_since_ms_ = NowMs();
    close_at_ms_ = 0;
}

// With no "yes" label it is a message: both buttons are hidden.
void MiniWifi::ShowAsk(Ask ask, const std::string& message, const char* yes) {
    ask_ = ask;
    lv_label_set_text(ask_text_, message.c_str());
    for (lv_obj_t* b : {ask_no_, ask_yes_}) {
        if (yes != nullptr) {
            lv_obj_remove_flag(b, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(b, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (yes != nullptr) {
        lv_label_set_text(ask_yes_label_, yes);
    }
    Show(kAsk);
}

void MiniWifi::OnAsk(bool yes) {
    if (hooks_.busy) hooks_.busy();
    Ask ask = ask_;
    ask_ = kAskNone;
    if (!yes) {
        return Show(kList);
    }
    if (ask == kAskForget) {
        SsidManager::GetInstance().RemoveSsid(target_.ssid);
        MiniPortal::Forget(target_.ssid);  // and the tap on its sign-in page, if it had one
        list_note_ = "Forgot " + target_.ssid;
        return Show(kList);
    }
    if (ask == kAskOpen) {
        return Join(target_, "");
    }
    Show(kList);
}

void MiniWifi::OnMic() {
    if (hooks_.busy) hooks_.busy();
    if (dictate_ == kNoDictate) {
        // Ears off: the microphone stays shut here too, and the screen says why.
        if (hooks_.muted && hooks_.muted()) {
            Hint("Taco's ears are off");
            return;
        }
        if (!hooks_.listen_start || !hooks_.listen_start()) {
            Hint("Go online to use this");
            return;
        }
        dictate_ = kDictateStarting;
        dictate_since_ms_ = NowMs();
        lv_label_set_text(mic_label_, "Wait");
        lv_obj_add_state(mic_, LV_STATE_DISABLED);
        Hint("Getting ready...");
    } else if (dictate_ == kDictateListening) {
        if (hooks_.listen_stop) hooks_.listen_stop();
        dictate_ = kDictateWaiting;
        dictate_since_ms_ = NowMs();
        lv_label_set_text(mic_label_, "Wait");
        lv_obj_add_state(mic_, LV_STATE_DISABLED);
        Hint("Thinking...");
    }
}

void MiniWifi::EndDictate(const std::string& note) {
    dictate_ = kNoDictate;
    lv_label_set_text(mic_label_, "Say it");
    lv_obj_remove_state(mic_, LV_STATE_DISABLED);
    Hint(note);
}
