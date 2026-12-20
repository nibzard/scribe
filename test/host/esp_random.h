#pragma once

// ABOUTME: Host stand-in for the ESP-IDF random header of the storage tests.
// ABOUTME: The values follow a fixed sequence, thus a test gets the same project IDs on each run.

#include <cstdint>

namespace scribe_test {
// Start the sequence again
void resetRandom();
}  // namespace scribe_test

uint32_t esp_random(void);
