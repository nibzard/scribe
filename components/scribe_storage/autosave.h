#pragma once

#include <esp_err.h>
#include <string>
#include <cstdint>

#include "piece_table.h"

// Document snapshot for safe background saves
struct DocSnapshot {
    std::string project_id;
    PieceTableSnapshot table;
    size_t word_count;
    uint64_t timestamp;
    uint64_t revision;
};

// Autosave manager - runs on storage task
class AutosaveManager {
public:
    static AutosaveManager& getInstance();

    // Initialize autosave manager
    esp_err_t init();

    // Save the document. The new text goes to "autosave.tmp" first. When the write is
    // complete, the file gets the name "autosave.new" and replaces "manuscript.md". A failed
    // write leaves no partial file that a recovery can mistake for a complete file.
    // The function makes a snapshot when the document reached a milestone (500 words more or
    // fewer than at the last snapshot).
    esp_err_t save(const DocSnapshot& snapshot);

    // Save at the request of the user (Ctrl+S), then make a snapshot when the document
    // changed since the last snapshot.
    esp_err_t saveNow(const DocSnapshot& snapshot);

private:
    AutosaveManager() = default;
    ~AutosaveManager() = default;

    // Save, then apply the snapshot policy of the caller
    esp_err_t performSave(const DocSnapshot& snapshot, bool user_requested);

    // Rotate the snapshots and copy the manuscript to manuscript.md.~1
    esp_err_t createSnapshot(const std::string& project_path);

    // Write "autosave.tmp", then move it over "manuscript.md"
    esp_err_t atomicSave(const std::string& project_path, const PieceTableSnapshot& table);
    esp_err_t writeSnapshot(FILE* f, const PieceTableSnapshot& table);

    // The project and the word count of the last snapshot. The count is a reference for the
    // milestones. After the boot the first save of a project sets the reference.
    std::string snapshot_project_;
    size_t snapshot_words_ = 0;
};
