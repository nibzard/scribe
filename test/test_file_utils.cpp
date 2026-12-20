// ABOUTME: Host tests for the file helpers of the storage code on a card under /tmp with the FAT rules.
// ABOUTME: Each test makes one file function fail and checks the bytes, the temporary files and the error.

#include <unity.h>
#include "esp_log.h"
#include "fat_card.h"
#include "file_io.h"
#include "../components/scribe_export/export_sd.h"
#include "file_utils.h"
#include "piece_table.h"

#include <cerrno>
#include <memory>
#include <string>
#include <vector>

using namespace scribe_test;

static const std::string kDir = "Exports";

static std::string path(const std::string& name) {
    return cardPath(kDir + "/" + name);
}

// The names of the files in the test folder
static std::vector<std::string> files() {
    return listDir(kDir);
}

static bool has(const std::vector<std::string>& names, const char* name) {
    for (const std::string& n : names) {
        if (n == name) {
            return true;
        }
    }
    return false;
}

// The number of calls of one operation since the last `clearCalls()`
static int countOp(Op op) {
    int count = 0;
    for (const Call& call : calls()) {
        if (call.op == op) {
            count++;
        }
    }
    return count;
}

void setUp() {
    openCard();
}

void tearDown() {
    closeCard();
}

// ============================================================================
// writeFileAtomically
// ============================================================================

