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
// file or when the read is not complete.
bool readRecoveredContent(const std::string& project_id, std::string& out);

// Keep the manuscript that is on the card. The function moves "autosave.new" to the
// snapshots folder as "manuscript.md.recovered", thus the recovered text is not lost.
esp_err_t discardRecoveredContent(const std::string& project_id);

// Call the function before the recovered text replaces the manuscript. The manuscript that
// is on the card moves to the snapshots folder as "manuscript.md.before_recovery", thus
// that text is not lost.
esp_err_t keepManuscriptBeforeRestore(const std::string& project_id);
