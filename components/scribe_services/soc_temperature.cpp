// ABOUTME: Reads the temperature of the chip die through the on-chip sensor of the ESP32-P4.
// ABOUTME: The Diagnostics screen and the diagnostics report show the value, so the user can
// ABOUTME: see how hot the chip runs.
#include "soc_temperature.h"

#include <driver/temperature_sensor.h>
#include <esp_log.h>

namespace soc_temperature {

// The sensor has ranges with a different accuracy. This range covers a device in a cold
// room and a device that is too hot, with an error of 1 degree.
constexpr int kRangeMinC = -10;
constexpr int kRangeMaxC = 80;

static const char* TAG = "SCRIBE_TEMP";
static temperature_sensor_handle_t s_handle = nullptr;

static esp_err_t init() {
    if (s_handle) {
        return ESP_OK;
    }
    temperature_sensor_config_t cfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(kRangeMinC, kRangeMaxC);
    esp_err_t ret = temperature_sensor_install(&cfg, &s_handle);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "The temperature sensor is not available: %s", esp_err_to_name(ret));
        return ret;
    }
    ret = temperature_sensor_enable(s_handle);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "The temperature sensor did not start: %s", esp_err_to_name(ret));
        temperature_sensor_uninstall(s_handle);
        s_handle = nullptr;
        return ret;
    }
    ESP_LOGI(TAG, "Die temperature sensor ready");
    return ESP_OK;
}

bool readCelsius(float& out_celsius) {
    if (!s_handle && init() != ESP_OK) {
        return false;
    }
    // The driver logs an error when the value is out of the range of the sensor.
    return temperature_sensor_get_celsius(s_handle, &out_celsius) == ESP_OK;
}

}  // namespace soc_temperature
