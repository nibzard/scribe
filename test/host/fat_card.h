#pragma once

// ABOUTME: A card on the host: a folder under /tmp with the file rules of FAT and fault injection.
// ABOUTME: A test calls openCard() in setUp() and closeCard() in tearDown().

#include <cstddef>
#include <string>
#include <vector>

namespace scribe_test {

// The file functions of the storage code that a test can make fail
enum class Op {
    Open,
    Read,
    Write,
    Flush,
    Sync,
    Close,
    Stat,
    Fstat,
    Rename,
    Unlink,
    Mkdir,
    Rmdir,
};

// One call of the storage code to a file function
struct Call {
    Op op;
    std::string path;   // The path of the call. For a rename: the old path.
    std::string target; // The new path of a rename, else empty
    bool failed;        // The call returned an error or a short count
    int error;          // errno after the call. The value has a meaning only when `failed`.
};

// A new card with the Scribe folders, mounted, with the FAT rules. Faults, calls and logs of
// the last test are gone. SCRIBE_BASE_PATH is the root of the card.
void openCard();

// Remove the card. The C library functions are back in the file table.
void closeCard();

// The card is in USB drive mode: a save reports ESP_ERR_INVALID_STATE
void unmountCard();
void mountCard();

// A path on the card: SCRIBE_BASE_PATH + "/" + relative
std::string cardPath(const std::string& relative);

// Make the call number `occurrence` of `op` on a path that contains `path_part` fail with
// `error`. The number 1 is the next call. A fault is gone after it fired, unless it is
// persistent. The path of a close, a read or a write is the path of the open of the file.
void failCall(Op op, const std::string& path_part, int occurrence, int error, bool persistent = false);

// The power fails before the call number `occurrence` of `op` on a path that contains
// `path_part`: the hook throws PowerCut and the call does not run. The storage code does not
// catch the exception, thus no cleanup runs and the buffers that the C library did not flush
// are lost. The card is then in the state of a crash at that point. Catch PowerCut in the test.
struct PowerCut {};
void powerCut(Op op, const std::string& path_part, int occurrence);

// Make the next write to a path that contains `path_part` stop after `bytes` bytes
// (ENOSPC). The number 0 makes the write fail before the first byte.
void shortWrite(const std::string& path_part, size_t bytes);

// Make the next read of a path that contains `path_part` return `bytes` bytes of the file,
// as when the file is shorter than `stat` reported.
void shortRead(const std::string& path_part, size_t bytes);

// The calls since `openCard()` or `clearCalls()`
const std::vector<Call>& calls();
void clearCalls();

// True when a call of `op` touched a path that contains `path_part` since the last
// `clearCalls()`
bool called(Op op, const std::string& path_part);

// The largest block of memory that one allocation can take on the device. The default is
// `scribe::kUnknownMemory`: no limit. A reader asks before it takes the memory for a file.
void setAvailableMemory(size_t bytes);

// The files of the card. The functions use the C library, not the file table.
std::string readFile(const std::string& relative);  // Empty when the file is missing
void writeFile(const std::string& relative, const std::string& content);
bool fileExists(const std::string& relative);
void removeFile(const std::string& relative);
std::vector<std::string> listDir(const std::string& relative);  // The names, sorted
// The paths of all files under the folder and its subfolders, relative to the card, sorted
std::vector<std::string> listFiles(const std::string& relative);

}  // namespace scribe_test