void test_write_file_atomically_creates_a_file() {
    const esp_err_t ret = scribe::writeFileAtomically(path("a.txt"), "Hello\n");
    TEST_ASSERT_EQUAL(ESP_OK, ret);
    TEST_ASSERT_EQUAL_STRING("Hello\n", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL(1, files().size());
    TEST_ASSERT_EQUAL(0, countLogs('E'));
}

void test_write_file_atomically_replaces_a_file() {
    writeFile(kDir + "/a.txt", "old");
    const esp_err_t ret = scribe::writeFileAtomically(path("a.txt"), "new text");
    TEST_ASSERT_EQUAL(ESP_OK, ret);
    TEST_ASSERT_EQUAL_STRING("new text", readFile(kDir + "/a.txt").c_str());
    // The old file and the temporary file are gone
    TEST_ASSERT_EQUAL(1, files().size());
    TEST_ASSERT_TRUE(has(files(), "a.txt"));
}

void test_write_file_keeps_the_old_file_when_the_open_fails() {
    writeFile(kDir + "/a.txt", "old");
    failCall(Op::Open, "a.txt.tmp", 1, EIO);
    const esp_err_t ret = scribe::writeFileAtomically(path("a.txt"), "new text");
    TEST_ASSERT_EQUAL(ESP_FAIL, ret);
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL(1, files().size());
    TEST_ASSERT_TRUE(logged('E', "Cannot open"));
}

void test_write_file_keeps_the_old_file_after_a_short_write() {
    writeFile(kDir + "/a.txt", "old");
    shortWrite("a.txt.tmp", 3);
    const esp_err_t ret = scribe::writeFileAtomically(path("a.txt"), "new text");
    TEST_ASSERT_EQUAL(ESP_FAIL, ret);
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
    // A part of the new file is of no use
    TEST_ASSERT_EQUAL(1, files().size());
    TEST_ASSERT_TRUE(logged('E', "Cannot write"));
}

void test_write_file_keeps_the_old_file_when_the_flush_fails() {
    writeFile(kDir + "/a.txt", "old");
    failCall(Op::Flush, "a.txt.tmp", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::writeFileAtomically(path("a.txt"), "new text"));
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL(1, files().size());
}

void test_write_file_keeps_the_old_file_when_the_sync_fails() {
    writeFile(kDir + "/a.txt", "old");
    failCall(Op::Sync, "a.txt.tmp", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::writeFileAtomically(path("a.txt"), "new text"));
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL(1, files().size());
    TEST_ASSERT_TRUE(logged('E', "fsync failed"));
}

void test_write_file_keeps_the_old_file_when_the_close_fails() {
    writeFile(kDir + "/a.txt", "old");
    failCall(Op::Close, "a.txt.tmp", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::writeFileAtomically(path("a.txt"), "new text"));
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL(1, files().size());
}

// The save stopped after the temporary file was complete. The old file cannot move out of
// the way (the first rename). The old file is in place and no temporary file is left.
void test_write_file_keeps_the_old_file_when_the_old_file_cannot_move() {
    writeFile(kDir + "/a.txt", "old");
    failCall(Op::Rename, "a.txt", 1, EIO);
    const esp_err_t ret = scribe::writeFileAtomically(path("a.txt"), "new text");
    TEST_ASSERT_EQUAL(ESP_FAIL, ret);
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL(1, files().size());
}

// The old file moved out of the way. The new file cannot move in (the second rename). The
// function puts the old file back (the third rename). The temporary file is gone.
void test_write_file_puts_the_old_file_back_when_the_new_file_cannot_move_in() {
    writeFile(kDir + "/a.txt", "old");
    failCall(Op::Rename, "a.txt", 2, EIO);
    const esp_err_t ret = scribe::writeFileAtomically(path("a.txt"), "new text");
    TEST_ASSERT_EQUAL(ESP_FAIL, ret);
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL(1, files().size());
    // The old file went to "a.txt.old" and came back
    TEST_ASSERT_TRUE(called(Op::Rename, "a.txt.old"));
    TEST_ASSERT_EQUAL(3, countOp(Op::Rename));
}

// The old file moved out of the way, the new file cannot move in, and the old file cannot
// come back. The function reports ESP_ERR_INVALID_STATE: the file with the name is gone and
// "a.txt.old" holds the previous text. The log says so. `recoverAtomicWrite` brings the old
// file back before the next read.
void test_write_file_reports_a_failed_rollback_and_the_old_file_comes_back() {
    writeFile(kDir + "/a.txt", "{\"old\": 1}");
    failCall(Op::Rename, "a.txt", 2, EIO);
    failCall(Op::Rename, "a.txt", 3, EIO);
    const esp_err_t ret = scribe::writeFileAtomically(path("a.txt"), "{\"new\": 2}");
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, ret);
    TEST_ASSERT_FALSE(fileExists(kDir + "/a.txt"));
    TEST_ASSERT_EQUAL_STRING("{\"old\": 1}", readFile(kDir + "/a.txt.old").c_str());
    TEST_ASSERT_TRUE(logged('E', "cannot come back"));

    TEST_ASSERT_EQUAL(scribe::FileRecovery::OldFile,
                      scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson));
    TEST_ASSERT_EQUAL_STRING("{\"old\": 1}", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_FALSE(fileExists(kDir + "/a.txt.old"));
    TEST_ASSERT_EQUAL(1, files().size());
}

// ============================================================================
// recoverAtomicWrite
// ============================================================================

// The write stopped before the temporary file got the name of the file. The temporary file is
// complete: it is the newest text. The old file goes away.
void test_recover_takes_the_complete_temporary_file() {
    writeFile(kDir + "/a.txt.old", "{\"old\": 1}");
    writeFile(kDir + "/a.txt.tmp", "{\"new\": 2}");
    TEST_ASSERT_EQUAL(scribe::FileRecovery::NewFile,
                      scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson));
    TEST_ASSERT_EQUAL_STRING("{\"new\": 2}", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL(1, files().size());
    TEST_ASSERT_TRUE(logged('W', "temporary file became the file"));
}

// The temporary file is a part of a write. The previous text comes back.
void test_recover_brings_the_old_file_back_when_the_temporary_file_is_a_part() {
    writeFile(kDir + "/a.txt.old", "{\"old\": 1}");
    writeFile(kDir + "/a.txt.tmp", "{\"new\": 2, \"mor");
    TEST_ASSERT_EQUAL(scribe::FileRecovery::OldFile,
                      scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson));
    TEST_ASSERT_EQUAL_STRING("{\"old\": 1}", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_FALSE(fileExists(kDir + "/a.txt.tmp"));
    TEST_ASSERT_EQUAL(1, files().size());
}

