#include "diagnostics_text.h"

#include <cstdarg>
#include <cstdio>

namespace {

// Add one formatted line to the report. A long line is cut at 255 characters.
void appendLine(std::string& out, const char* format, ...) __attribute__((format(printf, 2, 3)));
void appendLine(std::string& out, const char* format, ...) {
    char buf[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    out += buf;
    out += '\n';
}

const char* yesNo(bool value) {
    return value ? "yes" : "no";
}

}  // namespace

// The order of the lines is the order of a search for a defect: the time and the clock first
// (a report without a correct time is difficult to compare with a log), then the resources of
// the chip, then each group of devices, then the settings.
std::string formatDiagnosticsReport(const DiagnosticsFacts& f) {
    const DeviceFacts& d = f.device;
    std::string report;
    report.reserve(2048);

    appendLine(report, "Scribe diagnostics");
    appendLine(report, "Version: %s", f.version);
    appendLine(report, "Timestamp: %s", d.time_iso.c_str());
    // A clock that no network set makes the connection to GitHub fail. The line separates that
    // defect from a defect of the token. The flag is true after a time server set the clock in
    // this session. After a boot, the clock of the board can have the correct time before that:
    // the time stamp above shows the time of the device.
    appendLine(report, "Clock: %s",
               d.clock_synced ? "synchronized by a time server" : "not synchronized since the boot");
    report += '\n';

    report += "System\n";
    appendLine(report, "Chip: %s (%d cores)", d.chip_name.c_str(), d.cores);
    appendLine(report, "CPU: %d MHz", d.cpu_mhz);
    appendLine(report, "Flash: %lu MB", static_cast<unsigned long>(d.flash_mb));
    appendLine(report, "Internal RAM: %zu/%zu KB (largest %zu)", d.internal_free_kb,
               d.internal_total_kb, d.internal_largest_kb);
    appendLine(report, "DMA memory: %zu KB free (largest block %zu KB)", d.dma_free_kb,
               d.dma_largest_kb);
    if (d.has_psram) {
        appendLine(report, "PSRAM: %zu/%zu KB (largest %zu)", d.psram_free_kb, d.psram_total_kb,
                   d.psram_largest_kb);
    } else {
        appendLine(report, "PSRAM: not available");
    }
    if (d.ui_total_kb > 0) {
        appendLine(report, "LVGL memory: %zu/%zu KB (largest %zu)", d.ui_free_kb, d.ui_total_kb,
                   d.ui_largest_kb);
    } else {
        appendLine(report, "LVGL memory: no value");
    }
    if (d.soc_available) {
        appendLine(report, "SoC temperature: %.1f C", d.soc_celsius);
    } else {
        // The sensor gives no value when it is not on the chip or when the value is out of its
        // range. The report does not show the old number of the sensor.
        appendLine(report, "SoC temperature: no value");
    }
    appendLine(report, "Uptime: %llu s", static_cast<unsigned long long>(d.uptime_s));
    appendLine(report, "ESP-IDF: %s", d.idf_version);
    report += '\n';

    report += "Storage\n";
    appendLine(report, "SD card: %s",
               d.card_mounted ? (d.card_suspended ? "Not available" : "Mounted") : "Not mounted");
    appendLine(report, "Free space: %zu MB", static_cast<size_t>(d.card_mounted ? d.card_free_mb : 0));
    report += '\n';

    report += "Battery\n";
    if (d.battery_charging) {
        appendLine(report, "Charge: %d%% (Charging)", d.battery_percent);
    } else {
        appendLine(report, "Charge: %d%%", d.battery_percent);
    }
    // The monitor of the battery gives the voltage. Without a value from the monitor, the device
    // estimates the voltage from the charge, and the report says so.
    appendLine(report, "Cell voltage: %.2f V (%s)", d.battery_cell_voltage,
               d.battery_measured ? "measured" : "estimate");
    // The monitor sits between the battery and the device. On the battery, the power is that of
    // the device; on USB, it is the power that goes to the battery or comes from it.
    appendLine(report, "%s", batteryPowerText(d).c_str());
    report += '\n';

    report += "WiFi\n";
    appendLine(report, "Enabled: %s", yesNo(d.wifi_enabled));
    appendLine(report, "Connected: %s", yesNo(d.wifi_connected));
    if (d.wifi_connected && !d.ssid.empty()) {
        appendLine(report, "SSID: %s", d.ssid.c_str());
    }
    // The device has an address only during a connection. It has a MAC address only after the
    // first start of the driver of the Wi-Fi.
    if (!d.ip.empty()) {
        appendLine(report, "IP: %s", d.ip.c_str());
    }
    if (!d.mac.empty()) {
        appendLine(report, "MAC: %s", d.mac.c_str());
    }
    report += '\n';

    report += "Audio/IMU\n";
    // The audio path opens when a sound plays and closes after it. The line does not say that the
    // speaker or the microphones are absent.
    appendLine(report, "Audio: %s", d.audio_open ? "open (speaker, mics)" : "opens on demand");
    appendLine(report, "IMU: %s", d.imu_ready ? "ready" : "not detected");
    report += '\n';

    report += "Settings\n";
    appendLine(report, "Theme: %s", f.theme_id.c_str());
    appendLine(report, "Font size: %d", f.font_size);
    appendLine(report, "Keyboard layout: %s (%d)", f.keyboard_layout, f.keyboard_layout_value);
    appendLine(report, "Auto-sleep: %d", f.auto_sleep);
    appendLine(report, "Orientation: %s", f.orientation_label.c_str());
    appendLine(report, "Backup enabled: %s", yesNo(f.backup_enabled));
    appendLine(report, "WiFi mode: %s", f.wifi_auto ? "auto" : "off");

    return report;
}
