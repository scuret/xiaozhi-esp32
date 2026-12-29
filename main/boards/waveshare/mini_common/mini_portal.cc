#include "mini_portal.h"

#include <cstring>

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/task.h>
#include <ssid_manager.h>

#include "mini_wifi.h"
#include "settings.h"
#include "system_info.h"

#define TAG "MiniPortal"

namespace {

// What these requests call themselves: a plain phone browser, the same for every Mini. Sign-in pages often serve
// a simpler page to a phone. It says nothing about the Mini or its owner.
constexpr const char* kUserAgent = "Mozilla/5.0 (Linux; Android 13) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0 Mobile Safari/537.36";
constexpr int kSocketTimeoutMs = 4000;       // one read or write
constexpr int64_t kRequestLimitMs = 10000;   // one whole request
constexpr int kAnswerWaitMs = 150000;        // a person answering a prompt. The screen gives up a little sooner.
constexpr int kMaxTryAgain = 3;              // presses of "Try again" in one check
constexpr const char* kStoreKey = "portal_ok";

struct Collected {
    mini::PortalResponse* response;
};

esp_err_t OnHttpEvent(esp_http_client_event_t* event) {
    if (event->event_id == HTTP_EVENT_ON_HEADER && event->user_data != nullptr && event->header_key != nullptr &&
        event->header_value != nullptr) {
        auto* response = static_cast<Collected*>(event->user_data)->response;
        if (strcasecmp(event->header_key, "Location") == 0) {
            response->location = event->header_value;
        } else if (strcasecmp(event->header_key, "Set-Cookie") == 0 && response->cookies.size() < mini::kPortalMaxCookies) {
            response->cookies.emplace_back(event->header_value);
        }
    }
    return ESP_OK;
}

// One request, with a time limit, a size limit, and no following of redirects. The only headers set here are the
// browser name, the form's content type, and the cookies this same visit was given by this same site.
mini::PortalResponse Fetch(const mini::PortalRequest& request, const std::string& cookies) {
    mini::PortalResponse out;
    Collected collected{&out};
    esp_http_client_config_t config = {};
    config.url = request.url.c_str();
    config.timeout_ms = kSocketTimeoutMs;
    config.disable_auto_redirect = true;
    config.max_redirection_count = 0;
    config.crt_bundle_attach = esp_crt_bundle_attach;  // an https page must prove who it is, like any other
    config.user_agent = kUserAgent;
    config.buffer_size = 4096;
    config.buffer_size_tx = 4096;
    config.event_handler = OnHttpEvent;
    config.user_data = &collected;
    config.keep_alive_enable = false;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) {
        return out;
    }
    const int64_t start = esp_timer_get_time() / 1000;
    if (request.post) {
        esp_http_client_set_method(client, HTTP_METHOD_POST);
        esp_http_client_set_header(client, "Content-Type", "application/x-www-form-urlencoded");
    }
    if (!cookies.empty()) {
        esp_http_client_set_header(client, "Cookie", cookies.c_str());
    }
    bool ok = esp_http_client_open(client, request.post ? static_cast<int>(request.body.size()) : 0) == ESP_OK;
    if (ok && request.post && !request.body.empty()) {
        ok = esp_http_client_write(client, request.body.data(), static_cast<int>(request.body.size())) ==
             static_cast<int>(request.body.size());
    }
    if (ok) {
        ok = esp_http_client_fetch_headers(client) >= 0;
    }
    if (ok) {
        out.status = esp_http_client_get_status_code(client);
        char chunk[1024];
        while (true) {
            if (esp_timer_get_time() / 1000 - start > kRequestLimitMs) {
                ok = false;
                break;
            }
            int n = esp_http_client_read(client, chunk, sizeof(chunk));
            if (n < 0) {
                ok = !out.body.empty() || out.status != 0;  // a page cut short is still read as far as it came
                break;
            }
            if (n == 0) {
                break;
            }
            if (out.body.size() + static_cast<size_t>(n) > mini::kPortalMaxPage) {
                out.too_big = true;
                out.body.clear();
                break;
            }
            out.body.append(chunk, static_cast<size_t>(n));
        }
    }
    out.ok = ok && out.status > 0;
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return out;
}

