/*
 * Scribe - Distraction-Free Writing Device
 * Main entry point for Tab5 firmware
 *
 * Tasks:
 *  - ui_task owns LVGL, the editor, and the commands of the user. It is the only reader of
 *    g_event_queue.
 *  - storage_task does each write to the SD card. It also mounts, formats, and shares the
 *    card with a computer. It receives `StorageRequest` objects from g_storage_queue and
 *    sends the results to g_event_queue.
 *  - app_main reads the battery.
 *  - kbd_host reads the USB keyboard and sends key events to g_event_queue.
 */

#include <memory>
#include "app_event.h"
#include "app_build_info.h"
#include "diagnostics_report.h"
#include "save_coordinator.h"
#include "ble_probe.h"  // TEST ONLY: BLE keyboard spike, docs/plans/ble-keyboard.md Phase 0

#include "storage_manager.h"
#include "project_library.h"
#include "autosave.h"
#include "file_utils.h"
#include "recovery.h"
#include "session_state.h"
#include "editor_core.h"
#include "ui_app.h"
#include "localization.h"
#include "keyboard_host.h"
#include "ble_keyboard.h"
#include "wifi_manager.h"
#include "usb_msc_device.h"
#include "keybinding.h"
#include "space_hold_detector.h"
#include "power_manager.h"
#include "battery.h"
#include "ai_assist.h"
#include "github_backup.h"
#include "rtc_time.h"
#include "imu_manager.h"
#include "tab5_i2c.h"
#include "env_importer.h"
#include "export_sd.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <m5stack-tab5.hpp>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <lvgl.h>
#include "esp_lvgl_port.h"
#include <cerrno>
#include <ctime>
#include <memory>
#include <new>
#include <string>
#include <unistd.h>
#include <nvs_flash.h>

static const char* TAG = "SCRIBE_MAIN";

// Global event queue
QueueHandle_t g_event_queue = nullptr;

// The UI task is the only writer, and the storage task is the only reader
static QueueHandle_t g_storage_queue = nullptr;

// Keybinding dispatcher
static KeybindingDispatcher g_keybindings;

// Editor instance (owned by the UI task)
static EditorCore* g_editor = nullptr;

// UI app reference
static UIApp* g_ui = nullptr;

// Wait time for a send to a queue from a callback that must not block
static constexpr uint32_t kQueueWaitMs = 50;

// Period of the timer that wakes the UI task for its periodic work. The events of the
// queue wake the task at once; this timer is for the work that has no event.
static constexpr uint32_t kUiTickMs = 250;

// Time in which the user can repeat a command without the save that failed
static constexpr uint32_t kForceWindowMs = 10000;

// Maximum time for the storage task to write the files before the power off
static constexpr uint32_t kPowerOffWaitMs = 3000;

static constexpr uint32_t kBatteryPeriodMs = 10000;

// The low-battery toast comes one time. It can come again when the battery has this
// percentage or more.
static constexpr int kBatteryToastResetPercent = 25;

// The autosave tries again after this time when it could not start
static constexpr uint32_t kAutosaveRetryMs = 1000;

// Clipboard for copy, cut, and paste. Only the UI task uses it.
static std::string g_clipboard;
static constexpr size_t kClipboardMaxBytes = 256 * 1024;

// Copies the selection to the clipboard. With `cut`, the function then deletes the
// selection. The selection must be smaller than kClipboardMaxBytes.
static void copySelectionToClipboard(bool cut) {
    if (!g_editor || !g_editor->hasSelection()) {
        return;
    }
    std::string selection = g_editor->getSelectedText();
    if (selection.size() > kClipboardMaxBytes) {
        g_ui->showToast(Strings::getInstance().get("editor.clipboard_too_large"));
        return;
    }
    g_clipboard = std::move(selection);
    if (cut) {
        g_editor->deleteSelection();
    }
}

enum class StorageRequestType : uint8_t {
    Save,
    Export,
    ExportLogs,
    FlushLibrary,
    Mount,
    Format,
    VerifyCard,
    UsbEnter,
    UsbExit,
    // Remove the ".env" file from the card. The user agreed in the dialog
    DeleteEnvFile,
    // The user decided about the recovered text of a save that did not end. The manuscript
    // goes to the snapshots folder, then the recovered text takes its place (Restore), or the
    // recovered text goes to the snapshots folder (Discard). `project_id` names the project.
    RestoreRecovered,
    DiscardRecovered,
    PowerOff
};

// A request for the storage task. The UI task makes the request and puts it in the queue.
struct StorageRequest {
    StorageRequestType type = StorageRequestType::Save;

    // Save: the text to write
    EditorSnapshot snapshot;
    std::shared_ptr<const std::string> recovery_preview;
    // Save: Ctrl+S, or a save before a command. The user sees the result.
    bool user_requested = false;
    // Save: the document of the UI task at the time of the request
    uint32_t generation = 0;

    // Export: the document and file extension. Resolve the project folder at dispatch.
    // ExportLogs: the report.
    std::string text;
    std::string extension;

    // PowerOff: the position of the cursor goes to the session file
    std::string project_id;
    size_t cursor_pos = 0;
};

// The state of the commands and of the screens. The save logic is in `g_saves`. Only the UI
// task reads and writes it.
struct UiState {
    int autosave_interval_minutes = 0;
    TickType_t last_orientation_check = 0;

    // A computer was connected in this USB drive mode
    bool usb_storage_connected = false;
    // The exit of USB drive mode is in progress
    bool usb_storage_exiting = false;
    // The storage task writes the files for the power off
    bool power_off_waiting = false;
    TickType_t power_off_deadline = 0;

    // The Space hold detector saw a tap
    bool space_tap = false;
};

static UiState g_state;

// The save logic of the open document. Only the UI task uses it.
static SaveCoordinator g_saves;

static SpaceHoldDetector g_space_hold;

// Forward declarations
static void ui_task(void* arg);
static void storage_task(void* arg);
static void runCommand(SaveCommand action, const std::string& param);
static void requestAction(SaveCommand action, const std::string& param);
static bool tryQueueSave(bool user_requested);
static void resetSaveState();

// ---- Events and requests -------------------------------------------------------------------

static void toastKey(const char* key) {
    g_ui->showToast(Strings::getInstance().get(key));
}

