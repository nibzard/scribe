#pragma once

// ABOUTME: The seam between the storage code and the C library file functions.
// ABOUTME: The device keeps the C library; a host test replaces entries to simulate a failing card.

#include <cstdio>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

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
};

// The C library functions
inline const FileIo& libcFileIo() {
    static const FileIo libc = {
        fopen,  fclose, fread,  fwrite, fflush, fsync, stat,
        fstat,  rename, unlink, mkdir,  opendir, readdir, closedir,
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

}  // namespace scribe
