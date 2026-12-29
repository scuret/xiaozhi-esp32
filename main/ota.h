#ifndef _OTA_H
#define _OTA_H

#include <cstddef>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <esp_err.h>
#include "board.h"
#include "network_error.h"

class Ota {
public:
    // The maximum URL length in bytes, shared with the config portal.
    static constexpr std::size_t kMaxUrlLength = 255;

    // Accept an absolute HTTP(S) URL, or an empty value to use the default.
    // URLs must be ASCII; non-ASCII characters must be percent-encoded.
    static bool IsValidUrl(std::string_view url);

    Ota();
    ~Ota();

    NetworkResult<> CheckVersion();
    esp_err_t Activate();
    bool HasActivationChallenge() { return has_activation_challenge_; }
    bool HasNewVersion() { return has_new_version_; }
    // Mini Taco: the server's answer carried "assets": {"version", "url"}, a picture image it wants the Mini to hold.
    bool HasAssetsOffer() { return has_assets_offer_; }
    const std::string& GetAssetsVersion() const { return assets_version_; }
    const std::string& GetAssetsUrl() const { return assets_url_; }
    bool HasMqttConfig() { return has_mqtt_config_; }
    bool HasWebsocketConfig() { return has_websocket_config_; }
    bool HasActivationCode() { return has_activation_code_; }
    bool HasServerTime() { return has_server_time_; }
    bool StartUpgrade(std::function<void(int progress, size_t speed)> callback);
    static bool Upgrade(const std::string& firmware_url, std::function<void(int progress, size_t speed)> callback);
    void MarkCurrentVersionValid();

    const std::string& GetFirmwareVersion() const { return firmware_version_; }
    const std::string& GetCurrentVersion() const { return current_version_; }
    // Mini Taco: names for the screen. Every Mini build has the same version number, so the screen shows the
    // build's own name, "2.6.0+facaa21", as the admin page does. On other boards both are the plain version.
    // The plain number is still what is compared and what is sent to the server.
    static std::string CurrentBuildName();
    const std::string& GetFirmwareName() const { return firmware_name_.empty() ? firmware_version_ : firmware_name_; }
    const std::string& GetFirmwareUrl() const { return firmware_url_; }
    const std::string& GetActivationMessage() const { return activation_message_; }
    const std::string& GetActivationCode() const { return activation_code_; }
    std::string GetCheckVersionUrl();

private:
    std::string activation_message_;
    std::string activation_code_;
    bool has_new_version_ = false;
    bool has_assets_offer_ = false;
    std::string assets_version_;
    std::string assets_url_;
    bool has_mqtt_config_ = false;
    bool has_websocket_config_ = false;
    bool has_server_time_ = false;
    bool has_activation_code_ = false;
    bool has_serial_number_ = false;
    bool has_activation_challenge_ = false;
    std::string current_version_;
    std::string firmware_version_;
    std::string firmware_name_;
    std::string firmware_url_;
    std::string activation_challenge_;
    std::string serial_number_;
    int activation_timeout_ms_ = 30000;

    std::function<void(int progress, size_t speed)> upgrade_callback_;
    std::expected<std::vector<int>, std::string> ParseVersion(const std::string& version);
    bool IsNewVersionAvailable(const std::string& currentVersion, const std::string& newVersion);
    std::string GetActivationPayload();
    std::unique_ptr<Http> SetupHttp();
};

#endif // _OTA_H
