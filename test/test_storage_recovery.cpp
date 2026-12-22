// ABOUTME: Host tests for the save of a manuscript and for the recovery after a crash or a failed save.
// ABOUTME: Each test fails one step or cuts the power, then restarts (repair twice) and checks the bytes.

#include <unity.h>
#include "autosave.h"
#include "esp_log.h"
#include "fat_card.h"
#include "file_utils.h"
#include "piece_table.h"
#include "recovery.h"

#include <cerrno>
#include <string>
#include <vector>

using namespace scribe_test;

static const std::string kProject = "p_test";
static const std::string kOldText = "# Draft\n\nThe old text.\n";
static const std::string kNewText = "# Draft\n\nThe new text, with accented letters: \xc3\xa9\xc3\xa8.\n";
static const std::string kOtherText = "# Draft\n\nA third text.\n";

// The return value of a save that the PowerCut exception ended
static const esp_err_t kPowerCut = 0x7EEE;

static std::string inProject(const std::string& name) {
    return "Projects/" + kProject + "/" + name;
}

// A project folder with a manuscript and, optionally, one snapshot
static void seed(const std::string& manuscript, bool with_snapshot = false) {
    writeFile(inProject("manuscript.md"), manuscript);
    if (with_snapshot) {
        writeFile(inProject("snapshots/manuscript.md.~1"), "snapshot one\n");
    }
}

static DocSnapshot doc(const std::string& text, size_t words = 1) {
    PieceTable table;
    table.load(text);
    DocSnapshot snapshot;
    snapshot.project_id = kProject;
    snapshot.table = table.createSnapshot();
    snapshot.word_count = words;
    return snapshot;
}

// A save. When the power fails in the save, the function returns kPowerCut.
static esp_err_t save(const DocSnapshot& snapshot) {
    try {
        return AutosaveManager::getInstance().save(snapshot);
    } catch (const PowerCut&) {
        return kPowerCut;
    }
}

static esp_err_t save(const std::string& text) {
    return save(doc(text));
}

static esp_err_t saveNow(const std::string& text) {
    try {
        return AutosaveManager::getInstance().saveNow(doc(text));
    } catch (const PowerCut&) {
        return kPowerCut;
    }
}

// The content of every file of the project, in the order of the paths
static std::string projectState() {
    std::string state;
    for (const std::string& file : listFiles("Projects")) {
        state += file + "=" + readFile(file) + "\n";
    }
    return state;
}

// The restart of the device, or the open of the project: the repair runs, then it runs again.
// The second repair changes nothing. The function returns the state after the restart.
static std::string restart() {
    repairManuscript(kProject);
    const std::string first = projectState();
    repairManuscript(kProject);
    TEST_ASSERT_EQUAL_STRING(first.c_str(), projectState().c_str());
    return first;
}

// A save that fails while it writes the temporary file: the manuscript does not change and
// no temporary file stays. The caller gets ESP_FAIL and a log line.
static void assertSaveFailsBeforeTheTemporaryFileIsComplete() {
    const esp_err_t ret = save(kNewText);
    TEST_ASSERT_EQUAL(ESP_FAIL, ret);
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL(1, listFiles("Projects").size());
    TEST_ASSERT_TRUE(countLogs('E') > 0);
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
}

void setUp() {
    openCard();
}

void tearDown() {
    closeCard();
}

// ============================================================================
// A save without a fault
// ============================================================================