// Put an event in the queue of the UI task. The function does not wait. Call it from a
// callback, or from a task that must not wait for the UI task.
static void postEvent(EventType type, int int_param = 0, uint32_t param2 = 0, uint64_t u64_param = 0) {
    Event ev{};
    ev.type = type;
    ev.int_param = int_param;
    ev.param2 = param2;
    ev.u64_param = u64_param;
    if (xQueueSend(g_event_queue, &ev, 0) != pdTRUE) {
        ESP_LOGW(TAG, "The UI event queue is full. Event %d is dropped.", static_cast<int>(type));
    }
}

// Put an event in the queue that only wakes the UI task. The UI task runs its periodic
// work and the calls of `runOnUi` after each event, so the event needs no data. A full
// queue drops the event without a log line: the next tick comes at once, and a queued
// call runs at the next event.
static void postWakeEvent(EventType type) {
    Event ev{};
    ev.type = type;
    (void)xQueueSend(g_event_queue, &ev, 0);
}

// The timer task calls this function
static void uiTickCallback(void* arg) {
    (void)arg;
    postWakeEvent(EventType::UI_TICK);
}

// Like `postEvent`, but the function waits for a free place. The UI task must receive the
// result. Call it from the storage task only: the UI task never waits for the storage task.
static void postResultEvent(EventType type, int int_param = 0, uint32_t param2 = 0,
                            uint64_t u64_param = 0) {
    Event ev{};
    ev.type = type;
    ev.int_param = int_param;
    ev.param2 = param2;
    ev.u64_param = u64_param;
    if (xQueueSend(g_event_queue, &ev, portMAX_DELAY) != pdTRUE) {
        ESP_LOGE(TAG, "The result of event %d is not delivered.", static_cast<int>(type));
    }
}

// An event with a `std::string` for the UI task. The UI task deletes the string. The
// function returns false when the queue is full and it drops the event.
static bool postStringEvent(EventType type, const std::string& value) {
    std::string* param = new (std::nothrow) std::string(value);
    if (!param) {
        ESP_LOGW(TAG, "No memory for event %d.", static_cast<int>(type));
        return false;
    }
    Event ev{};
    ev.type = type;
    ev.data = param;
    if (xQueueSend(g_event_queue, &ev, 0) != pdTRUE) {
        delete param;
        ESP_LOGW(TAG, "The UI event queue is full. Event %d is dropped.", static_cast<int>(type));
        return false;
    }
    return true;
}

// Take the `std::string` of an event and delete it.
static bool takeStringParam(const Event& event, std::string& out) {
    std::string* param = static_cast<std::string*>(event.data);
    if (!param) {
        return false;
    }
    out = std::move(*param);
    delete param;
    return true;
}

static bool makeRequest(StorageRequestType type, StorageRequest*& out) {
    out = new (std::nothrow) StorageRequest{};
    if (!out) {
        return false;
    }
    out->type = type;
    return true;
}

// The function returns false and deletes the request when the queue is full.
static bool queueStorageRequest(StorageRequest* req) {
    if (xQueueSend(g_storage_queue, &req, 0) != pdTRUE) {
        delete req;
        ESP_LOGW(TAG, "The storage queue is full. One request is not executed.");
        return false;
    }
    return true;
}

// Queue a request that has no data. The function returns false when the request cannot start.
static bool queueSimpleRequest(StorageRequestType type) {
    StorageRequest* req = nullptr;
    if (!makeRequest(type, req)) {
        return false;
    }
    return queueStorageRequest(req);
}

// ---- The save logic. The functions run on the UI task. --------------------------------------
//
// `g_saves` makes the decisions (see save_coordinator.h). The functions here report what
// happened and do what the decision says: put a save in the queue, run a command, or tell
// the user.

static bool hasOpenProject() {
    return !g_ui->getCurrentProjectId().empty();
}

// True when the text in the editor is not the text that is on the card. Text that has no
// project is never on the card.
static bool isDocumentDirty() {
    if (!g_editor) {
        return false;
    }
    return g_saves.isDirty(g_editor->getRevision(), hasOpenProject(), g_editor->getLength());
}

// True when a save can start now. A complete text of a save that did not end is on the card
// and the user did not decide: the storage task refuses the save until the decision.
static bool storageCanSave() {
    StorageManager& storage = StorageManager::getInstance();
    return hasOpenProject() && storage.isMounted() && !storage.isSuspended() &&
           !g_ui->isStorageFormatInProgress() && !g_ui->isRecoveryPending() &&
           !g_state.power_off_waiting;
}

static void syncUnsavedFlag() {
    g_ui->setUnsavedChanges(isDocumentDirty());
}

// The text in the editor is on the card, or the editor shows a different document. Text
// that has no project stays "unsaved".
static void resetSaveState() {
    g_saves.documentOnCard(g_editor ? g_editor->getRevision() : 0, xTaskGetTickCount());
    g_ui->setSaving(false);
    g_ui->setUnsavedChanges(false);
    g_ui->setSaveFailed(false);
}

// The app does what a decision of the coordinator says about a command.
static void handleCommandFailure(const CommandFailure& failure) {
    if (failure.run_now) {
        runCommand(failure.command, failure.param);
        return;
    }
    if (failure.write_error) {
        toastKey("storage.write_error");
        return;
    }
    toastKey("power.unsaved_warning");
}

static void powerOffNow();
static void enterUsbStorage();
static void enterSleep();
static void startPowerOff();

static void runCommand(SaveCommand action, const std::string& param) {
    switch (action) {
        case SaveCommand::None:
            break;
        case SaveCommand::OpenProject:
            // `UIApp` tells the app through the "project opened" callback. The callback sets
            // the save state for the new document.
            g_ui->openProject(param);
            break;
        case SaveCommand::ArchiveProject: {
            const bool was_open = param == g_ui->getCurrentProjectId();
            g_ui->completeProjectArchive(param);
            if (was_open && !hasOpenProject()) {
                // The editor is empty now
                resetSaveState();
            }
            break;
        }
        case SaveCommand::ExportCommand:
            g_ui->runExportCommand(param);
            break;
        case SaveCommand::EnterUsbStorage:
            enterUsbStorage();
            break;
        case SaveCommand::Sleep:
            g_ui->flushSettings();
            enterSleep();
            break;
        case SaveCommand::PowerOff:
            startPowerOff();
            break;
    }
}

