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

// The facts of a device where everything is on and measured.
DiagnosticsFacts completeFacts() {
    DiagnosticsFacts f;
    f.version = "0.2.0";
    DeviceFacts& d = f.device;
    d.time_iso = "2026-12-22T09:00:00Z";
    d.chip_name = "ESP32-P4";
    d.cores = 2;
    d.cpu_mhz = 360;
    d.flash_mb = 16;
    d.internal_free_kb = 300;
    d.internal_total_kb = 768;
    d.internal_largest_kb = 100;
    d.has_psram = true;
    d.psram_free_kb = 30720;
    d.psram_total_kb = 32768;
    d.psram_largest_kb = 1024;
    d.uptime_s = 123;
    d.idf_version = "v5.5.2";
    d.card_mounted = true;
    d.card_free_mb = 1177;
    d.battery_percent = 77;
    d.battery_charging = true;
    d.wifi_enabled = true;
    d.wifi_connected = true;
    d.ssid = "net";
    d.speaker_ready = true;
    d.microphones_ready = true;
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

// The text that the report had before the tests came. The device writes it to the card
// unchanged: a reader of the report and a tool that parses it can depend on it.
const std::string kCompleteReport =
    lines({"Scribe diagnostics", "Version: 0.2.0", "Timestamp: 2026-12-22T09:00:00Z"}) + "\n" +
    lines({"System",
           "Chip: ESP32-P4 (2 cores)",
           "CPU: 360 MHz",
           "Flash: 16 MB",
           "Internal RAM: 300/768 KB (largest 100)",
           "PSRAM: 30720/32768 KB (largest 1024)",
           "Uptime: 123 s",
           "ESP-IDF: v5.5.2"}) + "\n" +
    lines({"Storage", "SD card: Mounted", "Free space: 1177 MB"}) + "\n" +
    lines({"Battery", "Charge: 77% (Charging)"}) + "\n" +
    lines({"WiFi", "Enabled: yes", "Connected: yes", "SSID: net"}) + "\n" +
    lines({"Audio/IMU", "Speaker: yes", "Microphones: yes", "IMU: ready"}) + "\n" +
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

// The name of the network is in the report only when the device is connected to it.
void test_the_report_shows_the_ssid_only_when_wifi_is_connected(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.wifi_connected = false;
    f.device.ssid = "net";
    std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("Connected: no\n\n") != std::string::npos);
    TEST_ASSERT_TRUE(report.find("SSID:") == std::string::npos);

    f = completeFacts();
    f.device.ssid = "";
    report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("Connected: yes\n\n") != std::string::npos);
    TEST_ASSERT_TRUE(report.find("SSID:") == std::string::npos);

    // Wi-Fi can be on (the stack runs) without a connection.
    f = completeFacts();
    f.device.wifi_enabled = false;
    f.device.wifi_connected = false;
    report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("Enabled: no\nConnected: no\n") != std::string::npos);
}

// Each switch of the report is "yes" or "no", and the mode of the Wi-Fi is a word.
void test_the_report_shows_yes_and_no_for_each_switch(void) {
    DiagnosticsFacts f = completeFacts();
    f.device.battery_charging = false;
    f.device.speaker_ready = false;
    f.device.microphones_ready = false;
    f.device.imu_ready = false;
    f.backup_enabled = false;
    f.wifi_auto = false;
    const std::string report = formatDiagnosticsReport(f);
    TEST_ASSERT_TRUE(report.find("Charge: 77% \n") != std::string::npos);
    TEST_ASSERT_TRUE(report.find("Speaker: no\nMicrophones: no\nIMU: not detected\n") != std::string::npos);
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
    TEST_ASSERT_TRUE(report.size() > kCompleteReport.size());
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
    RUN_TEST(test_the_report_shows_the_state_of_the_card);
    RUN_TEST(test_the_report_shows_the_ssid_only_when_wifi_is_connected);
    RUN_TEST(test_the_report_shows_yes_and_no_for_each_switch);
    RUN_TEST(test_a_long_line_is_cut_at_255_characters);
    RUN_TEST(test_the_settings_are_the_last_section_with_their_labels);
    return UNITY_END();
}
