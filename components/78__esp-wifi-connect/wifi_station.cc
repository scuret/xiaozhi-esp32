#include "wifi_station.h"
#include <cstring>
#include <algorithm>

#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <esp_idf_version.h>
#include <esp_log.h>
#include <esp_wifi.h>
#include <nvs.h>
#include "nvs_flash.h"
#include <esp_netif.h>
#include <esp_system.h>
#include "ssid_manager.h"

#define TAG "WifiStation"
#define WIFI_EVENT_CONNECTED BIT0
#define WIFI_EVENT_STOPPED BIT1
#define WIFI_EVENT_SCAN_DONE_BIT BIT2
#define MAX_RECONNECT_COUNT 5

// Mini Taco: requests from other tasks are posted to the event loop, so every change to the station's state
// happens on the one task that already handles the Wi-Fi events.
ESP_EVENT_DEFINE_BASE(WIFI_STATION_CMD);
enum { WIFI_STATION_CMD_SCAN = 1, WIFI_STATION_CMD_CONNECT = 2 };
struct ConnectCommand {
    char ssid[33];
    char password[65];
    uint8_t channel;
};
// A network that turned its password down is left alone for this long, so the radio is free to scan.
#define AUTH_RETRY_AFTER_US (5LL * 60 * 1000 * 1000)
#define CHOSEN_RECONNECT_COUNT 2

bool WifiStation::IsPasswordReason(int reason) {
    return reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || reason == WIFI_REASON_HANDSHAKE_TIMEOUT ||
           reason == WIFI_REASON_AUTH_FAIL || reason == WIFI_REASON_MIC_FAILURE ||
           reason == WIFI_REASON_802_1X_AUTH_FAILED;
}

WifiStation::WifiStation() {
    // Create the event group
    event_group_ = xEventGroupCreate();

    // 读取配置
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("wifi", NVS_READONLY, &nvs);
    if (err != ESP_OK) {
        max_tx_power_ = 0;
        remember_bssid_ = 0;
    } else {
        err = nvs_get_i8(nvs, "max_tx_power", &max_tx_power_);
        if (err != ESP_OK) {
            max_tx_power_ = 0;
        }
        err = nvs_get_u8(nvs, "remember_bssid", &remember_bssid_);
        if (err != ESP_OK) {
            remember_bssid_ = 0;
        }
        nvs_close(nvs);
    }
}

WifiStation::~WifiStation() {
    Stop();
    if (event_group_) {
        vEventGroupDelete(event_group_);
        event_group_ = nullptr;
    }
}

void WifiStation::AddAuth(const std::string &&ssid, const std::string &&password) {
    auto& ssid_manager = SsidManager::GetInstance();
    ssid_manager.AddSsid(ssid, password);
}

void WifiStation::Stop() {
    ESP_LOGI(TAG, "Stopping WiFi station");
    
    // Unregister event handlers FIRST to prevent scan done from triggering connect
    if (instance_any_id_ != nullptr) {
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, instance_any_id_);
        instance_any_id_ = nullptr;
    }
    if (instance_got_ip_ != nullptr) {
        esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, instance_got_ip_);
        instance_got_ip_ = nullptr;
    }

    if (instance_cmd_ != nullptr) {
        esp_event_handler_instance_unregister(WIFI_STATION_CMD, ESP_EVENT_ANY_ID, instance_cmd_);
        instance_cmd_ = nullptr;
    }
    list_pending_ = false;
    chosen_ = false;
    switching_ = false;
    connecting_ = false;
    connect_queue_.clear();

    // Stop timer
    if (timer_handle_ != nullptr) {
        esp_timer_stop(timer_handle_);
        esp_timer_delete(timer_handle_);
        timer_handle_ = nullptr;
    }

    // Now safe to stop scan, disconnect and stop WiFi (no event callbacks will fire)
    esp_wifi_scan_stop();
    esp_wifi_disconnect();
    esp_wifi_stop();

    if (station_netif_ != nullptr) {
        esp_netif_destroy_default_wifi(station_netif_);
        station_netif_ = nullptr;
    }
    
    // Reset was_connected_ flag to prevent stale state from affecting subsequent sessions
    was_connected_ = false;

    // Clear connected bit
    xEventGroupClearBits(event_group_, WIFI_EVENT_CONNECTED);
    
    // Set stopped event AFTER cleanup is complete to unblock WaitForConnected
    // This ensures no race condition with subsequent WiFi operations
    xEventGroupSetBits(event_group_, WIFI_EVENT_STOPPED);
}

