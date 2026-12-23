#pragma once

#include <esp_err.h>
#include <atomic>
#include "../scribe_hw/tab5_ina226.h"
#include "../scribe_hw/tab5_io_expander.h"

// Battery monitoring with the INA226 power monitor
class Battery {
public:
    static Battery& getInstance();

    // Initialize battery monitoring
    esp_err_t init();

    // Get battery percentage (0-100)
    int getPercentage() const;

    // Get battery voltage in volts, for one cell
    float getVoltage() const;

    // Check if battery is low (20% or less). The value is false when the battery monitor
    // gave no value.
    bool isLow() const;

    // Check if device is charging. The value is false when the read fails.
    bool isCharging() const;

    // Read the battery. A failed read keeps the last good value, so one bad read on the I2C
    // bus cannot show "battery empty". The function returns false when it has no value from
    // the monitor and shows an estimate. Call the function from a task that can wait for
    // the I2C bus, not from the UI task.
    bool update();

    // True after `update` read a value from the monitor
    bool hasMonitorValue() const { return has_monitor_value_.load(); }

    // The current of the battery in amperes, with the sign of the monitor. The power of the
    // battery in milliwatts: the voltage of the pack times the current. The monitor sits between
    // the battery and the device, thus on USB the values are not those of the device.
    float getCurrent() const;
    float getPowerMw() const;

    // True after `update` read a current from the monitor. Before that, the values above are 0.
    bool hasPowerValue() const { return has_power_value_.load(); }

private:
    Battery() = default;
    ~Battery() = default;

    // The main task writes these values. Other tasks read them.
    std::atomic<int> percentage_{100};
    std::atomic<float> voltage_{4.2f};
    std::atomic<bool> charging_{false};
    std::atomic<bool> has_monitor_value_{false};
    std::atomic<float> current_{0.0f};
    std::atomic<float> power_mw_{0.0f};
    std::atomic<bool> has_power_value_{false};

    tab5::Ina226 ina226_{};
    bool ina226_ready_{false};
    // The last read gave a value. Only the main task reads and writes it.
    bool last_read_ok_ = true;

    // Read the voltage of one cell. The function returns an error when the read fails or
    // when the value is not possible for the battery.
    esp_err_t readCellVoltage(float& out);

    // Convert voltage to percentage
    int voltageToPercentage(float voltage);
};