// The file is there. The files of other writes go away, and the file does not change.
void test_recover_cleans_the_files_next_to_a_file() {
    writeFile(kDir + "/a.txt", "{\"current\": 3}");
    writeFile(kDir + "/a.txt.tmp", "{\"newer\": 4}");
    writeFile(kDir + "/a.txt.old", "{\"older\": 2}");
    TEST_ASSERT_EQUAL(scribe::FileRecovery::None,
                      scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson));
    TEST_ASSERT_EQUAL_STRING("{\"current\": 3}", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL(1, files().size());
}

// Nothing is there: a device that never wrote the file.
void test_recover_does_nothing_without_files() {
    TEST_ASSERT_EQUAL(scribe::FileRecovery::None,
                      scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson));
    TEST_ASSERT_EQUAL(0, files().size());
}

// The temporary file is complete, but the card refuses the rename. The old file is still a
// candidate: it comes back.
void test_recover_falls_back_to_the_old_file_when_the_temporary_file_cannot_move() {
    writeFile(kDir + "/a.txt.old", "{\"old\": 1}");
    writeFile(kDir + "/a.txt.tmp", "{\"new\": 2}");
    failCall(Op::Rename, "a.txt.tmp", 1, EIO);
    TEST_ASSERT_EQUAL(scribe::FileRecovery::OldFile,
                      scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson));
    TEST_ASSERT_EQUAL_STRING("{\"old\": 1}", readFile(kDir + "/a.txt").c_str());
    // The complete temporary file stays: it is a text that nobody lost.
    TEST_ASSERT_TRUE(fileExists(kDir + "/a.txt.tmp"));
}

// The card cannot give the temporary file. It can be the newest text: it is not deleted. It
// goes under a name that no cleanup removes, and the previous file comes back.
void test_recover_keeps_a_temporary_file_that_the_card_cannot_read() {
    writeFile(kDir + "/a.txt.old", "{\"old\": 1}");
    writeFile(kDir + "/a.txt.tmp", "{\"new\": 2}");
    failCall(Op::Open, "a.txt.tmp", 1, EIO);
    TEST_ASSERT_EQUAL(scribe::FileRecovery::OldFile,
                      scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson));
    TEST_ASSERT_EQUAL_STRING("{\"old\": 1}", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_FALSE(fileExists(kDir + "/a.txt.tmp"));
    TEST_ASSERT_EQUAL_STRING("{\"new\": 2}", readFile(kDir + "/a.txt.unverified").c_str());
    TEST_ASSERT_TRUE(logged('W', "cannot read"));

    // A second one gets the next free name; the first stays
    removeFile(kDir + "/a.txt");
    writeFile(kDir + "/a.txt.old", "{\"old\": 1}");
    writeFile(kDir + "/a.txt.tmp", "{\"new\": 3}");
    failCall(Op::Open, "a.txt.tmp", 1, EIO);
    scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson);
    TEST_ASSERT_EQUAL_STRING("{\"new\": 2}", readFile(kDir + "/a.txt.unverified").c_str());
    TEST_ASSERT_EQUAL_STRING("{\"new\": 3}", readFile(kDir + "/a.txt.unverified_2").c_str());

    // The cleanup of a later start does not remove them
    scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson);
    TEST_ASSERT_TRUE(fileExists(kDir + "/a.txt.unverified"));
    TEST_ASSERT_TRUE(fileExists(kDir + "/a.txt.unverified_2"));
}

