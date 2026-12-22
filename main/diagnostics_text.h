#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// The facts of one diagnostics report. `diagnostics_report.cpp` reads them on the device from
// the hardware, from the services and from the settings. `formatDiagnosticsReport()` makes
// the text of the report from them. The text has no dependency on the hardware, thus the host
// tests compare it with the text that the device writes.
struct DiagnosticsFacts {
    // Header and system
    const char* version = "";
    std::string time_iso;
    std::string chip_name = "Unknown";
    int cores = 0;
    int cpu_mhz = 0;
    uint32_t flash_mb = 0;
    size_t internal_free_kb = 0;
    size_t internal_total_kb = 0;
    size_t internal_largest_kb = 0;
    bool has_psram = false;
    size_t psram_free_kb = 0;
    size_t psram_total_kb = 0;
    size_t psram_largest_kb = 0;
    uint64_t uptime_s = 0;
    const char* idf_version = "";

    // The card
    bool card_mounted = false;
    bool card_suspended = false;
    uint32_t card_free_mb = 0;

    // The battery
    int battery_percent = 0;
    bool battery_charging = false;

    // Wi-Fi
    bool wifi_enabled = false;
    bool wifi_connected = false;
    std::string ssid;

    // The devices
    bool speaker_ready = false;
    bool microphones_ready = false;
    bool imu_ready = false;

    // The settings. The labels are the texts that the report shows.
    std::string theme_id;
    int font_size = 0;
    const char* keyboard_layout = "";
    int keyboard_layout_value = 0;
    int auto_sleep = 0;
    std::string orientation_label;
    bool backup_enabled = false;
    bool wifi_auto = false;
};

// The text of the diagnostics report. Each section ends with an empty line.
std::string formatDiagnosticsReport(const DiagnosticsFacts& facts);
