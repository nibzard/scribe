/*
 * Scribe - Distraction-Free Writing Device
 * Main entry point for Tab5 firmware
 *
 * Tasks:
 *  - ui_task owns LVGL, the editor, and the commands of the user. It is the only reader of
 *    g_event_queue.
 *  - storage_task does each write to the SD card. It also mounts, formats, and shares the
 *    card with a computer. It receives `StorageRequest` objects from its queue and sends
 *    the results to g_event_queue. The task is in `storage_task.cpp`.
 *  - app_main reads the battery.
 *  - kbd_host reads the USB keyboard and sends key events to g_event_queue.
 *
 * The functions that put an event in g_event_queue are in `app_event.h`.
 */

#include <memory>
#include "app_event.h"
#include "app_build_info.h"
#include "diagnostics_report.h"
#include "save_coordinator.h"
#include "storage_request.h"
#include "storage_task.h"
#include "ble_probe.h"  // TEST ONLY: BLE keyboard spike, docs/plans/ble-keyboard.md Phase 0

#include "storage_manager.h"
#include "project_library.h"
#include "autosave.h"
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

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <m5stack-tab5.hpp>
#include <esp_err.h>
#include "sdkconfig.h"
#include <esp_log.h>
#include <esp_timer.h>
#include <lvgl.h>
#include "esp_lvgl_port.h"
#include <memory>
#include <string>
#include <nvs_flash.h>

static const char* TAG = "SCRIBE_MAIN";

// Global event queue
QueueHandle_t g_event_queue = nullptr;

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

// The requests of the storage task are in `storage_request.h`.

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
static void runCommand(SaveCommand action, const std::string& param);
static void requestAction(SaveCommand action, const std::string& param);
static bool tryQueueSave(bool user_requested);
static void resetSaveState();

// ---- The toast and the tick of the UI task ------------------------------------------------

static void toastKey(const char* key) {
    g_ui->showToast(Strings::getInstance().get(key));
}

// The timer task calls this function
static void uiTickCallback(void* arg) {
    (void)arg;
    postWakeEvent(EventType::UI_TICK);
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
    const bool success = saveDoneSucceeded(event.int_param);
    const bool user_requested = saveDoneUserRequested(event.int_param);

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

static void showEnvImportToast(EnvImportOutcome outcome) {
    const char* key = "usb_storage.env_none";
    switch (outcome) {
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
#if CONFIG_SCRIBE_DIM_DOZE
    // Each key press gives the backlight the level of the user back. The reset comes before
    // the handlers: the detector of the held Space gives no key to the UI.
    if (key_event.pressed) {
        PowerManager::getInstance().resetActivityTimer();
    }
#endif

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
            if (g_ui->handleRecoveryRestored(succeeded(event.int_param))) {
                resetSaveState();
            }
            break;
        case EventType::STORAGE_RECOVERY_DISCARDED:
            g_ui->handleRecoveryDiscarded(succeeded(event.int_param));
            break;
        case EventType::STORAGE_MOUNT_RESULT: {
            const bool mounted = succeeded(event.int_param);
            g_ui->handleStorageMountResult(mounted);
            if (mounted) handleCardMountedAgain();
            break;
        }
        case EventType::STORAGE_FORMAT_STATUS: {
            std::unique_ptr<StorageFormatStatus> status(
                static_cast<StorageFormatStatus*>(event.data));
            if (!status) {
                // The storage task could not make the text of the status. The outcome is in
                // `int_param`: the screen leaves the busy state, and the user hears the
                // result without the detail.
                const bool done = formatStatusDone(event.int_param);
                const bool success = formatStatusSucceeded(event.int_param);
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
            g_ui->handleExportResult(succeeded(event.int_param));
            break;
        case EventType::LOGS_EXPORT_DONE:
            toastKey(succeeded(event.int_param) ? "diagnostics.export_done" : "diagnostics.export_failed");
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
            if (succeeded(event.int_param)) {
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

            if (!succeeded(event.int_param)) {
                // The card is missing or not readable
                g_ui->showStoragePrompt();
                break;
            }

            const auto env_outcome = static_cast<EnvImportOutcome>(event.param2);
            if (env_outcome == EnvImportOutcome::NotFound) {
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
            if (env_outcome == EnvImportOutcome::Imported) {
                g_ui->askDeleteEnvFile();
            }
            break;
        }
        case EventType::ENV_FILE_DELETED:
            // The storage task removed the ".env" file, or it could not
            toastKey(succeeded(event.int_param) ? "usb_storage.env_deleted"
                                                : "usb_storage.env_delete_failed");
            break;
        case EventType::CARD_CHECK_RESULT:
            switch (cardCheckResult(event.int_param)) {
                case CardCheck::MountedAgain:
                    handleCardMountedAgain();
                    break;
                case CardCheck::NoCard:
                    toastKey("storage.sd_missing_title");
                    break;
                case CardCheck::Ok:
                    break;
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
    return pdMS_TO_TICKS(autosaveDelayMs(minutes));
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

#if CONFIG_SCRIBE_DIM_DOZE
    // Dim and Doze: the backlight follows the time without input. The periodic work runs
    // after each event, thus a key gives the level of the user back at once.
    g_ui->applyIdleBacklight();
#endif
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
    if (!g_event_queue || !initStorageQueue()) {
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

    // Initialize power manager. It also starts the battery monitor: the HUD shows the first
    // value.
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
    g_keybindings.setSelectWordLeftCallback([]() {
        if (g_editor) g_editor->moveCursorWordSelect(-1);
    });
    g_keybindings.setSelectWordRightCallback([]() {
        if (g_editor) g_editor->moveCursorWordSelect(1);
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
    g_keybindings.setSelectPageUpCallback([]() {
        if (g_editor) g_editor->moveCursorPageSelect(-1);
    });
    g_keybindings.setSelectPageDownCallback([]() {
        if (g_editor) g_editor->moveCursorPageSelect(1);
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
