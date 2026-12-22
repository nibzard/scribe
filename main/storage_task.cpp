// ABOUTME: The storage task and the handlers of its requests (`storage_task.h`). The task does
// ABOUTME: each write to the SD card: it saves, exports, mounts, formats, and shares the card.
// ABOUTME: The functions of this file run on the storage task only.

#include "storage_task.h"

#include "app_event.h"
#include "diagnostics_report.h"
#include "storage_manager.h"
#include "project_library.h"
#include "autosave.h"
#include "file_utils.h"
#include "recovery.h"
#include "session_state.h"
#include "localization.h"
#include "usb_msc_device.h"
#include "github_backup.h"
#include "env_importer.h"
#include "export_sd.h"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <esp_err.h>
#include <esp_log.h>
#include <cerrno>
#include <ctime>
#include <memory>
#include <new>
#include <string>
#include <unistd.h>

static const char* TAG = "SCRIBE_STORAGE_TASK";

// The UI task is the only writer, and the storage task is the only reader
static QueueHandle_t g_storage_queue = nullptr;

// Length of the queue. The UI task puts a request here without a wait: when the queue is
// full, `queueStorageRequest()` reports it and deletes the request.
static constexpr UBaseType_t kStorageQueueLength = 8;

bool initStorageQueue() {
    g_storage_queue = xQueueCreate(kStorageQueueLength, sizeof(StorageRequest*));
    return g_storage_queue != nullptr;
}

bool queueStorageRequest(StorageRequest* req) {
    if (xQueueSend(g_storage_queue, &req, 0) != pdTRUE) {
        delete req;
        ESP_LOGW(TAG, "The storage queue is full. One request is not executed.");
        return false;
    }
    return true;
}

bool queueSimpleRequest(StorageRequestType type) {
    StorageRequest* req = nullptr;
    if (!makeRequest(type, req)) {
        return false;
    }
    return queueStorageRequest(req);
}

static std::string getUtcTimestamp() {
    time_t now = time(nullptr);
    struct tm tm_info;
    gmtime_r(&now, &tm_info);
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_info);
    return std::string(buf);
}

static void handleSaveRequest(const StorageRequest& req) {
    StorageManager& storage = StorageManager::getInstance();

    bool success = false;
    bool recovery_pending = false;
    auto& library = ProjectLibrary::getInstance();
    // A card can change between enqueue and dispatch. Never recreate a missing
    // folder or write a stale request through an ambiguous library mapping.
    if (storage.isMounted() && !storage.isSuspended() &&
        library.canAccessProject(req.snapshot.project_id)) {
        AutosaveManager& autosave = AutosaveManager::getInstance();
        DocSnapshot snap{
            .project_id = req.snapshot.project_id,
            .table = req.snapshot.table,
            .word_count = req.snapshot.word_count,
            .timestamp = static_cast<uint64_t>(time(nullptr)),
            .revision = req.snapshot.revision
        };
        ESP_LOGI(TAG, "Saving project %s (%zu words)", snap.project_id.c_str(), snap.word_count);

        const esp_err_t ret =
            req.user_requested ? autosave.saveNow(snap) : autosave.save(snap);
        if (ret == ESP_ERR_INVALID_STATE && checkRecoveryNeeded(snap.project_id)) {
            // A complete text of a save that did not end is on the card. The UI task brings
            // the recovery screen; the next save starts after the decision.
            recovery_pending = true;
        } else if (ret == ESP_OK) {
            ProjectLibrary::getInstance().updateProjectSavedState(
                snap.project_id, snap.word_count, getUtcTimestamp());

            EditorState state;
            state.cursor_pos = req.snapshot.cursor_pos;
            state.scroll_offset = 0;
            state.last_edit_time = snap.timestamp;
            SessionState::getInstance().saveEditorState(snap.project_id, state);
            success = true;

            // The text is on the card. The cloud backup gets the same text. The upload runs
            // on the task of the backup, thus it does not delay this save.
            if (GitHubBackup::getInstance().isEnabled()) {
                auto* text = new (std::nothrow) std::string(scribe::snapshotText(snap.table));
                const esp_err_t queued = GitHubBackup::getInstance().queueBackup(
                    snap.project_id, std::shared_ptr<const std::string>(text));
                if (queued != ESP_OK) {
                    ESP_LOGW(TAG, "The cloud backup got no text of %s: %s",
                             snap.project_id.c_str(), esp_err_to_name(queued));
                }
            }
        } else {
            ESP_LOGE(TAG, "The save of %s failed: %s", snap.project_id.c_str(),
                     esp_err_to_name(ret));
        }
        storage.refreshFreeSpace();
    } else {
        ESP_LOGW(TAG, "The save of %s did not start. The project or card is unavailable.",
                 req.snapshot.project_id.c_str());
    }

    // The save must report a failure. The UI task then knows that the text is not on the card.
    postResultEvent(EventType::STORAGE_SAVE_DONE, saveDoneParam(success, req.user_requested),
                    req.generation, req.snapshot.revision);
    if (recovery_pending) {
        postResultEvent(EventType::STORAGE_RECOVERY_PENDING, 0, req.generation);
    }
}

