#include "session_state.h"
#include "storage_manager.h"
#include "file_utils.h"
#include "file_io.h"
#include <esp_log.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>

static const char* TAG = "SCRIBE_SESSION_STATE";

SessionState& SessionState::getInstance() {
    static SessionState instance;
    return instance;
}

esp_err_t SessionState::init() {
    ESP_LOGI(TAG, "Initializing session state storage");
    return ESP_OK;
}

std::string SessionState::getStatePath(const std::string& project_id) {
    return std::string(SCRIBE_LOGS_DIR) + "/state_" + project_id + ".json";
}

esp_err_t SessionState::saveEditorState(const std::string& project_id, const EditorState& state) {
    std::string path = getStatePath(project_id);

    // Write as simple JSON, through a temporary file
    char json[160];
    snprintf(json, sizeof(json),
             "{\n"
             "  \"cursor_pos\": %zu,\n"
             "  \"scroll_offset\": %zu,\n"
             "  \"last_edit_time\": %llu\n"
             "}\n",
             state.cursor_pos, state.scroll_offset, (unsigned long long)state.last_edit_time);

    esp_err_t ret = scribe::writeFileAtomically(path, json, strlen(json));
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to write state file %s: %s", path.c_str(), esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGD(TAG, "Saved state for project %s: cursor=%zu", project_id.c_str(), state.cursor_pos);
    return ESP_OK;
}

esp_err_t SessionState::loadEditorState(const std::string& project_id, EditorState& state) {
    std::string path = getStatePath(project_id);

    std::string content;
    esp_err_t ret = scribe::readWholeFile(path, content, scribe::kMaxSessionStateBytes);
    if (ret == ESP_ERR_NOT_FOUND) {
        // A write of the state stopped before the new file was in place. The previous file
        // comes back, thus the position of the last session is not lost.
        if (scribe::recoverAtomicWrite(path, scribe::isCompleteJson, scribe::kMaxSessionStateBytes) != scribe::FileRecovery::None) {
            ret = scribe::readWholeFile(path, content, scribe::kMaxSessionStateBytes);
        }
    }
    if (ret == ESP_ERR_NOT_FOUND) {
        ESP_LOGD(TAG, "No state file found for project %s", project_id.c_str());
        return ESP_ERR_NOT_FOUND;
    }
    if (ret != ESP_OK) {
        // The card cannot give the file. That is not a project without a state file.
        ESP_LOGW(TAG, "Cannot read the state file of %s: %s", project_id.c_str(),
                 esp_err_to_name(ret));
        return ret;
    }

    // Simple JSON parsing, one line at a time
    size_t start = 0;
    while (start < content.size()) {
        size_t end = content.find('\n', start);
        if (end == std::string::npos) {
            end = content.size();
        }
        const std::string line = content.substr(start, end - start);
        start = end + 1;

        // Parse cursor_pos
        if (line.find("\"cursor_pos\"") != std::string::npos) {
            sscanf(line.c_str(), "  \"cursor_pos\": %zu,", &state.cursor_pos);
        }
        // Parse scroll_offset
        else if (line.find("\"scroll_offset\"") != std::string::npos) {
            sscanf(line.c_str(), "  \"scroll_offset\": %zu,", &state.scroll_offset);
        }
        // Parse last_edit_time
        else if (line.find("\"last_edit_time\"") != std::string::npos) {
            sscanf(line.c_str(), "  \"last_edit_time\": %llu",
                   (unsigned long long*)&state.last_edit_time);
        }
    }
    ESP_LOGI(TAG, "Loaded state for project %s: cursor=%zu", project_id.c_str(), state.cursor_pos);
    return ESP_OK;
}

esp_err_t SessionState::clearEditorState(const std::string& project_id) {
    std::string path = getStatePath(project_id);

    if (scribe::ioUnlink(path.c_str()) == 0) {
        ESP_LOGI(TAG, "Cleared state for project %s", project_id.c_str());
        return ESP_OK;
    }

    return ESP_ERR_NOT_FOUND;
}
