#pragma once

#include <cstdint>
#include <string>

#include "diagnostics_facts.h"

// The facts of one diagnostics report: the version, the facts of the device
// (`diagnostics_facts.h`), and the settings. `diagnostics_report.cpp` reads them on the device.
// `formatDiagnosticsReport()` makes the text of the report from them. The text has no
// dependency on the hardware, thus the host tests compare it with the text that the device
// writes.
struct DiagnosticsFacts {
    // Header and system
    const char* version = "";
    DeviceFacts device;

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
