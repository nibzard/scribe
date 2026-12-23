// ABOUTME: The definitions behind the ESP-IDF stand-in headers of test/host.
// ABOUTME: Log lines stay in memory, error codes have their ESP-IDF names, random values repeat.

#include "esp_err.h"
#include "esp_log.h"
#include "esp_random.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace {

std::vector<scribe_test::LogLine>& logStore() {
    static std::vector<scribe_test::LogLine> lines;
    return lines;
}

uint32_t& randomState() {
    static uint32_t state = 0x12345678u;
    return state;
}

}  // namespace

namespace scribe_test {

void addLog(char level, const char* tag, const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    logStore().push_back({level, tag, buffer});
}

void clearLogs() {
    logStore().clear();
}

const std::vector<LogLine>& logs() {
    return logStore();
}

int countLogs(char level) {
    const auto& lines = logStore();
    if (level == 0) {
        return static_cast<int>(lines.size());
    }
    return static_cast<int>(std::count_if(lines.begin(), lines.end(),
                                          [level](const LogLine& line) { return line.level == level; }));
}

bool logged(char level, const std::string& text_part) {
    for (const LogLine& line : logStore()) {
        if (level != 0 && line.level != level) {
            continue;
        }
        if (line.text.find(text_part) != std::string::npos) {
            return true;
        }
    }
    return false;
}

void resetRandom() {
    randomState() = 0x12345678u;
}

}  // namespace scribe_test

const char* esp_err_to_name(esp_err_t code) {
    switch (code) {
        case ESP_OK:
            return "ESP_OK";
        case ESP_FAIL:
            return "ESP_FAIL";
        case ESP_ERR_NO_MEM:
            return "ESP_ERR_NO_MEM";
        case ESP_ERR_INVALID_ARG:
            return "ESP_ERR_INVALID_ARG";
        case ESP_ERR_INVALID_STATE:
            return "ESP_ERR_INVALID_STATE";
        case ESP_ERR_NOT_FOUND:
            return "ESP_ERR_NOT_FOUND";
        case ESP_ERR_INVALID_SIZE:
            return "ESP_ERR_INVALID_SIZE";
        case ESP_ERR_TIMEOUT:
            return "ESP_ERR_TIMEOUT";
        default:
            return "UNKNOWN ERROR";
    }
}

// A xorshift32 sequence: the same values on each platform
uint32_t esp_random(void) {
    uint32_t x = randomState();
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    randomState() = x;
    return x;
}
