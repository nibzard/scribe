#include "battery.h"
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

static const char* TAG = "SCRIBE_BATTERY";

namespace {

// Battery percentage calculation
struct BatteryCurve {
    float voltage;
    int percentage;
};

// Approximate LiPo discharge curve (per-cell for 2S pack)
constexpr BatteryCurve kBatteryCurve[] = {
    {4.2f, 100},
    {4.0f, 90},
    {3.85f, 70},
    {3.7f, 50},
    {3.6f, 30},
    {3.5f, 15},
    {3.3f, 5},
    {3.0f, 0},
};

// The estimate for the time before the monitor gives a value
constexpr float kEstimatedCellVoltage = 3.85f;

// The device does not run below this voltage. A lower value means that the read failed or
// that the monitor is off.
constexpr float kMinimumPackVoltage = 5.0f;

// The pack has two cells in series. The monitor reads the voltage of the pack.
constexpr float kCells = 2.0f;

}  // namespace

Battery& Battery::getInstance() {
    static Battery instance;
    return instance;
}

esp_err_t Battery::init() {
    ESP_LOGI(TAG, "Initializing battery monitor...");

    // Initialize IO expander for charge status.
    tab5::IOExpander::getInstance().init();

    // Initialize INA226 power monitor.
    ina226_ready_ = ina226_.init();
    if (ina226_ready_) {
        tab5::Ina226::Config cfg;
        cfg.sampling_rate = tab5::Ina226::Sampling::Rate16;
        cfg.bus_conversion_time = tab5::Ina226::ConversionTime::Us1100;
        cfg.shunt_conversion_time = tab5::Ina226::ConversionTime::Us1100;
        cfg.mode = tab5::Ina226::Mode::ShuntAndBus;
        cfg.shunt_res = 0.005f;
        cfg.max_expected_current = 2.0f;
        if (ina226_.configure(cfg) != ESP_OK) {
            ESP_LOGW(TAG, "The battery monitor has no configuration. Readings can be wrong.");
        }
        // The monitor averages 16 pairs of one shunt conversion and one bus conversion. The first
        // complete value comes after 16 x (1.1 ms + 1.1 ms) = 35.2 ms.
        vTaskDelay(pdMS_TO_TICKS(50));
    } else {
        ESP_LOGW(TAG, "INA226 not detected; battery readings will be estimated");
    }

    update();

    ESP_LOGI(TAG, "Battery monitor initialized: %d%% (%s)", getPercentage(),
             hasMonitorValue() ? "measured" : "estimated");
    return ESP_OK;
}

esp_err_t Battery::readCellVoltage(float& out) {
    if (!ina226_ready_) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    // INA226 reports pack voltage; convert to per-cell voltage for 2S pack.
    float pack_voltage = 0.0f;
    esp_err_t ret = ina226_.readBusVoltage(pack_voltage);
    if (ret != ESP_OK) {
        return ret;
    }
    if (pack_voltage < kMinimumPackVoltage || pack_voltage > 10.0f) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    out = pack_voltage / kCells;
    return ESP_OK;
}

bool Battery::update() {
    float cell_voltage = 0.0f;
    esp_err_t ret = readCellVoltage(cell_voltage);
    bool measured = (ret == ESP_OK);
    if (measured) {
        has_monitor_value_.store(true);
    } else if (has_monitor_value_.load()) {
        // Keep the last good value. The log comes one time for each failure.
        if (last_read_ok_) {
            ESP_LOGW(TAG, "The battery monitor did not answer: %s. The last value stays.",
                     esp_err_to_name(ret));
        }
        cell_voltage = voltage_.load();
    } else {
        if (last_read_ok_) {
            ESP_LOGW(TAG, "The battery monitor gave no value: %s. Show an estimate.",
                     esp_err_to_name(ret));
        }
        cell_voltage = kEstimatedCellVoltage;
    }
    last_read_ok_ = measured;

    voltage_.store(cell_voltage);
    percentage_.store(voltageToPercentage(cell_voltage));
    charging_.store(tab5::IOExpander::getInstance().isCharging());

    // The current and the power have no estimate. A failed read keeps the last good value, and
    // before the first good read there is no value. The power needs the voltage of the monitor:
    // with an estimate, it would be an estimate too.
    float current = 0.0f;
    if (ina226_ready_ && has_monitor_value_.load() && ina226_.readCurrent(current) == ESP_OK) {
        current_.store(current);
        power_mw_.store(cell_voltage * kCells * current * 1000.0f);
        has_power_value_.store(true);
    }

    ESP_LOGD(TAG, "Battery: %d%%, %.2fV, Charging: %s",
             percentage_.load(), voltage_.load(), charging_.load() ? "yes" : "no");
    return measured;
}

int Battery::voltageToPercentage(float voltage) {
    if (voltage > 4.2f) voltage = 4.2f;
    if (voltage < 3.0f) voltage = 3.0f;

    for (size_t i = 0; i < sizeof(kBatteryCurve) / sizeof(BatteryCurve) - 1; i++) {
        if (voltage >= kBatteryCurve[i + 1].voltage) {
            float t = (voltage - kBatteryCurve[i + 1].voltage) /
                      (kBatteryCurve[i].voltage - kBatteryCurve[i + 1].voltage);
            return kBatteryCurve[i + 1].percentage +
                   t * (kBatteryCurve[i].percentage - kBatteryCurve[i + 1].percentage);
        }
    }
    return 0;
}

bool Battery::isLow() const {
    // An estimate is not a measurement: do not warn the user about an empty battery.
    return has_monitor_value_.load() && percentage_.load() <= 20;
}

int Battery::getPercentage() const {
    return percentage_.load();
}

float Battery::getVoltage() const {
    return voltage_.load();
}

bool Battery::isCharging() const {
    return charging_.load();
}

float Battery::getCurrent() const {
    return current_.load();
}

float Battery::getPowerMw() const {
    return power_mw_.load();
}
