// ABOUTME: Reads the temperature of the chip die through the on-chip sensor of the ESP32-P4.
// ABOUTME: The Diagnostics screen and the diagnostics report show the value, so the user can
// ABOUTME: see how hot the chip runs.
#pragma once

namespace soc_temperature {

// Reads the die temperature in degrees Celsius. The first call installs and starts the
// sensor. Returns false when the sensor is not available or the value is out of the range
// of the sensor (the device is colder than -10 or hotter than 80 degrees): the caller then
// has no value to show. Call the function from the UI task only.
bool readCelsius(float& out_celsius);

}  // namespace soc_temperature