// A damaged ".old" file does not take the name of the file. It stays where it is.
void test_recover_does_not_promote_a_damaged_old_file() {
    writeFile(kDir + "/a.txt.old", "{\"old\": ");
    TEST_ASSERT_EQUAL(scribe::FileRecovery::None,
                      scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson));
    TEST_ASSERT_FALSE(fileExists(kDir + "/a.txt"));
    TEST_ASSERT_EQUAL_STRING("{\"old\": ", readFile(kDir + "/a.txt.old").c_str());
    TEST_ASSERT_TRUE(logged('E', "not a complete file"));
}
void test_write_file_fails_when_a_stale_old_file_stays() {
    writeFile(kDir + "/a.txt", "old");
    writeFile(kDir + "/a.txt.old", "older");
    failCall(Op::Unlink, "a.txt.old", 1, EPERM);
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::writeFileAtomically(path("a.txt"), "new text"));
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL_STRING("older", readFile(kDir + "/a.txt.old").c_str());
    TEST_ASSERT_FALSE(fileExists(kDir + "/a.txt.tmp"));
}

// ============================================================================
// moveFileOverwrite
// ============================================================================

void test_move_file_overwrite_needs_the_temporary_file() {
    writeFile(kDir + "/a.txt", "old");
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, scribe::moveFileOverwrite(path("a.txt.tmp"), path("a.txt")));
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
}

void test_move_file_overwrite_without_an_old_file_needs_one_rename() {
    writeFile(kDir + "/a.txt.tmp", "new");
    clearCalls();
    TEST_ASSERT_EQUAL(ESP_OK, scribe::moveFileOverwrite(path("a.txt.tmp"), path("a.txt")));
    TEST_ASSERT_EQUAL_STRING("new", readFile(kDir + "/a.txt").c_str());
    // The function looks at both files, then one rename puts the new file in place
    TEST_ASSERT_EQUAL(2, countOp(Op::Stat));
    TEST_ASSERT_EQUAL(1, countOp(Op::Rename));
    TEST_ASSERT_FALSE(called(Op::Unlink, "a.txt.old"));
    TEST_ASSERT_EQUAL(1, files().size());
}

void test_move_file_overwrite_removes_the_old_file_at_the_end() {
    writeFile(kDir + "/a.txt", "old");
    writeFile(kDir + "/a.txt.tmp", "new");
    TEST_ASSERT_EQUAL(ESP_OK, scribe::moveFileOverwrite(path("a.txt.tmp"), path("a.txt")));
    TEST_ASSERT_EQUAL_STRING("new", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL(1, files().size());
}

// The card of the host has the rule of FAT: a rename onto a file that exists fails with
// EEXIST. The test checks the fixture, thus the other tests can trust the rule.
void test_the_card_refuses_to_rename_over_a_file() {
    writeFile(kDir + "/a.txt", "old");
    writeFile(kDir + "/b.txt", "other");
    const int ret = scribe::ioRename(path("b.txt").c_str(), path("a.txt").c_str());
    TEST_ASSERT_EQUAL(-1, ret);
    TEST_ASSERT_EQUAL(EEXIST, errno);
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_EQUAL_STRING("other", readFile(kDir + "/b.txt").c_str());
}

// ============================================================================
// readWholeFile
// ============================================================================

void test_read_whole_file_of_a_missing_file_is_not_found() {
    std::string out = "unchanged";
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, scribe::readWholeFile(path("none.txt"), out));
    TEST_ASSERT_TRUE(out.empty());
    TEST_ASSERT_EQUAL(0, countLogs('E'));
}

// An I/O error is not a missing file: the caller must not make defaults and overwrite
void test_read_whole_file_reports_an_error_when_the_open_fails() {
    writeFile(kDir + "/a.txt", "text");
    failCall(Op::Open, "a.txt", 1, EIO);
    std::string out;
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::readWholeFile(path("a.txt"), out));
    TEST_ASSERT_TRUE(out.empty());
    TEST_ASSERT_EQUAL_STRING("text", readFile(kDir + "/a.txt").c_str());
}

void test_read_whole_file_closes_the_file_when_stat_fails() {
    writeFile(kDir + "/a.txt", "text");
    failCall(Op::Fstat, "a.txt", 1, EIO);
    std::string out;
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::readWholeFile(path("a.txt"), out));
    TEST_ASSERT_TRUE(out.empty());
    TEST_ASSERT_TRUE(called(Op::Close, "a.txt"));
}