void test_save_puts_the_new_text_in_the_manuscript() {
    seed(kOldText);
    TEST_ASSERT_EQUAL(ESP_OK, save(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    // No temporary file of the save stays
    TEST_ASSERT_EQUAL(1, listFiles("Projects").size());
    TEST_ASSERT_EQUAL(0, countLogs('E'));
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
}

void test_save_makes_the_project_folder() {
    TEST_ASSERT_EQUAL(ESP_OK, save(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_TRUE(fileExists("Projects/" + kProject));
}

void test_save_on_a_card_in_usb_drive_mode_writes_nothing() {
    seed(kOldText);
    unmountCard();
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, save(kNewText));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_FALSE(called(Op::Write, "autosave"));
    TEST_ASSERT_TRUE(logged('W', "not available"));
}

void test_save_fails_when_the_card_refuses_the_project_folder() {
    failCall(Op::Mkdir, kProject, 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, save(kNewText));
    TEST_ASSERT_EQUAL(0, listFiles("Projects").size());
    TEST_ASSERT_TRUE(logged('E', "Failed to create project dir"));
}

// ============================================================================
// A save that fails before the temporary file is complete
// ============================================================================

void test_save_fails_when_the_temporary_file_cannot_open() {
    seed(kOldText);
    failCall(Op::Open, "autosave.tmp", 1, EIO);
    assertSaveFailsBeforeTheTemporaryFileIsComplete();
    TEST_ASSERT_TRUE(logged('E', "Failed to open"));
}

void test_save_fails_after_a_short_write() {
    seed(kOldText);
    shortWrite("autosave.tmp", 7);
    assertSaveFailsBeforeTheTemporaryFileIsComplete();
    TEST_ASSERT_TRUE(logged('E', "wrote 7/"));
}

void test_save_fails_when_the_flush_fails() {
    seed(kOldText);
    failCall(Op::Flush, "autosave.tmp", 1, EIO);
    assertSaveFailsBeforeTheTemporaryFileIsComplete();
}

void test_save_fails_when_the_sync_fails() {
    seed(kOldText);
    failCall(Op::Sync, "autosave.tmp", 1, EIO);
    assertSaveFailsBeforeTheTemporaryFileIsComplete();
    TEST_ASSERT_TRUE(logged('W', "fsync failed"));
}

void test_save_fails_when_the_close_fails() {
    seed(kOldText);
    failCall(Op::Close, "autosave.tmp", 1, EIO);
    assertSaveFailsBeforeTheTemporaryFileIsComplete();
}

void test_save_fails_when_the_complete_file_cannot_get_its_name() {
    seed(kOldText);
    failCall(Op::Rename, "autosave.tmp", 1, EIO);
    assertSaveFailsBeforeTheTemporaryFileIsComplete();
    TEST_ASSERT_TRUE(logged('E', "Cannot rename"));
}

// ============================================================================
// A save that fails when the new file replaces the manuscript
// ============================================================================

// The old manuscript cannot move out of the way. The old text is in place and the complete
// new file stays for the recovery screen.
void test_save_keeps_the_complete_new_file_when_the_old_manuscript_cannot_move() {
    seed(kOldText);
    failCall(Op::Rename, "manuscript.md", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, save(kNewText));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("autosave.tmp")));
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
    std::string recovered;
    TEST_ASSERT_TRUE(readRecoveredContent(kProject, recovered));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), recovered.c_str());
    // The restart leaves both files as they are
    TEST_ASSERT_EQUAL_STRING(projectState().c_str(), restart().c_str());
}

// The old manuscript moved out of the way and the new file cannot move in. The function puts
// the old manuscript back. The complete new file stays for the recovery screen.
void test_save_puts_the_old_manuscript_back_when_the_new_file_cannot_move_in() {
    seed(kOldText);
    failCall(Op::Rename, "autosave.new", 2, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, save(kNewText));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("manuscript.md.old")));
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
}

// The old manuscript moved out of the way, the new file cannot move in, and the old
// manuscript cannot come back. At the return of the save, the manuscript is missing. The
// restart brings the old manuscript back from "manuscript.md.old". The new file stays.
void test_save_leaves_the_old_manuscript_for_the_restart_when_the_rollback_fails() {
    seed(kOldText);
    failCall(Op::Rename, "autosave.new", 2, EIO);       // the new file cannot move in
    failCall(Op::Rename, "manuscript.md.old", 2, EIO);  // the old manuscript cannot come back
    // The code says that the manuscript is missing, not only that the save failed
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, save(kNewText));
    TEST_ASSERT_FALSE(fileExists(inProject("manuscript.md")));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md.old")).c_str());
    TEST_ASSERT_TRUE(logged('E', "cannot come back"));

    const std::string after_restart = restart();
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("manuscript.md.old")));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
    TEST_ASSERT_EQUAL(2, listFiles("Projects").size());
}

// ============================================================================
// The power fails at each step of the save. The restart runs the repair twice.
// ============================================================================

// Before the temporary file opens
void test_power_cut_before_the_temporary_file_opens() {
    seed(kOldText, true);
    powerCut(Op::Open, "autosave.tmp", 1);
    TEST_ASSERT_EQUAL(kPowerCut, save(kNewText));
    const std::string state = restart();
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL(2, listFiles("Projects").size());  // the manuscript and the snapshot
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
    TEST_ASSERT_EQUAL_STRING(state.c_str(), projectState().c_str());
}

// During the write of the temporary file: the C library did not flush the buffer
void test_power_cut_during_the_write_of_the_temporary_file() {
    seed(kOldText, true);
    powerCut(Op::Flush, "autosave.tmp", 1);
    TEST_ASSERT_EQUAL(kPowerCut, save(kNewText));
    // The part of the write is on the card
    TEST_ASSERT_TRUE(fileExists(inProject("autosave.tmp")));
    restart();
    // The restart removes the part. The manuscript is the old text.
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("autosave.tmp")));
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
}

