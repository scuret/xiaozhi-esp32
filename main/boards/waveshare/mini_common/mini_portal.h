// Mini Taco: Wi-Fi networks that want something on a web page before they let anyone online (a hotel's "I agree"
// button, a cafe's room number). After the Mini joins a network, and before it talks to the server, it asks a
// plain web address whether the network is open. If a sign-in page answers instead:
//   - a page with only a button, a tick box, or one link: the screen asks, and the Mini answers after a tap. A
//     network agreed to once by a tap is agreed to again by itself when its page comes back from the same site.
//   - a page with up to four boxes: the screen asks for each on the keyboard, then the Mini answers. What is typed
//     is used once and never kept.
//   - anything else: the Mini does not try. The screen says so and shows the Mini's Wi-Fi address, which is what
//     the network's owner needs to let it in by hand.
// The rules for reading a page are in mini_portal_logic.h, and a computer tests them. This file is the part that
// talks to the network and the screen.
//
// Nothing of the Mini's own goes to such a page: these requests carry no token and no saved password, only what
// the page itself asked for and what was typed for it. No script from a page is ever run.
// Status: builds. Never run on a real network.
#ifndef MINI_PORTAL_H
#define MINI_PORTAL_H

#include <atomic>
#include <functional>
#include <mutex>
#include <string>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "mini_portal_logic.h"

class MiniWifi;

class MiniPortal {
public:
    struct Hooks {
        std::function<void()> busy;  // someone is using the screen: keep it lit
        // This network's page was not passed. show_list: the child asked for another network, so show the list.
        // Otherwise nobody answered or the child said "Not now": look for another saved network quietly.
        std::function<void(const std::string& ssid, bool show_list)> other_wifi;
    };
    void Begin(MiniWifi* screen, Hooks hooks);

    // Any task. Returns at once; the work runs on its own task. proceed(passed) is called once when the check is
    // over, unless Wi-Fi drops or another Check starts first. passed is true when the network is open, or nothing
    // could be learned about it; false when a sign-in page still stands in the way.
    void Check(const std::string& ssid, std::function<void(bool passed)> proceed);
    // Any task. Wi-Fi dropped: whatever is running stops quietly and its screen closes.
    void Cancel();
    bool running() const { return running_ > 0; }
    // For the status report: what happened with a sign-in page on the network the Mini is on.
    mini::PortalState state() const { return state_; }

    // Forgets the tap for one network. Any task.
    static void Forget(const std::string& ssid);
    // Forgets the taps for networks that are no longer saved. Any task.
    static void KeepSaved();

private:
    struct Job {
        MiniPortal* self;
        uint32_t generation;
        std::string ssid;
        std::function<void(bool)> proceed;
    };
    static void TaskEntry(void* arg);
    void Run(Job& job);
    bool Stale(const Job& job) const { return job.generation != generation_; }
    // Shows a prompt and waits for the answer. Returns kAnswerGone when nobody answers or the job is stale.
    int Ask(const Job& job, int kind, const std::string& message, const std::string& small, const std::string& big,
            const char* yes, const char* no, std::string* text);
    void Note(const Job& job, const std::string& message);
    mini::PortalProbe Probe(std::string* url);
    void Finish(Job& job, mini::PortalState state, bool passed);

    MiniWifi* screen_ = nullptr;
    Hooks hooks_;
    std::atomic<uint32_t> generation_{0};
    std::atomic<int> running_{0};
    std::atomic<mini::PortalState> state_{mini::PortalState::kNone};
    std::string state_ssid_;  // the network state_ is about. Worker tasks only, one at a time in practice.
    SemaphoreHandle_t answered_ = nullptr;
    std::mutex answer_mutex_;
    uint32_t answer_generation_ = 0;  // guarded by answer_mutex_
    int answer_ = 0;                  // guarded by answer_mutex_
    std::string answer_text_;         // guarded by answer_mutex_
};

#endif
