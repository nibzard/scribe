// ABOUTME: Host tests for the text of the diagnostics report (main/diagnostics_text.h).
// ABOUTME: The report is a file in Logs/ on the card. Each test compares the whole text.

#include <unity.h>
#include "diagnostics_text.h"

#include <string>
#include <vector>

void setUp() {}
void tearDown() {}

// The text of a list of lines. Each line ends with a new line.
std::string lines(std::initializer_list<const char*> list) {
    std::string out;
    for (const char* line : list) {
        out += line;
        out += '\n';
    }
    return out;
}

// True when the report has the line. The line ends with a new line: "Uptime: 1 s" does not
// match "Uptime: 123 s".
bool hasLine(const std::string& report, const std::string& line) {
    return report.find(line + "\n") != std::string::npos;
}

// The facts of a device where everything is on and measured.
DiagnosticsFacts completeFacts() {
    DiagnosticsFacts f;
    f.version = "0.2.0";
    DeviceFacts& d = f.device;
    d.time_iso = "2026-12-22T09:00:00Z";
    d.clock_synced = true;
    d.chip_name = "ESP32-P4";
    d.cores = 2;
    d.cpu_mhz = 360;
    d.flash_mb = 16;
    d.internal_free_kb = 300;
    d.internal_total_kb = 768;
    d.internal_largest_kb = 100;
    d.dma_free_kb = 180;
    d.dma_largest_kb = 64;
    d.has_psram = true;
    d.psram_free_kb = 30720;
    d.psram_total_kb = 32768;
    d.psram_largest_kb = 1024;
    d.ui_free_kb = 96;
    d.ui_total_kb = 128;
    d.ui_largest_kb = 20;
    d.soc_available = true;
    d.soc_celsius = 42.5f;
    d.uptime_s = 123;
    d.idf_version = "v5.5.2";
    d.card_mounted = true;
    d.card_free_mb = 1177;
    d.battery_percent = 77;
    d.battery_charging = true;
    d.battery_measured = true;
    d.battery_cell_voltage = 3.85f;
    d.battery_power_measured = true;
    d.battery_current_ma = -123.0f;
    d.battery_power_mw = -947.1f;
    d.wifi_enabled = true;
    d.wifi_connected = true;
    d.ssid = "net";
    d.ip = "192.168.1.5";
    d.mac = "24:6F:28:AA:BB:CC";
    d.audio_open = true;
    d.imu_ready = true;
    f.theme_id = "dracula";
    f.font_size = 16;
    f.keyboard_layout = "US (English)";
    f.keyboard_layout_value = 0;
    f.auto_sleep = 2;
    f.orientation_label = "Auto";
    f.backup_enabled = true;
    f.wifi_auto = true;
    return f;
}

// The text of the report of that device. A reader of the report and a tool that parses it can
// depend on the names of the lines.
const std::string kCompleteReport =
    lines({"Scribe diagnostics", "Version: 0.2.0", "Timestamp: 2026-12-22T09:00:00Z",
           "Clock: synchronized by a time server"}) +
    "\n" +
    lines({"System",
           "Chip: ESP32-P4 (2 cores)",
           "CPU: 360 MHz",
           "Flash: 16 MB",
           "Internal RAM: 300/768 KB (largest 100)",
           "DMA memory: 180 KB free (largest block 64 KB)",
           "PSRAM: 30720/32768 KB (largest 1024)",
           "LVGL memory: 96/128 KB (largest 20)",
           "SoC temperature: 42.5 C",
           "Uptime: 123 s",
           "ESP-IDF: v5.5.2"}) +
    "\n" +
    lines({"Storage", "SD card: Mounted", "Free space: 1177 MB"}) + "\n" +
    lines({"Battery", "Charge: 77% (Charging)", "Cell voltage: 3.85 V (measured)",
           "Battery power: -947 mW, current -123 mA"}) + "\n" +
    lines({"WiFi", "Enabled: yes", "Connected: yes", "SSID: net", "IP: 192.168.1.5",
           "MAC: 24:6F:28:AA:BB:CC"}) +
    "\n" +
    lines({"Audio/IMU", "Audio: open (speaker, mics)", "IMU: ready"}) + "\n" +
    lines({"Settings",
           "Theme: dracula",
           "Font size: 16",
           "Keyboard layout: US (English) (0)",
           "Auto-sleep: 2",
           "Orientation: Auto",
           "Backup enabled: yes",
           "WiFi mode: auto"});

