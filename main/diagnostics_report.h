#pragma once

#include <esp_err.h>
#include <string>

#include "settings_store.h"

// Build the text of the diagnostics report. The function reads the hardware and the state
// of the services. It does no I/O on the SD card, thus the UI task can call it.
// `diagnostics_text.h` makes the text from the facts: the host tests compare that text.
std::string buildDiagnosticsReport(const AppSettings& settings);

// Write the report to a new file in the Logs folder on the SD card. Call the function on the
// storage task, because the write can take time. The function returns ESP_ERR_INVALID_STATE
// when the card is not available. It returns an error when it cannot write the file.
esp_err_t writeDiagnosticsReport(const std::string& report);