std::string Remembered() { return Settings("charm", false).GetString(kStoreKey, ""); }
void SetRemembered(const std::string& list) {
    Settings settings("charm", true);
    if (list.empty()) {
        settings.EraseKey(kStoreKey);
    } else {
        settings.SetString(kStoreKey, list);
    }
}

}  // namespace

void MiniPortal::Begin(MiniWifi* screen, Hooks hooks) {
    screen_ = screen;
    hooks_ = std::move(hooks);
    answered_ = xSemaphoreCreateBinary();
}

void MiniPortal::Forget(const std::string& ssid) {
    std::string list = Remembered();
    std::string kept = mini::PortalForget(list, ssid);
    if (kept != list) {
        SetRemembered(kept);
    }
}

void MiniPortal::KeepSaved() {
    std::string list = Remembered();
    if (list.empty()) {
        return;
    }
    std::vector<std::string> saved;
    for (const auto& item : SsidManager::GetInstance().GetSsidList()) {
        saved.push_back(item.ssid);
    }
    std::string kept = mini::PortalKeepSaved(list, saved);
    if (kept != list) {
        SetRemembered(kept);
    }
}

void MiniPortal::Check(const std::string& ssid, std::function<void(bool)> proceed) {
    if (screen_ == nullptr) {
        if (proceed) proceed(true);
        return;
    }
    auto* job = new Job{this, ++generation_, ssid, std::move(proceed)};
    running_++;
    // The stack holds a secure connection's handshake, which is the deepest thing here.
    if (xTaskCreate(TaskEntry, "portal", 10240, job, 2, nullptr) != pdPASS) {
        running_--;
        ESP_LOGW(TAG, "portal: no memory for the check, going on without it");
        if (job->proceed) job->proceed(true);
        delete job;
    }
}

void MiniPortal::Cancel() {
    generation_++;
    if (running_ > 0) {
        xSemaphoreGive(answered_);  // wake a job that waits for an answer, so it sees it is stale
        if (screen_ != nullptr && screen_->Asking()) {
            screen_->EndAsking();
        }
    }
}

void MiniPortal::TaskEntry(void* arg) {
    Job* job = static_cast<Job*>(arg);
    job->self->Run(*job);
    job->self->running_--;
    delete job;
    vTaskDelete(nullptr);
}

// Asks the two check addresses: the first one twice if it says nothing, then the second one once.
mini::PortalProbe MiniPortal::Probe(std::string* url) {
    const char* tries[] = {mini::kPortalProbeUrl, mini::kPortalProbeUrl, mini::kPortalProbeUrl2};
    for (const char* address : tries) {
        mini::PortalProbe probe = mini::ReadPortalProbe(Fetch(mini::PortalRequest{address, false, ""}, ""));
        if (probe != mini::PortalProbe::kUnknown) {
            if (url != nullptr) *url = address;
            return probe;
        }
    }
    return mini::PortalProbe::kUnknown;
}

int MiniPortal::Ask(const Job& job, int kind, const std::string& message, const std::string& small, const std::string& big,
                    const char* yes, const char* no, std::string* text) {
    if (Stale(job)) {
        return MiniWifi::kAnswerGone;
    }
    MiniWifi::Prompt prompt;
    prompt.kind = static_cast<MiniWifi::Prompt::Kind>(kind);
    prompt.message = message;
    prompt.small = small;
    prompt.big = big;
    prompt.yes = yes != nullptr ? yes : "";
    prompt.no = no != nullptr ? no : "";
    xSemaphoreTake(answered_, 0);  // an old answer nobody collected
    const uint32_t generation = job.generation;
    screen_->AskFor(prompt, [this, generation](MiniWifi::Answer answer, const std::string& typed) {
        {
            std::lock_guard<std::mutex> lock(answer_mutex_);
            answer_generation_ = generation;
            answer_ = answer;
            answer_text_ = typed;
        }
        xSemaphoreGive(answered_);
    });
    if (hooks_.busy) hooks_.busy();
    const int64_t until = esp_timer_get_time() / 1000 + kAnswerWaitMs;
    while (!Stale(job)) {
        int64_t left = until - esp_timer_get_time() / 1000;
        if (left <= 0) {
            break;
        }
        if (xSemaphoreTake(answered_, pdMS_TO_TICKS(left)) != pdTRUE) {
            break;
        }
        std::lock_guard<std::mutex> lock(answer_mutex_);
        if (answer_generation_ != generation) {
            continue;  // an answer to somebody else's question
        }
        if (text != nullptr) *text = answer_text_;
        std::fill(answer_text_.begin(), answer_text_.end(), '\0');
        answer_text_.clear();
        return answer_;
    }
    return MiniWifi::kAnswerGone;
}