// The report has a section for each group of facts, in a fixed order. An empty line separates
// the sections. The last section has no empty line after it.
void test_the_report_has_a_section_for_each_group_of_facts(void) {
    const std::string report = formatDiagnosticsReport(completeFacts());
    TEST_ASSERT_EQUAL_STRING(kCompleteReport.c_str(), report.c_str());
    TEST_ASSERT_TRUE(report.empty() || report.back() == '\n');
    size_t empty_lines = 0;
    size_t start = 0;
    while (start < report.size()) {
        const size_t end = report.find('\n', start);
        if (end == start) {
            ++empty_lines;
        }
        start = end + 1;
    }
    TEST_ASSERT_EQUAL_size_t(6, empty_lines);
}

// A device without PSRAM says so. The numbers of the PSRAM have no meaning then.
void test_without_psram_the_report_says_that_psram_is_not_available(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.has_psram = false;
    f.device.psram_free_kb = 30720;
    f.device.psram_total_kb = 32768;
    std::string report = formatDiagnosticsReport(f);
    const std::string no_psram = "PSRAM: not available\n";
    const size_t position = report.find(no_psram);
    TEST_ASSERT_TRUE(position != std::string::npos);
    // The rest of the report is the same.
    report.replace(position, no_psram.size(), "PSRAM: 30720/32768 KB (largest 1024)\n");
    TEST_ASSERT_EQUAL_STRING(kCompleteReport.c_str(), report.c_str());
}

// The report says whether a time server set the clock. A clock that no network set makes the
// connection to GitHub fail.
void test_the_report_shows_the_state_of_the_clock(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.clock_synced = false;
    f.device.time_iso = "2026-01-12T00:00:04Z";
    std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(hasLine(report, "Timestamp: 2026-01-12T00:00:04Z"));
    TEST_ASSERT_TRUE(hasLine(report, "Clock: not synchronized since the boot"));
    TEST_ASSERT_FALSE(hasLine(report, "Clock: synchronized by a time server"));
    // The rest of the report is the same.
    const std::string changed =
        lines({"Timestamp: 2026-01-12T00:00:04Z", "Clock: not synchronized since the boot"});
    const std::string before =
        lines({"Timestamp: 2026-12-22T09:00:00Z", "Clock: synchronized by a time server"});
    const size_t position = report.find(changed);
    TEST_ASSERT_TRUE(position != std::string::npos);
    report.replace(position, changed.size(), before);
    TEST_ASSERT_EQUAL_STRING(kCompleteReport.c_str(), report.c_str());
}

// The memory that direct memory access can reach and the pool of LVGL are small. A defect of
// the memory shows there first.
void test_the_report_shows_the_memory_of_dma_and_of_lvgl(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.dma_free_kb = 37;
    f.device.dma_largest_kb = 16;
    f.device.ui_free_kb = 9;
    f.device.ui_total_kb = 128;
    f.device.ui_largest_kb = 1;
    const std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(hasLine(report, "DMA memory: 37 KB free (largest block 16 KB)"));
    TEST_ASSERT_TRUE(hasLine(report, "LVGL memory: 9/128 KB (largest 1)"));

    // A build of LVGL without a pool gives no value.
    DiagnosticsFacts g = completeFacts();
    g.device.ui_total_kb = 0;
    const std::string other = formatDiagnosticsReport(g);
    TEST_ASSERT_TRUE(hasLine(other, "LVGL memory: no value"));
    TEST_ASSERT_FALSE(other.find("LVGL memory: 96") != std::string::npos);
}

// The sensor of the chip has a value in its range only. Out of the range, the report says that
// there is no value.
void test_the_report_shows_the_temperature_of_the_chip_or_no_value(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.soc_celsius = -5.2f;
    TEST_ASSERT_TRUE(hasLine(formatDiagnosticsReport(f), "SoC temperature: -5.2 C"));
    f.device.soc_celsius = 79.96f;
    TEST_ASSERT_TRUE(hasLine(formatDiagnosticsReport(f), "SoC temperature: 80.0 C"));

    f = completeFacts();
    f.device.soc_available = false;
    f.device.soc_celsius = 42.5f;
    const std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(hasLine(report, "SoC temperature: no value"));
    TEST_ASSERT_FALSE(hasLine(report, "SoC temperature: 42.5 C"));
}

