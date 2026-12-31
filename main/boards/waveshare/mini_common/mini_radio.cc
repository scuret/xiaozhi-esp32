#include "mini_radio.h"
#include "mini_radio_logic.h"

#include <esp_event.h>
#include <esp_log.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs.h>

#define TAG "MiniRadio"

namespace mini {
namespace {

RadioWatch watch;

// The Wi-Fi library reads this key when it starts, so a kept power is in force from the first try of the next start.
int8_t KeptPower() {
    nvs_handle_t nvs;
    int8_t v = 0;
    if (nvs_open("wifi", NVS_READONLY, &nvs) != ESP_OK) return 0;
    if (nvs_get_i8(nvs, "max_tx_power", &v) != ESP_OK) v = 0;
    nvs_close(nvs);
    return v;
}
void KeepPower(int8_t v) {
    nvs_handle_t nvs;
    if (nvs_open("wifi", NVS_READWRITE, &nvs) != ESP_OK) return;
    esp_err_t err = v == 0 ? nvs_erase_key(nvs, "max_tx_power") : nvs_set_i8(nvs, "max_tx_power", v);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) nvs_commit(nvs);
    nvs_close(nvs);
}

void OnWifi(void*, esp_event_base_t, int32_t id, void* data) {
    if (id == WIFI_EVENT_STA_CONNECTED) {
        if (watch.OnJoined()) {
            KeepPower(watch.power);
            ESP_LOGW(TAG, "joined at sending power %d (quarter dBm, 0 is full), kept for the next start", watch.power);
        }
        return;
    }
    if (id != WIFI_EVENT_STA_DISCONNECTED) return;
    int8_t before = watch.power;
    if (!watch.OnDropped(static_cast<wifi_event_sta_disconnected_t*>(data)->reason)) return;
    // 0 is not a power the driver takes: full power is 80 quarter dBm, and the driver caps it at what the board allows.
    esp_wifi_set_max_tx_power(watch.power == 0 ? 80 : watch.power);
    ESP_LOGW(TAG, "%d joins unanswered, sending power moved from %d to %d (quarter dBm, 0 is full)", kRadioUnanswered, before, watch.power);
}

void Wait(void*) {
    // The event loop is made a little after the board is. Registering fails until then.
    while (esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &OnWifi, nullptr, nullptr) != ESP_OK) vTaskDelay(pdMS_TO_TICKS(200));
    ESP_LOGI(TAG, "watching for unanswered joins, starting power %d (quarter dBm, 0 is full)", watch.power);
    vTaskDelete(nullptr);
}

}  // namespace

void RadioStart() {
    watch.power = KeptPower();
    xTaskCreate(&Wait, "mini_radio", 3072, nullptr, 2, nullptr);
}

}  // namespace mini
