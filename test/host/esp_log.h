#pragma once

// ABOUTME: Host stand-in for the ESP-IDF log header of the storage tests.
// ABOUTME: The macros keep the lines in memory for the assertions; nothing goes to the output.

#include <string>
#include <vector>

namespace scribe_test {

struct LogLine {
    char level;
    std::string tag;
    std::string text;
};

void addLog(char level, const char* tag, const char* format, ...) __attribute__((format(printf, 3, 4)));
void clearLogs();

// The lines since the last `clearLogs()`
const std::vector<LogLine>& logs();

// The number of lines of one level: 'E', 'W', 'I' or 'D'. The level 0 counts all lines.
int countLogs(char level);

// True when a line of the level contains the text. The level 0 looks at every line.
bool logged(char level, const std::string& text_part);

}  // namespace scribe_test

#define ESP_LOGE(tag, format, ...) ::scribe_test::addLog('E', tag, format, ##__VA_ARGS__)
#define ESP_LOGW(tag, format, ...) ::scribe_test::addLog('W', tag, format, ##__VA_ARGS__)
#define ESP_LOGI(tag, format, ...) ::scribe_test::addLog('I', tag, format, ##__VA_ARGS__)
#define ESP_LOGD(tag, format, ...) ::scribe_test::addLog('D', tag, format, ##__VA_ARGS__)