void WifiStation::OnScanBegin(std::function<void()> on_scan_begin) {
    on_scan_begin_ = on_scan_begin;
}

void WifiStation::OnConnect(std::function<void(const std::string& ssid)> on_connect) {
    on_connect_ = on_connect;
}

void WifiStation::OnConnected(std::function<void(const std::string& ssid)> on_connected) {
    on_connected_ = on_connected;
}

void WifiStation::OnDisconnected(std::function<void(int reason)> on_disconnected) {
    on_disconnected_ = on_disconnected;
}

void WifiStation::Start() {
    // Note: esp_netif_init() and esp_wifi_init() should be called once before calling this method
    // WiFi driver is initialized by WifiManager::Initialize() and kept alive
    
    // Clear stopped event bit so WaitForConnected works properly
    // Clear scan done bit so Stop() can wait for scan to complete
    xEventGroupClearBits(event_group_, WIFI_EVENT_STOPPED | WIFI_EVENT_SCAN_DONE_BIT);
    use_saved_channels_scan_ = true;
    last_scan_used_saved_channels_ = false;
    
    // Create the default WiFi station interface
    station_netif_ = esp_netif_create_default_wifi_sta();
    if (!hostname_.empty()) {
        esp_err_t err = esp_netif_set_hostname(station_netif_, hostname_.c_str());
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Station DHCP hostname: %s", hostname_.c_str());
        } else {
            ESP_LOGW(TAG, "Failed to set station DHCP hostname: %s", esp_err_to_name(err));
        }
    }

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &WifiStation::WifiEventHandler,
                                                        this,
                                                        &instance_any_id_));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                                                        IP_EVENT_STA_GOT_IP,
                                                        &WifiStation::IpEventHandler,
                                                        this,
                                                        &instance_got_ip_));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_STATION_CMD,
                                                        ESP_EVENT_ANY_ID,
                                                        &WifiStation::CommandHandler,
                                                        this,
                                                        &instance_cmd_));
    {
        std::lock_guard<std::mutex> lock(list_mutex_);
        auth_failed_.clear();
    }
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());

    if (max_tx_power_ != 0) {
        ESP_ERROR_CHECK(esp_wifi_set_max_tx_power(max_tx_power_));
    }

    // Setup the timer to scan WiFi.
    // skip_unhandled_events = false so the timer can wake the CPU from light
    // sleep on its own; otherwise an idle device that failed to connect would
    // never retry the scan, because esp_timer_get_next_alarm_for_wake_up
    // (components/esp_timer/src/esp_timer.c) excludes timers with this flag
    // from light-sleep wakeup sources.
    esp_timer_create_args_t timer_args = {
        .callback = [](void* arg) {
            static_cast<WifiStation*>(arg)->StartScan();
        },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "WiFiScanTimer",
        .skip_unhandled_events = false
    };
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &timer_handle_));
}

bool WifiStation::WaitForConnected(int timeout_ms) {
    // Wait for either connected or stopped event
    auto bits = xEventGroupWaitBits(event_group_, WIFI_EVENT_CONNECTED | WIFI_EVENT_STOPPED, 
                                    pdFALSE, pdFALSE, timeout_ms / portTICK_PERIOD_MS);
    // Return true only if connected (not if stopped)
    return (bits & WIFI_EVENT_CONNECTED) != 0;
}