// After the temporary file is complete, before it gets the name "autosave.new"
void test_power_cut_before_the_complete_file_gets_its_name() {
    seed(kOldText, true);
    powerCut(Op::Rename, "autosave.tmp", 1);
    TEST_ASSERT_EQUAL(kPowerCut, save(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.tmp")).c_str());
    restart();
    // A file with the name "autosave.tmp" is a part of a write for the recovery. The new text
    // is not on the card after the restart: the save did not reach the marker "autosave.new".
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("autosave.tmp")));
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
    // The snapshot of the last save is still there
    TEST_ASSERT_EQUAL_STRING("snapshot one\n", readFile(inProject("snapshots/manuscript.md.~1")).c_str());
}

// After "autosave.new" is complete, before the old manuscript moves
void test_power_cut_before_the_old_manuscript_moves() {
    seed(kOldText, true);
    powerCut(Op::Rename, "manuscript.md.old", 1);
    TEST_ASSERT_EQUAL(kPowerCut, save(kNewText));
    restart();
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
    std::string recovered;
    TEST_ASSERT_TRUE(readRecoveredContent(kProject, recovered));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), recovered.c_str());
    TEST_ASSERT_EQUAL_STRING("snapshot one\n", readFile(inProject("snapshots/manuscript.md.~1")).c_str());
}

// After the old manuscript moved to "manuscript.md.old", before the new file moves in.
// This is the state that the recovery screen is for.
void test_power_cut_after_the_old_manuscript_moved() {
    seed(kOldText, true);
    powerCut(Op::Rename, "autosave.new", 2);
    TEST_ASSERT_EQUAL(kPowerCut, save(kNewText));
    TEST_ASSERT_FALSE(fileExists(inProject("manuscript.md")));
    TEST_ASSERT_TRUE(fileExists(inProject("manuscript.md.old")));

    restart();
    // The previous text comes back. The complete new text is still there for the user.
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("manuscript.md.old")));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
    TEST_ASSERT_EQUAL_STRING("snapshot one\n", readFile(inProject("snapshots/manuscript.md.~1")).c_str());
}

// After the new file is in place, before "manuscript.md.old" goes away. (The first unlink of
// that name removes a stale file before the old manuscript gets the name. The second one
// removes the file after the save.)
void test_power_cut_before_the_old_manuscript_goes_away() {
    seed(kOldText, true);
    powerCut(Op::Unlink, "manuscript.md.old", 2);
    TEST_ASSERT_EQUAL(kPowerCut, save(kNewText));
    TEST_ASSERT_TRUE(fileExists(inProject("manuscript.md.old")));

    restart();
    // The save is complete: the new text is the manuscript, the old file is gone
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("manuscript.md.old")));
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
    TEST_ASSERT_EQUAL_STRING("snapshot one\n", readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL(2, listFiles("Projects").size());
}

// ============================================================================
// The decisions of the recovery screen
// ============================================================================

// The user keeps the manuscript on the card. The recovered text goes to the snapshots folder.
void test_discard_keeps_the_recovered_text_with_the_snapshots() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    TEST_ASSERT_EQUAL(ESP_OK, discardRecoveredContent(kProject));
    TEST_ASSERT_FALSE(fileExists(inProject("autosave.new")));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("snapshots/manuscript.md.recovered")).c_str());
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
    restart();
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
}

// The user restores the recovered text. Before that, the manuscript on the card moves to the
// snapshots folder.
void test_keep_manuscript_before_restore_moves_the_manuscript() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    TEST_ASSERT_EQUAL(ESP_OK, keepManuscriptBeforeRestore(kProject));
    TEST_ASSERT_FALSE(fileExists(inProject("manuscript.md")));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("snapshots/manuscript.md.before_recovery")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
}

// The move fails: the recovered text stays where it was, and the caller gets an error.
void test_discard_fails_and_keeps_the_recovered_text_when_the_move_fails() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    failCall(Op::Rename, "manuscript.md.recovered", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, discardRecoveredContent(kProject));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
}

// The recovered text of an earlier recovery is in the snapshots folder. The move takes a
// name that no file has, thus that text stays even when the move fails.
void test_discard_keeps_an_earlier_recovered_file() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    writeFile(inProject("snapshots/manuscript.md.recovered"), "recovered last week\n");

    failCall(Op::Rename, "manuscript.md_2.recovered", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, discardRecoveredContent(kProject));
    TEST_ASSERT_EQUAL_STRING("recovered last week\n", readFile(inProject("snapshots/manuscript.md.recovered")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());

    TEST_ASSERT_EQUAL(ESP_OK, discardRecoveredContent(kProject));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("snapshots/manuscript.md_2.recovered")).c_str());
    TEST_ASSERT_EQUAL_STRING("recovered last week\n", readFile(inProject("snapshots/manuscript.md.recovered")).c_str());
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
}

