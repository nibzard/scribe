#include "autosave.h"
#include "storage_manager.h"
#include "file_utils.h"
#include "file_io.h"
#include <esp_log.h>
#include <sys/stat.h>
#include <cerrno>
#include <cstring>
#include <unistd.h>

static const char* TAG = "SCRIBE_AUTOSAVE";

AutosaveManager& AutosaveManager::getInstance() {
    static AutosaveManager instance;
    return instance;
}

esp_err_t AutosaveManager::init() {
    ESP_LOGI(TAG, "Autosave manager initialized");
    return ESP_OK;
}

namespace {

// SPECS.md: "Rotate snapshots on manual Save or on significant milestones (for example,
// +500 words)". The milestone counts in both directions: a large deletion is also a change
// of the document.
constexpr size_t kSnapshotMilestoneWords = 500;

}  // namespace

esp_err_t AutosaveManager::save(const DocSnapshot& snapshot) {
    return performSave(snapshot, false);
}

esp_err_t AutosaveManager::saveNow(const DocSnapshot& snapshot) {
    ESP_LOGI(TAG, "Save at the request of the user for project %s", snapshot.project_id.c_str());
    return performSave(snapshot, true);
}

esp_err_t AutosaveManager::performSave(const DocSnapshot& snapshot, bool user_requested) {
    StorageManager& storage = StorageManager::getInstance();
    // USB drive mode and a format make the card unavailable. A save must not report success.
    if (!storage.isMounted() || storage.isSuspended()) {
        ESP_LOGW(TAG, "The storage is not available. The document is not saved.");
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t dir_ret = storage.ensureDirectories();
    if (dir_ret != ESP_OK) {
        ESP_LOGE(TAG, "Storage dirs unavailable: %s", esp_err_to_name(dir_ret));
        return dir_ret;
    }
    const std::string project_path = std::string(SCRIBE_PROJECTS_DIR) + "/" + snapshot.project_id;

    esp_err_t ret = atomicSave(project_path, snapshot.table);
    if (ret != ESP_OK) {
        return ret;
    }

    // A snapshot is a copy of the manuscript. A document that did not change makes no new
    // snapshot: the snapshot history stays.
    bool make_snapshot = false;
    if (user_requested) {
        make_snapshot = true;
        snapshot_project_ = snapshot.project_id;
        snapshot_words_ = snapshot.word_count;
    } else if (snapshot_project_ != snapshot.project_id) {
        // The first save after the boot or after a change of the project sets the reference.
        // The word count of the last snapshot on the card is not known.
        snapshot_project_ = snapshot.project_id;
        snapshot_words_ = snapshot.word_count;
    } else {
        const size_t difference = (snapshot.word_count > snapshot_words_)
                                      ? (snapshot.word_count - snapshot_words_)
                                      : (snapshot_words_ - snapshot.word_count);
        if (difference >= kSnapshotMilestoneWords) {
            make_snapshot = true;
            snapshot_words_ = snapshot.word_count;
        }
    }

    if (make_snapshot) {
        esp_err_t snap_ret = createSnapshot(project_path);
        if (snap_ret != ESP_OK) {
            // The manuscript is saved. A missing snapshot is not a failed save.
            ESP_LOGW(TAG, "No snapshot after the save: %s", esp_err_to_name(snap_ret));
        }
    }

    return ESP_OK;
}

esp_err_t AutosaveManager::atomicSave(const std::string& project_path,
                                      const PieceTableSnapshot& table) {
    struct stat st;
    if (scribe::ioStat(project_path.c_str(), &st) != 0) {
        if (scribe::ioMkdir(project_path.c_str(), 0755) != 0 && errno != EEXIST) {
            ESP_LOGE(TAG, "Failed to create project dir %s: errno %d (%s)", project_path.c_str(),
                     errno, strerror(errno));
            return ESP_FAIL;
        }
    }

    const std::string new_path = project_path + "/autosave.new";
    const std::string final_path = project_path + "/manuscript.md";
    if (scribe::ioStat(new_path.c_str(), &st) != 0) {
        if (errno != ENOENT) return ESP_FAIL;
    } else if (scribe::filesAreEqual(new_path, final_path)) {
        // An identical candidate has no pending decision.
        if (scribe::ioUnlink(new_path.c_str()) != 0) return ESP_FAIL;
    } else {
        // A complete text of a save that did not end is on the card, and the user did not
        // decide about it. The save must not take that text away: `checkProjectRecovery`
        // brings the recovery screen, and the next save starts after the decision.
        ESP_LOGW(TAG, "The project %s has a complete text of a save that did not end. The save waits.",
                 project_path.c_str());
        return ESP_ERR_INVALID_STATE;
    }

    // Step 1: write the new text to the temporary file
    const std::string tmp_path = project_path + "/autosave.tmp";
    FILE* f = scribe::ioOpen(tmp_path.c_str(), "wb");
    if (!f) {
        ESP_LOGE(TAG, "Failed to open %s: errno %d (%s)", tmp_path.c_str(), errno,
                 strerror(errno));
        return ESP_FAIL;
    }

    esp_err_t write_ret = writeSnapshot(f, table);
    if (write_ret == ESP_OK && scribe::ioFlush(f) != 0) {
        write_ret = ESP_FAIL;
    }
    if (write_ret == ESP_OK && scribe::ioSync(fileno(f)) != 0) {
        ESP_LOGW(TAG, "fsync failed for %s: errno %d (%s)", tmp_path.c_str(), errno,
                 strerror(errno));
        write_ret = ESP_FAIL;
    }
    const int close_ret = scribe::ioClose(f);
    if (write_ret == ESP_OK && close_ret != 0) {
        write_ret = ESP_FAIL;
    }

    if (write_ret != ESP_OK) {
        // A part of the file is of no use for a recovery. The old manuscript is unchanged.
        ESP_LOGE(TAG, "Failed to write %s: %s", tmp_path.c_str(), esp_err_to_name(write_ret));
        scribe::ioUnlink(tmp_path.c_str());
        return write_ret;
    }

    // Step 2: the complete file gets the name "autosave.new". A recovery then knows that
    // this file is complete. "autosave.tmp" is always a file that a failure cut off.
    if (scribe::ioRename(tmp_path.c_str(), new_path.c_str()) != 0) {
        ESP_LOGE(TAG, "Cannot rename %s to %s: errno %d (%s)", tmp_path.c_str(),
                 new_path.c_str(), errno, strerror(errno));
        scribe::ioUnlink(tmp_path.c_str());
        return ESP_FAIL;
    }

    // Step 3: put the new file in place of the manuscript. FAT cannot rename over an
    // existing file. The helper moves the old manuscript first. When the helper fails, the
    // old manuscript is in place and "autosave.new" stays for a recovery.
    return scribe::moveFileOverwrite(new_path, final_path);
}

esp_err_t AutosaveManager::writeSnapshot(FILE* f, const PieceTableSnapshot& table) {
    if (!f || !table.original_buffer || !table.add_buffer) {
        return ESP_ERR_INVALID_ARG;
    }

    const std::string& original = *table.original_buffer;
    const std::string& add = *table.add_buffer;

    scribe::TransferBudget budget;
    for (const auto& piece : table.pieces) {
        const std::string& buffer = (piece.type == Piece::Type::ORIGINAL) ? original : add;
        if (piece.start + piece.length > buffer.size()) {
            ESP_LOGE(TAG, "Snapshot piece out of bounds");
            return ESP_FAIL;
        }

        if (piece.length > 0) {
            size_t written = budget.write(f, buffer.data() + piece.start, piece.length);
            if (written != piece.length) {
                ESP_LOGE(TAG, "Failed to write snapshot data: wrote %zu/%zu errno %d (%s)",
                         written, piece.length, errno, strerror(errno));
                return ESP_FAIL;
            }
        }
    }

    return ESP_OK;
}

esp_err_t AutosaveManager::createSnapshot(const std::string& project_path) {
    const std::string snapshot_dir = project_path + "/snapshots";
    struct stat st;
    if (scribe::ioStat(snapshot_dir.c_str(), &st) != 0) {
        if (scribe::ioMkdir(snapshot_dir.c_str(), 0755) != 0 && errno != EEXIST) {
            ESP_LOGE(TAG, "Failed to create snapshot dir %s: errno %d (%s)", snapshot_dir.c_str(),
                     errno, strerror(errno));
            return ESP_FAIL;
        }
    }

    const std::string snap3 = snapshot_dir + "/manuscript.md.~3";
    const std::string snap2 = snapshot_dir + "/manuscript.md.~2";
    const std::string snap1 = snapshot_dir + "/manuscript.md.~1";
    // The copy of the manuscript waits here until the rotation moved the names
    const std::string staged = snapshot_dir + "/manuscript.md.new";
    const std::string final_path = project_path + "/manuscript.md";

    // A save stopped after the copy and before the rotation ended. The copy is complete
    // (a copy gets its name only when the whole text is there): it is the snapshot of the
    // save. When "~1" is free, the copy takes its place. Else the rotation did not start and
    // the copy is a copy of the manuscript that is still there: it goes.
    if (scribe::pathExists(staged)) {
        if (!scribe::pathExists(snap1)) {
            if (scribe::ioRename(staged.c_str(), snap1.c_str()) != 0) {
                ESP_LOGW(TAG, "Cannot place staged snapshot %s; keeping it for next attempt",
                         staged.c_str());
                return ESP_FAIL;
            }
            ESP_LOGW(TAG, "The snapshot copy of a stopped save is in its place: %s",
                     snap1.c_str());
        } else {
            scribe::ioUnlink(staged.c_str());
        }
    }

    if (!scribe::pathExists(final_path)) {
        ESP_LOGW(TAG, "No manuscript to snapshot");
        return ESP_ERR_NOT_FOUND;
    }
    if (scribe::filesAreEqual(final_path, snap1)) {
        ESP_LOGD(TAG, "Document did not change, the snapshots stay as they are");
        return ESP_OK;
    }

    // The copy comes first. A copy that fails costs no snapshot.
    esp_err_t ret = scribe::copyFile(final_path, staged);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to write the snapshot copy %s: %s", staged.c_str(),
                 esp_err_to_name(ret));
        return ret;
    }

    // Rotate snapshots: ~3 goes away, ~2 becomes ~3, ~1 becomes ~2, the copy becomes ~1.
    // When the names cannot move (the oldest snapshot cannot go away), FAT refuses the
    // renames: the snapshots stay as they are, and the copy stays for the next save.
    scribe::ioUnlink(snap3.c_str());
    scribe::ioRename(snap2.c_str(), snap3.c_str());
    scribe::ioRename(snap1.c_str(), snap2.c_str());
    if (scribe::ioRename(staged.c_str(), snap1.c_str()) != 0) {
        ESP_LOGW(TAG, "The snapshot %s cannot move into its place. The snapshots stay as they are.",
                 snap1.c_str());
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Created snapshot %s", snap1.c_str());
    return ESP_OK;
}
