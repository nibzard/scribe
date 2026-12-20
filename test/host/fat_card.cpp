// ABOUTME: The card of the host tests: hooks in the file table, faults, a journal and the FAT rules.
// ABOUTME: The hooks call the C library for every call that must succeed.

#include "fat_card.h"
#include "esp_log.h"
#include "esp_random.h"
#include "file_io.h"
#include "storage_manager.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>

namespace scribe_test {
namespace {

// A fault without a byte limit makes the call fail
constexpr size_t kNoLimit = static_cast<size_t>(-1);

struct Fault {
    Op op;
    std::string path_part;
    int occurrence;
    int seen = 0;
    int error;
    bool persistent;
    bool cut;      // The power fails: the call does not run
    size_t limit;  // The bytes that a short read or write still moves
};

struct Card {
    std::vector<Fault> faults;
    std::vector<Call> journal;
    std::unordered_map<FILE*, std::string> file_paths;
    std::unordered_map<int, std::string> fd_paths;
    size_t available_bytes = scribe::kUnknownMemory;
};

Card& card() {
    static Card c;
    return c;
}

void record(Op op, const std::string& a, const std::string& b, bool failed, int err) {
    card().journal.push_back({op, a, b, failed, err});
}

void track(FILE* file, const char* path) {
    if (!file) {
        return;
    }
    card().file_paths[file] = path;
    card().fd_paths[fileno(file)] = path;
}

std::string pathOf(FILE* file) {
    const auto it = card().file_paths.find(file);
    return it == card().file_paths.end() ? std::string() : it->second;
}

std::string pathOfFd(int fd) {
    const auto it = card().fd_paths.find(fd);
    return it == card().fd_paths.end() ? std::string() : it->second;
}

bool matches(const Fault& f, const std::string& a, const std::string& b) {
    return (!a.empty() && a.find(f.path_part) != std::string::npos) ||
           (!b.empty() && b.find(f.path_part) != std::string::npos);
}

// The fault that makes this call fail, or null. Every fault of the operation counts the call;
// the first fault that is due makes the call fail.
Fault* take(Op op, const std::string& a, const std::string& b) {
    Fault* due = nullptr;
    for (Fault& f : card().faults) {
        if (f.op != op || !matches(f, a, b)) {
            continue;
        }
        f.seen++;
        if (!due && (f.persistent ? f.seen >= f.occurrence : f.seen == f.occurrence)) {
            due = &f;
        }
    }
    if (due && due->cut) {
        throw PowerCut{};
    }
    return due;
}

// A fault that fired is gone, unless it is persistent.
void retire(const Fault* fired) {
    if (fired->persistent) {
        return;
    }
    auto& faults = card().faults;
    faults.erase(std::remove_if(faults.begin(), faults.end(),
                                [fired](const Fault& f) { return &f == fired; }),
                 faults.end());
}

FILE* hookOpen(const char* path, const char* mode) {
    Fault* f = take(Op::Open, path, "");
    if (f) {
        errno = f->error;
        record(Op::Open, path, "", true, errno);
        retire(f);
        return nullptr;
    }
    FILE* file = fopen(path, mode);
    record(Op::Open, path, "", file == nullptr, errno);
    track(file, path);
    return file;
}

size_t hookRead(void* ptr, size_t size, size_t count, FILE* file) {
    const std::string path = pathOf(file);
    Fault* f = take(Op::Read, path, "");
    size_t read;
    if (f) {
        // The file is shorter than the caller expects
        const size_t bytes = f->limit == kNoLimit ? 0 : std::min(size * count, f->limit);
        read = (bytes > 0) ? fread(ptr, 1, bytes, file) : 0;
        errno = f->error;
        retire(f);
    } else {
        read = fread(ptr, size, count, file);
    }
    record(Op::Read, path, "", f != nullptr || ferror(file) != 0, errno);
    return read;
}

size_t hookWrite(const void* ptr, size_t size, size_t count, FILE* file) {
    const std::string path = pathOf(file);
    Fault* f = take(Op::Write, path, "");
    size_t written;
    if (f) {
        // The card takes a part of the data
        const size_t bytes = f->limit == kNoLimit ? 0 : std::min(size * count, f->limit);
        written = (bytes > 0) ? fwrite(ptr, 1, bytes, file) : 0;
        errno = f->error;
        retire(f);
    } else {
        written = fwrite(ptr, size, count, file);
    }
    record(Op::Write, path, "", written != count, errno);
    return written;
}

int hookFlush(FILE* file) {
    const std::string path = pathOf(file);
    Fault* f = take(Op::Flush, path, "");
    int ret = 0;
    if (f) {
        errno = f->error;
        ret = EOF;
        retire(f);
    } else {
        ret = fflush(file);
    }
    record(Op::Flush, path, "", ret != 0, errno);
    return ret;
}

int hookSync(int fd) {
    const std::string path = pathOfFd(fd);
    Fault* f = take(Op::Sync, path, "");
    int ret = 0;
    if (f) {
        errno = f->error;
        ret = -1;
        retire(f);
    } else {
        ret = fsync(fd);
    }
    record(Op::Sync, path, "", ret != 0, errno);
    return ret;
}

int hookClose(FILE* file) {
    const std::string path = pathOf(file);
    Fault* f = take(Op::Close, path, "");
    card().fd_paths.erase(fileno(file));
    card().file_paths.erase(file);
    // The file closes in each case. The failure is in the return value.
    int ret = fclose(file);
    if (f) {
        errno = f->error;
        ret = EOF;
        retire(f);
    }
    record(Op::Close, path, "", ret != 0, errno);
    return ret;
}

int hookStat(const char* path, struct stat* st) {
    Fault* f = take(Op::Stat, path, "");
    int ret = 0;
    if (f) {
        errno = f->error;
        ret = -1;
        retire(f);
    } else {
        ret = stat(path, st);
    }
    record(Op::Stat, path, "", ret != 0, errno);
    return ret;
}

int hookFstat(int fd, struct stat* st) {
    const std::string path = pathOfFd(fd);
    Fault* f = take(Op::Fstat, path, "");
    int ret = 0;
    if (f) {
        errno = f->error;
        ret = -1;
        retire(f);
    } else {
        ret = fstat(fd, st);
    }
    record(Op::Fstat, path, "", ret != 0, errno);
    return ret;
}

int hookRename(const char* from, const char* to) {
    Fault* f = take(Op::Rename, from, to);
    int ret = 0;
    if (f) {
        errno = f->error;
        ret = -1;
        retire(f);
    } else {
        struct stat st;
        if (stat(to, &st) == 0) {
            // FAT: a file with the new name is in the way
            errno = EEXIST;
            ret = -1;
        } else {
            ret = rename(from, to);
        }
    }
    record(Op::Rename, from, to, ret != 0, errno);
    return ret;
}

int hookUnlink(const char* path) {
    Fault* f = take(Op::Unlink, path, "");
    int ret = 0;
    if (f) {
        errno = f->error;
        ret = -1;
        retire(f);
    } else {
        ret = unlink(path);
    }
    record(Op::Unlink, path, "", ret != 0, errno);
    return ret;
}

int hookRmdir(const char* path) {
    Fault* f = take(Op::Rmdir, path, "");
    int ret = 0;
    if (f) {
        errno = f->error;
        ret = -1;
        retire(f);
    } else {
        ret = rmdir(path);
    }
    record(Op::Rmdir, path, "", ret != 0, errno);
    return ret;
}

int hookMkdir(const char* path, mode_t mode) {
    Fault* f = take(Op::Mkdir, path, "");
    int ret = 0;
    if (f) {
        errno = f->error;
        ret = -1;
        retire(f);
    } else {
        ret = mkdir(path, mode);
    }
    record(Op::Mkdir, path, "", ret != 0, errno);
    return ret;
}

// The largest block of memory that one allocation can take. A test sets it.
size_t hookAvailableBytes() {
    return card().available_bytes;
}

void installHooks() {
    scribe::FileIo& io = scribe::fileIo();
    io.available_bytes = hookAvailableBytes;
    io.open = hookOpen;
    io.close = hookClose;
    io.read = hookRead;
    io.write = hookWrite;
    io.flush = hookFlush;
    io.sync = hookSync;
    io.stat = hookStat;
    io.fstat = hookFstat;
    io.rename = hookRename;
    io.unlink = hookUnlink;
    io.mkdir = hookMkdir;
    io.rmdir = hookRmdir;
}

// Remove a file or a folder with its content. The function uses the C library.
void removeTree(const std::string& path) {
    DIR* dir = opendir(path.c_str());
    if (!dir) {
        unlink(path.c_str());
        return;
    }
    while (struct dirent* entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name != "." && name != "..") {
            removeTree(path + "/" + name);
        }
    }
    closedir(dir);
    rmdir(path.c_str());
}

// Make the folders of the path. The function uses the C library.
void makeParents(const std::string& path) {
    for (size_t slash = path.find('/', std::string(SCRIBE_BASE_PATH).size() + 1);
         slash != std::string::npos; slash = path.find('/', slash + 1)) {
        mkdir(path.substr(0, slash).c_str(), 0755);
    }
}

void fixtureFailure(const char* what, int error) {
    fprintf(stderr, "The host card fixture cannot %s: errno %d (%s)\n", what, error,
            strerror(error));
    abort();
}

}  // namespace