void WifiStation::StartScan() {
    std::vector<uint8_t> channels;
    if (use_saved_channels_scan_) {
        channels = SsidManager::GetInstance().GetSavedChannels();
    }

    if (channels.empty()) {
        last_scan_used_saved_channels_ = false;
        ESP_LOGI(TAG, "Scanning all channels");
        esp_wifi_scan_start(nullptr, false);
        return;
    }

    wifi_scan_config_t scan_config = {};
    last_scan_used_saved_channels_ = true;

    if (channels.size() == 1) {
        scan_config.channel = channels[0];
        ESP_LOGI(TAG, "Scanning saved channel %u", channels[0]);
    } else {
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 0)
        for (uint8_t ch : channels) {
            if (CHANNEL_TO_BIT_NUMBER(ch) == 0) {
                continue;
            }
            if (ch >= 1 && ch <= 14) {
                scan_config.channel_bitmap.ghz_2_channels |= CHANNEL_TO_BIT(ch);
            } else {
                scan_config.channel_bitmap.ghz_5_channels |= CHANNEL_TO_BIT(ch);
            }
        }
        ESP_LOGI(TAG, "Scanning %d saved channels", static_cast<int>(channels.size()));
#else
        scan_config.channel = channels[0];
        ESP_LOGI(TAG, "Scanning first saved channel %u", channels[0]);
#endif
    }

    esp_err_t err = esp_wifi_scan_start(&scan_config, false);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Saved-channel scan failed: %s, falling back to full scan",
                 esp_err_to_name(err));
        last_scan_used_saved_channels_ = false;
        use_saved_channels_scan_ = false;
        esp_wifi_scan_start(nullptr, false);
    }
}

void WifiStation::HandleScanResult() {
    uint16_t ap_num = 0;
    esp_wifi_scan_get_ap_num(&ap_num);
    wifi_ap_record_t *ap_records = (wifi_ap_record_t *)malloc(ap_num * sizeof(wifi_ap_record_t));
    esp_wifi_scan_get_ap_records(&ap_num, ap_records);
    // sort by rssi descending
    std::sort(ap_records, ap_records + ap_num, [](const wifi_ap_record_t& a, const wifi_ap_record_t& b) {
        return a.rssi > b.rssi;
    });

    // Mini Taco: the on-screen list asked for this scan, or was waiting for one. A scan of the saved channels
    // only would show a part of what is in range, so the list waits for a full one.
    if (list_pending_ && !last_scan_used_saved_channels_) {
        list_pending_ = false;
        std::vector<WifiScanEntry> entries;
        for (int i = 0; i < ap_num; i++) {
            const auto& r = ap_records[i];
            std::string name((const char*)r.ssid, strnlen((const char*)r.ssid, sizeof(r.ssid)));
            if (name.empty()) {
                continue;  // a hidden network
            }
            // Sorted strongest first, so the first of each name is the one to show.
            if (std::any_of(entries.begin(), entries.end(), [&](const WifiScanEntry& e) { return e.ssid == name; })) {
                continue;
            }
            entries.push_back({name, r.rssi, r.authmode == WIFI_AUTH_OPEN, r.primary});
        }
        ScanListCallback callback;
        {
            std::lock_guard<std::mutex> lock(list_mutex_);
            callback = list_callback_;
        }
        if (callback) {
            callback(entries);
        }
    }
    // A scan made for the list while a network is in use, or being joined, must not start another join.
    if (IsConnected() || connecting_ || switching_) {
        free(ap_records);
        return;
    }

    auto& ssid_manager = SsidManager::GetInstance();
    auto ssid_list = ssid_manager.GetSsidList();
    int64_t now_us = esp_timer_get_time();
    for (int i = 0; i < ap_num; i++) {
        auto ap_record = ap_records[i];
        auto it = std::find_if(ssid_list.begin(), ssid_list.end(), [ap_record](const SsidItem& item) {
            return strcmp((char *)ap_record.ssid, item.ssid.c_str()) == 0;
        });
        if (it != ssid_list.end()) {
            // Mini Taco: this one turned its saved password down a moment ago. Trying it again at every scan
            // would keep the radio too busy to show the list.
            bool resting = false;
            {
                std::lock_guard<std::mutex> lock(list_mutex_);
                for (const auto& f : auth_failed_) {
                    if (f.ssid == it->ssid && now_us < f.retry_after_us) {
                        resting = true;
                    }
                }
            }
            if (resting) {
                continue;
            }
            ESP_LOGI(TAG, "Found AP: %s, BSSID: %02x:%02x:%02x:%02x:%02x:%02x, RSSI: %d, Channel: %d, Authmode: %d",
                (char *)ap_record.ssid, 
                ap_record.bssid[0], ap_record.bssid[1], ap_record.bssid[2],
                ap_record.bssid[3], ap_record.bssid[4], ap_record.bssid[5],
                ap_record.rssi, ap_record.primary, ap_record.authmode);
            WifiApRecord record = {
                .ssid = it->ssid,
                .password = it->password,
                .channel = ap_record.primary,
                .authmode = ap_record.authmode,
                .bssid = {0}
            };
            memcpy(record.bssid, ap_record.bssid, 6);
            connect_queue_.push_back(record);
        }
    }
    free(ap_records);

    if (connect_queue_.empty()) {
        if (last_scan_used_saved_channels_) {
            ESP_LOGI(TAG, "No AP on saved channels, starting full scan");
            use_saved_channels_scan_ = false;
            last_scan_used_saved_channels_ = false;
            StartScan();
            return;
        }
        ESP_LOGI(TAG, "No AP found, next scan in %d seconds", scan_current_interval_microseconds_ / 1000 / 1000);
        esp_timer_stop(timer_handle_);
        esp_timer_start_once(timer_handle_, scan_current_interval_microseconds_);
        UpdateScanInterval();
        return;
    }

    StartConnect();
}

