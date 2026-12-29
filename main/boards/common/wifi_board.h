#ifndef WIFI_BOARD_H
#define WIFI_BOARD_H

#include "board.h"
#include "sdkconfig.h"
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <esp_timer.h>

class WifiBoard : public Board {
protected:
    esp_timer_handle_t connect_timer_ = nullptr;
    bool in_config_mode_ = false;
    NetworkEventCallback network_event_callback_ = nullptr;

    virtual std::string GetBoardJson() override;

    /**
     * Handle network event (called from WiFi manager callbacks)
     * @param event The network event type
     * @param data Additional data (e.g., SSID for Connecting/Connected events)
     */
    void OnNetworkEvent(NetworkEvent event, const std::string& data = "");

    /**
     * Start WiFi connection attempt
     */
    void TryWifiConnect();

#if !CONFIG_MINI_TACO
    /**
     * Enter WiFi configuration mode
     */
    void StartWifiConfigMode();
#endif

    /**
     * Mini Taco: called when there is no saved network, or none of the saved ones was joined in time.
     * A board that returns true shows its own network list and keeps looking; the phone hotspot page is not started.
     * A Mini Taco build has no phone hotspot page at all: the station keeps looking whatever this returns.
     * May run on the timer task.
     */
    virtual bool OnNoKnownNetwork(bool have_saved) { return false; }
    // Whether the phone setup page offers its advanced settings, which include a custom update address.
    virtual bool PortalAdvancedSettings() { return true; }

    /**
     * WiFi connection timeout callback
     */
    static void OnWifiConnectTimeout(void* arg);

public:
    WifiBoard();
    virtual ~WifiBoard();
    
    virtual std::string GetBoardType() override;
    
    /**
     * Start network connection asynchronously
     * This function returns immediately. Network events are notified through the callback set by SetNetworkEventCallback().
     */
    virtual void StartNetwork() override;
    
    virtual NetworkInterface* GetNetwork() override;
    virtual void SetNetworkEventCallback(NetworkEventCallback callback) override;
    virtual const char* GetNetworkStateIcon() override;
    virtual void SetPowerSaveLevel(PowerSaveLevel level) override;
    virtual AudioCodec* GetAudioCodec() override { return nullptr; }
    virtual std::string GetDeviceStatusJson() override;
    
#if !CONFIG_MINI_TACO
    /**
     * Enter WiFi configuration mode (thread-safe, can be called from any task)
     * Mini Taco: not in a Mini build. A Mini sets up Wi-Fi on its own screen.
     */
    void EnterWifiConfigMode();
#endif
    
    /**
     * Check if in WiFi config mode
     */
    bool IsInWifiConfigMode() const;
};

#endif // WIFI_BOARD_H