// The card can be absent, mounted, or mounted but given to the computer (USB drive mode).
void test_the_report_shows_the_state_of_the_card(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.card_mounted = false;
    f.device.card_free_mb = 1177;
    std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("SD card: Not mounted\nFree space: 0 MB\n") != std::string::npos);

    f = completeFacts();
    f.device.card_suspended = true;
    report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("SD card: Not available\nFree space: 1177 MB\n") != std::string::npos);

    f = completeFacts();
    f.device.card_mounted = false;
    f.device.card_suspended = true;
    report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("SD card: Not mounted\n") != std::string::npos);
}

// The monitor of the battery gives the voltage. Without a value from the monitor, the device
// estimates the voltage, and the report says so.
void test_the_report_shows_the_charge_and_the_voltage_of_the_battery(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.battery_percent = 0;
    f.device.battery_charging = false;
    f.device.battery_measured = false;
    f.device.battery_cell_voltage = 3.85f;
    f.device.battery_power_measured = false;
    std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("Battery\nCharge: 0%\nCell voltage: 3.85 V (estimate)\n"
                                 "Battery power: no value\n\n") != std::string::npos);

    f.device.battery_measured = true;
    f.device.battery_power_measured = true;
    f.device.battery_cell_voltage = 4.171f;
    report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("Charge: 0%\nCell voltage: 4.17 V (measured)\n") != std::string::npos);

    // A line has no space at its end.
    TEST_ASSERT_FALSE(report.find(" \n") != std::string::npos);
}

// The monitor of the battery sits between the battery and the device. It gives the power and the
// current of the battery, with the sign of the monitor. Without a value, the report says so.
void test_the_report_shows_the_power_and_the_current_of_the_battery(void) {
    TEST_ASSERT_TRUE(hasLine(formatDiagnosticsReport(completeFacts()),
                             "Battery power: -947 mW, current -123 mA"));

    // The numbers have no meaning when the monitor gave no value.
    DiagnosticsFacts f = completeFacts();
    f.device.battery_power_measured = false;
    std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("Cell voltage: 3.85 V (measured)\nBattery power: no value\n\n") !=
                     std::string::npos);

    // From one watt and from one ampere, the text has the larger unit.
    f.device.battery_power_measured = true;
    f.device.battery_power_mw = 9501.8f;
    f.device.battery_current_ma = 1234.0f;
    TEST_ASSERT_TRUE(hasLine(formatDiagnosticsReport(f), "Battery power: 9.50 W, current 1.23 A"));
    f.device.battery_power_mw = -0.4f;
    f.device.battery_current_ma = 999.6f;
    TEST_ASSERT_TRUE(hasLine(formatDiagnosticsReport(f), "Battery power: 0 mW, current 1000 mA"));
}

// The device has an address only during a connection, and a MAC address only after the first
// start of the driver of the Wi-Fi. The report shows each address that the device has.
void test_the_report_shows_the_network_and_the_addresses_that_the_device_has(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.wifi_connected = false;
    f.device.ssid = "net";
    f.device.ip = "";
    std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("Enabled: yes\nConnected: no\n") != std::string::npos);
    TEST_ASSERT_FALSE(report.find("SSID:") != std::string::npos);
    TEST_ASSERT_FALSE(report.find("IP:") != std::string::npos);
    // The MAC address stays: the driver started.
    TEST_ASSERT_TRUE(hasLine(report, "MAC: 24:6F:28:AA:BB:CC"));

    f = completeFacts();
    f.device.wifi_enabled = false;
    f.device.wifi_connected = false;
    f.device.ip = "";
    f.device.mac = "";
    report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("WiFi\nEnabled: no\nConnected: no\n\n") != std::string::npos);
    TEST_ASSERT_FALSE(report.find("MAC:") != std::string::npos);

    // The connection has no name: the report shows the connection and not the name.
    f = completeFacts();
    f.device.ssid = "";
    report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("Connected: yes\nIP: 192.168.1.5\n") != std::string::npos);
    TEST_ASSERT_FALSE(report.find("SSID:") != std::string::npos);
}

