// Mini Taco: the Wi-Fi screen. A list of the networks in range, a keyboard for a password, and a button to say
// the password instead of typing it.
//
// It opens when the Wi-Fi icon is tapped, and by itself when no saved network answers. Tapping a saved network
// joins it. Tapping a new one asks for its password. A long press on a saved one offers to forget it.
// A password is saved only after the network has let the Mini in, so a wrong one never replaces a good one.
// Saved passwords are never shown.
//
// Saying a password needs the server, so it only works while the Mini is online on some other network.
// The server sends back the characters it heard; they go into the box to be checked and fixed by hand.
//
// Everything that touches LVGL runs on the LVGL task. Other tasks leave what they have in the inbox, and a timer
// on the LVGL task picks it up, so no other task ever waits for the display lock.
// Status: builds. Never run on the board.
#ifndef MINI_WIFI_H
#define MINI_WIFI_H

#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <lvgl.h>
#include <wifi_station.h>

#include "display/display.h"

class MiniWifi {
public:
    struct Hooks {
        std::function<void()> busy;           // someone is using the screen: keep it lit
        std::function<bool()> muted;          // ears off: the microphone must not open, so no spoken password
        std::function<bool()> listen_start;   // start listening for a spoken password; false when the Mini cannot
        std::function<void()> listen_stop;
    };
    static constexpr size_t kMaxPassword = 63;
    static constexpr size_t kMinPassword = 8;

    // Call once after the display's own screen is built.
    void Begin(Display* display, Hooks hooks);
    // Any task.
    void Open(const std::string& note = "", bool by_itself = false);
    void Close();
    bool IsOpen() const { return open_; }
    // True from the press of the microphone button until the answer is in, so the board keeps telling the server.
    bool Dictating() const { return dictate_ != kNoDictate; }

    // Any task: what happened elsewhere.
    void OnConnected(const std::string& ssid);
    void OnConnectFailed(const std::string& ssid, int reason, bool chosen);
    void OnDictateReady();
    void OnDictated(const std::string& text, const std::string& error);
    // Any task. Ears went off: a spoken password that was being heard ends now.
    void OnMuted();

    // A question, a message, or a box to type in, shown on this screen for another part of the Mini: the helper
    // for Wi-Fi sign-in pages (mini_portal). It uses this screen's keyboard and buttons, so it fits both boards.
    struct Prompt {
        enum Kind { kChoice, kText, kNote } kind = kNote;
        std::string message;     // the words. For kText, the line over the box.
        std::string small, big;  // kChoice: a small gray line, and a line in large type, under the message
        std::string yes, no;     // kChoice: the two buttons, "yes" on top
        size_t max = 96;         // kText: the most characters
    };
    enum Answer { kAnswerYes, kAnswerNo, kAnswerGone };  // Gone: the screen closed with no answer
    using PromptDone = std::function<void(Answer answer, const std::string& text)>;
    // Any task. done is called once, on the LVGL task. After an answer the screen shows "One moment..." until
    // the next AskFor or EndAsking.
    void AskFor(const Prompt& prompt, PromptDone done);
    void EndAsking();
    bool Asking() const { return asking_; }

private:
    enum View { kList, kKeys, kJoining, kAsk, kPrompt, kPromptKeys };
    enum Ask { kAskNone, kAskForget, kAskOpen };
    enum Page { kLower, kUpper, kNumbers, kSymbols };
    enum Dictate { kNoDictate, kDictateStarting, kDictateListening, kDictateWaiting };
    struct Row {
        std::string ssid;
        bool open = false, saved = false, current = false, needs_password = false, near = false;
        int8_t rssi = 0;
        uint8_t channel = 0;
    };
    struct Inbox {
        std::mutex mutex;
        bool want_open = false, want_close = false, by_itself = false;
        std::string note;
        bool have_scan = false;
        std::vector<WifiScanEntry> scan;
        bool connected = false;
        std::string connected_ssid;
        bool failed = false, failed_chosen = false;
        std::string failed_ssid;
        int failed_reason = 0;
        bool dictate_ready = false, dictated = false, muted = false;
        std::string dictated_text, dictated_error;
        bool have_prompt = false, end_prompt = false;
        Prompt prompt;
        PromptDone prompt_done;
    };

    void Tick();
    void DoOpen(const std::string& note, bool by_itself);
    void DoClose();
    void Show(View view);
    void RequestScan();
    void BuildRows();
    void DrawList();
    void OnRow(size_t index, bool long_press);
    void ShowKeys(const Row& row, const std::string& note);
    void SetPage(Page page);
    void OnKey(const char* text);
    void DrawField();
    void Join(const Row& row, const std::string& password);
    void ShowAsk(Ask ask, const std::string& message, const char* yes);
    void OnAsk(bool yes);
    void OnMic();
    void EndDictate(const std::string& note);
    void Hint(const std::string& text);
    void ShowPrompt();
    void FinishPrompt(Answer answer);
    int64_t NowMs() const;

    Display* display_ = nullptr;
    Hooks hooks_;
    Inbox inbox_;
    volatile bool open_ = false;
    volatile Dictate dictate_ = kNoDictate;
    volatile bool asking_ = false;  // a prompt has the screen
    Prompt prompt_;
    PromptDone prompt_done_;        // empty once it is answered
    int64_t prompt_since_ms_ = 0;
    bool by_itself_ = false;
    View view_ = kList;
    Ask ask_ = kAskNone;
    Page page_ = kLower;
    std::vector<WifiScanEntry> found_;
    std::vector<Row> rows_;
    bool rows_stale_ = false;
    Row target_;              // the network a password is being typed for, or that is being joined
    std::string password_;
    std::string list_note_;
    int64_t last_scan_ms_ = 0, joining_since_ms_ = 0, dictate_since_ms_ = 0, close_at_ms_ = 0;

    lv_obj_t* panel_ = nullptr;
    lv_obj_t* list_view_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* keys_view_ = nullptr;
    lv_obj_t* hint_ = nullptr;
    lv_obj_t* field_ = nullptr;
    lv_obj_t* matrix_ = nullptr;
    lv_obj_t* mic_ = nullptr;
    lv_obj_t* mic_label_ = nullptr;
    lv_obj_t* join_ = nullptr;
    lv_obj_t* ask_view_ = nullptr;
    lv_obj_t* ask_text_ = nullptr;
    lv_obj_t* ask_no_ = nullptr;
    lv_obj_t* ask_yes_ = nullptr;
    lv_obj_t* ask_yes_label_ = nullptr;
    lv_obj_t* join_label_ = nullptr;
    lv_obj_t* prompt_view_ = nullptr;
    lv_obj_t* prompt_text_ = nullptr;
    lv_obj_t* prompt_small_ = nullptr;
    lv_obj_t* prompt_big_ = nullptr;
    lv_obj_t* prompt_yes_ = nullptr;
    lv_obj_t* prompt_yes_label_ = nullptr;
    lv_obj_t* prompt_no_ = nullptr;
    lv_obj_t* prompt_no_label_ = nullptr;
    lv_timer_t* timer_ = nullptr;
};

#endif