// The repair cannot move the old manuscript back. The function reports ESP_FAIL and the log
// says where the text is. The manuscript is still missing, and the recovery screen offers
// the new text. The caller must not read the project as empty.
void test_repair_reports_when_the_old_manuscript_cannot_come_back() {
    writeFile(inProject("manuscript.md.old"), kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    failCall(Op::Rename, "manuscript.md.old", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, repairManuscript(kProject));
    TEST_ASSERT_FALSE(fileExists(inProject("manuscript.md")));
    TEST_ASSERT_TRUE(fileExists(inProject("manuscript.md.old")));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md.old")).c_str());
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
    TEST_ASSERT_TRUE(logged('E', "cannot come back"));

    // The next restart moves the file: the text comes back.
    restart();
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
}

// The repair removes a part of a write and a stale ".old" file next to a manuscript
void test_repair_cleans_the_temporary_files_next_to_the_manuscript() {
    seed(kOldText);
    writeFile(inProject("autosave.tmp"), "a part of a write");
    writeFile(inProject("manuscript.md.old"), "stale");
    const std::string state = restart();
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL(1, listFiles("Projects").size());
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
}

// No manuscript and no ".old" file: the complete new file is the only text. It becomes the
// manuscript, as after the first save of a project.
void test_repair_makes_the_complete_new_file_the_manuscript_when_nothing_else_is_there() {
    writeFile(inProject("autosave.new"), kNewText);
    restart();
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
}

void test_recovery_is_not_needed_when_the_new_file_has_the_text_of_the_manuscript() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kOldText);
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
    writeFile(inProject("autosave.new"), kNewText);
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
    TEST_ASSERT_FALSE(checkRecoveryNeeded("p_none"));
}

// A complete "autosave.new" of an interrupted save is on the card and the user did not
// decide. A save does not start: it returns ESP_ERR_INVALID_STATE and writes nothing. The
// text of the interrupted save is still there for the decision.
void test_a_save_does_not_start_while_a_recovery_is_undecided() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);  // the user did not decide yet
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
    clearCalls();
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, save(kOtherText));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("autosave.tmp")));
    TEST_ASSERT_FALSE(called(Op::Write, "autosave"));
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
    TEST_ASSERT_TRUE(logged('W', "did not end"));

    // After the decision, the save starts
    TEST_ASSERT_EQUAL(ESP_OK, discardRecoveredContent(kProject));
    TEST_ASSERT_EQUAL(ESP_OK, save(kOtherText));
    TEST_ASSERT_EQUAL_STRING(kOtherText.c_str(), readFile(inProject("manuscript.md")).c_str());
}

// The user restores the recovered text. The manuscript on the card goes to the snapshots
// folder under a name that no file has. The recovered text becomes the manuscript on the
// card: the restore is complete before the editor shows it.
void test_restore_puts_the_recovered_text_in_place_and_keeps_the_manuscript() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    // The order is the order of the storage task: the manuscript goes first
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, restoreRecoveredContent(kProject));
    TEST_ASSERT_EQUAL(ESP_OK, keepManuscriptBeforeRestore(kProject));
    TEST_ASSERT_FALSE(fileExists(inProject("manuscript.md")));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("snapshots/manuscript.md.before_recovery")).c_str());
    TEST_ASSERT_EQUAL(ESP_OK, restoreRecoveredContent(kProject));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("autosave.new")));
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, restoreRecoveredContent(kProject));  // nothing left to do

    // The power fails between the two steps: the next start promotes the recovered text
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    restart();
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
}

// The power fails after the manuscript moved to the snapshots folder and before the
// recovered text moved in place. The next start brings the recovered text as the manuscript:
// "autosave.new" is the only text, thus the repair promotes it.
void test_power_cut_between_keep_and_restore() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    TEST_ASSERT_EQUAL(ESP_OK, keepManuscriptBeforeRestore(kProject));
    restart();
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("snapshots/manuscript.md.before_recovery")).c_str());
    TEST_ASSERT_FALSE(checkRecoveryNeeded(kProject));
}

// The move of the recovered text fails: the text is still there, the manuscript is in the
// snapshots folder, and the user can repeat the restore.
void test_restore_fails_and_keeps_the_recovered_text() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    TEST_ASSERT_EQUAL(ESP_OK, keepManuscriptBeforeRestore(kProject));
    failCall(Op::Rename, "autosave.new", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, restoreRecoveredContent(kProject));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
    TEST_ASSERT_TRUE(checkRecoveryNeeded(kProject));
    TEST_ASSERT_EQUAL(ESP_OK, restoreRecoveredContent(kProject));  // the user repeats
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
}