// The file is shorter than stat reported (a write that a failure cut off)
void test_read_whole_file_reports_an_error_after_a_short_read() {
    writeFile(kDir + "/a.txt", "0123456789");
    shortRead("a.txt", 4);
    std::string out;
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::readWholeFile(path("a.txt"), out));
    TEST_ASSERT_TRUE(out.empty());
    TEST_ASSERT_TRUE(logged('E', "Read 4 of 10 bytes"));
}

void test_read_whole_file_of_an_empty_file_and_of_bytes_with_zero() {
    writeFile(kDir + "/empty.txt", "");
    std::string out = "x";
    TEST_ASSERT_EQUAL(ESP_OK, scribe::readWholeFile(path("empty.txt"), out));
    TEST_ASSERT_TRUE(out.empty());

    const std::string bytes = std::string("a\0", 2) + std::string("\0\xff", 2);
    writeFile(kDir + "/bin.txt", bytes);
    TEST_ASSERT_EQUAL(ESP_OK, scribe::readWholeFile(path("bin.txt"), out));
    TEST_ASSERT_EQUAL(bytes.size(), out.size());
    TEST_ASSERT_EQUAL_MEMORY(bytes.data(), out.data(), bytes.size());
}

// A file over the limit of the reader stays on the card and nothing of it goes into the
// memory. The limit is inclusive: a file with exactly `max_bytes` is fine.
void test_read_whole_file_refuses_a_file_over_the_limit() {
    writeFile(kDir + "/a.txt", "0123456789");
    std::string out;
    TEST_ASSERT_EQUAL(ESP_OK, scribe::readWholeFile(path("a.txt"), out, 10));
    TEST_ASSERT_EQUAL(10, out.size());

    out = "unchanged";
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, scribe::readWholeFile(path("a.txt"), out, 9));
    TEST_ASSERT_TRUE(out.empty());
    TEST_ASSERT_EQUAL_STRING("0123456789", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_TRUE(logged('E', "has 10 bytes"));

    // A missing file is still a missing file
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, scribe::readWholeFile(path("none.txt"), out, 1));
    writeFile(kDir + "/empty.txt", "");
    TEST_ASSERT_EQUAL(ESP_OK, scribe::readWholeFile(path("empty.txt"), out, 0));
}

// A complete temporary file over the limit is not a candidate: the previous file comes back.
void test_recover_does_not_take_a_temporary_file_over_the_limit() {
    writeFile(kDir + "/a.txt.old", "{\"old\": 1}");
    writeFile(kDir + "/a.txt.tmp", "{\"new\": 2, \"padding\": \"xxxxxxxxxxxxxxxxxxxxxxxxxxxx\"}");
    TEST_ASSERT_EQUAL(scribe::FileRecovery::OldFile,
                      scribe::recoverAtomicWrite(path("a.txt"), scribe::isCompleteJson, 20));
    TEST_ASSERT_EQUAL_STRING("{\"old\": 1}", readFile(kDir + "/a.txt").c_str());
}

// The device has no exceptions: a reader asks for the memory before it takes it. When the
// largest free block is smaller than the file, the reader reports ESP_ERR_NO_MEM and takes
// nothing. The file stays on the card.
void test_read_whole_file_refuses_a_file_that_does_not_fit_the_memory() {
    writeFile(kDir + "/a.txt", "0123456789");
    std::string out;
    setAvailableMemory(9);
    TEST_ASSERT_EQUAL(ESP_ERR_NO_MEM, scribe::readWholeFile(path("a.txt"), out));
    TEST_ASSERT_TRUE(out.empty());
    TEST_ASSERT_TRUE(logged('E', "largest free block"));
    TEST_ASSERT_EQUAL_STRING("0123456789", readFile(kDir + "/a.txt").c_str());

    // The block for the file and its terminator is enough
    setAvailableMemory(11);
    TEST_ASSERT_EQUAL(ESP_OK, scribe::readWholeFile(path("a.txt"), out));
    TEST_ASSERT_EQUAL(10, out.size());

    // Unknown memory: no limit
    setAvailableMemory(scribe::kUnknownMemory);
    TEST_ASSERT_EQUAL(ESP_OK, scribe::readWholeFile(path("a.txt"), out));
    TEST_ASSERT_EQUAL(10, out.size());
}

