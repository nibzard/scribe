#pragma once

// ABOUTME: The seam between the storage code and the C library file functions.
// ABOUTME: The device keeps the C library; a host test replaces entries to simulate a failing card.

#include <algorithm>
#include <cstdio>
#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#if __has_include(<esp_heap_caps.h>)
#include <esp_heap_caps.h>
#include <sdkconfig.h>
#define SCRIBE_FILE_IO_HAS_HEAP 1
#endif

namespace scribe {

// One entry for each C library function that the storage code calls. An entry has the
// signature of the function, thus a replacement can call the C library for the calls that
// must succeed.
struct FileIo {
    FILE* (*open)(const char* path, const char* mode);
    int (*close)(FILE* file);
    size_t (*read)(void* ptr, size_t size, size_t count, FILE* file);
    size_t (*write)(const void* ptr, size_t size, size_t count, FILE* file);
    int (*flush)(FILE* file);
    int (*sync)(int fd);
    int (*stat)(const char* path, struct stat* st);
    int (*fstat)(int fd, struct stat* st);
    int (*rename)(const char* from, const char* to);
    int (*unlink)(const char* path);
    int (*mkdir)(const char* path, mode_t mode);
    DIR* (*opendir)(const char* path);
    struct dirent* (*readdir)(DIR* dir);
    int (*closedir)(DIR* dir);
    int (*rmdir)(const char* path);
    // The largest block of memory that one allocation can take now. A reader of a file asks
    // before it takes the memory for the file. The value is `kUnknownMemory` when the device
    // cannot say.
    size_t (*available_bytes)();
};

// The device cannot say how much memory is free
constexpr size_t kUnknownMemory = static_cast<size_t>(-1);

// The largest block of the memory that a large allocation takes. On the device, a large
// allocation goes to the PSRAM.
inline size_t largestFreeBlock() {
#if defined(SCRIBE_FILE_IO_HAS_HEAP)
#if defined(CONFIG_SPIRAM) && CONFIG_SPIRAM
    return heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
#else
    return heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
#endif
#else
    return kUnknownMemory;
#endif
}

// The C library functions
inline const FileIo& libcFileIo() {
    static const FileIo libc = {
        fopen,  fclose, fread,  fwrite, fflush, fsync, stat,
        fstat,  rename, unlink, mkdir,  opendir, readdir, closedir, rmdir,
        largestFreeBlock,
    };
    return libc;
}

// The table in use. The device never changes a value.
inline FileIo& fileIo() {
    static FileIo table = libcFileIo();
    return table;
}

// Put the C library functions back in the table
inline void resetFileIo() {
    fileIo() = libcFileIo();
}

// The calls of the storage code. Each one goes through the table above.
inline FILE* ioOpen(const char* path, const char* mode) { return fileIo().open(path, mode); }
inline int ioClose(FILE* file) { return fileIo().close(file); }
inline size_t ioRead(void* ptr, size_t size, size_t count, FILE* file) {
    return fileIo().read(ptr, size, count, file);
}
inline size_t ioWrite(const void* ptr, size_t size, size_t count, FILE* file) {
    return fileIo().write(ptr, size, count, file);
}
// A single 4 MiB FAT write can starve the idle task for longer than the
// watchdog interval. Keep the budget across pieces and stop at any short I/O.
class TransferBudget {
public:
    template<typename Operation>
    size_t transfer(size_t length, Operation operation) {
        size_t offset = 0;
        while (offset < length) {
            if (remaining_ == 0) {
#ifdef ESP_PLATFORM
                vTaskDelay(1);
#endif
                remaining_ = kChunk;
            }
            const size_t count = std::min(length - offset, remaining_);
            const size_t done = operation(offset, count);
            remaining_ -= done;
            offset += done;
            if (done != count) break;
        }
        return offset;
    }

    size_t write(FILE* file, const char* data, size_t length) {
        return transfer(length, [&](size_t offset, size_t count) {
            return ioWrite(data + offset, 1, count, file);
        });
    }

private:
    static constexpr size_t kChunk = 128 * 1024;
    size_t remaining_ = kChunk;
};

inline int ioFlush(FILE* file) { return fileIo().flush(file); }
inline int ioSync(int fd) { return fileIo().sync(fd); }
inline int ioStat(const char* path, struct stat* st) { return fileIo().stat(path, st); }
inline int ioFstat(int fd, struct stat* st) { return fileIo().fstat(fd, st); }
inline int ioRename(const char* from, const char* to) { return fileIo().rename(from, to); }
inline int ioUnlink(const char* path) { return fileIo().unlink(path); }
inline int ioMkdir(const char* path, mode_t mode) { return fileIo().mkdir(path, mode); }
inline DIR* ioOpenDir(const char* path) { return fileIo().opendir(path); }
inline struct dirent* ioReadDir(DIR* dir) { return fileIo().readdir(dir); }
inline int ioCloseDir(DIR* dir) { return fileIo().closedir(dir); }
inline int ioRmdir(const char* path) { return fileIo().rmdir(path); }
inline size_t ioAvailableBytes() { return fileIo().available_bytes(); }

}  // namespace scribe