// An empty recovered text is a complete text: the user saved an empty document.
void test_an_empty_recovered_text_is_valid() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), "");
    const RecoveryCheck check = checkProjectRecovery(kProject);
    TEST_ASSERT_EQUAL(ESP_OK, check.repair);
    TEST_ASSERT_TRUE(check.needed);
    TEST_ASSERT_TRUE(check.content_valid);
    TEST_ASSERT_TRUE(check.content.empty());
}

// A recovered text over the limit of the device does not go into the memory. The check
// reports it: the recovery is needed, but the text is not valid for the editor.
void test_a_recovered_text_over_the_limit_is_not_valid() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), std::string(scribe::kMaxManuscriptBytes + 1, 'x'));
    const RecoveryCheck check = checkProjectRecovery(kProject);
    TEST_ASSERT_EQUAL(ESP_OK, check.repair);
    TEST_ASSERT_TRUE(check.needed);
    TEST_ASSERT_FALSE(check.content_valid);
    TEST_ASSERT_TRUE(check.content.empty());
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
}

// The check puts the files in a known state and reads the recovered text in one call.
void test_check_project_recovery_reads_the_text_after_the_repair() {
    seed(kOldText, true);
    // The state after a crash between the two renames of the save
    removeFile(inProject("manuscript.md"));
    writeFile(inProject("manuscript.md.old"), kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    const RecoveryCheck check = checkProjectRecovery(kProject);
    TEST_ASSERT_EQUAL(ESP_OK, check.repair);
    TEST_ASSERT_TRUE(check.needed);
    TEST_ASSERT_TRUE(check.content_valid);
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), check.content.c_str());
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    // The text is still there until the user decides: the next check sees it again
    TEST_ASSERT_TRUE(checkProjectRecovery(kProject).needed);
}

// The check reports a repair that could not move the old manuscript back, and the
// recovered text is still a candidate.
void test_check_project_recovery_reports_a_failed_repair() {
    writeFile(inProject("manuscript.md.old"), kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    failCall(Op::Rename, "manuscript.md.old", 1, EIO);
    const RecoveryCheck check = checkProjectRecovery(kProject);
    TEST_ASSERT_EQUAL(ESP_FAIL, check.repair);
    TEST_ASSERT_TRUE(check.needed);
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), check.content.c_str());
}

// The decision for the open project: the user is asked when the editor has no text that is
// not on the card; the text on the card goes to the snapshots folder without a question when
// the editor has newer text, because a restore would take that text away. Nothing moves
// after a failed repair or when no text waits.
void test_decide_recovery_puts_the_editor_text_first() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    const RecoveryCheck check = checkProjectRecovery(kProject);
    TEST_ASSERT_EQUAL(ESP_OK, check.repair);
    TEST_ASSERT_EQUAL(RecoveryDecision::AskTheUser, decideRecovery(check, false));
    TEST_ASSERT_EQUAL(RecoveryDecision::KeepTheEditorText, decideRecovery(check, true));

    // No text waits
    const RecoveryCheck clean = checkProjectRecovery("p_none");
    TEST_ASSERT_EQUAL(RecoveryDecision::Nothing, decideRecovery(clean, true));

    // A failed repair: nothing moves, whatever the editor has
    RecoveryCheck failed = check;
    failed.repair = ESP_FAIL;
    TEST_ASSERT_EQUAL(RecoveryDecision::Nothing, decideRecovery(failed, false));
    TEST_ASSERT_EQUAL(RecoveryDecision::Nothing, decideRecovery(failed, true));
}

// ============================================================================
// Snapshots
// ============================================================================

// A save at the request of the user makes a snapshot of the text it saved. The snapshots
// rotate: ~3 goes away, ~2 becomes ~3, ~1 becomes ~2.
void test_save_now_rotates_the_snapshots() {
    seed(kOldText);
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("snapshots/manuscript.md.~1")).c_str());

    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kOtherText));
    TEST_ASSERT_EQUAL_STRING(kOtherText.c_str(), readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("snapshots/manuscript.md.~2")).c_str());

    const std::string fourth = "# Draft\n\nThe fourth text.\n";
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(fourth));
    TEST_ASSERT_EQUAL_STRING(fourth.c_str(), readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING(kOtherText.c_str(), readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("snapshots/manuscript.md.~3")).c_str());
}

// A save at the request of the user without a change of the document makes no snapshot
void test_save_now_without_a_change_makes_no_snapshot() {
    seed(kOldText);
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kNewText));
    const std::string state = projectState();
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kNewText));
    TEST_ASSERT_EQUAL_STRING(state.c_str(), projectState().c_str());
}

// An ordinary save makes a snapshot when the document has 500 words more or fewer than at
// the last snapshot.
void test_save_makes_a_snapshot_at_a_milestone() {
    TEST_ASSERT_EQUAL(ESP_OK, save(doc(kNewText, 10)));
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.~1")));
    TEST_ASSERT_EQUAL(ESP_OK, save(doc(kNewText, 400)));
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.~1")));
    TEST_ASSERT_EQUAL(ESP_OK, save(doc(kNewText, 520)));
    TEST_ASSERT_TRUE(fileExists(inProject("snapshots/manuscript.md.~1")));
}

