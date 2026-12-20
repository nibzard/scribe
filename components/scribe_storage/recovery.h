#pragma once

#include <esp_err.h>
#include <string>

// Recovery after a crash or a failed save.
//
// A save writes the new text to "autosave.tmp" first. When the write is complete, the file
// gets the name "autosave.new". Then the save gives the old manuscript the name
// "manuscript.md.old", puts the new file in place, and deletes the ".old" file. When the
// power fails in one of these steps, a temporary file stays on the card. The functions here
// bring the files back in a known state and give the recovered text to the recovery screen.
//
// A file with the name "autosave.new" is always complete. A file with the name
// "autosave.tmp" is always a part of a write that a failure stopped. The recovery offers
// only a complete file.

// Path of the complete new text of a save that did not end: "<project>/autosave.new"
std::string getAutosaveNewPath(const std::string& project_id);

// Put the files of a project in a known state. Call the function before the manuscript is
// read: on boot and when a project opens.
//  - The manuscript is missing and "manuscript.md.old" is there: the save stopped after the
//    old manuscript got the other name. The previous manuscript comes back.
//  - The manuscript and the ".old" file are missing and "autosave.new" is there: the
//    complete new file becomes the manuscript.
//  - "autosave.tmp" is there: the file is a part of a write. The function deletes it.
// The function returns ESP_FAIL when a file could not move: the manuscript is still missing,
// and the file that holds the text is where it was. The caller must not read the project as
// empty.
esp_err_t repairManuscript(const std::string& project_id);

// True when a complete new text is on the card and the text differs from the manuscript
bool checkRecoveryNeeded(const std::string& project_id);

// Read the recovered text from "autosave.new". The function returns false when there is no
// file or when the read is not complete. An empty file is a complete text: the user saved
// an empty document.
bool readRecoveredContent(const std::string& project_id, std::string& out);

// The result of `checkProjectRecovery`
struct RecoveryCheck {
    // ESP_FAIL when a file of the project could not move: the manuscript is still missing.
    esp_err_t repair = ESP_OK;
    // A complete text of a save that did not end is on the card, and it differs from the
    // manuscript. The user must decide before a save starts.
    bool needed = false;
    // True when `content` is the complete text of that save
    bool content_valid = false;
    std::string content;
};

// The recovery check of a project that opens: at the start, at a switch of the project, when
// the card comes back, and at the end of USB drive mode. The function puts the files of the
// project in a known state, then it looks for the complete text of a save that did not end.
// Call the function before the manuscript is read. A save does not start while that text is
// on the card: `AutosaveManager` returns ESP_ERR_INVALID_STATE until the user decides.
RecoveryCheck checkProjectRecovery(const std::string& project_id);

// What the UI does with a check of the project that is open
enum class RecoveryDecision : uint8_t {
    // No text waits for a decision, or the repair failed (the caller says that)
    Nothing = 0,
    // The recovery screen comes: the editor has no text that is not on the card
    AskTheUser,
    // The editor has text that is not on the card: it is newer than the text on the card, and
    // a restore would take it away. The text on the card goes to the snapshots folder without
    // a question, and the save starts after that.
    KeepTheEditorText,
};

// The decision for the open project after a check. See `RecoveryDecision`.
RecoveryDecision decideRecovery(const RecoveryCheck& check, bool editor_has_unsaved_text);

// Keep the manuscript that is on the card. The function moves "autosave.new" to the
// snapshots folder under a name that no file has: "manuscript.md.recovered", or
// "manuscript.md_2.recovered", and so on. The recovered text of an earlier recovery stays.
esp_err_t discardRecoveredContent(const std::string& project_id);

// Call the function before the recovered text replaces the manuscript. The manuscript that
// is on the card moves to the snapshots folder under a name that no file has:
// "manuscript.md.before_recovery", or "manuscript.md_2.before_recovery", and so on.
esp_err_t keepManuscriptBeforeRestore(const std::string& project_id);

// Put the recovered text in the place of the manuscript. Call `keepManuscriptBeforeRestore`
// first: the function returns ESP_ERR_INVALID_STATE while the manuscript is still there.
// After the function, the recovered text is the manuscript on the card, thus the restore is
// complete even when the power fails before the next save. When the move fails,
// "autosave.new" is still there: the user can repeat the restore.
esp_err_t restoreRecoveredContent(const std::string& project_id);

// Verify the exact preview before moving either file, including on retries.
esp_err_t restoreVerified(const std::string& project_id, const std::string& preview);
