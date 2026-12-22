// ABOUTME: The text that waits for a cloud backup, and the rules for the next attempt of an upload.
// ABOUTME: Pure logic with no I/O. GitHubBackup owns one queue and calls it under its mutex.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Where the backup goes
enum class BackupProvider {
    GITHUB_REPO,   // A file in a repository of GitHub
    GITHUB_GIST    // A secret Gist of GitHub
};

enum class BackupStatus {
    IDLE,     // Off, or on with nothing to upload
    QUEUED,   // Text changed. The upload waits for a quiet period or for a network.
    SYNCING,  // An upload runs
    SUCCESS,  // The last upload was a success
    FAILED,   // The last upload failed. The device tries again later.
    CONFLICT  // The file changed on GitHub. The device saved its copy as a second file.
};

// Why the last upload failed
enum class BackupError {
    NONE,
    NETWORK,       // No connection, a timeout, or the secure connection failed
    AUTH,          // GitHub does not accept the token, or the token has no permission
    NOT_FOUND,     // GitHub cannot find the repository or the branch
    RATE_LIMITED,  // GitHub limits the number of requests
    TOO_LARGE,     // The document is above the size limit
    SERVER,        // GitHub reported an error on its side
    OTHER          // GitHub refused the request for another reason
};

// The queue of the cloud backup, and the rules for the next attempt of an upload. See SPECS.md
// section 6.8.
//
// A save of a project puts the text of that project in the queue. The upload starts after a
// quiet period of 15 seconds, and at the latest 5 minutes after the first change. The device
// is offline most of the time: the text waits for a network, and that wait costs nothing. A
// failed upload starts again after a wait that doubles each time.
//
// The class has no I/O. The caller gives the time, tells whether the device has a network, and
// does the upload:
//
//   1. `queue` when a save has the text of a project.
//   2. `nextDue` when the task of the backup has time. The result is the text for one upload.
//   3. `applyResult` when that upload ended.
//
// `GitHubBackup` owns one queue. The task of the backup is the only caller of `nextDue` and of
// `applyResult`, and it never starts an upload before `applyResult` of the last one.
class BackupQueue {
public:
    // The limit of the text of one project, in bytes
    static constexpr size_t kMaxContentBytes = 1024 * 1024;
    // The largest number of projects with text that waits for an upload
    static constexpr size_t kMaxQueuedProjects = 16;
    static constexpr size_t kMaxProjectIdLength = 128;

    // The quiet period after the last change of a project, in milliseconds. The upload starts
    // when no new text comes in this period.
    static constexpr int64_t kQuietPeriodMs = 15000;
    // The longest time from the first change of the text to its upload, in milliseconds
    static constexpr int64_t kForceAfterMs = 5 * 60 * 1000;
    // The first wait after a failure of the network or of GitHub. The wait doubles each time.
    static constexpr int64_t kRetryNetworkMs = 30000;
    // The wait after a failure that a new attempt cannot correct soon: GitHub does not accept
    // the token, or GitHub cannot find the repository.
    static constexpr int64_t kRetryConfigMs = 15 * 60 * 1000;
    static constexpr int64_t kRetryMaxMs = 30 * 60 * 1000;

    // The text of one project that waits for an upload
    struct Item {
        std::string project_id;
        // The pointer changes when new text comes. The task of the backup holds its own
        // pointer during an upload, thus the text that it reads does not change.
        std::shared_ptr<const std::string> content;
        uint32_t hash = 0;
        int64_t first_change_ms = 0;  // When the text became different from the upload
        int64_t last_change_ms = 0;   // When the last new text came
        int64_t retry_at_ms = 0;      // The next attempt starts not before this time
        int failures = 0;
        // GitHub refused to replace the file, and the second file did not get the text yet.
        // The next attempt writes the second file only.
        bool conflicted = false;
        // "Sync now" wants this text on GitHub now: its next upload comes without the quiet
        // period and without the wait after a failure. `nextDue` removes the mark.
        bool sync_now = false;
    };