// The manuscript is saved, the snapshot is not. The save reports success and a warning.
void test_a_failed_snapshot_is_not_a_failed_save() {
    seed(kOldText);
    failCall(Op::Open, "manuscript.md.new", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.~1")));
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.new")));
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.new.tmp")));
    TEST_ASSERT_TRUE(logged('W', "No snapshot after the save"));
    restart();
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
}

// ============================================================================
// The power fails inside the rotation of the snapshots. The manuscript is on the card
// before the rotation starts; a cut costs one older snapshot at the most.
// ============================================================================

static void seedSnapshots() {
    writeFile(inProject("snapshots/manuscript.md.~1"), "A\n");
    writeFile(inProject("snapshots/manuscript.md.~2"), "B\n");
    writeFile(inProject("snapshots/manuscript.md.~3"), "C\n");
}

// The copy comes before the rotation. A cut before the copy costs nothing: every snapshot
// stays, and the next save makes the snapshot of the saved text.
void test_power_cut_before_the_snapshot_copy() {
    seed(kOldText);
    seedSnapshots();
    powerCut(Op::Open, "manuscript.md.new", 1);
    TEST_ASSERT_EQUAL(kPowerCut, saveNow(kNewText));
    restart();
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING("C\n", readFile(inProject("snapshots/manuscript.md.~3")).c_str());
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~3")).c_str());
}

// After the copy, before the rotation removes "~3": every snapshot stays, and the complete
// copy is a copy of the manuscript that is still there. The next save makes a new copy.
void test_power_cut_after_the_copy_before_the_rotation() {
    seed(kOldText);
    seedSnapshots();
    powerCut(Op::Unlink, "manuscript.md.~3", 1);
    TEST_ASSERT_EQUAL(kPowerCut, saveNow(kNewText));
    TEST_ASSERT_TRUE(fileExists(inProject("snapshots/manuscript.md.new")));
    restart();
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING("C\n", readFile(inProject("snapshots/manuscript.md.~3")).c_str());
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~3")).c_str());
}

// After the copy, inside the rotation: "~3" went away and the cut came before "~2" moved.
// The history has a hole at "~3"; the next save makes it complete, and "C" is the price of
// the cut.
void test_power_cut_inside_the_rotation_loses_one_snapshot() {
    seed(kOldText);
    seedSnapshots();
    powerCut(Op::Rename, "manuscript.md.~2", 1);
    TEST_ASSERT_EQUAL(kPowerCut, saveNow(kNewText));
    restart();
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.~3")));
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kOtherText));
    TEST_ASSERT_EQUAL_STRING(kOtherText.c_str(), readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~3")).c_str());
}

// After the rotation moved the names, before the copy takes the place of "~1": the copy is
// complete. The next save puts it in place before it looks at the change.
void test_power_cut_before_the_copy_takes_its_place() {
    seed(kOldText);
    seedSnapshots();
    // The renames in order: the copy's own, "~2" to "~3", "~1" to "~2", then the copy to
    // "~1". The second rename that names "~1" is the last one.
    powerCut(Op::Rename, "manuscript.md.~1", 2);
    TEST_ASSERT_EQUAL(kPowerCut, saveNow(kNewText));
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.~1")));
    TEST_ASSERT_TRUE(fileExists(inProject("snapshots/manuscript.md.new")));
    restart();
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~3")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.new")));
}

// The power fails inside the repair, before the old manuscript moves back. Nothing changed:
// the next repair does the move.
void test_power_cut_inside_the_repair() {
    writeFile(inProject("manuscript.md.old"), kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    powerCut(Op::Rename, "manuscript.md.old", 1);
    bool cut = false;
    try {
        repairManuscript(kProject);
    } catch (const PowerCut&) {
        cut = true;
    }
    TEST_ASSERT_TRUE(cut);
    TEST_ASSERT_FALSE(fileExists(inProject("manuscript.md")));
    TEST_ASSERT_TRUE(fileExists(inProject("manuscript.md.old")));
    restart();
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
}

// The copy fails. The rotation did not start: every snapshot stays, and the save is a save.
void test_a_failed_snapshot_copy_costs_no_snapshot() {
    seed(kOldText);
    seedSnapshots();
    failCall(Op::Open, "manuscript.md.new", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING("C\n", readFile(inProject("snapshots/manuscript.md.~3")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.new")));
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.new.tmp")));
    TEST_ASSERT_TRUE(logged('W', "No snapshot after the save"));
}

// The oldest snapshot cannot go away (a read-only card, a full card). The renames of the
// rotation fail on FAT and the names stay. The complete copy waits for the next save, and
// that save rotates the names when the card lets it.
void test_a_rotation_that_cannot_move_keeps_every_snapshot() {
    seed(kOldText);
    seedSnapshots();
    failCall(Op::Unlink, "manuscript.md.~3", 1, EPERM);
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING("C\n", readFile(inProject("snapshots/manuscript.md.~3")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("snapshots/manuscript.md.new")).c_str());
    TEST_ASSERT_TRUE(logged('W', "cannot move into its place"));

    // The next save: the card lets the oldest snapshot go
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kOtherText));
    TEST_ASSERT_EQUAL_STRING(kOtherText.c_str(), readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~3")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.new")));
}

