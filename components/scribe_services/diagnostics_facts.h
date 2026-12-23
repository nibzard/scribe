// ABOUTME: The facts of the device that the Diagnostics screen shows and that the diagnostics
// ABOUTME: report writes. One reader gives both the same values.
// ABOUTME: The header needs no header of the hardware: the host tests of the screens compile the
// ABOUTME: screen and give their own facts.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

// The state of the device at one moment. The sizes are in kilobytes (KB) and in megabytes (MB),
// as the screen and the report show them.
struct DeviceFacts {
    // The chip and its memory
    std::string chip_name = "Unknown";
    int cores = 0;
    int cpu_mhz = 0;
    uint32_t flash_mb = 0;
    size_t internal_free_kb = 0;
    size_t internal_total_kb = 0;
    size_t internal_largest_kb = 0;
    // The internal memory that direct memory access (DMA) can reach. The buffers of LVGL and
    // the driver of the Wi-Fi chip use it.
    size_t dma_free_kb = 0;
    size_t dma_largest_kb = 0;
    bool has_psram = false;
    size_t psram_free_kb = 0;
    size_t psram_total_kb = 0;
    size_t psram_largest_kb = 0;
    // The pool of LVGL: the memory of the objects of every screen. It has one fixed size, and a
    // screen cannot be made when the pool is full. The total is 0 when LVGL has no pool.
    size_t ui_free_kb = 0;
    size_t ui_total_kb = 0;
    size_t ui_largest_kb = 0;
    uint64_t uptime_s = 0;
    const char* idf_version = "";

    // The temperature of the chip. `soc_available` is false when the sensor gave no value.
    bool soc_available = false;
    float soc_celsius = 0.0f;

    // The clock. `time_iso` is the time in UTC, for example 2026-12-22T09:00:00Z.
    std::string time_iso;
    bool clock_synced = false;

    // The card
    bool card_mounted = false;
    bool card_suspended = false;
    uint32_t card_free_mb = 0;

    // The battery
    int battery_percent = 0;
    bool battery_charging = false;
    // The monitor of the battery gave a value. Without it, the voltage is an estimate.
    bool battery_measured = false;
    float battery_cell_voltage = 0.0f;

    // The monitor of the battery sits between the battery and the device. Its values are those of
    // the device only when the device runs on the battery. The values have the sign of the
    // monitor. `battery_power_measured` is false when the monitor gave no value.
    bool battery_power_measured = false;
    float battery_current_ma = 0.0f;
    float battery_power_mw = 0.0f;

    // Wi-Fi. The name of the network is there only during a connection. An address is empty
    // when the device has none.
    bool wifi_enabled = false;
    bool wifi_connected = false;
    std::string ssid;
    std::string ip;
    std::string mac;

    // The other devices. The audio path is open only while a sound plays.
    bool audio_open = false;
    bool imu_ready = false;
};

// A value in thousandths of a unit, as a short text. Below one unit the text has the number in
// thousandths ("486 mW"). From one unit it has two digits after the point ("1.23 W").
inline std::string formatMilli(float value, const char* small_unit, const char* unit) {
    char text[32];
    const float magnitude = (value < 0.0f) ? -value : value;
    if (magnitude < 1000.0f) {
        std::snprintf(text, sizeof(text), "%ld %s", std::lround(value), small_unit);
    } else {
        std::snprintf(text, sizeof(text), "%.2f %s", static_cast<double>(value) / 1000.0, unit);
    }
    return text;
}

// The text of the power and of the current of the battery. The Diagnostics screen and the
// diagnostics report show the same text. Without a value from the monitor, the text says so.
inline std::string batteryPowerText(const DeviceFacts& f) {
    if (!f.battery_power_measured) {
        return "Battery power: no value";
    }
    return "Battery power: " + formatMilli(f.battery_power_mw, "mW", "W") + ", current " +
           formatMilli(f.battery_current_ma, "mA", "A");
}

// Reads the facts from the hardware and from the services. Call the function from the UI task
// only: the sensor of the chip temperature starts on its first call, and the pool of LVGL belongs
// to the UI task.
DeviceFacts readDeviceFacts();
