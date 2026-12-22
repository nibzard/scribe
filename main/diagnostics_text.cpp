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

std::string formatDiagnosticsReport(const DiagnosticsFacts& f) {
    std::string report;
    report.reserve(2048);

    appendLine(report, "Scribe diagnostics");
    appendLine(report, "Version: %s", f.version);
    appendLine(report, "Timestamp: %s", f.time_iso.c_str());
    report += '\n';

    report += "System\n";
    appendLine(report, "Chip: %s (%d cores)", f.chip_name.c_str(), f.cores);
    appendLine(report, "CPU: %d MHz", f.cpu_mhz);
    appendLine(report, "Flash: %lu MB", static_cast<unsigned long>(f.flash_mb));
    appendLine(report, "Internal RAM: %zu/%zu KB (largest %zu)", f.internal_free_kb, f.internal_total_kb,
               f.internal_largest_kb);
    if (f.has_psram) {
        appendLine(report, "PSRAM: %zu/%zu KB (largest %zu)", f.psram_free_kb, f.psram_total_kb,
                   f.psram_largest_kb);
    } else {
        appendLine(report, "PSRAM: not available");
    }
    appendLine(report, "Uptime: %llu s", static_cast<unsigned long long>(f.uptime_s));
    appendLine(report, "ESP-IDF: %s", f.idf_version);
    report += '\n';

    report += "Storage\n";
    appendLine(report, "SD card: %s",
               f.card_mounted ? (f.card_suspended ? "Not available" : "Mounted") : "Not mounted");
    appendLine(report, "Free space: %zu MB", static_cast<size_t>(f.card_mounted ? f.card_free_mb : 0));
    report += '\n';

    report += "Battery\n";
    appendLine(report, "Charge: %d%% %s", f.battery_percent, f.battery_charging ? "(Charging)" : "");
    report += '\n';

    report += "WiFi\n";
    appendLine(report, "Enabled: %s", yesNo(f.wifi_enabled));
    appendLine(report, "Connected: %s", yesNo(f.wifi_connected));
    if (f.wifi_connected && !f.ssid.empty()) {
        appendLine(report, "SSID: %s", f.ssid.c_str());
    }
    report += '\n';

    report += "Audio/IMU\n";
    appendLine(report, "Speaker: %s", yesNo(f.speaker_ready));
    appendLine(report, "Microphones: %s", yesNo(f.microphones_ready));
    appendLine(report, "IMU: %s", f.imu_ready ? "ready" : "not detected");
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