void MiniPortal::Note(const Job& job, const std::string& message) {
    if (Stale(job)) {
        return;
    }
    MiniWifi::Prompt prompt;
    prompt.kind = MiniWifi::Prompt::kNote;
    prompt.message = message;
    screen_->AskFor(prompt, nullptr);
}

void MiniPortal::Finish(Job& job, mini::PortalState state, bool passed) {
    if (Stale(job)) {
        return;
    }
    state_ = state;
    state_ssid_ = job.ssid;
    if (screen_->Asking()) {
        screen_->EndAsking();
    }
    if (job.proceed) {
        job.proceed(passed);
    }
}

void MiniPortal::Run(Job& job) {
    using mini::PortalKind;
    using mini::PortalProbe;
    using mini::PortalState;
    using mini::PortalWhy;
    const std::string name = mini::PortalShortName(job.ssid, 32);
    bool asked_anything = false;
    for (int attempt = 0; attempt <= kMaxTryAgain && !Stale(job); attempt++) {
        std::string probe_url;
        PortalProbe probe = Probe(&probe_url);
        if (Stale(job)) {
            return;
        }
        if (probe == PortalProbe::kOpen) {
            // A network that was passed earlier keeps saying so. One that was blocked and is open now is just open.
            PortalState state = state_ssid_ == job.ssid && state_ != PortalState::kBlocked ? state_.load() : PortalState::kNone;
            ESP_LOGI(TAG, "portal: \"%s\" is open%s", name.c_str(), asked_anything ? " now" : "");
            return Finish(job, state, true);
        }
        if (probe == PortalProbe::kUnknown) {
            ESP_LOGW(TAG, "portal: \"%s\": the check addresses did not answer, so nothing is known. Going on.", name.c_str());
            return Finish(job, PortalState::kNone, true);
        }

        // A sign-in page stands in the way.
        KeepSaved();
        mini::PortalCookies jar;
        mini::PortalLoaded loaded = mini::LoadPortal(Fetch, jar, mini::PortalRequest{probe_url, false, ""});
        PortalWhy why = PortalWhy::kStillClosed;
        bool typed_something = false, tapped = false, alone = false, gave_up = false;
        std::string tapped_host, first_host;
        for (int step = 0; step < mini::kPortalMaxSteps && !Stale(job); step++) {
            if (!loaded.ok) {
                why = loaded.why;
                break;
            }
            if (loaded.plan.kind != PortalKind::kAgree && loaded.plan.kind != PortalKind::kSignIn) {
                why = loaded.plan.why;
                break;
            }
            const std::string host = mini::PortalHost(loaded.url);
            if (first_host.empty()) first_host = host;
            std::vector<std::string> typed;
            if (loaded.plan.kind == PortalKind::kAgree) {
                if (mini::PortalMayAnswerAlone(loaded.plan, Remembered(), job.ssid, host)) {
                    alone = true;
                } else if (!(tapped && host == tapped_host)) {
                    asked_anything = true;
                    int answer = Ask(job, MiniWifi::Prompt::kChoice, mini::PortalAgreeText(job.ssid), "The page is from " + host, "",
                                     mini::kPortalAgreeYes, mini::kPortalAgreeNo, nullptr);
                    if (Stale(job)) {
                        return;
                    }
                    if (answer != MiniWifi::kAnswerYes) {
                        ESP_LOGI(TAG, "portal: \"%s\" asks for an agreement on %s: %s. Staying offline here.", name.c_str(), host.c_str(),
                                 answer == MiniWifi::kAnswerNo ? "the answer was Not now" : "nobody answered");
                        gave_up = true;
                        break;
                    }
                    tapped = true;
                    tapped_host = host;
                }
            } else {
                asked_anything = true;
                const auto& form = loaded.page.forms[loaded.plan.form];
                for (int index : loaded.plan.ask) {
                    std::string text;
                    std::string label = mini::PortalShortName(form.fields[index].label, 28);
                    int answer = Ask(job, MiniWifi::Prompt::kText, label.empty() ? "Type it here" : label, "", "", nullptr, nullptr, &text);
                    if (Stale(job)) {
                        return;
                    }
                    if (answer != MiniWifi::kAnswerYes) {
                        gave_up = true;
                        break;
                    }
                    typed.push_back(text);
                }
                if (gave_up) {
                    ESP_LOGI(TAG, "portal: \"%s\" asks for a sign-in on %s, and it was not filled in. Staying offline here.", name.c_str(),
                             host.c_str());
                    break;
                }
                typed_something = true;
            }
            Note(job, "Connecting...");
            mini::PortalRequest answer = mini::PortalAnswer(loaded.url, loaded.page, loaded.plan, typed);
            for (auto& t : typed) std::fill(t.begin(), t.end(), '\0');
            if (answer.url.empty()) {
                why = PortalWhy::kUnknown;
                break;
            }
            mini::PortalLoaded after = mini::LoadPortal(Fetch, jar, answer);
            std::fill(answer.body.begin(), answer.body.end(), '\0');
            // Some networks take a moment to open after the answer.
            PortalProbe now = PortalProbe::kUnknown;
            for (int look = 0; look < 3 && !Stale(job) && now != PortalProbe::kOpen; look++) {
                vTaskDelay(pdMS_TO_TICKS(look == 0 ? 300 : 1500));
                now = Probe(nullptr);
            }
            if (Stale(job)) {
                return;
            }
            if (now == PortalProbe::kOpen) {
                if (!typed_something && tapped && !first_host.empty()) {
                    SetRemembered(mini::PortalRemember(Remembered(), job.ssid, first_host));
                }
                ESP_LOGI(TAG, "portal: \"%s\": %s on %s, and the network is open", name.c_str(),
                         typed_something ? "signed in" : alone && !tapped ? "agreed again by itself" : "agreed after a tap", host.c_str());
                return Finish(job, typed_something ? PortalState::kSignedIn : PortalState::kAccepted, true);
            }
            // Still closed. The page that came back may be the next step. Otherwise look at the sign-in page afresh.
            if (after.ok && (after.plan.kind == PortalKind::kAgree || after.plan.kind == PortalKind::kSignIn)) {
                loaded = after;
            } else {
                loaded = mini::LoadPortal(Fetch, jar, mini::PortalRequest{probe_url, false, ""});
            }
            why = PortalWhy::kStillClosed;
        }
        if (Stale(job)) {
            return;
        }
        if (alone && !tapped) {
            Forget(job.ssid);  // the remembered tap did not open the network: ask again next time
        }
        if (gave_up) {
            Finish(job, PortalState::kBlocked, false);
            if (hooks_.other_wifi) hooks_.other_wifi(job.ssid, false);
            return;
        }
        ESP_LOGW(TAG, "portal: \"%s\" needs a sign-in the Mini cannot do: %s", name.c_str(), mini::PortalWhyName(why));
        state_ = PortalState::kBlocked;
        state_ssid_ = job.ssid;
        asked_anything = true;
        // The address is what the network's owner needs to let the Mini in by hand.
        std::string mac = SystemInfo::GetMacAddress();
        for (char& c : mac) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        int answer = Ask(job, MiniWifi::Prompt::kChoice, mini::kPortalBlockedText, "This Mini's Wi-Fi address", mac,
                         attempt < kMaxTryAgain ? mini::kPortalRetry : nullptr, mini::kPortalOther, nullptr);
        if (Stale(job)) {
            return;
        }
        if (answer == MiniWifi::kAnswerYes) {
            Note(job, "Trying again...");
            continue;
        }
        Finish(job, PortalState::kBlocked, false);
        if (hooks_.other_wifi) hooks_.other_wifi(job.ssid, answer == MiniWifi::kAnswerNo);
        return;
    }
}