void WifiStation::StartConnect() {
    auto ap_record = connect_queue_.front();
    connect_queue_.erase(connect_queue_.begin());
    ssid_ = ap_record.ssid;
    password_ = ap_record.password;
    connecting_ = true;
    esp_timer_stop(timer_handle_);  // a scan in the middle of a join would fail the join

    if (on_connect_) {
        on_connect_(ssid_);
    }

    wifi_config_t wifi_config;
    bzero(&wifi_config, sizeof(wifi_config));
    size_t ssid_len = ap_record.ssid.size();
    if (ssid_len > sizeof(wifi_config.sta.ssid)) {
        ssid_len = sizeof(wifi_config.sta.ssid);
    }
    memcpy(wifi_config.sta.ssid, ap_record.ssid.data(), ssid_len);

    size_t password_len = ap_record.password.size();
    if (password_len > sizeof(wifi_config.sta.password)) {
        password_len = sizeof(wifi_config.sta.password);
    }
    memcpy(wifi_config.sta.password, ap_record.password.data(), password_len);

    if (ap_record.channel != 0) {
        // We just found this AP; start on its channel instead of scanning all.
        wifi_config.sta.channel = ap_record.channel;
    }

    if (remember_bssid_) {
        // Explicit opt-in: pin to this exact AP (BSSID + channel) for the fastest
        // reconnect. This intentionally disables roaming between same-SSID APs.
        memcpy(wifi_config.sta.bssid, ap_record.bssid, 6);
        wifi_config.sta.bssid_set = true;
    } else if (ap_record.channel == 0) {
        // Channel unknown: ask the driver to scan every channel and connect to
        // the same-SSID AP with the strongest signal.
        wifi_config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
        wifi_config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
        wifi_config.sta.failure_retry_cnt = failure_retry_cnt_;
    } else {
        // Channel is already known from our scan. Use a fast scan on that
        // channel so connect does not walk the whole band again.
        wifi_config.sta.scan_method = WIFI_FAST_SCAN;
        wifi_config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
        wifi_config.sta.failure_retry_cnt = failure_retry_cnt_;
    }
    wifi_config.sta.listen_interval = 10;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));

    reconnect_count_ = 0;
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        // Mini Taco: this used to stop the firmware. A join that cannot start is a failed join, no more.
        ESP_LOGW(TAG, "Could not start joining %s: %s", ssid_.c_str(), esp_err_to_name(err));
        bool chosen = chosen_;
        chosen_ = false;
        connecting_ = false;
        if (on_connect_failed_) {
            on_connect_failed_(ssid_, 0, chosen);
        }
        esp_timer_stop(timer_handle_);
        esp_timer_start_once(timer_handle_, 2 * 1000 * 1000);
    }
}

