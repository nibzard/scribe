#include "env_importer.h"
#include "ai_assist.h"
#include "github_backup.h"
#include <esp_log.h>
#include <cstdio>
#include <cerrno>
#include <cctype>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

static const char* TAG = "SCRIBE_ENV_IMPORT";

namespace {

// The largest ".env" file that the device reads
constexpr long kMaxEnvFileBytes = 64 * 1024;
// The largest single line in ".env" (accommodates keys up to AIAssist::kMaxKeyLength)
constexpr size_t kMaxEnvLineBytes = 1200;

std::string trim(const std::string& input) {
    size_t start = 0;
    while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) {
        start++;
    }
    size_t end = input.size();
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
        end--;
    }
    return input.substr(start, end - start);
}

void stripQuotes(std::string& value) {
    if (value.size() < 2) {
        return;
    }
    char first = value.front();
    char last = value.back();
    if ((first == '"' && last == '"') || (first == '\'' && last == '\'')) {
        value = value.substr(1, value.size() - 2);
    }
}
} // namespace

EnvImportResult importEnvFile(const char* path) {
    EnvImportResult result;
    if (!path || !path[0]) {
        result.error = "Invalid path";
        return result;
    }

    FILE* f = fopen(path, "r");
    if (!f) {
        if (errno == ENOENT) {
            return result;
        }
        char buf[128];
        snprintf(buf, sizeof(buf), "Failed to open .env: %s", strerror(errno));
        result.error = buf;
        return result;
    }

    result.found = true;

    // A file with keys is small. A larger file is not a ".env" file that the device reads.
    struct stat st;
    if (fstat(fileno(f), &st) != 0) {
        fclose(f);
        result.error = "Failed to inspect .env";
        return result;
    }
    if (st.st_size < 0 || st.st_size > kMaxEnvFileBytes) {
        fclose(f);
        result.error = "The .env file is too large";
        return result;
    }

    std::string raw;
    raw.reserve(256);
    while (true) {
        raw.clear();
        bool overlong = false;
        bool has_nul = false;
        int c = EOF;
        while ((c = fgetc(f)) != EOF) {
            if (c == '\n') {
                break;
            }
            if (c == '\0') {
                has_nul = true;
            }
            if (raw.size() < kMaxEnvLineBytes) {
                raw.push_back(static_cast<char>(c));
            } else {
                overlong = true;
            }
        }
        if (c == EOF && raw.empty() && !overlong) {
            break;
        }
        if (overlong) {
            ESP_LOGW(TAG, "A line of the .env file has more than %u bytes. The line is not used.",
                     static_cast<unsigned>(kMaxEnvLineBytes));
            if (result.error.empty()) {
                result.error = "A line in .env is too long";
            }
            continue;
        }
        if (has_nul) {
            ESP_LOGW(TAG, "A line of the .env file contains a NUL byte. The line is not used.");
            if (result.error.empty()) {
                result.error = "A line in .env is invalid";
            }
            continue;
        }

        std::string trimmed = trim(raw);
        if (trimmed.empty() || trimmed[0] == '#') {
            continue;
        }

        if (trimmed.rfind("export ", 0) == 0) {
            trimmed = trim(trimmed.substr(7));
        }

        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) {
            continue;
        }

        std::string key = trim(trimmed.substr(0, eq));
        std::string value = trim(trimmed.substr(eq + 1));
        if (key.empty()) {
            continue;
        }
        stripQuotes(value);
        if (value.empty()) {
            continue;
        }

        if (key == "OPENAI_API_KEY") {
            result.keys_found++;
            esp_err_t ret = AIAssist::getInstance().setAPIKey(value);
            if (ret == ESP_OK) {
                result.ai_key_set = true;
            } else if (result.error.empty()) {
                result.error = "OpenAI key invalid";
            }
        } else if (key == "GITHUB_TOKEN" || key == "GITHUB_API_TOKEN") {
            result.keys_found++;
            esp_err_t ret = GitHubBackup::getInstance().setToken(value);
            if (ret == ESP_OK) {
                result.github_token_set = true;
            } else if (result.error.empty()) {
                result.error = "GitHub token invalid";
            }
        }
    }

    const bool read_error = ferror(f) != 0;
    fclose(f);

    if (read_error && result.error.empty()) {
        result.error = "Failed to read .env";
    }

    if (result.keys_found == 0) {
        ESP_LOGI(TAG, "No recognized keys in .env");
    }

    return result;
}
