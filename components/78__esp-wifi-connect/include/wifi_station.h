#ifndef _WIFI_STATION_H_
#define _WIFI_STATION_H_

#include <string>
#include <vector>
#include <functional>
#include <mutex>

#include <esp_event.h>
#include <esp_timer.h>
#include <esp_netif.h>
#include <esp_wifi_types_generic.h>

// WiFi power save level enumeration
enum class WifiPowerSaveLevel {
    LOW_POWER,    // Maximum power saving (WIFI_PS_MAX_MODEM)
    BALANCED,     // Minimum power saving (WIFI_PS_MIN_MODEM)
    PERFORMANCE,  // No power saving (WIFI_PS_NONE) - full power
};

struct WifiApRecord {
    std::string ssid;
    std::string password;
    int channel;
    wifi_auth_mode_t authmode;
    uint8_t bssid[6];
};

// Mini Taco: one network a scan found, for the on-screen list. The strongest access point of each name.
struct WifiScanEntry {
    std::string ssid;
    int8_t rssi;
    bool open;        // no password
    uint8_t channel;
};

/**
 * WifiStation - WiFi station mode handler
 * 
 * This class handles connecting to WiFi access points in station mode.
 * Note: WiFi driver must be initialized before using this class.
 */
class WifiStation {
public:
    WifiStation();
    ~WifiStation();

    // Delete copy constructor and assignment operator
    WifiStation(const WifiStation&) = delete;
    WifiStation& operator=(const WifiStation&) = delete;

    void AddAuth(const std::string &&ssid, const std::string &&password);
    void Start();
    void Stop();
    bool IsConnected();
    bool WaitForConnected(int timeout_ms = 10000);
    int8_t GetRssi();
    std::string GetSsid() const { return ssid_; }
    std::string GetIpAddress() const { return ip_address_; }
    uint8_t GetChannel();
    void SetPowerSaveLevel(WifiPowerSaveLevel level);

    void OnConnect(std::function<void(const std::string& ssid)> on_connect);
    void OnConnected(std::function<void(const std::string& ssid)> on_connected);
    void OnDisconnected(std::function<void(int reason)> on_disconnected);
    void OnScanBegin(std::function<void()> on_scan_begin);
    void SetScanIntervalRange(int min_interval_seconds, int max_interval_seconds);
    void SetHostname(const std::string& hostname) { hostname_ = hostname; }

    // How many times to retry the strongest same-SSID AP before falling back to
    // a weaker one. Only effective when remember_bssid is off (default). A value
    // of 3 means the driver will attempt the best AP up to 3 extra times before
    // giving up and trying the next-best BSSID.
    void SetFailureRetryCnt(uint8_t cnt) { failure_retry_cnt_ = cnt; }

    // ---- Mini Taco: the on-screen Wi-Fi list. All three may be called from any task. ----
    using ScanListCallback = std::function<void(const std::vector<WifiScanEntry>&)>;
    // chosen: the network was picked by ConnectTo, not found among the saved ones.
    using ConnectFailedCallback = std::function<void(const std::string& ssid, int reason, bool chosen)>;
    // Scans every channel and hands back what was found. The callback runs on the Wi-Fi event task.
    // Nothing comes back if the radio is busy joining a network: ask again.
    void ScanForList(ScanListCallback callback);
    // Leaves the current network and joins this one. The password is saved only once the network has
    // given an address, so a wrong one never replaces a good one.
    void ConnectTo(const std::string& ssid, const std::string& password, uint8_t channel = 0);
    void OnConnectFailed(ConnectFailedCallback callback) { on_connect_failed_ = callback; }
    // Saved networks that turned the saved password down since the last start.
    std::vector<std::string> GetAuthFailed();
    static bool IsPasswordReason(int reason);

private:
    EventGroupHandle_t event_group_;
    esp_timer_handle_t timer_handle_ = nullptr;
    esp_event_handler_instance_t instance_any_id_ = nullptr;
    esp_event_handler_instance_t instance_got_ip_ = nullptr;
    esp_netif_t* station_netif_ = nullptr;
    std::string ssid_;
    std::string password_;
    std::string ip_address_;
    std::string hostname_;
    int8_t max_tx_power_;
    uint8_t remember_bssid_;
    uint8_t failure_retry_cnt_ = 3;  // Retries on strongest AP before falling back
    int reconnect_count_ = 0;

    // Exponential backoff for scan interval
    int scan_min_interval_microseconds_ = 10 * 1000 * 1000;   // Default 10 seconds
    int scan_max_interval_microseconds_ = 300 * 1000 * 1000;  // Default 5 minutes
    int scan_current_interval_microseconds_ = 10 * 1000 * 1000;  // Current interval
    std::function<void(const std::string& ssid)> on_connect_;
    std::function<void(const std::string& ssid)> on_connected_;
    std::function<void(int reason)> on_disconnected_;
    std::function<void()> on_scan_begin_;
    std::vector<WifiApRecord> connect_queue_;
    bool was_connected_ = false;  // Track if we were connected before disconnection
    bool use_saved_channels_scan_ = true;       // First scan uses saved channels when known
    bool last_scan_used_saved_channels_ = false;

    // Mini Taco
    struct AuthFail { std::string ssid; int64_t retry_after_us; };
    esp_event_handler_instance_t instance_cmd_ = nullptr;
    std::mutex list_mutex_;                 // guards list_callback_ and auth_failed_
    ScanListCallback list_callback_;
    std::vector<AuthFail> auth_failed_;
    ConnectFailedCallback on_connect_failed_;
    bool list_pending_ = false;             // the fields below are touched on the Wi-Fi event task only
    bool chosen_ = false;                   // the network being joined came from ConnectTo
    bool switching_ = false;                // leaving one network to join a chosen one
    bool connecting_ = false;               // between the start of a join and its address or its last failure
    void DoScanForList();
    void DoConnectTo(const std::string& ssid, const std::string& password, uint8_t channel);
    static void CommandHandler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data);

    void StartScan();
    void HandleScanResult();
    void StartConnect();
    void UpdateScanInterval();  // Exponential backoff for scan interval
    static void WifiEventHandler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data);
    static void IpEventHandler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data);
};

#endif // _WIFI_STATION_H_