// ---- Mini Taco: the on-screen Wi-Fi list ----

void WifiStation::ScanForList(ScanListCallback callback) {
    {
        std::lock_guard<std::mutex> lock(list_mutex_);
        list_callback_ = std::move(callback);
    }
    esp_event_post(WIFI_STATION_CMD, WIFI_STATION_CMD_SCAN, nullptr, 0, pdMS_TO_TICKS(200));
}

void WifiStation::ConnectTo(const std::string& ssid, const std::string& password, uint8_t channel) {
    ConnectCommand cmd = {};
    strlcpy(cmd.ssid, ssid.c_str(), sizeof(cmd.ssid));
    strlcpy(cmd.password, password.c_str(), sizeof(cmd.password));
    cmd.channel = channel;
    esp_event_post(WIFI_STATION_CMD, WIFI_STATION_CMD_CONNECT, &cmd, sizeof(cmd), pdMS_TO_TICKS(200));
}

std::vector<std::string> WifiStation::GetAuthFailed() {
    std::lock_guard<std::mutex> lock(list_mutex_);
    std::vector<std::string> names;
    for (const auto& f : auth_failed_) {
        names.push_back(f.ssid);
    }
    return names;
}

void WifiStation::CommandHandler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    auto* this_ = static_cast<WifiStation*>(arg);
    if (event_id == WIFI_STATION_CMD_SCAN) {
        this_->DoScanForList();
    } else if (event_id == WIFI_STATION_CMD_CONNECT && event_data != nullptr) {
        auto* cmd = static_cast<ConnectCommand*>(event_data);
        cmd->ssid[sizeof(cmd->ssid) - 1] = 0;
        cmd->password[sizeof(cmd->password) - 1] = 0;
        this_->DoConnectTo(cmd->ssid, cmd->password, cmd->channel);
    }
}

void WifiStation::DoScanForList() {
    list_pending_ = true;
    if (esp_wifi_scan_start(nullptr, false) == ESP_OK) {
        last_scan_used_saved_channels_ = false;
    }
    // Otherwise a scan is already running, or a join is. If it is a full scan, its result fills the list.
}

void WifiStation::DoConnectTo(const std::string& ssid, const std::string& password, uint8_t channel) {
    ESP_LOGI(TAG, "Chosen on the screen: %s", ssid.c_str());
    esp_timer_stop(timer_handle_);
    connect_queue_.clear();
    WifiApRecord record = {
        .ssid = ssid,
        .password = password,
        .channel = channel,
        .authmode = WIFI_AUTH_OPEN,
        .bssid = {0}
    };
    connect_queue_.push_back(record);
    {
        // It is being tried by hand, so it is no longer resting.
        std::lock_guard<std::mutex> lock(list_mutex_);
        for (auto& f : auth_failed_) {
            if (f.ssid == ssid) {
                f.retry_after_us = 0;
            }
        }
    }
    bool stale = switching_;
    chosen_ = true;
    if (!stale && (IsConnected() || connecting_)) {
        // Leave the network in use first. The join starts when the radio says it has left.
        switching_ = true;
        if (esp_wifi_disconnect() == ESP_OK) {
            return;
        }
    }
    switching_ = false;
    esp_wifi_scan_stop();
    if (stale) {
        esp_wifi_disconnect();
    }
    StartConnect();
}

int8_t WifiStation::GetRssi() {
    // Check if connected first
    if (!IsConnected()) {
        return 0;  // Return 0 if not connected
    }
    
    // Get station info
    wifi_ap_record_t ap_info;
    esp_err_t err = esp_wifi_sta_get_ap_info(&ap_info);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to get AP info: %s", esp_err_to_name(err));
        return 0;
    }
    return ap_info.rssi;
}