// Do what a decision says. The decision is the result of `saveResult`, or the failure of a
// save that could not start.
static void handleStep(const SaveResult& result) {
    switch (result.step) {
        case SaveStep::QueueSave:
            // The command waits for the new text of the user. The queue has a free place
            // or not: in both cases the coordinator knows the state after `tryQueueSave`.
            (void)tryQueueSave(true);
            break;
        case SaveStep::RunCommand:
            runCommand(result.command, result.param);
            break;
        case SaveStep::CommandFailed:
            handleCommandFailure(
                g_saves.takeCommandFailure(g_ui->getInputGeneration(), xTaskGetTickCount()));
            break;
        case SaveStep::RetrySaveLater:
        case SaveStep::Nothing:
            break;
    }
}

// Put a save of the open document in the queue of the storage task. The coordinator decided
// that the save must start. The function reports the outcome to the coordinator, and it
// does what a failed start of a save before a command needs. The function returns false
// when the save did not start.
static bool tryQueueSave(bool user_requested) {
    StorageRequest* req = nullptr;
    if (!makeRequest(StorageRequestType::Save, req)) {
        SaveResult failed;
        g_ui->setSaveFailed(true);
        failed.step = g_saves.saveNotQueued(user_requested, xTaskGetTickCount());
        handleStep(failed);
        return false;
    }
    req->snapshot = g_editor->createSnapshot(g_ui->getCurrentProjectId());
    req->user_requested = user_requested;
    req->generation = g_saves.generation();

    if (!queueStorageRequest(req)) {
        // The queue is full: one request is not executed. The command of the user must
        // not wait for a result that never comes.
        SaveResult failed;
        g_ui->setSaveFailed(true);
        failed.step = g_saves.saveNotQueued(user_requested, xTaskGetTickCount());
        handleStep(failed);
        return false;
    }
    g_saves.saveQueued(user_requested);
    g_ui->setSaving(true);
    return true;
}

// Run a command that needs the open document on the card. The command waits when a save
// must come first.
static void requestAction(SaveCommand action, const std::string& param) {
    const uint32_t now = xTaskGetTickCount();
    const SaveStep step = g_saves.command(action, param, storageCanSave(), isDocumentDirty(),
                                          hasOpenProject(), g_ui->getInputGeneration(), now);
    switch (step) {
        case SaveStep::RunCommand:
            runCommand(action, param);
            break;
        case SaveStep::QueueSave:
            (void)tryQueueSave(true);
            break;
        case SaveStep::CommandFailed:
            handleCommandFailure(g_saves.takeCommandFailure(g_ui->getInputGeneration(), now));
            break;
        case SaveStep::RetrySaveLater:
        case SaveStep::Nothing:
            break;
    }
}

static void handleStorageSaveResult(const Event& event) {
    const bool success = (event.int_param & 1) != 0;
    const bool user_requested = (event.int_param & 2) != 0;

    const SaveResult result =
        g_saves.saveResult(event.param2, success, user_requested, event.u64_param,
                           g_editor->getRevision(), xTaskGetTickCount());
    if (result.ignored) {
        // The save wrote a document that the editor does not show anymore
        return;
    }

    g_ui->setSaving(g_saves.isSaving());
    // The warning of a failed save stays in the HUD until a save of this document ends
    // well. A result of an earlier document cannot clear it (see `ignored` above).
    g_ui->setSaveFailed(!success);

    if (!success) {
        toastKey("storage.write_error");
        // The autosave tries again after a short time. A command that waited fails now.
        g_ui->refreshHUD();
        handleStep(result);
        return;
    }

    syncUnsavedFlag();
    g_ui->refreshHUD();

    if (result.show_saved_toast) {
        toastKey("hud.saved");
    }
    handleStep(result);
}

// ---- USB drive mode, sleep, and power off. The functions run on the UI task. --------------

static void enterUsbStorage() {
    StorageManager& storage = StorageManager::getInstance();
    UsbMscDevice& usb_msc = UsbMscDevice::getInstance();

    if (usb_msc.isActive()) {
        g_ui->showUsbStorage();
        return;
    }
    if (!storage.isMounted()) {
        toastKey("storage.sd_missing_title");
        return;
    }

    // Write the settings while the firmware still has the card
    g_ui->flushSettings();
    storage.setSuspended(true);
    // A computer can read the card for a long time
    PowerManager::getInstance().setSleepBlocked(true);

    // The storage task releases the file system. Thus no write is in progress when the
    // computer gets the card.
    if (!queueSimpleRequest(StorageRequestType::UsbEnter)) {
        storage.setSuspended(false);
        PowerManager::getInstance().setSleepBlocked(false);
        toastKey("storage.write_error");
    }
}

static void exitUsbStorage() {
    if (g_state.usb_storage_exiting) {
        return;
    }
    g_state.usb_storage_exiting = true;
    g_ui->setUsbStorageExiting(true);

    if (!queueSimpleRequest(StorageRequestType::UsbExit)) {
        g_state.usb_storage_exiting = false;
        g_ui->setUsbStorageExiting(false);
        toastKey("storage.write_error");
    }
}

static void showEnvImportToast(uint32_t outcome) {
    const char* key = "usb_storage.env_none";
    switch (static_cast<EnvImportOutcome>(outcome)) {
        case EnvImportOutcome::Imported: key = "usb_storage.env_imported"; break;
        case EnvImportOutcome::ImportedPartly: key = "usb_storage.env_partly"; break;
        case EnvImportOutcome::NoKeyValid: key = "usb_storage.env_invalid"; break;
        case EnvImportOutcome::Empty: key = "usb_storage.env_empty"; break;
        case EnvImportOutcome::Error: key = "usb_storage.env_error"; break;
        default: break;
    }
    toastKey(key);
}

// The storage task mounted the card again. The card can have different files.
static void handleCardMountedAgain() {
    if (g_ui->handleCardAvailable()) {
        // The text in the editor is the text on the card
        resetSaveState();
    } else {
        syncUnsavedFlag();
    }
    // The HUD shows whether the card can take the text now
    g_ui->refreshHUD();
    // A complete text of a save that did not end is on the card. The decision comes before
    // the user writes on, unless a background discard is already in flight.
    if (g_ui->isRecoveryPending() && !g_ui->isRecoveryInFlight()) {
        g_ui->showRecovery();
    }
}

static void enterSleep() {
    BleKeyboard::suspend();
    PowerManager::getInstance().enterSleep();
    BleKeyboard::resume();

    // The function continues after the wake. The card can be missing or different, or the
    // card host can need a new start. The storage task checks the card before it does the
    // next request: this request is the first in its queue.
    queueSimpleRequest(StorageRequestType::VerifyCard);
}

