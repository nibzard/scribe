#include "recovery.h"
#include "storage_manager.h"
#include "file_utils.h"
#include "file_io.h"
#include <esp_log.h>
#include <sys/stat.h>
#include <cerrno>
#include <cstring>
#include <unistd.h>

static const char* TAG = "SCRIBE_RECOVERY";

namespace {

std::string getManuscriptPath(const std::string& project_id) {
    return std::string(SCRIBE_PROJECTS_DIR) + "/" + project_id + "/manuscript.md";
}

// Give a file a new name. A file with the new name goes away first. FAT cannot rename a
// file over an existing file.
bool moveFile(const std::string& from, const std::string& to) {
    scribe::ioUnlink(to.c_str());
    if (scribe::ioRename(from.c_str(), to.c_str()) != 0) {
        ESP_LOGE(TAG, "Cannot move %s to %s: errno %d", from.c_str(), to.c_str(), errno);
        return false;
    }
    return true;
}

}  // namespace

std::string getAutosaveNewPath(const std::string& project_id) {
    return std::string(SCRIBE_PROJECTS_DIR) + "/" + project_id + "/autosave.new";
}

esp_err_t repairManuscript(const std::string& project_id) {
    const std::string manuscript = getManuscriptPath(project_id);
    const std::string old_file = manuscript + ".old";
    const std::string new_file = getAutosaveNewPath(project_id);

    // A part of a write is of no use. Only "autosave.new" holds a complete text.
    scribe::ioUnlink((std::string(SCRIBE_PROJECTS_DIR) + "/" + project_id + "/autosave.tmp").c_str());

    if (scribe::pathExists(manuscript)) {
        // The new file is in place. The old file is not needed.
        scribe::ioUnlink(old_file.c_str());
        return ESP_OK;
    }

    if (scribe::pathExists(old_file)) {
        // The save stopped after the old manuscript got the other name. The previous text
        // comes back. "autosave.new" holds the newer text for the recovery screen.
        ESP_LOGW(TAG, "The manuscript of %s is missing. The previous version comes back.",
                 project_id.c_str());
        if (!moveFile(old_file, manuscript)) {
            ESP_LOGE(TAG, "The previous version of %s cannot come back. It is in %s.",
                     project_id.c_str(), old_file.c_str());
            return ESP_FAIL;
        }
        return ESP_OK;
    }

    if (scribe::pathExists(new_file)) {
        // There is no manuscript. The complete new file is the only copy of the text.
        ESP_LOGW(TAG, "The manuscript of %s is missing. The last saved text comes back.",
                 project_id.c_str());
        if (!moveFile(new_file, manuscript)) {
            ESP_LOGE(TAG, "The last saved text of %s cannot come back. It is in %s.",
                     project_id.c_str(), new_file.c_str());
            return ESP_FAIL;
        }
    }
    return ESP_OK;
}

bool checkRecoveryNeeded(const std::string& project_id) {
    const std::string new_path = getAutosaveNewPath(project_id);
    if (!scribe::pathExists(new_path)) {
        return false;
    }
    // A complete file with the text of the manuscript has nothing to recover.
    return !scribe::filesAreEqual(new_path, getManuscriptPath(project_id));
}

bool readRecoveredContent(const std::string& project_id, std::string& out) {
    return scribe::readWholeFile(getAutosaveNewPath(project_id), out) == ESP_OK;
}

esp_err_t discardRecoveredContent(const std::string& project_id) {
    const std::string new_path = getAutosaveNewPath(project_id);
    if (!scribe::pathExists(new_path)) {
        return ESP_OK;
    }

    const std::string snapshot_dir = std::string(SCRIBE_PROJECTS_DIR) + "/" + project_id +
                                     "/snapshots";
    scribe::ioMkdir(snapshot_dir.c_str(), 0755);

    // Keep the recovered text with the snapshots. The user can open the file on a computer.
    const std::string keep_path = snapshot_dir + "/manuscript.md.recovered";
    if (!moveFile(new_path, keep_path)) {
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "The recovered text of %s is in the snapshots folder", project_id.c_str());
    return ESP_OK;
}

esp_err_t keepManuscriptBeforeRestore(const std::string& project_id) {
    const std::string manuscript = getManuscriptPath(project_id);
    if (!scribe::pathExists(manuscript)) {
        return ESP_OK;
    }

    const std::string snapshot_dir = std::string(SCRIBE_PROJECTS_DIR) + "/" + project_id +
                                     "/snapshots";
    scribe::ioMkdir(snapshot_dir.c_str(), 0755);
    if (!moveFile(manuscript, snapshot_dir + "/manuscript.md.before_recovery")) {
        return ESP_FAIL;
    }
    return ESP_OK;
}