// The copy of a stopped save is complete. "~1" is free: the copy takes its place at the
// next save, and an unchanged document makes no rotation.
void test_the_copy_of_a_stopped_save_takes_its_place() {
    seed(kNewText);
    writeFile(inProject("snapshots/manuscript.md.~2"), "A\n");
    writeFile(inProject("snapshots/manuscript.md.~3"), "B\n");
    writeFile(inProject("snapshots/manuscript.md.new"), kNewText);
    TEST_ASSERT_EQUAL(ESP_OK, saveNow(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("snapshots/manuscript.md.~1")).c_str());
    TEST_ASSERT_EQUAL_STRING("A\n", readFile(inProject("snapshots/manuscript.md.~2")).c_str());
    TEST_ASSERT_EQUAL_STRING("B\n", readFile(inProject("snapshots/manuscript.md.~3")).c_str());
    TEST_ASSERT_FALSE(fileExists(inProject("snapshots/manuscript.md.new")));
    TEST_ASSERT_TRUE(logged('W', "stopped save is in its place"));
}


void test_verified_restore_rolls_back_failed_promotion() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    failCall(Op::Rename, "autosave.new", 1, EIO);
    TEST_ASSERT_NOT_EQUAL(ESP_OK, restoreVerified(kProject, kNewText));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
    TEST_ASSERT_EQUAL(ESP_OK, restoreVerified(kProject, kNewText));
}

void test_verified_restore_rejects_repeated_request() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    TEST_ASSERT_EQUAL(ESP_OK, restoreVerified(kProject, kNewText));
    TEST_ASSERT_NOT_EQUAL(ESP_OK, restoreVerified(kProject, kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("snapshots/manuscript.md.before_recovery")).c_str());
}

void test_verified_restore_rejects_changed_or_unreadable_candidate() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kNewText);
    std::string changed = kNewText;
    changed[0] ^= 1;
    TEST_ASSERT_NOT_EQUAL(ESP_OK, restoreVerified(kProject, changed));
    shortRead("autosave.new", 1);
    TEST_ASSERT_NOT_EQUAL(ESP_OK, restoreVerified(kProject, kNewText));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("autosave.new")).c_str());
}

void test_verified_restore_distinguishes_empty_from_oversize() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), std::string(scribe::kMaxManuscriptBytes + 1, 'x'));
    TEST_ASSERT_NOT_EQUAL(ESP_OK, restoreVerified(kProject, ""));
    TEST_ASSERT_EQUAL_STRING(kOldText.c_str(), readFile(inProject("manuscript.md")).c_str());
    TEST_ASSERT_TRUE(fileExists(inProject("autosave.new")));
    writeFile(inProject("autosave.new"), "");
    TEST_ASSERT_EQUAL(ESP_OK, restoreVerified(kProject, ""));
    TEST_ASSERT_TRUE(fileExists(inProject("manuscript.md")));
    TEST_ASSERT_TRUE(readFile(inProject("manuscript.md")).empty());
}

void test_identical_candidate_allows_the_next_save_only_after_complete_comparison() {
    seed(kOldText);
    writeFile(inProject("autosave.new"), kOldText);
    shortRead("autosave.new", 1);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, save(kNewText));
    TEST_ASSERT_TRUE(fileExists(inProject("autosave.new")));
    TEST_ASSERT_EQUAL(ESP_OK, save(kNewText));
    TEST_ASSERT_EQUAL_STRING(kNewText.c_str(), readFile(inProject("manuscript.md")).c_str());
}