static void startPowerOff() {
    StorageRequest* req = nullptr;
    if (makeRequest(StorageRequestType::PowerOff, req)) {
        req->project_id = g_ui->getCurrentProjectId();
        req->cursor_pos = g_editor ? g_editor->getCursor().pos : 0;
    }

    // Write the settings while the firmware still has the card
    g_ui->flushSettings();
    g_state.power_off_waiting = true;
    g_state.power_off_deadline = xTaskGetTickCount() + pdMS_TO_TICKS(kPowerOffWaitMs);

    if (!req || !queueStorageRequest(req)) {
        // The storage task cannot write the files. The document is on the card.
        powerOffNow();
    }
}

static void powerOffNow() {
    g_state.power_off_waiting = false;
    // The function does not return
    BleKeyboard::suspend();
    PowerManager::getInstance().powerOff();
}

// ---- Keys ----------------------------------------------------------------------------------

static void handleKeyEvent(const KeyEvent& key_event) {
    if (g_state.power_off_waiting) {
        // Text that the user types now is lost at the power off
        return;
    }

    bool handled = false;
    // Give Space to the detector when the editor has the key, or when the detector waits for
    // the release of a press that it saw.
    const bool space_for_detector =
        key_event.key == KeyEvent::Key::SPACE &&
        (g_ui->isEditorActive() || g_space_hold.waitingForRelease());

    if (space_for_detector) {
        g_state.space_tap = false;
        handled = g_space_hold.processEvent(key_event);
        const bool tap = g_state.space_tap;
        g_state.space_tap = false;
        if (tap && g_ui->isEditorActive()) {
            // The user tapped Space: write a space. The press went to the detector, thus
            // the editor gets the key now.
            KeyEvent tap_event = key_event;
            tap_event.pressed = true;
            tap_event.shift = false;
            tap_event.ctrl = false;
            tap_event.alt = false;
            tap_event.meta = false;
            tap_event.text[0] = ' ';
            tap_event.text[1] = 0;
            tap_event.char_code = ' ';

            if (!g_ui->handleKeyEvent(tap_event)) {
                g_keybindings.processEvent(tap_event);
                g_ui->updateEditor();
            }
        }
    }
    if (handled) {
        return;
    }

    if (g_ui->handleKeyEvent(key_event)) {
        return;
    }

    g_keybindings.processEvent(key_event);
    g_ui->updateEditor();
}

// ---- Events. The functions run on the UI task. ---------------------------------------------

static void handleEvent(const Event& event) {
    StorageManager& storage = StorageManager::getInstance();
    UsbMscDevice& usb_msc = UsbMscDevice::getInstance();

    switch (event.type) {
        case EventType::KEY_EVENT:
            handleKeyEvent(event.key_event);
            break;
        case EventType::MENU_OPEN:
            g_ui->showMenu();
            break;
        case EventType::HUD_TOGGLE:
            g_ui->toggleHUD();
            break;
        case EventType::SAVE_REQUEST:
            // A save at the request of the user. When it cannot start, the user hears it.
            if (g_saves.userSave(storageCanSave()) != SaveStep::QueueSave || !tryQueueSave(true)) {
                toastKey(hasOpenProject() ? "storage.write_error" : "storage.no_project");
            }
            break;
        case EventType::PROJECT_SWITCH: {
            std::string target;
            if (takeStringParam(event, target) && !target.empty() &&
                target != g_ui->getCurrentProjectId()) {
                requestAction(SaveCommand::OpenProject, target);
            }
            break;
        }
        case EventType::PROJECT_ARCHIVE: {
            std::string target;
            if (takeStringParam(event, target) && !target.empty()) {
                requestAction(SaveCommand::ArchiveProject, target);
            }
            break;
        }
        case EventType::EXPORT_COMMAND: {
            // A command of the Export screen. The open document goes to the card first.
            std::string command;
            if (takeStringParam(event, command) && !command.empty()) {
                requestAction(SaveCommand::ExportCommand, command);
            }
            break;
        }
        case EventType::SLEEP_ENTER:
            requestAction(SaveCommand::Sleep, std::string());
            break;
        case EventType::POWER_OFF:
            requestAction(SaveCommand::PowerOff, std::string());
            break;
        case EventType::POWER_OFF_EXECUTE:
            powerOffNow();
            break;
        case EventType::STORAGE_SAVE_DONE:
            handleStorageSaveResult(event);
            break;
        case EventType::STORAGE_RECOVERY_PENDING:
            if (event.param2 == g_saves.generation()) {
                // The save of the open document did not start: the recovery screen comes first.
                g_ui->checkCurrentProjectRecovery();
            }
            break;
        case EventType::STORAGE_RECOVERY_RESTORED:
            if (g_ui->handleRecoveryRestored(event.int_param == 1)) {
                resetSaveState();
            }
            break;
        case EventType::STORAGE_RECOVERY_DISCARDED:
            g_ui->handleRecoveryDiscarded(event.int_param == 1);
            break;
        case EventType::STORAGE_MOUNT_RESULT:
            g_ui->handleStorageMountResult(event.int_param == 1);
            if (event.int_param == 1) handleCardMountedAgain();
            break;
        case EventType::STORAGE_FORMAT_STATUS: {
            std::unique_ptr<StorageFormatStatus> status(
                static_cast<StorageFormatStatus*>(event.data));
            if (!status) {
                // The storage task could not make the text of the status. The outcome is in
                // `int_param`: the screen leaves the busy state, and the user hears the
                // result without the detail.
                const bool done = (event.int_param & 1) != 0;
                const bool success = (event.int_param & 2) != 0;
                if (done && success) {
                    resetSaveState();
                }
                g_ui->handleStorageFormatUpdate(done, success, std::string(), std::string());
                if (done && success) {
                    g_ui->flushSettings();
                }
                break;
            }
            if (status->done && status->success) {
                // The card has no text of the open document
                resetSaveState();
            }
            g_ui->handleStorageFormatUpdate(status->done, status->success, status->status,
                                            status->detail);
            if (status->done && status->success) {
                // The format removed the settings file
                g_ui->flushSettings();
            }
            break;
        }
        case EventType::EXPORT_DONE:
            g_ui->handleExportResult(event.int_param == 1);
            break;
        case EventType::LOGS_EXPORT_DONE:
            toastKey(event.int_param == 1 ? "diagnostics.export_done" : "diagnostics.export_failed");
            break;
        case EventType::USB_STORAGE_REQUEST:
            if (event.int_param == 1) {
                requestAction(SaveCommand::EnterUsbStorage, std::string());
            } else {
                exitUsbStorage();
            }
            break;
        case EventType::USB_STORAGE_STATUS: {
            const bool connected = event.int_param == 1;
            g_ui->setUsbStorageConnected(connected);
            if (connected) {
                g_state.usb_storage_connected = true;
            } else {
                // A computer read the card and disconnected. The firmware can use the card
                // again.
                const bool was_connected = g_state.usb_storage_connected;
                g_state.usb_storage_connected = false;
                if (was_connected && !g_state.usb_storage_exiting) {
                    exitUsbStorage();
                }
            }
            break;
        }
        case EventType::USB_STORAGE_ENTERED:
            if (event.int_param == 1) {
                g_state.usb_storage_connected = false;
                g_state.usb_storage_exiting = false;
                g_ui->showUsbStorage();
                g_ui->setUsbStorageConnected(usb_msc.isConnected());
            } else {
                // The storage task mounted the card again
                storage.setSuspended(false);
                PowerManager::getInstance().setSleepBlocked(false);
                toastKey("storage.write_error");
            }
            break;
        case EventType::USB_STORAGE_EXITED: {
            PowerManager::getInstance().setSleepBlocked(false);
            g_state.usb_storage_exiting = false;
            g_state.usb_storage_connected = false;
            g_ui->setUsbStorageExiting(false);

            if (event.int_param != 1) {
                // The card is missing or not readable
                g_ui->showStoragePrompt();
                break;
            }

            const uint32_t env_outcome = event.param2;
            if (env_outcome == static_cast<uint32_t>(EnvImportOutcome::NotFound)) {
                handleCardMountedAgain();
                showEnvImportToast(env_outcome);
            } else {
                // The user put a ".env" file on the card. The result of the import is the
                // important message.
                showEnvImportToast(env_outcome);
                handleCardMountedAgain();
            }
            // The recovery screen stays up when the card brought a text that needs a decision.
            if (!g_ui->isRecoveryPending() || g_ui->isRecoveryInFlight()) {
                g_ui->showAdvanced();
            }

            // The file shows the keys in plain text. When each key of the file is on the
            // device, the user can delete the file with one command.
            if (env_outcome == static_cast<uint32_t>(EnvImportOutcome::Imported)) {
                g_ui->askDeleteEnvFile();
            }
            break;
        }
        case EventType::ENV_FILE_DELETED:
            // The storage task removed the ".env" file, or it could not
            toastKey(event.int_param == 1 ? "usb_storage.env_deleted"
                                          : "usb_storage.env_delete_failed");
            break;
        case EventType::CARD_CHECK_RESULT:
            if (event.int_param == 1) {
                handleCardMountedAgain();
            } else if (event.int_param == 2) {
                toastKey("storage.sd_missing_title");
            }
            break;
        case EventType::BATTERY_LOW:
            toastKey("power.low_battery");
            break;
        case EventType::UI_TICK:
        case EventType::UI_CALL:
            // The UI task does the work after this function returns.
            break;
    }
}