// The editor and the reader share one limit: a document that the editor holds always fits
// a read, and a file that the reader takes always fits the editor.
static_assert(scribe::kMaxManuscriptBytes == kMaxDocumentBytes,
              "The manuscript limit of the storage code is the document limit of the editor");

// ============================================================================
// writeNewFile and findNewFilePath
// ============================================================================

void test_write_new_file_refuses_a_path_in_use() {
    writeFile(kDir + "/a.txt", "old");
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, scribe::writeNewFile(path("a.txt"), "new"));
    TEST_ASSERT_EQUAL_STRING("old", readFile(kDir + "/a.txt").c_str());
    TEST_ASSERT_FALSE(fileExists(kDir + "/a.txt.tmp"));
}

void test_write_new_file_and_its_failure() {
    TEST_ASSERT_EQUAL(ESP_OK, scribe::writeNewFile(path("a.txt"), std::string("new")));
    TEST_ASSERT_EQUAL_STRING("new", readFile(kDir + "/a.txt").c_str());

    failCall(Op::Rename, "b.txt", 1, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::writeNewFile(path("b.txt"), std::string("new")));
    TEST_ASSERT_FALSE(fileExists(kDir + "/b.txt"));
    TEST_ASSERT_FALSE(fileExists(kDir + "/b.txt.tmp"));
    TEST_ASSERT_EQUAL(1, files().size());
}

void test_find_new_file_path_skips_the_names_in_use() {
    std::string out;
    TEST_ASSERT_TRUE(scribe::findNewFilePath(path("copy"), ".md", out));
    TEST_ASSERT_EQUAL_STRING(path("copy.md").c_str(), out.c_str());

    writeFile(kDir + "/copy.md", "x");
    writeFile(kDir + "/copy_2.md", "x");
    TEST_ASSERT_TRUE(scribe::findNewFilePath(path("copy"), ".md", out));
    TEST_ASSERT_EQUAL_STRING(path("copy_3.md").c_str(), out.c_str());
}

// ============================================================================
// copyFile and filesAreEqual
// ============================================================================

void test_copy_file_copies_the_bytes() {
    writeFile(kDir + "/src.txt", std::string("a\0b", 3));
    TEST_ASSERT_EQUAL(ESP_OK, scribe::copyFile(path("src.txt"), path("dst.txt")));
    TEST_ASSERT_EQUAL_STRING("a\0b", readFile(kDir + "/dst.txt").c_str());
    TEST_ASSERT_TRUE(scribe::filesAreEqual(path("src.txt"), path("dst.txt")));
    TEST_ASSERT_FALSE(fileExists(kDir + "/dst.txt.tmp"));
}

void test_copy_file_needs_the_source_and_reports_a_short_write() {
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, scribe::copyFile(path("none.txt"), path("dst.txt")));

    writeFile(kDir + "/src.txt", "0123456789");
    shortRead("src.txt", 3);
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::copyFile(path("src.txt"), path("dst.txt")));
    TEST_ASSERT_FALSE(fileExists(kDir + "/dst.txt"));
    shortWrite("dst.txt.tmp", 4);
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::copyFile(path("src.txt"), path("dst.txt")));
    TEST_ASSERT_FALSE(fileExists(kDir + "/dst.txt"));
    TEST_ASSERT_FALSE(fileExists(kDir + "/dst.txt.tmp"));
}