void openCard() {
    // The fixture removes its root on each test. The root must be a disposable folder.
    if (strncmp(SCRIBE_BASE_PATH, "/tmp/", 5) != 0) {
        fprintf(stderr, "SCRIBE_BASE_PATH must be under /tmp for the host tests: %s\n",
                SCRIBE_BASE_PATH);
        abort();
    }

    scribe::resetFileIo();
    card() = Card{};
    removeTree(SCRIBE_BASE_PATH);
    clearLogs();
    resetRandom();
    installHooks();

    // The folder that holds the card. On the device, the mount point "/sdcard" is there.
    const std::string base = SCRIBE_BASE_PATH;
    mkdir(base.substr(0, base.rfind('/')).c_str(), 0755);

    StorageManager& storage = StorageManager::getInstance();
    storage.mountCard();
    const esp_err_t ret = storage.ensureDirectories();
    if (ret != ESP_OK) {
        fixtureFailure("make the Scribe folders", errno);
    }
    clearCalls();
    clearLogs();
}

void closeCard() {
    scribe::resetFileIo();
    removeTree(SCRIBE_BASE_PATH);
    card() = Card{};
}

void unmountCard() {
    StorageManager::getInstance().unmount();
}

void mountCard() {
    StorageManager::getInstance().mountCard();
}