void test_transient_rename_failure_keeps_staged_snapshot_when_snap1_missing(void) {
    writeFile(inProject("manuscript.md"), "current");
    const std::string staged = inProject("snapshots/manuscript.md.new");
    const std::string snap1 = inProject("snapshots/manuscript.md.~1");
    writeFile(staged, "interrupted snapshot");

    // Fail the rename of staged -> snap1.
    failCall(Op::Rename, "manuscript.md.new", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_OK, saveNow("current"));

    // staged must not be unlinked when snap1 is still absent.
    TEST_ASSERT_TRUE(fileExists(staged));
    TEST_ASSERT_FALSE(fileExists(snap1));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_verified_restore_rolls_back_failed_promotion);
    RUN_TEST(test_verified_restore_rejects_repeated_request);
    RUN_TEST(test_verified_restore_rejects_changed_or_unreadable_candidate);
    RUN_TEST(test_verified_restore_distinguishes_empty_from_oversize);
    RUN_TEST(test_identical_candidate_allows_the_next_save_only_after_complete_comparison);
    RUN_TEST(test_save_puts_the_new_text_in_the_manuscript);
    RUN_TEST(test_save_makes_the_project_folder);
    RUN_TEST(test_save_on_a_card_in_usb_drive_mode_writes_nothing);
    RUN_TEST(test_save_fails_when_the_card_refuses_the_project_folder);
    RUN_TEST(test_save_fails_when_the_temporary_file_cannot_open);
    RUN_TEST(test_save_fails_after_a_short_write);
    RUN_TEST(test_save_fails_when_the_flush_fails);
    RUN_TEST(test_save_fails_when_the_sync_fails);
    RUN_TEST(test_save_fails_when_the_close_fails);
    RUN_TEST(test_save_fails_when_the_complete_file_cannot_get_its_name);
    RUN_TEST(test_save_keeps_the_complete_new_file_when_the_old_manuscript_cannot_move);
    RUN_TEST(test_save_puts_the_old_manuscript_back_when_the_new_file_cannot_move_in);
    RUN_TEST(test_save_leaves_the_old_manuscript_for_the_restart_when_the_rollback_fails);
    RUN_TEST(test_power_cut_before_the_temporary_file_opens);
    RUN_TEST(test_power_cut_during_the_write_of_the_temporary_file);
    RUN_TEST(test_power_cut_before_the_complete_file_gets_its_name);
    RUN_TEST(test_power_cut_before_the_old_manuscript_moves);
    RUN_TEST(test_power_cut_after_the_old_manuscript_moved);
    RUN_TEST(test_power_cut_before_the_old_manuscript_goes_away);
    RUN_TEST(test_discard_keeps_the_recovered_text_with_the_snapshots);
    RUN_TEST(test_keep_manuscript_before_restore_moves_the_manuscript);
    RUN_TEST(test_discard_fails_and_keeps_the_recovered_text_when_the_move_fails);
    RUN_TEST(test_discard_keeps_an_earlier_recovered_file);
    RUN_TEST(test_repair_reports_when_the_old_manuscript_cannot_come_back);
    RUN_TEST(test_repair_cleans_the_temporary_files_next_to_the_manuscript);
    RUN_TEST(test_repair_makes_the_complete_new_file_the_manuscript_when_nothing_else_is_there);
    RUN_TEST(test_recovery_is_not_needed_when_the_new_file_has_the_text_of_the_manuscript);
    RUN_TEST(test_a_save_does_not_start_while_a_recovery_is_undecided);
    RUN_TEST(test_restore_puts_the_recovered_text_in_place_and_keeps_the_manuscript);
    RUN_TEST(test_power_cut_between_keep_and_restore);
    RUN_TEST(test_restore_fails_and_keeps_the_recovered_text);
    RUN_TEST(test_an_empty_recovered_text_is_valid);
    RUN_TEST(test_a_recovered_text_over_the_limit_is_not_valid);
    RUN_TEST(test_check_project_recovery_reads_the_text_after_the_repair);
    RUN_TEST(test_check_project_recovery_reports_a_failed_repair);
    RUN_TEST(test_decide_recovery_puts_the_editor_text_first);
    RUN_TEST(test_save_now_rotates_the_snapshots);
    RUN_TEST(test_save_now_without_a_change_makes_no_snapshot);
    RUN_TEST(test_save_makes_a_snapshot_at_a_milestone);
    RUN_TEST(test_a_failed_snapshot_is_not_a_failed_save);
    RUN_TEST(test_power_cut_after_the_copy_before_the_rotation);
    RUN_TEST(test_power_cut_inside_the_rotation_loses_one_snapshot);
    RUN_TEST(test_power_cut_before_the_snapshot_copy);
    RUN_TEST(test_power_cut_before_the_copy_takes_its_place);
    RUN_TEST(test_power_cut_inside_the_repair);
    RUN_TEST(test_a_failed_snapshot_copy_costs_no_snapshot);
    RUN_TEST(test_a_rotation_that_cannot_move_keeps_every_snapshot);
    RUN_TEST(test_the_copy_of_a_stopped_save_takes_its_place);
    RUN_TEST(test_transient_rename_failure_keeps_staged_snapshot_when_snap1_missing);
    return UNITY_END();
}