// A destination that exists never goes away. The copy does not start, and the previous
// file stays: a copy that fails later must not take it with it.
void test_copy_file_leaves_a_destination_that_exists() {
    writeFile(kDir + "/src.txt", "new");
    writeFile(kDir + "/dst.txt", "previous");
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, scribe::copyFile(path("src.txt"), path("dst.txt")));
    TEST_ASSERT_EQUAL_STRING("previous", readFile(kDir + "/dst.txt").c_str());
    TEST_ASSERT_FALSE(fileExists(kDir + "/dst.txt.tmp"));
    TEST_ASSERT_FALSE(called(Op::Unlink, "dst.txt"));
}

void test_files_are_equal() {
    writeFile(kDir + "/a.txt", "same");
    writeFile(kDir + "/b.txt", "same");
    writeFile(kDir + "/c.txt", "other");
    TEST_ASSERT_TRUE(scribe::filesAreEqual(path("a.txt"), path("b.txt")));
    TEST_ASSERT_FALSE(scribe::filesAreEqual(path("a.txt"), path("c.txt")));
    TEST_ASSERT_FALSE(scribe::filesAreEqual(path("a.txt"), path("none.txt")));
    TEST_ASSERT_FALSE(scribe::filesAreEqual(path("none.txt"), path("none.txt")));
}

// ============================================================================
// snapshotText
// ============================================================================

void test_snapshot_text_follows_the_pieces() {
    PieceTable table;
    table.load("Hello world");
    table.insert(5, ",");
    table.insert(5, " oh");
    const PieceTableSnapshot snapshot = table.createSnapshot();
    TEST_ASSERT_EQUAL_STRING("Hello oh, world", scribe::snapshotText(snapshot).c_str());
}

void test_snapshot_text_is_empty_when_a_piece_is_out_of_its_buffer() {
    PieceTableSnapshot snapshot;
    snapshot.original_buffer = std::make_shared<const std::string>("abc");
    snapshot.add_buffer = std::make_shared<const std::string>("");
    snapshot.pieces.push_back(Piece(Piece::Type::ORIGINAL, 0, 0, 10));
    snapshot.total_length = 10;
    TEST_ASSERT_TRUE(scribe::snapshotText(snapshot).empty());
    TEST_ASSERT_TRUE(logged('E', "not in its buffer"));
}

void test_snapshot_text_of_an_empty_table_is_empty() {
    PieceTableSnapshot snapshot;
    TEST_ASSERT_TRUE(scribe::snapshotText(snapshot).empty());
}

void test_large_transfer_stops_on_a_later_chunk_failure() {
    const std::string text(300 * 1024, 'x');
    writeFile(kDir + "/large", "original");
    failCall(Op::Write, "large.tmp", 2, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::writeFileAtomically(path("large"), text));
    TEST_ASSERT_EQUAL_STRING("original", readFile(kDir + "/large").c_str());
    TEST_ASSERT_EQUAL(ESP_OK, scribe::writeFileAtomically(path("large"), text));
    std::string result;
    failCall(Op::Read, "large", 2, EIO);
    TEST_ASSERT_EQUAL(ESP_FAIL, scribe::readWholeFile(path("large"), result, text.size()));
    TEST_ASSERT_TRUE(result.empty());
    TEST_ASSERT_EQUAL(ESP_OK, scribe::readWholeFile(path("large"), result, text.size()));
    TEST_ASSERT_TRUE(text == result);
}