// Each switch of the report is "yes" or "no", and the mode of the Wi-Fi is a word.
void test_the_report_shows_yes_and_no_for_each_switch(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.battery_charging = false;
    f.device.audio_open = false;
    f.device.imu_ready = false;
    f.backup_enabled = false;
    f.wifi_auto = false;
    const std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(hasLine(report, "Charge: 77%"));
    TEST_ASSERT_TRUE(report.find("Audio: opens on demand\nIMU: not detected\n") != std::string::npos);
    TEST_ASSERT_TRUE(report.find("Backup enabled: no\nWiFi mode: off\n") != std::string::npos);
}

// A line is cut at 255 characters. A name of a network can be longer.
void test_a_long_line_is_cut_at_255_characters(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.ssid = std::string(400, 'n');
    const std::string report = formatDiagnosticsReport(f);
    const size_t start = report.find("SSID: ");
    TEST_ASSERT_TRUE(start != std::string::npos);
    const size_t end = report.find('\n', start);
    TEST_ASSERT_EQUAL_size_t(255, end - start);
    // The sections after the long line are in the report.
    TEST_ASSERT_TRUE(report.find("\n\nAudio/IMU\n") != std::string::npos);
    TEST_ASSERT_TRUE(report.find("\n\nSettings\n") != std::string::npos);
    TEST_ASSERT_TRUE(report.size() > kCompleteReport.size());
}

// The audio path opens when a sound plays and closes after it. The line says that, and not that
// the speaker or the microphones are absent.
void test_the_audio_line_says_whether_the_audio_path_is_open(void) {
    TEST_ASSERT_TRUE(hasLine(formatDiagnosticsReport(completeFacts()), "Audio: open (speaker, mics)"));
    DiagnosticsFacts f = completeFacts();
    f.device.audio_open = false;
    const std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(hasLine(report, "Audio: opens on demand"));
    TEST_ASSERT_FALSE(report.find("Speaker:") != std::string::npos);
    TEST_ASSERT_FALSE(report.find("Microphones:") != std::string::npos);
}

// The settings are the last section. Their labels are the texts that the device shows.
void test_the_settings_are_the_last_section_with_their_labels(void) {
    DiagnosticsFacts f = completeFacts();
    f.theme_id = "solarized-light";
    f.font_size = 34;
    f.keyboard_layout = "Croatian (QWERTZ)";
    f.keyboard_layout_value = 4;
    f.auto_sleep = 0;
    f.orientation_label = "Portrait, inverted";
    const std::string report = formatDiagnosticsReport(f);
    const std::string settings =
        report.substr(report.find("Settings\n"));
    TEST_ASSERT_EQUAL_STRING(
        lines({"Settings",
               "Theme: solarized-light",
               "Font size: 34",
               "Keyboard layout: Croatian (QWERTZ) (4)",
               "Auto-sleep: 0",
               "Orientation: Portrait, inverted",
               "Backup enabled: yes",
               "WiFi mode: auto"})
            .c_str(),
        settings.c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_report_has_a_section_for_each_group_of_facts);
    RUN_TEST(test_without_psram_the_report_says_that_psram_is_not_available);
    RUN_TEST(test_the_report_shows_the_state_of_the_clock);
    RUN_TEST(test_the_report_shows_the_memory_of_dma_and_of_lvgl);
    RUN_TEST(test_the_report_shows_the_temperature_of_the_chip_or_no_value);
    RUN_TEST(test_the_report_shows_the_state_of_the_card);
    RUN_TEST(test_the_report_shows_the_charge_and_the_voltage_of_the_battery);
    RUN_TEST(test_the_report_shows_the_power_and_the_current_of_the_battery);
    RUN_TEST(test_the_report_shows_the_network_and_the_addresses_that_the_device_has);
    RUN_TEST(test_the_report_shows_yes_and_no_for_each_switch);
    RUN_TEST(test_a_long_line_is_cut_at_255_characters);
    RUN_TEST(test_the_audio_line_says_whether_the_audio_path_is_open);
    RUN_TEST(test_the_settings_are_the_last_section_with_their_labels);
    return UNITY_END();
}