static void sendFormatStatus(bool done, bool success, const std::string& status,
                             const std::string& detail) {
    // The outcome is in `int_param` in both cases. A payload that the device cannot make
    // must not drop the end of the format: the screen would stay busy.
    const int outcome = formatStatusParam(done, success);
    StorageFormatStatus* payload = new (std::nothrow) StorageFormatStatus{
        .done = done,
        .success = success,
        .status = status,
        .detail = detail
    };
    if (!payload) {
        ESP_LOGE(TAG, "No memory for the text of the format status. The outcome goes without text.");
        postResultEvent(EventType::STORAGE_FORMAT_STATUS, outcome);
        return;
    }
    Event ev{};
    ev.type = EventType::STORAGE_FORMAT_STATUS;
    ev.int_param = outcome;
    ev.data = payload;
    if (xQueueSend(g_event_queue, &ev, portMAX_DELAY) != pdTRUE) {
        delete payload;
    }
}

static void handleFormatRequest() {
    StorageManager& storage = StorageManager::getInstance();
    Strings& strings = Strings::getInstance();

    // A save during the format writes to the old file system
    storage.setSuspended(true);
    sendFormatStatus(false, false, strings.get("storage.formatting"),
                     strings.get("storage.formatting_detail"));

    esp_err_t ret = storage.formatCard();
    if (ret != ESP_OK) {
        storage.setSuspended(false);
        sendFormatStatus(true, false, strings.get("storage.format_failed"),
                         std::string("Format failed: ") + esp_err_to_name(ret));
        return;
    }

    sendFormatStatus(false, false, strings.get("storage.verify"),
                     strings.get("storage.verify_detail"));

    std::string detail;
    ret = storage.verifyCard(&detail);
    if (ret != ESP_OK) {
        if (detail.empty()) {
            detail = std::string("Verify failed: ") + esp_err_to_name(ret);
        }
        // Do not use a card that failed the write test
        storage.unmount();
        storage.setSuspended(false);
        sendFormatStatus(true, false, strings.get("storage.format_failed"), detail);
        return;
    }

    // The card is empty. Read its project list before the UI task learns that the format
    // ended: the UI task then shows the list of the new card.
    ProjectLibrary& library = ProjectLibrary::getInstance();
    library.reset();
    library.load();
    storage.refreshFreeSpace();
    storage.setSuspended(false);

    sendFormatStatus(true, true, strings.get("storage.status_ready"),
                     strings.get("storage.format_ready_detail"));
}

