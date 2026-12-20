#pragma once

#include <esp_err.h>
#include <cstddef>
#include <string>

#include "piece_table.h"

struct PieceTableSnapshot;

// File helpers for the SD card.
//
// The card uses the FAT file system. On FAT, `rename()` fails when a file with the new name
// exists. The helpers here do the steps that make a write safe:
//
// 1. Write the new content to "<name>.tmp" and call `fsync`.
// 2. Give the old file the name "<name>.old".
// 3. Rename "<name>.tmp" to "<name>".
// 4. Delete "<name>.old".
//
// When the power fails in one of these steps, the old file or the new file is always complete.

namespace scribe {

// The largest file that each reader takes. A larger file stays on the card and the reader
// reports ESP_ERR_INVALID_SIZE; nothing of it goes into the memory. The limits are a budget:
// the device has PSRAM for the text, the undo history and the layout of one manuscript, and
// the metadata files are small by design. The manuscript limit is the limit of the editor:
// a document that the editor holds always fits a read.
constexpr size_t kMaxManuscriptBytes = kMaxDocumentBytes;
constexpr size_t kMaxSettingsBytes = 64 * 1024;
constexpr size_t kMaxLibraryBytes = 1024 * 1024;
constexpr size_t kMaxProjectJsonBytes = 16 * 1024;
constexpr size_t kMaxSessionStateBytes = 4 * 1024;
// No limit
constexpr size_t kUnboundedRead = static_cast<size_t>(-1);

// Read the complete file into `out`. The function returns ESP_ERR_NOT_FOUND when the file
// does not exist. It returns ESP_FAIL when the read is not complete. It returns
// ESP_ERR_INVALID_SIZE when the file has more than `max_bytes`, and `out` stays empty.
esp_err_t readWholeFile(const std::string& path, std::string& out,
                        size_t max_bytes = kUnboundedRead);

// True when a file or a directory with this path exists
bool pathExists(const std::string& path);

// Put the temporary file in place of the old file. See the steps in the comment at the top.
// The temporary file must be complete. The function returns ESP_ERR_NOT_FOUND when the
// temporary file does not exist. When the function returns ESP_FAIL, the old file is in
// place and the temporary file is still there. When the old file cannot come back after the
// temporary file could not move in, the function returns ESP_ERR_INVALID_STATE: the old file
// has the name "<final_path>.old", and `recoverAtomicWrite` brings it back.
esp_err_t moveFileOverwrite(const std::string& tmp_path, const std::string& final_path);

// Write a file through "<path>.tmp". See the steps in the comment at the top. When the
// function returns an error, the old file is unchanged and no temporary file is left.
esp_err_t writeFileAtomically(const std::string& path, const char* data, size_t length);

// True when the text is a complete JSON document
bool isCompleteJson(const std::string& text);

// What `recoverAtomicWrite` found
enum class FileRecovery {
    None,      // The file was there, or no file of a stopped write was usable
    NewFile,   // The complete temporary file of a stopped write became the file
    OldFile,   // The ".old" file of a stopped write came back as the file
};

// Put the files of a stopped write of `path` in a known state. Call the function before the
// file is read: at the start, after a mount, and at the end of USB drive mode.
//  - `path` is there: it is the file. A temporary file and an ".old" file of other writes go
//    away.
//  - `path` is missing and "<path>.tmp" is complete (`is_complete` says so): the temporary
//    file is the newest text. It becomes the file, and an ".old" file goes away.
//  - `path` is missing and "<path>.tmp" is a part of a write (the device read all of it and
//    it is not complete): the file goes away. When the device cannot read the file, it may be
//    the newest text: it stays as "<path>.unverified", or "<path>.unverified_2", and so on.
//  - `path` is missing and "<path>.old" is a complete file: the previous text comes back with
//    its name. A damaged ".old" file stays where it is.
//  - Nothing is there: nothing changes.
// The function never removes the only complete text that it finds. A temporary file with
// more than `max_bytes` is not a candidate.
FileRecovery recoverAtomicWrite(const std::string& path, bool (*is_complete)(const std::string&),
                                size_t max_bytes = kUnboundedRead);

inline esp_err_t writeFileAtomically(const std::string& path, const std::string& text) {
    return writeFileAtomically(path, text.data(), text.size());
}

// Write a file to a path that must be free. The function writes "<path>.tmp" first. It
// returns ESP_ERR_INVALID_STATE when a file with this path exists.
esp_err_t writeNewFile(const std::string& path, const char* data, size_t length);

inline esp_err_t writeNewFile(const std::string& path, const std::string& text) {
    return writeNewFile(path, text.data(), text.size());
}

// A path for a new file that no file has: "<base><extension>", or "<base>_2<extension>",
// "<base>_3<extension>", and so on. The function returns false when all these names are in
// use. Write the file with `writeNewFile`, thus a file of another writer stays unchanged.
bool findNewFilePath(const std::string& base, const std::string& extension, std::string& out);

// Copy a file to a path that must be free. The function returns ESP_ERR_NOT_FOUND when the
// source does not exist, ESP_ERR_INVALID_STATE when the destination exists, and ESP_FAIL
// when the copy is not complete. A destination that exists never goes away: a copy that
// fails must not take the previous file with it.
esp_err_t copyFile(const std::string& from, const std::string& to);

// True when both files exist and have the same bytes
bool filesAreEqual(const std::string& a, const std::string& b);

// Make the text of a snapshot of a piece table. A save on another task can use the snapshot
// at the same time: the buffers of a snapshot do not change. The function returns an empty
// string when a part of the snapshot is not in its buffer.
std::string snapshotText(const PieceTableSnapshot& table);

}  // namespace scribe
