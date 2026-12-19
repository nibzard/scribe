#pragma once

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <time.h>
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

// The function runs on the task of the backup when the status changes. It must not call the
// functions of this class. The interface marshals the call to the UI task.
using BackupStatusCallback = std::function<void(BackupStatus status)>;

// Cloud backup to GitHub. See SPECS.md section 6.8.
//
// A save of a project puts the text of that project in a queue. The task of the backup uploads
// the text after a quiet period of 15 seconds, and at the latest 5 minutes after the first
// change. The upload runs on the task of the backup only: a slow network never delays the
// interface or a save. The device is offline most of the time: the task waits for a network.
// A failed upload starts again after a wait that doubles each time.
class GitHubBackup {
public:
    // Length of a GitHub token in bytes
    static constexpr size_t kMinTokenLength = 20;
    static constexpr size_t kMaxTokenLength = 256;
    // The limit of the text of one project, in bytes
    static constexpr size_t kMaxContentBytes = 1024 * 1024;
    static constexpr size_t kMaxOwnerLength = 39;
    static constexpr size_t kMaxRepoLength = 100;
    static constexpr size_t kMaxBranchLength = 255;
    static constexpr size_t kMaxProjectIdLength = 128;
    // The largest number of projects with text that waits for an upload
    static constexpr size_t kMaxQueuedProjects = 16;

    static GitHubBackup& getInstance();

    // Start the task of the backup and read the stored token. The other functions also start
    // the task, thus a call is not necessary. The function returns an error when the task
    // did not start.
    esp_err_t init();

    // Turn the backup on or off. Off removes the text that waits for an upload.
    void setEnabled(bool enabled);
    bool isEnabled() const;

    // Store a GitHub token. The device stores the token in its secure storage, not on the
    // card.  - ESP_ERR_INVALID_ARG: the token has an invalid length or character.
    esp_err_t setToken(const std::string& token);

    // True when the device has a token
    bool hasToken() const;

    // Set the target of the backup. A Gist needs no repository: the owner, the name, and the
    // branch can be empty. An empty branch means "main".
    //  - ESP_ERR_INVALID_ARG: the provider is a repository, and the owner, the name, or the
    //    branch is not valid.
    esp_err_t configure(BackupProvider provider, const std::string& repo_owner,
                        const std::string& repo_name, const std::string& branch = "");

    BackupProvider getProvider() const;
    std::string getRepoOwner() const;
    std::string getRepoName() const;
    std::string getBranch() const;

    // True when the device has a token and a complete target
    bool isConfigured() const;

    // Put the text of a project in the queue. The new text replaces the text of that project
    // that waits for an upload. The function does nothing when the backup is off or when the
    // text did not change since the last upload.
    //  - ESP_ERR_INVALID_ARG: the project id is not valid.
    //  - ESP_ERR_INVALID_SIZE: the text is above `kMaxContentBytes`.
    //  - ESP_ERR_NO_MEM: the device has no memory for the text.
    esp_err_t queueBackup(const std::string& project_id, const std::string& content);
    // The same, without a copy of the text. The text must not change after the call.
    esp_err_t queueBackup(const std::string& project_id,
                          std::shared_ptr<const std::string> content);

    // Upload the text that waits now, without the quiet period and without the wait after a
    // failure.  - ESP_ERR_INVALID_STATE: the backup is off or the target is not complete.
    //  - ESP_ERR_NOT_FOUND: no text waits for an upload.
    esp_err_t syncNow();

    BackupStatus getStatus() const;
    BackupError getLastError() const;

    // True when text waits for an upload, or an upload runs
    bool isPending() const;

    // The time of the last successful upload. The result is 0 when there was no upload since
    // the start, or when the clock was not set.
    time_t getLastSyncTime() const;

    void setStatusCallback(BackupStatusCallback callback);

    // Rules for the names of the target. The interface uses them to check the input of the
    // user before a call of `configure`.
    static bool isValidToken(const std::string& token);
    static bool isValidOwner(const std::string& owner);
    static bool isValidRepoName(const std::string& name);
    static bool isValidBranch(const std::string& branch);
    static bool isValidProjectId(const std::string& project_id);

private:
    GitHubBackup() = default;
    ~GitHubBackup() = default;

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
    };

    // The settings that one upload uses
    struct Target {
        BackupProvider provider = BackupProvider::GITHUB_REPO;
        std::string token;
        std::string owner;
        std::string name;
        std::string branch;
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

    mutable std::mutex mutex_;
    std::atomic<bool> enabled_{false};
    BackupProvider provider_ = BackupProvider::GITHUB_REPO;
    std::string token_;
    std::string repo_owner_;
    std::string repo_name_;
    std::string branch_ = "main";

    std::vector<std::shared_ptr<Item>> items_;
    bool syncing_ = false;   // True while an upload runs
    // `syncNow()` sets the flag. The task of the backup ignores the quiet period and the wait
    // after a failure until no text waits.
    bool force_ = false;
    BackupStatus last_result_ = BackupStatus::IDLE;
    BackupError last_error_ = BackupError::NONE;
    time_t last_sync_ = 0;

    // The last upload. A new text with the same hash and length does not start an upload.
    std::string uploaded_id_;
    uint32_t uploaded_hash_ = 0;
    size_t uploaded_length_ = 0;

    // The other functions set this member under the mutex. The task of the backup copies it
    // under the mutex before a call.
    BackupStatusCallback callback_;

    // The state that the task of the backup reported the last time. Only that task uses it.
    BackupStatus reported_ = BackupStatus::IDLE;

    QueueHandle_t queue_ = nullptr;  // Created before the task starts
    TaskHandle_t task_ = nullptr;

    // Start the task of the backup when it does not run
    esp_err_t start();
    // Call with the mutex
    esp_err_t queueLocked(const std::string& project_id,
                          std::shared_ptr<const std::string> content);
    bool configuredLocked() const;
    BackupStatus statusLocked() const;
    // True when the target is still the target of the settings
    bool targetIsCurrentLocked(const Target& target) const;
    void removeItemLocked(const std::shared_ptr<Item>& item);
    // Call with the mutex. Remove the wait after a failure for all text: the user changed the
    // target or the token, and that can be the cause of the failure.
    void clearRetriesLocked();
    // Put a message in the queue. A message that is there is sufficient.
    void wake();
    // Call with the mutex, after an upload
    void applyResultLocked(const std::shared_ptr<Item>& item,
                           const std::shared_ptr<const std::string>& uploaded,
                           const UploadResult& result, const Target& target);

    static bool isDue(const Item& item, int64_t now);

    static void workerTask(void* arg);
    void workerLoop();
    // Upload the next text that is due, when there is one
    void processDueWork();
    // Tell the status callback when the status changed
    void reportStatus();

    UploadResult upload(const Target& target, const std::string& project_id,
                        const std::string& content, bool conflicted);
    UploadResult uploadToRepository(const Target& target, const std::string& project_id,
                                    const std::string& content, bool conflicted);
    UploadResult uploadToGist(const Target& target, const std::string& project_id,
                              const std::string& content);
    // Write the text in a second file of the repository after a conflict
    static UploadResult saveConflictCopy(const Target& target, const std::string& base_url,
                                         const std::string& query, const std::string& content);
};