// ---- The UI task ---------------------------------------------------------------------------

static TickType_t autosaveDelayFromMinutes(int minutes) {
    if (minutes <= 0) {
        minutes = 1;
    }
    const uint32_t ms = static_cast<uint32_t>(minutes) * 60U * 1000U;
    return pdMS_TO_TICKS(ms);
}

// True when `later` is at or after `time`. The function is correct when the tick count
// starts again at zero.
static bool timeReached(TickType_t later, TickType_t time) {
    return static_cast<int32_t>(later - time) <= 0;
}

// Work that the UI task does when no event came
static void uiPeriodicWork() {
    const TickType_t now = xTaskGetTickCount();

    // The storage task must end the power off in a short time
    if (g_state.power_off_waiting && timeReached(g_state.power_off_deadline, now)) {
        powerOffNow();
    }

    const int minutes = g_ui->getAutosaveIntervalMinutes();
    if (minutes != g_state.autosave_interval_minutes) {
        g_state.autosave_interval_minutes = minutes;
        g_saves.setAutosaveDelay(autosaveDelayFromMinutes(minutes));
    }

    if (g_editor) {
        if (g_saves.textChanged(g_editor->getRevision(), now)) {
            syncUnsavedFlag();
        }

        // Save the document after the time without input. A save that cannot start now
        // (the card is not there, the queue is full) starts after the retry time; the
        // coordinator set that time.
        if (g_saves.autosave(storageCanSave(), isDocumentDirty(), now) == SaveStep::QueueSave &&
            tryQueueSave(false)) {
            ESP_LOGI(TAG, "Autosave triggered");
        }
    }

    if (timeReached(g_state.last_orientation_check + pdMS_TO_TICKS(250), now)) {
        g_state.last_orientation_check = now;
        g_ui->updateAutoOrientation();
    }

    // The policy of the WiFi starts or stops the WiFi for a request, the schedule, or the
    // end of the work.
    g_ui->tickWiFiPolicy();
}

static void ui_task(void* arg) {
    (void)arg;
    ESP_LOGI(TAG, "UI task started");
    BleKeyboard::resume();

    UIApp& ui = UIApp::getInstance();
    StorageManager& storage = StorageManager::getInstance();
    const bool use_lvgl_port = ui.usesLvglPort();

    g_state.autosave_interval_minutes = ui.getAutosaveIntervalMinutes();
    g_saves.setTiming(pdMS_TO_TICKS(kForceWindowMs), pdMS_TO_TICKS(kAutosaveRetryMs));
    g_saves.setAutosaveDelay(autosaveDelayFromMinutes(g_state.autosave_interval_minutes));

    // Open the project of the last session. The open runs the recovery check of the project:
    // a complete text of a save that did not end brings the recovery screen before the user
    // writes on.
    const std::string boot_id = storage.isMounted() ? UIApp::pickStartupProject() : std::string();

    resetSaveState();

    if (use_lvgl_port) {
        lvgl_port_lock(0);
    }
    if (!storage.isMounted()) {
        // The storage screen shows that there is no card. It mounts a card that comes later.
        ui.showStoragePrompt();
    } else {
        // The editor shows the recovery screen when the project needs a decision
        ui.showEditor();
        if (ui.getCurrentProjectId().empty()) {
            if (boot_id.empty()) {
                // The card has no project
                ui.showFirstRun();
            }
        }
    }
    // A user who enabled Bluetooth but has no bond needs a way to pair without USB. The
    // recovery screen of the project comes first.
    const auto bluetooth = BleKeyboard::status();
    if (bluetooth.enabled && !bluetooth.paired && storage.isMounted() && !ui.isRecoveryPending())
        ui.showBluetooth();
    if (use_lvgl_port) {
        lvgl_port_unlock();
    }

    // TCP/IP is ready at this time
    startSNTP();

    while (true) {
        Event event;
        // The queue wakes this task: a key, a touch, the result of another task, the tick
        // of the timer, or a call that `runOnUi` queued. The periodic work runs after each
        // event.
        if (xQueueReceive(g_event_queue, &event, portMAX_DELAY) == pdTRUE) {
            if (use_lvgl_port) {
                lvgl_port_lock(0);
            }
            handleEvent(event);
            if (use_lvgl_port) {
                lvgl_port_unlock();
            }
        }

        if (use_lvgl_port) {
            lvgl_port_lock(0);
        }
        uiPeriodicWork();
        ui.processAsyncEvents();
        if (!use_lvgl_port) {
            lv_timer_handler();
        }
        if (use_lvgl_port) {
            lvgl_port_unlock();
        }
    }

    vTaskDelete(nullptr);
}

