#include "file_utils.h"
#include "file_io.h"
#include "piece_table.h"
#include <cJSON.h>
#include <esp_log.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>

static const char* TAG = "SCRIBE_FILE";

namespace scribe {

esp_err_t readWholeFile(const std::string& path, std::string& out, size_t max_bytes) {
    out.clear();

    FILE* f = ioOpen(path.c_str(), "rb");
    if (!f) {
        return (errno == ENOENT) ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    }

    struct stat st;
    if (ioFstat(fileno(f), &st) != 0 || st.st_size < 0) {
        ioClose(f);
        return ESP_FAIL;
    }

    const size_t size = static_cast<size_t>(st.st_size);
    if (size > max_bytes) {
        // The file does not fit the budget of the reader. Nothing of it goes into the memory.
        ioClose(f);
        ESP_LOGE(TAG, "%s has %u bytes. The reader takes %u bytes.", path.c_str(),
                 static_cast<unsigned>(size), static_cast<unsigned>(max_bytes));
        return ESP_ERR_INVALID_SIZE;
    }

    // The firmware has no C++ exceptions: an allocation that cannot succeed stops the
    // device. The reader asks for the memory before it takes it.
    const size_t available = ioAvailableBytes();
    if (size >= available) {
        ioClose(f);
        ESP_LOGE(TAG, "%s has %u bytes. The largest free block of memory is %u bytes.",
                 path.c_str(), static_cast<unsigned>(size), static_cast<unsigned>(available));
        return ESP_ERR_NO_MEM;
    }

    out.resize(size);
    const size_t read = TransferBudget{}.transfer(size, [&](size_t offset, size_t count) {
        return ioRead(out.data() + offset, 1, count, f);
    });
    ioClose(f);

    if (read != size) {
        ESP_LOGE(TAG, "Read %u of %u bytes from %s", static_cast<unsigned>(read),
                 static_cast<unsigned>(size), path.c_str());
        out.clear();
        return ESP_FAIL;
    }
    return ESP_OK;
}

bool pathExists(const std::string& path) {
    struct stat st;
    return ioStat(path.c_str(), &st) == 0;
}

esp_err_t moveFileOverwrite(const std::string& tmp_path, const std::string& final_path) {
    struct stat st;
    if (ioStat(tmp_path.c_str(), &st) != 0) {
        return ESP_ERR_NOT_FOUND;
    }

    if (ioStat(final_path.c_str(), &st) != 0) {
        // There is no old file. One rename puts the new file in place.
        if (ioRename(tmp_path.c_str(), final_path.c_str()) != 0) {
            ESP_LOGE(TAG, "Cannot rename %s to %s: errno %d", tmp_path.c_str(),
                     final_path.c_str(), errno);
            return ESP_FAIL;
        }
        return ESP_OK;
    }

    // The old file gets another name until the new file is in place.
    const std::string old_path = final_path + ".old";
    ioUnlink(old_path.c_str());
    if (ioRename(final_path.c_str(), old_path.c_str()) != 0) {
        ESP_LOGE(TAG, "Cannot move %s to %s: errno %d", final_path.c_str(), old_path.c_str(),
                 errno);
        return ESP_FAIL;
    }

    if (ioRename(tmp_path.c_str(), final_path.c_str()) != 0) {
        ESP_LOGE(TAG, "Cannot rename %s to %s: errno %d", tmp_path.c_str(), final_path.c_str(),
                 errno);
        // Put the old file back.
        if (ioRename(old_path.c_str(), final_path.c_str()) != 0) {
            // The old file could not come back. It has the name "<final_path>.old" and the
            // complete temporary file is still there. `recoverAtomicWrite` brings the old file
            // back before the next read of the file.
            ESP_LOGE(TAG, "The old file %s cannot come back from %s: errno %d", final_path.c_str(),
                     old_path.c_str(), errno);
            return ESP_ERR_INVALID_STATE;
        }
        return ESP_FAIL;
    }

    ioUnlink(old_path.c_str());
    return ESP_OK;
}

esp_err_t writeFileAtomically(const std::string& path, const char* data, size_t length) {
    const std::string tmp_path = path + ".tmp";
    FILE* f = ioOpen(tmp_path.c_str(), "wb");
    if (!f) {
        ESP_LOGE(TAG, "Cannot open %s: errno %d", tmp_path.c_str(), errno);
        return ESP_FAIL;
    }

    esp_err_t ret = ESP_OK;
    if (length > 0 && TransferBudget{}.write(f, data, length) != length) {
        ESP_LOGE(TAG, "Cannot write %u bytes to %s: errno %d", static_cast<unsigned>(length),
                 tmp_path.c_str(), errno);
        ret = ESP_FAIL;
    }
    if (ret == ESP_OK && ioFlush(f) != 0) {
        ret = ESP_FAIL;
    }
    if (ret == ESP_OK && ioSync(fileno(f)) != 0) {
        ESP_LOGE(TAG, "fsync failed for %s: errno %d", tmp_path.c_str(), errno);
        ret = ESP_FAIL;
    }
    const int close_ret = ioClose(f);
    if (ret == ESP_OK && close_ret != 0) {
        ret = ESP_FAIL;
    }

    if (ret != ESP_OK) {
        // A part of the new file is of no use. The old file is unchanged.
        ioUnlink(tmp_path.c_str());
        return ret;
    }

    ret = moveFileOverwrite(tmp_path, path);
    if (ret != ESP_OK) {
        ioUnlink(tmp_path.c_str());
    }
    return ret;
}

esp_err_t writeNewFile(const std::string& path, const char* data, size_t length) {
    if (pathExists(path)) {
        return ESP_ERR_INVALID_STATE;
    }

    const std::string tmp_path = path + ".tmp";
    FILE* f = ioOpen(tmp_path.c_str(), "wb");
    if (!f) {
        ESP_LOGE(TAG, "Cannot open %s: errno %d", tmp_path.c_str(), errno);
        return ESP_FAIL;
    }

    esp_err_t ret = ESP_OK;
    if (length > 0 && TransferBudget{}.write(f, data, length) != length) {
        ret = ESP_FAIL;
    }
    if (ret == ESP_OK && ioFlush(f) != 0) {
        ret = ESP_FAIL;
    }
    if (ret == ESP_OK && ioSync(fileno(f)) != 0) {
        ret = ESP_FAIL;
    }
    const int close_ret = ioClose(f);
    if (ret == ESP_OK && close_ret != 0) {
        ret = ESP_FAIL;
    }

    if (ret == ESP_OK && ioRename(tmp_path.c_str(), path.c_str()) != 0) {
        ret = ESP_FAIL;
    }
    if (ret != ESP_OK) {
        ioUnlink(tmp_path.c_str());
    }
    return ret;
}

bool findNewFilePath(const std::string& base, const std::string& extension, std::string& out) {
    for (int attempt = 1; attempt < 1000; attempt++) {
        std::string path = base;
        if (attempt > 1) {
            path += "_" + std::to_string(attempt);
        }
        path += extension;
        if (!pathExists(path)) {
            out = path;
            return true;
        }
    }
    ESP_LOGE(TAG, "No free file name for %s", base.c_str());
    return false;
}

bool isCompleteJson(const std::string& text) {
    cJSON* root = cJSON_Parse(text.c_str());
    if (!root) {
        return false;
    }
    cJSON_Delete(root);
    return true;
}

FileRecovery recoverAtomicWrite(const std::string& path, bool (*is_complete)(const std::string&),
                                size_t max_bytes) {
    const std::string tmp_path = path + ".tmp";
    const std::string old_path = path + ".old";

    if (pathExists(path)) {
        // The file is there. A temporary file belongs to a newer write that did not end,
        // and the ".old" file belongs to the write that ended. Neither one is the file.
        ioUnlink(tmp_path.c_str());
        ioUnlink(old_path.c_str());
        return FileRecovery::None;
    }

    if (pathExists(tmp_path)) {
        std::string text;
        const esp_err_t read = readWholeFile(tmp_path, text, max_bytes);
        if (read == ESP_OK && is_complete(text)) {
            // The write stopped before the temporary file got the name of the file. The text
            // is complete, thus it is the newest text.
            if (ioRename(tmp_path.c_str(), path.c_str()) == 0) {
                ioUnlink(old_path.c_str());
                ESP_LOGW(TAG, "%s was missing. The complete temporary file became the file.",
                         path.c_str());
                return FileRecovery::NewFile;
            }
            ESP_LOGE(TAG, "The complete temporary file %s cannot become %s: errno %d",
                     tmp_path.c_str(), path.c_str(), errno);
        } else if (read == ESP_OK) {
            // The device read the whole file and it is not complete: a part of a write. It is
            // of no use.
            ioUnlink(tmp_path.c_str());
        } else {
            // The card could not give the file, or it is over the budget. It can be the
            // newest text: it stays under a name that no cleanup removes, for a computer.
            std::string keep;
            if (findNewFilePath(path + ".unverified", "", keep) && ioRename(tmp_path.c_str(), keep.c_str()) == 0) {
                ESP_LOGW(TAG, "The device cannot read %s (%s). It is in %s now.", tmp_path.c_str(),
                         esp_err_to_name(read), keep.c_str());
            } else {
                ESP_LOGE(TAG, "The device cannot read %s (%s) and cannot keep it aside.", tmp_path.c_str(),
                         esp_err_to_name(read));
            }
        }
    }

    if (pathExists(old_path)) {
        // The write stopped after the old file got the other name. The previous text comes
        // back when it is a complete file: a damaged file does not take the name.
        std::string text;
        if (readWholeFile(old_path, text, max_bytes) == ESP_OK && is_complete(text)) {
            if (ioRename(old_path.c_str(), path.c_str()) == 0) {
                ESP_LOGW(TAG, "%s was missing. The previous file came back.", path.c_str());
                return FileRecovery::OldFile;
            }
            ESP_LOGE(TAG, "The old file %s cannot come back as %s: errno %d", old_path.c_str(),
                     path.c_str(), errno);
        } else {
            ESP_LOGE(TAG, "The old file %s is not a complete file. It stays where it is.",
                     old_path.c_str());
        }
    }

    return FileRecovery::None;
}

esp_err_t copyFile(const std::string& from, const std::string& to) {
    if (pathExists(to)) {
        // The destination is a file that somebody made. The copy does not take its place:
        // a copy that fails later would have taken it away. See `moveFileOverwrite`.
        return ESP_ERR_INVALID_STATE;
    }

    const std::string tmp_path = to + ".tmp";
    FILE* src = ioOpen(from.c_str(), "rb");
    if (!src) {
        return (errno == ENOENT) ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    }
    FILE* dst = ioOpen(tmp_path.c_str(), "wb");
    if (!dst) {
        ioClose(src);
        return ESP_FAIL;
    }

    struct stat st;
    char buffer[4096];
    esp_err_t ret = ESP_FAIL;
    if (ioFstat(fileno(src), &st) == 0 && st.st_size >= 0) {
        const size_t size = static_cast<size_t>(st.st_size);
        const size_t copied = TransferBudget{}.transfer(size, [&](size_t, size_t count) {
            size_t done = 0;
            while (done < count) {
                const size_t bytes = std::min(sizeof(buffer), count - done);
                if (ioRead(buffer, 1, bytes, src) != bytes ||
                    ioWrite(buffer, 1, bytes, dst) != bytes) break;
                done += bytes;
            }
            return done;
        });
        if (copied == size) ret = ESP_OK;
    }

    if (ret == ESP_OK && ioFlush(dst) != 0) {
        ret = ESP_FAIL;
    }
    if (ret == ESP_OK && ioSync(fileno(dst)) != 0) {
        ret = ESP_FAIL;
    }
    const int close_ret = ioClose(dst);
    if (ret == ESP_OK && close_ret != 0) {
        ret = ESP_FAIL;
    }
    ioClose(src);

    if (ret == ESP_OK && ioRename(tmp_path.c_str(), to.c_str()) != 0) {
        ret = ESP_FAIL;
    }
    if (ret != ESP_OK) {
        ioUnlink(tmp_path.c_str());
    }
    return ret;
}

bool filesAreEqual(const std::string& a, const std::string& b) {
    FILE* fa = ioOpen(a.c_str(), "rb");
    FILE* fb = ioOpen(b.c_str(), "rb");
    if (!fa || !fb) {
        if (fa) ioClose(fa);
        if (fb) ioClose(fb);
        return false;
    }

    struct stat sa, sb;
    bool equal = ioFstat(fileno(fa), &sa) == 0 && ioFstat(fileno(fb), &sb) == 0 &&
                 sa.st_size >= 0 && sa.st_size == sb.st_size;
    if (equal) {
        const size_t size = static_cast<size_t>(sa.st_size);
        char buf_a[512], buf_b[512];
        const size_t compared = TransferBudget{}.transfer(size, [&](size_t, size_t count) {
            size_t done = 0;
            while (done < count) {
                const size_t bytes = std::min(sizeof(buf_a), count - done);
                if (ioRead(buf_a, 1, bytes, fa) != bytes ||
                    ioRead(buf_b, 1, bytes, fb) != bytes ||
                    memcmp(buf_a, buf_b, bytes) != 0) {
                    break;
                }
                done += bytes;
            }
            return done;
        });
        equal = (compared == size);
    }
    if (ioClose(fa) != 0) equal = false;
    if (ioClose(fb) != 0) equal = false;
    return equal;
}

std::string snapshotText(const PieceTableSnapshot& table) {
    if (!table.original_buffer || !table.add_buffer) {
        return "";
    }
    const std::string& original = *table.original_buffer;
    const std::string& add = *table.add_buffer;

    std::string text;
    text.reserve(table.total_length);
    for (const auto& piece : table.pieces) {
        const std::string& buffer = (piece.type == Piece::Type::ORIGINAL) ? original : add;
        if (piece.start + piece.length > buffer.size()) {
            ESP_LOGE(TAG, "A part of the snapshot is not in its buffer");
            return "";
        }
        if (piece.length > 0) {
            text.append(buffer.data() + piece.start, piece.length);
        }
    }
    return text;
}

}  // namespace scribe