// Mount the card, then read the project list. The function returns ESP_OK when the firmware
// can use the card.
static esp_err_t mountAndLoadLibrary() {
    StorageManager& storage = StorageManager::getInstance();
    esp_err_t ret = storage.mountCard();
    if (ret == ESP_OK) {
        // The files on the card can be different from the files in the memory
        ret = ProjectLibrary::getInstance().load();
        storage.refreshFreeSpace();
    } else {
        ESP_LOGW(TAG, "The mount failed: %s", esp_err_to_name(ret));
    }
    return ret;
}

static void mountAndReport() {
    postResultEvent(EventType::STORAGE_MOUNT_RESULT,
                    successParam(mountAndLoadLibrary() == ESP_OK));
}

// The device slept. Check that the card answers, and start it again when it does not.
static void handleVerifyCardRequest() {
    StorageManager& storage = StorageManager::getInstance();
    CardCheck result = CardCheck::Ok;

    if (storage.isMounted()) {
        if (storage.verifyCard(nullptr) == ESP_OK) {
            postResultEvent(EventType::CARD_CHECK_RESULT, static_cast<int>(result));
            return;
        }
        ESP_LOGW(TAG, "The SD card does not answer after the sleep. Start it again.");
        storage.unmount();
        storage.invalidateCard();
    }

    result = mountAndLoadLibrary() == ESP_OK ? CardCheck::MountedAgain : CardCheck::NoCard;
    postResultEvent(EventType::CARD_CHECK_RESULT, static_cast<int>(result));
}