// ---- The storage task ----------------------------------------------------------------------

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
    postResultEvent(EventType::STORAGE_SAVE_DONE, (success ? 1 : 0) | (req.user_requested ? 2 : 0),
                    req.generation, req.snapshot.revision);
    if (recovery_pending) {
        postResultEvent(EventType::STORAGE_RECOVERY_PENDING, 0, req.generation);
    }
}

static void sendFormatStatus(bool done, bool success, const std::string& status,
                             const std::string& detail) {
    // The outcome is in `int_param` in both cases. A payload that the device cannot make
    // must not drop the end of the format: the screen would stay busy.
    const int outcome = (done ? 1 : 0) | (success ? 2 : 0);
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
                    mountAndLoadLibrary() == ESP_OK ? 1 : 0);
}

// The device slept. Check that the card answers, and start it again when it does not.
static void handleVerifyCardRequest() {
    StorageManager& storage = StorageManager::getInstance();
    int result = 0;

    if (storage.isMounted()) {
        if (storage.verifyCard(nullptr) == ESP_OK) {
            postResultEvent(EventType::CARD_CHECK_RESULT, result);
            return;
        }
        ESP_LOGW(TAG, "The SD card does not answer after the sleep. Start it again.");
        storage.unmount();
        storage.invalidateCard();
    }

    result = mountAndLoadLibrary() == ESP_OK ? 1 : 2;
    postResultEvent(EventType::CARD_CHECK_RESULT, result);
}

static uint32_t envImportOutcome(const EnvImportResult& result) {
    if (result.ai_key_set || result.github_token_set) {
        // `error` is not empty when a key of the file is not in the storage. The user must
        // correct the file, thus the file must stay.
        const bool complete = result.error.empty();
        return complete ? static_cast<uint32_t>(EnvImportOutcome::Imported)
                        : static_cast<uint32_t>(EnvImportOutcome::ImportedPartly);
    }
    if (!result.found && result.error.empty()) {
        return static_cast<uint32_t>(EnvImportOutcome::NotFound);
    }
    if (!result.error.empty()) {
        return static_cast<uint32_t>(EnvImportOutcome::Error);
    }
    if (result.keys_found > 0) {
        return static_cast<uint32_t>(EnvImportOutcome::NoKeyValid);
    }
    return static_cast<uint32_t>(EnvImportOutcome::Empty);
}

static void storage_task(void* arg) {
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
                postResultEvent(EventType::EXPORT_DONE, ret == ESP_OK ? 1 : 0);
                break;
            }

            case StorageRequestType::ExportLogs: {
                const esp_err_t ret = writeDiagnosticsReport(req->text);
                if (ret != ESP_OK) {
                    ESP_LOGW(TAG, "The export of the logs failed: %s", esp_err_to_name(ret));
                }
                postResultEvent(EventType::LOGS_EXPORT_DONE, ret == ESP_OK ? 1 : 0);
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
                postResultEvent(EventType::USB_STORAGE_ENTERED, ret == ESP_OK ? 1 : 0);
                break;
            }

            case StorageRequestType::UsbExit: {
                usb_msc.stop();
                storage.setSuspended(false);

                uint32_t env_outcome = static_cast<uint32_t>(EnvImportOutcome::NotFound);
                const bool mounted = mountAndLoadLibrary() == ESP_OK;
                if (mounted) {
                    const std::string env_path = std::string(SCRIBE_BASE_PATH) + "/.env";
                    env_outcome = envImportOutcome(importEnvFile(env_path.c_str()));
                }
                postResultEvent(EventType::USB_STORAGE_EXITED, mounted ? 1 : 0, env_outcome);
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
                postResultEvent(EventType::ENV_FILE_DELETED, ret == ESP_OK ? 1 : 0);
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
                postResultEvent(EventType::STORAGE_RECOVERY_RESTORED, ret == ESP_OK ? 1 : 0);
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
                postResultEvent(EventType::STORAGE_RECOVERY_DISCARDED, ret == ESP_OK ? 1 : 0);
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

// ---- Entry point ---------------------------------------------------------------------------

extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "Scribe v%s starting...", scribeVersion());
    ESP_LOGI(TAG, "Open. Type. Your words are safe.");

    // Initialize Tab5 BSP early to own the internal I2C bus and share it.
    espp::M5StackTab5& tab5_bsp = espp::M5StackTab5::get();
    tab5::I2CBus& i2c_bus = tab5::I2CBus::getInstance();
    i2c_master_bus_handle_t bus_handle = tab5_bsp.internal_i2c().handle();
    if (!bus_handle) {
        ESP_LOGE(TAG, "Tab5 internal I2C not initialized");
    } else {
        esp_err_t i2c_ret = i2c_bus.adopt(bus_handle);
        if (i2c_ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to adopt Tab5 I2C bus: %s", esp_err_to_name(i2c_ret));
        }
    }

    // Initialize NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "Erasing NVS and reinitializing...");
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

#if CONFIG_SCRIBE_BLE_PROBE
    ble_probe_start();