uint8_t WifiStation::GetChannel() {
    // Check if connected first
    if (!IsConnected()) {
        return 0;  // Return 0 if not connected
    }
    
    // Get station info
    wifi_ap_record_t ap_info;
    esp_err_t err = esp_wifi_sta_get_ap_info(&ap_info);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to get AP info: %s", esp_err_to_name(err));
        return 0;
    }
    return ap_info.primary;
}

bool WifiStation::IsConnected() {
    return xEventGroupGetBits(event_group_) & WIFI_EVENT_CONNECTED;
}

void WifiStation::SetScanIntervalRange(int min_interval_seconds, int max_interval_seconds) {
    scan_min_interval_microseconds_ = min_interval_seconds * 1000 * 1000;
    scan_max_interval_microseconds_ = max_interval_seconds * 1000 * 1000;
    scan_current_interval_microseconds_ = scan_min_interval_microseconds_;
}


void WifiStation::SetPowerSaveLevel(WifiPowerSaveLevel level) {
    wifi_ps_type_t ps_type;
    switch (level) {
        case WifiPowerSaveLevel::LOW_POWER:
            ps_type = WIFI_PS_MAX_MODEM;  // Maximum power saving
            ESP_LOGI(TAG, "Setting WiFi power save level: LOW_POWER (MAX_MODEM)");
            break;
        case WifiPowerSaveLevel::BALANCED:
            ps_type = WIFI_PS_MIN_MODEM;  // Minimum power saving
            ESP_LOGI(TAG, "Setting WiFi power save level: BALANCED (MIN_MODEM)");
            break;
        case WifiPowerSaveLevel::PERFORMANCE:
        default:
            ps_type = WIFI_PS_NONE;       // No power saving
            ESP_LOGI(TAG, "Setting WiFi power save level: PERFORMANCE (NONE)");
            break;
    }
    ESP_ERROR_CHECK(esp_wifi_set_ps(ps_type));
}

void WifiStation::UpdateScanInterval() {
    // Apply exponential backoff: double the interval, up to max
    if (scan_current_interval_microseconds_ < scan_max_interval_microseconds_) {
        scan_current_interval_microseconds_ *= 2;
        if (scan_current_interval_microseconds_ > scan_max_interval_microseconds_) {
            scan_current_interval_microseconds_ = scan_max_interval_microseconds_;
        }
    }
}