void test_export_preserves_multilingual_markdown_and_previous_copies() {
    const std::string text = "# Knjiga\r\nčaj 世界 🙂\n";
    TEST_ASSERT_EQUAL(ESP_OK, exportToSD("Projects/p_a/", text, ".md"));
    TEST_ASSERT_EQUAL(ESP_OK, exportToSD("Projects/p_a/", "", ".md"));
    TEST_ASSERT_EQUAL(ESP_OK, exportToSD("Projects/p_a/", text, ".txt"));
    TEST_ASSERT_EQUAL(3, files().size());
    bool markdown = false, plain = false, empty = false;
    for (const auto& file : files()) {
        const auto bytes = readFile(kDir + "/" + file);
        if (file.substr(file.size() - 3) == ".md") {
            if (bytes.empty()) empty = true;
            else markdown = bytes == text;
        } else if (file.substr(file.size() - 4) == ".txt") plain = bytes == text;
    }
    TEST_ASSERT_TRUE(markdown && plain && empty);
    shortWrite(".tmp", 2);
    TEST_ASSERT_NOT_EQUAL(ESP_OK, exportToSD("Projects/p_a/", text, ".md"));
    TEST_ASSERT_EQUAL(3, files().size());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_export_preserves_multilingual_markdown_and_previous_copies);
    RUN_TEST(test_large_transfer_stops_on_a_later_chunk_failure);
    RUN_TEST(test_write_file_atomically_creates_a_file);
    RUN_TEST(test_write_file_atomically_replaces_a_file);
    RUN_TEST(test_write_file_keeps_the_old_file_when_the_open_fails);
    RUN_TEST(test_write_file_keeps_the_old_file_after_a_short_write);
    RUN_TEST(test_write_file_keeps_the_old_file_when_the_flush_fails);
    RUN_TEST(test_write_file_keeps_the_old_file_when_the_sync_fails);
    RUN_TEST(test_write_file_keeps_the_old_file_when_the_close_fails);
    RUN_TEST(test_write_file_keeps_the_old_file_when_the_old_file_cannot_move);
    RUN_TEST(test_write_file_puts_the_old_file_back_when_the_new_file_cannot_move_in);
    RUN_TEST(test_write_file_reports_a_failed_rollback_and_the_old_file_comes_back);
    RUN_TEST(test_recover_takes_the_complete_temporary_file);
    RUN_TEST(test_recover_brings_the_old_file_back_when_the_temporary_file_is_a_part);
    RUN_TEST(test_recover_cleans_the_files_next_to_a_file);
    RUN_TEST(test_recover_does_nothing_without_files);
    RUN_TEST(test_recover_falls_back_to_the_old_file_when_the_temporary_file_cannot_move);
    RUN_TEST(test_recover_keeps_a_temporary_file_that_the_card_cannot_read);
    RUN_TEST(test_recover_does_not_promote_a_damaged_old_file);
    RUN_TEST(test_write_file_fails_when_a_stale_old_file_stays);
    RUN_TEST(test_move_file_overwrite_needs_the_temporary_file);
    RUN_TEST(test_move_file_overwrite_without_an_old_file_needs_one_rename);
    RUN_TEST(test_move_file_overwrite_removes_the_old_file_at_the_end);
    RUN_TEST(test_the_card_refuses_to_rename_over_a_file);
    RUN_TEST(test_read_whole_file_of_a_missing_file_is_not_found);
    RUN_TEST(test_read_whole_file_reports_an_error_when_the_open_fails);
    RUN_TEST(test_read_whole_file_closes_the_file_when_stat_fails);
    RUN_TEST(test_read_whole_file_reports_an_error_after_a_short_read);
    RUN_TEST(test_read_whole_file_of_an_empty_file_and_of_bytes_with_zero);
    RUN_TEST(test_read_whole_file_refuses_a_file_over_the_limit);
    RUN_TEST(test_recover_does_not_take_a_temporary_file_over_the_limit);
    RUN_TEST(test_read_whole_file_refuses_a_file_that_does_not_fit_the_memory);
    RUN_TEST(test_write_new_file_refuses_a_path_in_use);
    RUN_TEST(test_write_new_file_and_its_failure);
    RUN_TEST(test_find_new_file_path_skips_the_names_in_use);
    RUN_TEST(test_copy_file_copies_the_bytes);
    RUN_TEST(test_copy_file_needs_the_source_and_reports_a_short_write);
    RUN_TEST(test_copy_file_leaves_a_destination_that_exists);
    RUN_TEST(test_files_are_equal);
    RUN_TEST(test_snapshot_text_follows_the_pieces);
    RUN_TEST(test_snapshot_text_is_empty_when_a_piece_is_out_of_its_buffer);
    RUN_TEST(test_snapshot_text_of_an_empty_table_is_empty);
    return UNITY_END();
}
