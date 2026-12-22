#include "recovery.h"
#include "storage_manager.h"
#include "file_utils.h"
#include "file_io.h"
#include <esp_log.h>
#include <sys/stat.h>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <unistd.h>

static const char* TAG = "SCRIBE_RECOVERY";

namespace {

std::string getManuscriptPath(const std::string& project_id) {
    return std::string(SCRIBE_PROJECTS_DIR) + "/" + project_id + "/manuscript.md";
}

// Never unlink a destination on an uncertain stat result.
bool moveFile(const std::string& from, const std::string& to) {
    struct stat st;
    if (scribe::ioStat(to.c_str(), &st) == 0 || errno != ENOENT) return false;
    if (scribe::ioRename(from.c_str(), to.c_str()) != 0) {
        ESP_LOGE(TAG, "Cannot move %s to %s: errno %d", from.c_str(), to.c_str(), errno);
        return false;
    }
    return true;
}

// Make the snapshots folder, then give a path in it that no file has: "<manuscript.md><suffix>",
// or "<manuscript.md>_2<suffix>", and so on. A file of an earlier recovery stays.
bool makeSnapshotName(const std::string& project_id, const char* suffix, std::string& out) {
    const std::string snapshot_dir = std::string(SCRIBE_PROJECTS_DIR) + "/" + project_id +
                                     "/snapshots";
    scribe::ioMkdir(snapshot_dir.c_str(), 0755);
    return scribe::findNewFilePath(snapshot_dir + "/manuscript.md", suffix, out);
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
    return scribe::readWholeFile(getAutosaveNewPath(project_id), out, scribe::kMaxManuscriptBytes) == ESP_OK &&
           fitsDocument(out);
}

RecoveryCheck checkProjectRecovery(const std::string& project_id) {
    RecoveryCheck check;
    check.repair = repairManuscript(project_id);
    // The repair could not put the manuscript back: the complete text of the stopped save is
    // still a candidate for the recovery screen.
    check.needed = checkRecoveryNeeded(project_id);
    if (check.needed) {
        check.content_valid = readRecoveredContent(project_id, check.content);
    }
    return check;
}

RecoveryDecision decideRecovery(const RecoveryCheck& check, bool editor_has_unsaved_text) {
    if (check.repair != ESP_OK || !check.needed) {
        return RecoveryDecision::Nothing;
    }
    return editor_has_unsaved_text ? RecoveryDecision::KeepTheEditorText
                                   : RecoveryDecision::AskTheUser;
}

esp_err_t discardRecoveredContent(const std::string& project_id) {
    const std::string new_path = getAutosaveNewPath(project_id);
    if (!scribe::pathExists(new_path)) {
        return ESP_OK;
    }

    std::string keep_path;
    if (!makeSnapshotName(project_id, ".recovered", keep_path)) {
        return ESP_FAIL;
    }
    // Keep the recovered text with the snapshots. The user can open the file on a computer.
    if (!moveFile(new_path, keep_path)) {
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "The recovered text of %s is in %s", project_id.c_str(), keep_path.c_str());
    return ESP_OK;
}

static esp_err_t preserveManuscript(const std::string& project_id, std::string& keep_path) {
    const std::string manuscript = getManuscriptPath(project_id);
    struct stat st;
    if (scribe::ioStat(manuscript.c_str(), &st) != 0) {
        return errno == ENOENT ? ESP_OK : ESP_FAIL;
    }

    if (!makeSnapshotName(project_id, ".before_recovery", keep_path)) {
        return ESP_FAIL;
    }
    if (!moveFile(manuscript, keep_path)) {
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "The manuscript of %s is in %s until the restore ends", project_id.c_str(),
             keep_path.c_str());
    return ESP_OK;
}

esp_err_t keepManuscriptBeforeRestore(const std::string& project_id) {
    std::string keep_path;
    return preserveManuscript(project_id, keep_path);
}

esp_err_t restoreRecoveredContent(const std::string& project_id) {
    const std::string new_path = getAutosaveNewPath(project_id);
    const std::string manuscript = getManuscriptPath(project_id);
    if (!scribe::pathExists(new_path)) {
        return ESP_ERR_NOT_FOUND;
    }
    if (scribe::pathExists(manuscript)) {
        // The manuscript on the card must go to the snapshots folder before it goes away.
        return ESP_ERR_INVALID_STATE;
    }
    if (!moveFile(new_path, manuscript)) {
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "The recovered text of %s is the manuscript now", project_id.c_str());
    return ESP_OK;
}

esp_err_t restoreVerified(const std::string& project_id, const std::string& preview) {
    if (!fitsDocument(preview)) return ESP_ERR_INVALID_SIZE;
    FILE* file = scribe::ioOpen(getAutosaveNewPath(project_id).c_str(), "rb");
    if (!file) return ESP_FAIL;

    // Compare in chunks so the storage task needs no second manuscript buffer.
    struct stat st;
    bool matches = scribe::ioFstat(fileno(file), &st) == 0 && st.st_size >= 0 &&
                   static_cast<size_t>(st.st_size) == preview.size();
    if (matches) {
        char buffer[512];
        const size_t compared = scribe::TransferBudget{}.transfer(
            preview.size(), [&](size_t offset, size_t count) {
                size_t done = 0;
                while (done < count) {
                    const size_t bytes = std::min(sizeof(buffer), count - done);
                    if (scribe::ioRead(buffer, 1, bytes, file) != bytes ||
                        memcmp(buffer, preview.data() + offset + done, bytes) != 0) {
                        break;
                    }
                    done += bytes;
                }
                return done;
            });
        matches = (compared == preview.size());
    }
    if (scribe::ioClose(file) != 0 || !matches) return ESP_FAIL;
    std::string keep_path;
    const esp_err_t kept = preserveManuscript(project_id, keep_path);
    if (kept != ESP_OK) return kept;

    const esp_err_t result = restoreRecoveredContent(project_id);
    if (result != ESP_OK && !keep_path.empty() &&
        !moveFile(keep_path, getManuscriptPath(project_id))) {
        ESP_LOGE(TAG, "Restore rollback failed. Previous manuscript retained at %s", keep_path.c_str());
        return ESP_ERR_INVALID_STATE;
    }
    return result;
}