// Static event handler functions
void WifiStation::WifiEventHandler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    auto* this_ = static_cast<WifiStation*>(arg);
    if (event_id == WIFI_EVENT_STA_START) {
        this_->StartScan();
        if (this_->on_scan_begin_) {
            this_->on_scan_begin_();
        }
    } else if (event_id == WIFI_EVENT_SCAN_DONE) {
        xEventGroupSetBits(this_->event_group_, WIFI_EVENT_SCAN_DONE_BIT);
        this_->HandleScanResult();
    } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(this_->event_group_, WIFI_EVENT_CONNECTED);
        
        // Notify disconnected callback only once when transitioning from connected to disconnected
        bool was_connected = this_->was_connected_;
        this_->was_connected_ = false;
        wifi_event_sta_disconnected_t* event = static_cast<wifi_event_sta_disconnected_t*>(event_data);
        ESP_LOGI(TAG, "WiFi disconnected, reason: %d", event->reason);
        if (was_connected && this_->on_disconnected_) {
            this_->on_disconnected_(event->reason);
        }
        
        // Mini Taco: the old network was left on purpose, to join the one chosen on the screen.
        if (this_->switching_) {
            this_->switching_ = false;
            if (!this_->connect_queue_.empty()) {
                this_->StartConnect();
                return;
            }
        }

        // A chosen network gets fewer tries, and a password that was turned down gets one more, no more:
        // the person is waiting at the screen, and five tries of a wrong password take most of a minute.
        int max_tries = this_->chosen_ ? CHOSEN_RECONNECT_COUNT : MAX_RECONNECT_COUNT;
        if (IsPasswordReason(event->reason) && !was_connected) {
            max_tries = 1;
        }
        if (this_->reconnect_count_ < max_tries) {
            this_->connecting_ = true;
            esp_wifi_connect();
            this_->reconnect_count_++;
            ESP_LOGI(TAG, "Reconnecting %s (attempt %d / %d)", this_->ssid_.c_str(), this_->reconnect_count_, max_tries);
            return;
        }

        // Out of tries for this network.
        bool chosen = this_->chosen_;
        this_->chosen_ = false;
        this_->connecting_ = false;
        if (IsPasswordReason(event->reason)) {
            std::lock_guard<std::mutex> lock(this_->list_mutex_);
            int64_t until = esp_timer_get_time() + AUTH_RETRY_AFTER_US;
            auto it = std::find_if(this_->auth_failed_.begin(), this_->auth_failed_.end(),
                                   [&](const AuthFail& f) { return f.ssid == this_->ssid_; });
            if (it != this_->auth_failed_.end()) {
                it->retry_after_us = until;
            } else if (!chosen) {
                // Only a saved network is marked. A wrong password typed for a new one is simply not saved.
                this_->auth_failed_.push_back({this_->ssid_, until});
            }
        }
        if (this_->on_connect_failed_) {
            this_->on_connect_failed_(this_->ssid_, event->reason, chosen);
        }

        if (!this_->connect_queue_.empty()) {
            this_->StartConnect();
            return;
        }

        esp_timer_stop(this_->timer_handle_);
        if (chosen) {
            // Go straight back to the networks it knows.
            this_->use_saved_channels_scan_ = false;
            this_->scan_current_interval_microseconds_ = this_->scan_min_interval_microseconds_;
            esp_timer_start_once(this_->timer_handle_, 500 * 1000);
            return;
        }
        ESP_LOGI(TAG, "No more AP to connect, next scan in %d seconds", 
                 this_->scan_current_interval_microseconds_ / 1000 / 1000);
        esp_timer_start_once(this_->timer_handle_, this_->scan_current_interval_microseconds_);
        this_->UpdateScanInterval();
    } else if (event_id == WIFI_EVENT_STA_CONNECTED) {
    }
}

void WifiStation::IpEventHandler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    auto* this_ = static_cast<WifiStation*>(arg);
    auto* event = static_cast<ip_event_got_ip_t*>(event_data);

    char ip_address[16];
    esp_ip4addr_ntoa(&event->ip_info.ip, ip_address, sizeof(ip_address));
    this_->ip_address_ = ip_address;
    ESP_LOGI(TAG, "Got IP: %s", this_->ip_address_.c_str());
    
    // Mini Taco: a network chosen on the screen is saved now, when its password has been proved.
    if (this_->chosen_) {
        this_->chosen_ = false;
        SsidManager::GetInstance().AddSsid(this_->ssid_, this_->password_);
    }
    this_->connecting_ = false;
    this_->switching_ = false;
    {
        std::lock_guard<std::mutex> lock(this_->list_mutex_);
        std::erase_if(this_->auth_failed_, [&](const AuthFail& f) { return f.ssid == this_->ssid_; });
    }

    xEventGroupSetBits(this_->event_group_, WIFI_EVENT_CONNECTED);
    this_->was_connected_ = true;  // Mark as connected for disconnect notification
    if (this_->on_connected_) {
        this_->on_connected_(this_->ssid_);
    }
    this_->connect_queue_.clear();
    this_->reconnect_count_ = 0;
    this_->use_saved_channels_scan_ = true;

    wifi_ap_record_t ap_info;
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
        SsidManager::GetInstance().UpdateSsidChannel(this_->ssid_, ap_info.primary);
    }

    // Reset scan interval to minimum for fast reconnect if disconnected later
    this_->scan_current_interval_microseconds_ = this_->scan_min_interval_microseconds_;
}
