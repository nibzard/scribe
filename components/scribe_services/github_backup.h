#pragma once

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <time.h>

#include "backup_queue.h"

// The function runs on the task of the backup when the status changes. It must not call the
// functions of this class. The interface marshals the call to the UI task.
using BackupStatusCallback = std::function<void(BackupStatus status)>;

// Cloud backup to GitHub. See SPECS.md section 6.8.
//
// A save of a project puts the text of that project in a queue (`BackupQueue`), which also has
// the rules for the time of each upload. The task of the backup does the uploads: the upload
// runs on that task only, thus a slow network never delays the interface or a save. The device
// is offline most of the time: the task waits for a network.
class GitHubBackup {
public:
    // Length of a GitHub token in bytes
    static constexpr size_t kMinTokenLength = 20;
    static constexpr size_t kMaxTokenLength = 256;
    // The limit of the text of one project, in bytes
    static constexpr size_t kMaxContentBytes = BackupQueue::kMaxContentBytes;
    static constexpr size_t kMaxOwnerLength = 39;
    static constexpr size_t kMaxRepoLength = 100;
    static constexpr size_t kMaxBranchLength = 255;
    static constexpr size_t kMaxProjectIdLength = BackupQueue::kMaxProjectIdLength;
    // The largest number of projects with text that waits for an upload
    static constexpr size_t kMaxQueuedProjects = BackupQueue::kMaxQueuedProjects;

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

    using Item = BackupQueue::Item;
    using UploadResult = BackupQueue::UploadResult;

    // The settings that one upload uses
    struct Target {
        BackupProvider provider = BackupProvider::GITHUB_REPO;
        std::string token;
        std::string owner;
        std::string name;
        std::string branch;
    };

    mutable std::mutex mutex_;
    std::atomic<bool> enabled_{false};
    BackupProvider provider_ = BackupProvider::GITHUB_REPO;
    std::string token_;
    std::string repo_owner_;
    std::string repo_name_;
    std::string branch_ = "main";

    // The text that waits for an upload, and the last upload. The task of the backup is the
    // only caller of `nextDue` and of `applyResult`.
    BackupQueue backup_queue_;
    BackupStatus last_result_ = BackupStatus::IDLE;
    BackupError last_error_ = BackupError::NONE;
    time_t last_sync_ = 0;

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
    // Put a message in the queue. A message that is there is sufficient.
    void wake();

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