#endif

    // Initialize the queues
    g_event_queue = xQueueCreate(32, sizeof(Event));
    g_storage_queue = xQueueCreate(8, sizeof(StorageRequest*));
    if (!g_event_queue || !g_storage_queue) {
        ESP_LOGE(TAG, "Failed to create the queues");
        return;
    }

    // Initialize the storage. Without a card, the device starts and the text stays in the
    // memory until a card is available.
    StorageManager& storage = StorageManager::getInstance();
    ret = storage.init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "The SD card is not available: %s", esp_err_to_name(ret));
    }

    AutosaveManager::getInstance().init();
    SessionState::getInstance().init();

    // Read the project list
    ProjectLibrary& library = ProjectLibrary::getInstance();
    ret = library.load();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "The project list is not available: %s", esp_err_to_name(ret));
    }

    // Initialize battery monitor. The HUD shows the first value.
    Battery::getInstance().init();

    // Initialize power manager
    PowerManager& power = PowerManager::getInstance();
    power.init();

    // The audio path stays closed at boot. AudioManager opens it for a sound.
    // Initialize IMU (BMI270)
    ImuManager& imu = ImuManager::getInstance();
    ret = imu.init();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "IMU init failed: %s", esp_err_to_name(ret));
    }

    // Initialize RTC time (SNTP will be started after TCP/IP is ready)
    initTimeSync();

    // Initialize AI assistance (optional)
    AIAssist::getInstance().init();

    // Start the task of the cloud backup (optional)
    ret = GitHubBackup::getInstance().init();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "GitHub backup init failed: %s", esp_err_to_name(ret));
    }

    // Initialize UI (LVGL)
    UIApp& ui = UIApp::getInstance();
    g_ui = &ui;
    ret = ui.init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize UI: %s", esp_err_to_name(ret));
        return;
    }

    // Create editor instance
    g_editor = new EditorCore();
    ui.setEditor(g_editor);

    // runOnUi() puts a call in a queue of the UI. This event wakes the UI task, which runs
    // the calls after each event.
    ui.setUiCallPendingCallback([]() {
        postWakeEvent(EventType::UI_CALL);
    });

    // The app saves the open document first, then it opens or archives a project
    ui.setProjectOpenRequestCallback([](const std::string& id) {
        postStringEvent(EventType::PROJECT_SWITCH, id);
    });
    ui.setProjectArchiveRequestCallback([](const std::string& id) {
        postStringEvent(EventType::PROJECT_ARCHIVE, id);
    });
    // A command of the Export screen needs the open document on the card first. The event
    // takes the command to the UI task, which owns the save state. When the queue drops the
    // event, the command runs without a save.
    ui.setExportCommandRequestCallback([](const std::string& command) {
        return postStringEvent(EventType::EXPORT_COMMAND, command);
    });
    // The user chose "Delete" in the question about the ".env" file. The storage task removes
    // the file. The callback returns false when the request cannot start.
    ui.setEnvDeleteRequestCallback([]() {
        return queueSimpleRequest(StorageRequestType::DeleteEnvFile);
    });
    // The user decided about the recovered text of a save that did not end. The moves run on
    // the storage task. The callback returns false when the request cannot start.
    ui.setRecoveryActionCallback([](bool restore, const std::string& project_id,
                                    std::shared_ptr<const std::string> preview) {
        StorageRequest* req = nullptr;
        if (!makeRequest(restore ? StorageRequestType::RestoreRecovered
                                  : StorageRequestType::DiscardRecovered,
                         req)) {
            return false;
        }
        req->project_id = project_id;
        req->recovery_preview = std::move(preview);
        return queueStorageRequest(req);
    });

    // A project is open. The document in the editor is a different document now, and the
    // library has a change. Both callbacks run on the UI task.
    ui.setProjectOpenedCallback([](const std::string& id) {
        resetSaveState();
        queueSimpleRequest(StorageRequestType::FlushLibrary);
    });

    // The UI asks for a save, sleep, or power off after a save. Events take the command to
    // the UI task, thus each callback can run on any task.
    ui.setSaveRequestCallback([]() {
        postEvent(EventType::SAVE_REQUEST);
    });
    ui.setSleepRequestCallback([]() {
        postEvent(EventType::SLEEP_ENTER);
    });
    ui.setPowerOffRequestCallback([]() {
        postEvent(EventType::POWER_OFF);
    });
    // The activity timer calls this callback in the FreeRTOS timer task
    power.setSleepRequestCallback([]() {
        postEvent(EventType::SLEEP_ENTER);
    });

    // The storage task does the work that needs the card
    ui.setExportRequestCallback(
        [](const std::string& project_id, const std::string& content, const std::string& extension) {
            StorageRequest* req = nullptr;
            if (!makeRequest(StorageRequestType::Export, req)) {
                return false;
            }
            req->project_id = project_id;
            req->text = content;
            req->extension = extension;
            return queueStorageRequest(req);
        });
    ui.setLogsExportRequestCallback([]() -> bool {
        // The report reads no file, thus the UI task can build it here
        StorageRequest* req = nullptr;
        if (!makeRequest(StorageRequestType::ExportLogs, req)) {
            return false;
        }
        req->text = buildDiagnosticsReport(g_ui->getSettings());
        return queueStorageRequest(req);
    });
    ui.setStorageFormatRequestCallback([]() -> bool {
        return queueSimpleRequest(StorageRequestType::Format);
    });
    ui.setStorageMountRequestCallback([]() -> bool {
        return queueSimpleRequest(StorageRequestType::Mount);
    });
    ui.setUsbStorageRequestCallback([](bool enable) {
        postEvent(EventType::USB_STORAGE_REQUEST, enable ? 1 : 0);
    });
    UsbMscDevice::getInstance().setStatusCallback([](bool connected) {
        // The TinyUSB task calls this callback
        postEvent(EventType::USB_STORAGE_STATUS, connected ? 1 : 0);
    });

    // Set up keybinding callbacks
    g_keybindings.setMenuCallback([]() {
        postEvent(EventType::MENU_OPEN);
    });
    g_keybindings.setHUDCallback([]() {
        g_ui->toggleHUD();
    });
    g_keybindings.setNewProjectCallback([]() {
        g_ui->showNewProject();
    });
    g_keybindings.setSwitchProjectCallback([]() {
        g_ui->showProjectSwitcher();
    });
    g_keybindings.setExportCallback([]() {
        g_ui->showExport();
    });
    g_keybindings.setSettingsCallback([]() {
        g_ui->showSettings();
    });
    g_keybindings.setFindCallback([]() {
        g_ui->showFind();
    });
    g_keybindings.setSaveCallback([]() {
        postEvent(EventType::SAVE_REQUEST);
    });

    // Editor keybindings
    g_keybindings.setInsertTextCallback([](const std::string& text) {
        if (g_editor) g_editor->insert(text);
    });
    g_keybindings.setDeleteCharCallback([](int direction) {
        if (g_editor) g_editor->deleteChar(direction);
    });
    g_keybindings.setDeleteWordCallback([](int direction) {
        if (g_editor) g_editor->deleteWord(direction);
    });
    g_keybindings.setMoveLeftCallback([](int delta) {
        if (g_editor) g_editor->moveCursorRelative(delta);
    });
    g_keybindings.setMoveRightCallback([](int delta) {
        if (g_editor) g_editor->moveCursorRelative(delta);
    });
    g_keybindings.setSelectLeftCallback([](int delta) {
        if (g_editor) g_editor->moveCursorRelativeSelect(delta);
    });
    g_keybindings.setSelectRightCallback([](int delta) {
        if (g_editor) g_editor->moveCursorRelativeSelect(delta);
    });
    g_keybindings.setMoveUpCallback([](int delta) {
        if (g_editor) g_editor->moveCursorLine(delta);
    });
    g_keybindings.setMoveDownCallback([](int delta) {
        if (g_editor) g_editor->moveCursorLine(delta);
    });
    g_keybindings.setSelectUpCallback([](int delta) {
        if (g_editor) g_editor->moveCursorLineSelect(delta);
    });
    g_keybindings.setSelectDownCallback([](int delta) {
        if (g_editor) g_editor->moveCursorLineSelect(delta);
    });
    g_keybindings.setMoveHomeCallback([]() {
        if (g_editor) g_editor->moveCursorLineStart();
    });
    g_keybindings.setMoveEndCallback([]() {
        if (g_editor) g_editor->moveCursorLineEnd();
    });
    g_keybindings.setMoveWordLeftCallback([]() {
        if (g_editor) g_editor->moveCursorWord(-1);
    });
    g_keybindings.setMoveWordRightCallback([]() {
        if (g_editor) g_editor->moveCursorWord(1);
    });
    g_keybindings.setMoveDocStartCallback([]() {
        if (g_editor) g_editor->moveCursorDocumentStart();
    });
    g_keybindings.setMoveDocEndCallback([]() {
        if (g_editor) g_editor->moveCursorDocumentEnd();
    });
    g_keybindings.setMovePageUpCallback([]() {
        // A page is one screen of rows, not a fixed number of paragraphs.
        if (g_editor) g_editor->moveCursorPage(-1);
    });
    g_keybindings.setMovePageDownCallback([]() {
        if (g_editor) g_editor->moveCursorPage(1);
    });
    g_keybindings.setUndoCallback([]() {
        if (g_editor) g_editor->undo();
    });
    g_keybindings.setRedoCallback([]() {
        if (g_editor) g_editor->redo();
    });
    g_keybindings.setSelectAllCallback([]() {
        if (g_editor) g_editor->selectAll();
    });
    g_keybindings.setToggleModeCallback([]() {
        if (!g_editor) return;
        EditorMode mode = g_editor->getMode();
        g_editor->setMode(mode == EditorMode::DRAFT ? EditorMode::REVISE : EditorMode::DRAFT);
    });
    g_keybindings.setAIMagicCallback([]() {
        AIAssist& ai = AIAssist::getInstance();
        if (!ai.isEnabled()) {
            // The text tells the user the next step. "AI: off" is the short text of the HUD.
            g_ui->showToast(Strings::getInstance().get("ai.disabled_hint"));
        } else {
            g_ui->showMagicBar();
        }
    });

    // Copy, cut, and paste with an internal clipboard. Only the UI task uses the clipboard.
    g_keybindings.setCopyCallback([]() { copySelectionToClipboard(false); });
    g_keybindings.setCutCallback([]() { copySelectionToClipboard(true); });
    g_keybindings.setPasteCallback([]() {
        if (g_editor && !g_clipboard.empty()) {
            g_editor->insert(g_clipboard);
        }
    });

    // Power management callbacks
    g_keybindings.setPowerOffCallback([]() {
        g_ui->showPowerOffConfirmation();
    });

    // Initialize keyboard host
    KeyboardHost& keyboard = KeyboardHost::getInstance();
    auto sendKey = [](const KeyEvent& event) {
        Event ev{};
        ev.type = EventType::KEY_EVENT;
        ev.key_event = event;
        // Do not block the keyboard host task. A full queue means that the UI task is
        // slow or stuck. The function waits a short time, then it drops the event.
        if (xQueueSend(g_event_queue, &ev, pdMS_TO_TICKS(kQueueWaitMs)) != pdTRUE) {
            ESP_LOGW(TAG, "The UI event queue is full. One key event is dropped.");
        }
    };
    keyboard.setCallback(sendKey);
    if (BleKeyboard::available)
        BleKeyboard::init(sendKey, WiFiManager::getInstance().init() == ESP_OK);
    ret = keyboard.init();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Keyboard init failed: %s", esp_err_to_name(ret));
    }

    // Initialize Space hold detector
    g_space_hold.init();
    g_space_hold.setHUDCallback([]() {
        // The timer task calls this callback
        postEvent(EventType::HUD_TOGGLE);
    });
    g_space_hold.setTapCallback([]() {
        g_state.space_tap = true;
    });

    // The UI task blocks on its queue. This timer wakes it for the periodic work.
    const esp_timer_create_args_t ui_tick_args = {
        .callback = &uiTickCallback,
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "ui_tick",
        .skip_unhandled_events = false,
    };
    esp_timer_handle_t ui_tick_timer = nullptr;
    ESP_ERROR_CHECK(esp_timer_create(&ui_tick_args, &ui_tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(ui_tick_timer, kUiTickMs * 1000ULL));

    // Start tasks
    xTaskCreate(ui_task, "ui_task", 16384, nullptr, 5, nullptr);
    xTaskCreate(storage_task, "storage_task", 12288, nullptr, 3, nullptr);

    // Start UI
    ui.start();
    keyboard.start();

    ESP_LOGI(TAG, "Scribe ready.");

    // The main task reads the battery. The read needs the I2C bus, thus the UI task does not
    // do it.
    bool low_toast_shown = false;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(kBatteryPeriodMs));
        Battery::getInstance().update();

        if (Battery::getInstance().isLow()) {
            if (!low_toast_shown) {
                low_toast_shown = true;
                postEvent(EventType::BATTERY_LOW);
            }
        } else if (Battery::getInstance().getPercentage() >= kBatteryToastResetPercent) {
            // The battery charged. The warning can come again.
            low_toast_shown = false;
        }
    }
}
