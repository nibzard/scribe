#pragma once

#include <string>

// Initialize RTC time (call early)
void initTimeSync();

// Start SNTP (call after TCP/IP is ready)
void startSNTP();

// True after a time server set the clock of the device. False until then: the device has the
// time of its real-time clock, or a default time.
bool isTimeSynced();

// Get current time as ISO 8601 string
std::string getCurrentTimeISO();