void setAvailableMemory(size_t bytes) {
    card().available_bytes = bytes;
}

std::string cardPath(const std::string& relative) {
    return std::string(SCRIBE_BASE_PATH) + "/" + relative;
}

void failCall(Op op, const std::string& path_part, int occurrence, int error, bool persistent) {
    card().faults.push_back({op, path_part, occurrence, 0, error, persistent, false, kNoLimit});
}

void powerCut(Op op, const std::string& path_part, int occurrence) {
    card().faults.push_back({op, path_part, occurrence, 0, 0, false, true, kNoLimit});
}

void shortWrite(const std::string& path_part, size_t bytes) {
    card().faults.push_back({Op::Write, path_part, 1, 0, ENOSPC, false, false, bytes});
}

void shortRead(const std::string& path_part, size_t bytes) {
    card().faults.push_back({Op::Read, path_part, 1, 0, 0, false, false, bytes});
}

const std::vector<Call>& calls() {
    return card().journal;
}

void clearCalls() {
    card().journal.clear();
}

bool called(Op op, const std::string& path_part) {
    for (const Call& call : card().journal) {
        if (call.op != op) {
            continue;
        }
        if (call.path.find(path_part) != std::string::npos ||
            call.target.find(path_part) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::string readFile(const std::string& relative) {
    FILE* f = fopen(cardPath(relative).c_str(), "rb");
    if (!f) {
        return "";
    }
    std::string out;
    char buffer[4096];
    size_t n;
    while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0) {
        out.append(buffer, n);
    }
    fclose(f);
    return out;
}

void writeFile(const std::string& relative, const std::string& content) {
    const std::string path = cardPath(relative);
    makeParents(path);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) {
        fixtureFailure("open a file", errno);
    }
    if (!content.empty() && fwrite(content.data(), 1, content.size(), f) != content.size()) {
        fixtureFailure("write a file", errno);
    }
    fclose(f);
}

bool fileExists(const std::string& relative) {
    struct stat st;
    return stat(cardPath(relative).c_str(), &st) == 0;
}

void removeFile(const std::string& relative) {
    unlink(cardPath(relative).c_str());
}

std::vector<std::string> listDir(const std::string& relative) {
    std::vector<std::string> names;
    DIR* dir = opendir(cardPath(relative).c_str());
    if (!dir) {
        return names;
    }
    while (struct dirent* entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name != "." && name != "..") {
            names.push_back(name);
        }
    }
    closedir(dir);
    std::sort(names.begin(), names.end());
    return names;
}

void collectFiles(const std::string& relative, std::vector<std::string>& out) {
    for (const std::string& name : listDir(relative)) {
        const std::string child = relative + "/" + name;
        struct stat st;
        if (stat(cardPath(child).c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
            collectFiles(child, out);
        } else {
            out.push_back(child);
        }
    }
}

std::vector<std::string> listFiles(const std::string& relative) {
    std::vector<std::string> files;
    collectFiles(relative, files);
    return files;
}

}  // namespace scribe_test