void storage_task(void* arg) {
    (void)arg;
    ESP_LOGI(TAG, "Storage task started");

    StorageManager& storage = StorageManager::getInstance();
    ProjectLibrary& library = ProjectLibrary::getInstance();
    UsbMscDevice& usb_msc = UsbMscDevice::getInstance();

    while (true) {
        StorageRequest* req = nullptr;
        if (xQueueReceive(g_storage_queue, &req, portMAX_DELAY) != pdTRUE || !req) {
            continue;
        }
        std::unique_ptr<StorageRequest> request(req);

        switch (req->type) {
            case StorageRequestType::Save:
                handleSaveRequest(*req);
                break;

            case StorageRequestType::Export: {
                const esp_err_t ret =
                    storage.isMounted() && !storage.isSuspended() && library.canAccessProject(req->project_id)
                        ? exportToSD(getProjectDir(req->project_id), req->text, req->extension)
                        : ESP_ERR_INVALID_STATE;
                if (ret != ESP_OK) {
                    ESP_LOGW(TAG, "The export failed: %s", esp_err_to_name(ret));
                }
                postResultEvent(EventType::EXPORT_DONE, successParam(ret == ESP_OK));
                break;
            }

            case StorageRequestType::ExportLogs: {
                const esp_err_t ret = writeDiagnosticsReport(req->text);
                if (ret != ESP_OK) {
                    ESP_LOGW(TAG, "The export of the logs failed: %s", esp_err_to_name(ret));
                }
                postResultEvent(EventType::LOGS_EXPORT_DONE, successParam(ret == ESP_OK));
                break;
            }

            case StorageRequestType::FlushLibrary:
                if (storage.isMounted()) {
                    library.flush();
                }
                break;

            case StorageRequestType::Mount:
                // The card was not in the device at the boot, or the user changed it. This
                // task does one request at a time, thus no other request uses the card now.
                mountAndReport();
                break;

            case StorageRequestType::Format:
                handleFormatRequest();
                break;

            case StorageRequestType::VerifyCard:
                handleVerifyCardRequest();
                break;

            case StorageRequestType::UsbEnter: {
                esp_err_t ret = ESP_OK;
                if (storage.isMounted()) {
                    // The computer reads the files. They must have the latest data.
                    library.flush();
                    ret = storage.unmount();
                }
                if (ret == ESP_OK && storage.hasCard()) {
                    ret = usb_msc.start(storage.getCard());
                } else if (ret == ESP_OK) {
                    ret = ESP_ERR_INVALID_STATE;
                }
                if (ret != ESP_OK) {
                    // The firmware uses the card again
                    storage.setSuspended(false);
                    storage.mountCard();
                }
                postResultEvent(EventType::USB_STORAGE_ENTERED, successParam(ret == ESP_OK));
                break;
            }

            case StorageRequestType::UsbExit: {
                usb_msc.stop();
                storage.setSuspended(false);

                EnvImportOutcome env_outcome = EnvImportOutcome::NotFound;
                const bool mounted = mountAndLoadLibrary() == ESP_OK;
                if (mounted) {
                    const std::string env_path = std::string(SCRIBE_BASE_PATH) + "/.env";
                    env_outcome = envImportOutcomeOf(importEnvFile(env_path.c_str()));
                }
                postResultEvent(EventType::USB_STORAGE_EXITED, successParam(mounted),
                                static_cast<uint32_t>(env_outcome));
                break;
            }

            case StorageRequestType::DeleteEnvFile: {
                // The keys of the ".env" file are in the secure storage, and the file shows
                // them in plain text. The user agreed that the file goes away.
                esp_err_t ret = ESP_ERR_INVALID_STATE;
                if (storage.isMounted() && !storage.isSuspended()) {
                    const std::string env_path = std::string(SCRIBE_BASE_PATH) + "/.env";
                    // A file that is not there is also gone
                    ret = (unlink(env_path.c_str()) == 0 || errno == ENOENT) ? ESP_OK : ESP_FAIL;
                }
                if (ret != ESP_OK) {
                    ESP_LOGW(TAG, "The .env file is not deleted: %s", esp_err_to_name(ret));
                }
                postResultEvent(EventType::ENV_FILE_DELETED, successParam(ret == ESP_OK));
                break;
            }

            case StorageRequestType::RestoreRecovered: {
                // The manuscript on the card goes to the snapshots folder, then the recovered
                // text takes its place. The moves run on this task, one at a time.
                esp_err_t ret = ESP_ERR_INVALID_STATE;
                if (storage.isMounted() && !storage.isSuspended() && library.canAccessProject(req->project_id)) {
                    if (req->recovery_preview) {
                        ret = restoreVerified(req->project_id, *req->recovery_preview);
                    }
                }
                if (ret != ESP_OK) {
                    ESP_LOGW(TAG, "The restore of the recovered text of %s did not end: %s",
                             req->project_id.c_str(), esp_err_to_name(ret));
                }
                postResultEvent(EventType::STORAGE_RECOVERY_RESTORED, successParam(ret == ESP_OK));
                break;
            }

            case StorageRequestType::DiscardRecovered: {
                esp_err_t ret = ESP_ERR_INVALID_STATE;
                if (storage.isMounted() && !storage.isSuspended() && library.canAccessProject(req->project_id)) {
                    ret = discardRecoveredContent(req->project_id);
                }
                if (ret != ESP_OK) {
                    ESP_LOGW(TAG, "The recovered text of %s did not go to the snapshots folder: %s",
                             req->project_id.c_str(), esp_err_to_name(ret));
                }
                postResultEvent(EventType::STORAGE_RECOVERY_DISCARDED, successParam(ret == ESP_OK));
                break;
            }

            case StorageRequestType::PowerOff: {
                if (storage.isMounted()) {
                    if (library.canAccessProject(req->project_id)) {
                        EditorState state;
                        state.cursor_pos = req->cursor_pos;
                        state.scroll_offset = 0;
                        state.last_edit_time = static_cast<uint64_t>(time(nullptr));
                        SessionState::getInstance().saveEditorState(req->project_id, state);
                    }
                    library.flush();
                    storage.setSuspended(true);
                    // The release of the file system writes the changed data to the card
                    storage.unmount();
                }
                postResultEvent(EventType::POWER_OFF_EXECUTE);
                break;
            }
        }
    }
}