    // What one upload did
    struct UploadResult {
        BackupError error = BackupError::NONE;
        // True when the file changed on GitHub, and a second file got the text of the device
        bool conflict_copy_saved = false;
        // True when the file changed on GitHub, and the second file did not get the text
        bool conflict_detected = false;
        bool retry = true;  // False when a new attempt with the same text cannot succeed
    };

    // The result of a function of the queue
    enum class Result {
        OK,
        INVALID_ARG,  // The project id is not valid, or there is no text
        INVALID_SIZE, // The text is above `kMaxContentBytes`
        NO_MEM,       // The queue is full
        NOT_FOUND     // `requestSyncNow`: no text waits for an upload
    };

    // What the queue concluded when an upload ended
    struct Outcome {
        // False when the backup is off: the queue forgot the text, and the status is not
        // for the interface.
        bool recorded = false;
        BackupStatus status = BackupStatus::IDLE;
        BackupError error = BackupError::NONE;
        // True when the upload was a success and the target did not change: the text is at
        // the target.
        bool at_target = false;
    };

    // The last upload that the queue remembers. A new text with the same project, hash, and
    // length does not start an upload.
    struct Uploaded {
        std::string project_id;  // Empty when the device uploaded nothing to the current target
        uint32_t hash = 0;
        size_t length = 0;
    };

    static bool isValidProjectId(const std::string& project_id);
    // FNV-1a hash of the bytes of the text. The length is in the hash also.
    static uint32_t hashBytes(const char* data, size_t length);
    // The wait before the next attempt
    static int64_t retryDelayMs(BackupError error, int failures);
    // True when the quiet period of the text is over, or when its longest wait is over
    static bool isDue(const Item& item, int64_t now);

    // Put the text of a project in the queue. The new text replaces the text of that project
    // that waits for an upload. The function does nothing when the text did not change since
    // the last upload.
    Result queue(const std::string& project_id, std::shared_ptr<const std::string> content,
                 int64_t now);

    // "Sync now": the next upload of each text that waits comes without the quiet period and
    // without the wait after a failure. Each of these texts gets one such upload. A text that
    // the queue gets after this call is not in the request.
    Result requestSyncNow();

    // The text of the next upload. The result is null when nothing is due now. Without a
    // network nothing is due: the text waits. An upload runs from this call until
    // `applyResult`.
    std::shared_ptr<Item> nextDue(int64_t now, bool online);

    // The upload of the text `uploaded` of the `item` of `nextDue` ended with `result`.
    // `target_is_current` is false when the user changed the target or the token during the
    // upload. `enabled` is false when the user turned the backup off during the upload.
    Outcome applyResult(const std::shared_ptr<Item>& item,
                        const std::shared_ptr<const std::string>& uploaded,
                        const UploadResult& result, bool target_is_current, bool enabled,
                        int64_t now);

    // The status for the interface. `last_result` is the result of the last upload that the
    // queue recorded. The caller gives IDLE when the backup is off.
    BackupStatus status(BackupStatus last_result) const;

    // True while an upload runs
    bool syncing() const { return in_flight_ != nullptr; }
    // True when no text waits for an upload
    bool empty() const { return items_.empty(); }
    // True when text waits for an upload, or an upload runs
    bool pending() const { return syncing() || !items_.empty(); }

    // Off: remove the text that waits for an upload. An upload that runs ends without a
    // result.
    void clear();
    // Remove the wait after a failure for all text: the user changed the target or the token,
    // and that can be the cause of the failure.
    void clearRetries();
    // The user changed the target. The other target does not have the text of the last upload,
    // and on a new file no conflict is possible.
    void targetChanged();

    const std::vector<std::shared_ptr<Item>>& items() const { return items_; }
    const Uploaded& uploaded() const { return uploaded_; }

private:
    void erase(const Item* item);
    bool remembers(const std::string& project_id, uint32_t hash, size_t length) const;

    std::vector<std::shared_ptr<Item>> items_;
    // The item of the upload that runs
    std::shared_ptr<Item> in_flight_;
    uint64_t clear_generation_ = 0;
    uint64_t in_flight_generation_ = 0;
    Uploaded uploaded_;
};
