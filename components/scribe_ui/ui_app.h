#pragma once

#include <esp_err.h>
#include "sdkconfig.h"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <lvgl.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "key_event.h"
#include "settings_store.h"
#include "editor_core.h"
#include "../scribe_services/ai_assist.h"
#include "../scribe_services/ai_context.h"
#include "../scribe_services/ai_request.h"
#include "../scribe_services/github_backup.h"
#include "../scribe_services/wifi_manager.h"
#include "../scribe_services/wifi_policy.h"
#include "ui_screens/dialog_backup.h"
#include "ui_screens/confirm_dialog.h"
#include "../scribe_export/send_to_computer.h"

// Forward declarations
class EditorCore;
class ScreenEditor;
class ScreenMenu;
class ScreenProjects;
class ScreenExport;
class ScreenSettings;
class ScreenHelp;
class ScreenRecovery;
class ScreenNewProject;
class ScreenFind;
class ScreenFirstRun;
class ScreenDiagnostics;
class ScreenAdvanced;
class ScreenStorage;
class ScreenWiFi;
class ScreenBluetooth;
class ScreenBackup;
class ScreenAI;
class ScreenAIPrompt;
class ScreenMagicBar;
class ScreenUsbStorage;
class DialogPowerOff;

// Main UI application class
// Manages LVGL initialization, screen routing, and event handling

class UIApp {
public:
    static UIApp& getInstance();

    // Initialize LVGL and display
    esp_err_t init();

    // Start the UI task
    esp_err_t start();

    // Set the editor core instance
    void setEditor(EditorCore* editor);

    // Show editor screen (default)
    void showEditor();

    // Show menu screen
    void showMenu();

    // Show project switcher
    void showProjectSwitcher();

    // Show new project dialog
    void showNewProject();

    // Open a project by ID. The function returns false when the project is not on the card
    // or when the card cannot be read.
    bool openProject(const std::string& id);

    // Override the open of a project. With a callback, the app saves the open document
    // first, then it calls `openProject`.
    void setProjectOpenRequestCallback(std::function<void(const std::string& id)> cb) {
        project_open_request_cb_ = std::move(cb);
    }

    // The app gets this callback after the app opens a project, also when the app itself
    // selects the project (the project of the last session). The callback runs on the UI
    // task. The app sets the save state for the new document.
    void setProjectOpenedCallback(std::function<void(const std::string& id)> cb) {
        project_opened_cb_ = std::move(cb);
    }

    // Archive a project (move its folder to the Archive folder). When the project is open,
    // the function asks the app to save the document first. The app then calls
    // `completeProjectArchive`.
    void archiveProject(const std::string& id);
    void completeProjectArchive(const std::string& id);
    void setProjectArchiveRequestCallback(std::function<void(const std::string& id)> cb) {
        project_archive_request_cb_ = std::move(cb);
    }

    // Read the open project from the card again. Call the function after USB drive mode,
    // because a computer can change the files. The function returns true when the text in
    // the editor is the text on the card. It returns false when text that is not on the
    // card stays in the memory.
    bool reloadCurrentProject();

    // Close the open project. The editor is then empty. Call the function after a format of
    // the card, or when the folder of the project is gone.
    void detachCurrentProject();

    // The card is available again, and its files can be different: the end of USB drive
    // mode, or another card after a sleep. The storage task read the project list before
    // the call. The function returns true when the text in the editor is the text on the
    // card (see `reloadCurrentProject`).
    bool handleCardAvailable();

    // The card has a new file system. Forget the open project and the project list.
    void handleStorageFormatted();

    // Show find bar
    void showFind();

    // Show export screen
    void showExport();

    // Show settings
    void showSettings();

    // Show settings with the list of one setting open (for example "keyboard_layout"). A key
    // without a list opens the settings only.
    void showSettingsFor(const char* setting_key);

    // Show help
    void showHelp();

    // Show recovery dialog
    void showRecovery();

    // Show first run tip
    void showFirstRun();

    // The project that opens at the boot: the project of the last session when its folder
    // is on the card, else the most recent project that is on the card. The result is empty
    // when the card has no project.
    static std::string pickStartupProject();

    // Show diagnostics
    void showDiagnostics();

    // Exports the diagnostics report. The storage task writes the report.
    void exportDiagnostics();

    // Show advanced settings
    void showAdvanced();

    // Show storage settings
    void showStorage();
    void showStoragePrompt();
    void setStorageFormatRequestCallback(std::function<bool()> cb) { storage_format_request_cb_ = cb; }

    // The storage screen asks the app to mount the card when the card is not mounted: the
    // card was not in the device at the boot, or the user changed the card. The mount runs
    // on the storage task. The callback returns false when it cannot start the mount. The
    // result comes with `handleStorageMountResult`.
    void setStorageMountRequestCallback(std::function<bool()> cb) { storage_mount_request_cb_ = std::move(cb); }
    void handleStorageMountResult(bool success);
    void handleStorageFormatUpdate(bool done, bool success, const std::string& status, const std::string& detail);

    // Show USB storage screen
    void showUsbStorage();
    void setUsbStorageConnected(bool connected);
    // True while the storage task mounts the card again after USB drive mode
    void setUsbStorageExiting(bool exiting);
    void setUsbStorageRequestCallback(std::function<void(bool)> cb) { usb_storage_request_cb_ = std::move(cb); }

    // The app does the export on the storage task. The callback returns false when it
    // cannot start the export. The result comes with `handleExportResult`.
    using ExportRequestCallback = std::function<bool(const std::string& project_id,
                                                     const std::string& content,
                                                     const std::string& extension)>;
    void setExportRequestCallback(ExportRequestCallback cb) { export_request_cb_ = std::move(cb); }
    void handleExportResult(bool success);

    // A command of the Export screen needs the open document on the card first: the device
    // changes its USB mode, or it writes a file. With a callback, `handleExport` gives the
    // command to the app. The app saves the document, then it calls `runExportCommand`. The
    // callback returns false when it cannot take the command; the command then runs at once.
    void setExportCommandRequestCallback(std::function<bool(const std::string& command)> cb) {
        export_command_request_cb_ = std::move(cb);
    }
    // Run a command of the Export screen. "send_to_computer" shows the instructions.
    // "sd_md" and "sd_txt" write the file on the card.
    void runExportCommand(const std::string& command);

    // The app writes the diagnostics report on the storage task
    void setLogsExportRequestCallback(std::function<bool()> cb) { logs_export_request_cb_ = std::move(cb); }

    // After the import of a ".env" file: the file shows the keys in plain text. The function
    // shows a question with two answers. "Delete" gives the command to the app through the
    // callback. The callback returns false when the command cannot start; the user then sees
    // a message. The event `ENV_FILE_DELETED` brings the result of the storage task.
    void setEnvDeleteRequestCallback(std::function<bool()> cb) { env_delete_request_cb_ = std::move(cb); }
    void askDeleteEnvFile();

    // The app saves the document now (the same path as Ctrl+S)
    void setSaveRequestCallback(std::function<void()> cb) { save_request_cb_ = std::move(cb); }

    // The app saves the document before the device enters sleep or powers off
    void setSleepRequestCallback(std::function<void()> cb) { sleep_request_cb_ = std::move(cb); }
    void setPowerOffRequestCallback(std::function<void()> cb) { power_off_request_cb_ = std::move(cb); }

    // Run a function on the UI task. Tasks that do not own LVGL use this function to change
    // the screen.
    void runOnUi(std::function<void()> fn);

    // Like `runOnUi`, but the caller waits for a free place in the queue, up to `timeout_ms`.
    // The function returns false when the queue stays full. Use it for a result that the UI
    // must receive. Do not call it from the UI task.
    bool runOnUiWaiting(std::function<void()> fn, uint32_t timeout_ms);

    // The app calls this function after `runOnUi` puts a call in the queue. The UI task
    // blocks on its event queue, so the app posts an event that wakes the task.
    void setUiCallPendingCallback(std::function<void()> cb) { ui_call_pending_cb_ = std::move(cb); }

    // Show WiFi settings
    void showWiFi();
    void showBluetooth();

    // Show backup settings
    void showBackup();

    // Show AI settings
    void showAI();

    // Show AI prompt
    void showMagicBar();
    void hideMagicBar();

    // Show power off confirmation
    void showPowerOffConfirmation();

    // Toggle HUD (F1 or Space hold)
    void toggleHUD();

    // Show toast notification
    void showToast(const char* message);

    // Update editor display
    void updateEditor();

    // Show the state of the document in the HUD, when the HUD is visible. The function does
    // not draw the text again.
    void refreshHUD();

    // Set the state of the document for the HUD: changes that are not on the card
    void setUnsavedChanges(bool unsaved) { unsaved_changes_ = unsaved; }

    // Write changed settings to the card now. Call the function before sleep, power off, and
    // USB drive mode.
    void flushSettings();

    // A touch or another input of the user. The function resets the auto-sleep timer.
    void noteUserInput();

    // A count that changes with each new input of the user. The UI task uses it to know
    // that a command is a new command, not the auto-repeat of a key.
    uint32_t getInputGeneration() const { return input_generation_; }

    // A number for the screen that is open. The number changes when the UI task opens or
    // closes a screen.
    int currentScreenId() const { return static_cast<int>(current_screen_); }

    // Input handling
    bool handleKeyEvent(const KeyEvent& event);
    bool isEditorActive() const;

    // Process queued async events (AI streaming, etc.)
    void processAsyncEvents();

    const std::string& getCurrentProjectId() const { return current_project_id_; }
    const std::string& getCurrentProjectPath() const { return current_project_path_; }
    const std::string& getCurrentProjectName() const { return current_project_name_; }
    bool usesLvglPort() const { return lvgl_port_enabled_; }
    void updateAutoOrientation();
    // Applies the policy of the WiFi: starts or stops the WiFi for a request, the schedule,
    // or the end of the work. The periodic work of the UI task calls it.
    void tickWiFiPolicy();
#if CONFIG_SCRIBE_DIM_DOZE
    // Dim and Doze: the backlight follows the time without input. The periodic work of the
    // UI task calls the function, and a touch calls it through `runOnUi`.
    void applyIdleBacklight();
    // True in Doze: the backlight is off while the level of the user is not 0.
    bool isInDoze() const;
#endif
    void setRecoveredContent(const std::string& project_id, std::string content, bool valid);
    // True while a complete text of a save that did not end waits for the decision of the
    // user. A save does not start then.
    bool isRecoveryPending() const { return !recovered_project_id_.empty(); }
    bool isRecoveryInFlight() const { return recovery_in_flight_; }
    // A save of the open project did not start because that text is on the card. The function
    // runs the recovery check. The editor has changes that are not on the card: the text on
    // the card is older, and it goes to the snapshots folder without a question. Else the
    // recovery screen comes.
    void checkCurrentProjectRecovery();
    // The storage task put the recovered text in the place of the manuscript, or it could
    // not. On a failure, the recovery screen stays: the candidates are still on the card.
    bool handleRecoveryRestored(bool ok);
    // The storage task moved the recovered text to the snapshots folder, or it could not.
    void handleRecoveryDiscarded(bool ok);
    // The app puts the decision of the user in the queue of the storage task. The callback
    // returns false when the request cannot start.
    void setRecoveryActionCallback(std::function<bool(bool restore, const std::string& project_id, std::shared_ptr<const std::string>)> cb) {
        recovery_action_cb_ = std::move(cb);
    }
    void setSaving(bool saving) { saving_ = saving; }
    bool isSaving() const { return saving_; }
    // A save of the open document failed. The warning stays in the HUD until a save of this
    // document ends well: the user sees that the text is in the memory only.
    void setSaveFailed(bool failed) { save_failed_ = failed; }
    bool isSaveFailed() const { return save_failed_; }
    bool isStorageFormatInProgress() const { return storage_format_in_progress_; }
    int getAutosaveIntervalMinutes() const { return settings_.autosave_interval; }

    // The settings that are in use
    const AppSettings& getSettings() const { return settings_; }

private:
    UIApp() : hud_visible_(false),
              editor_screen_(nullptr), menu_screen_(nullptr),
              projects_screen_(nullptr), new_project_screen_(nullptr),
              export_screen_(nullptr), settings_screen_(nullptr),
              help_screen_(nullptr), recovery_screen_(nullptr),
              first_run_screen_(nullptr), find_bar_(nullptr),
              diagnostics_screen_(nullptr), advanced_screen_(nullptr),
              storage_screen_(nullptr),
              usb_storage_screen_(nullptr),
              wifi_screen_(nullptr), backup_screen_(nullptr), ai_screen_(nullptr),
              ai_prompt_(nullptr), magic_bar_(nullptr), power_off_dialog_(nullptr) {}
    ~UIApp() = default;

    bool hud_visible_;
    bool lvgl_ready_ = false;
    bool lvgl_port_enabled_ = false;
    bool export_in_progress_ = false;
    // The number of the current "Send to Computer". A result of an earlier send has a
    // different number.
    uint32_t send_session_ = 0;
    bool recovery_select_restore_ = true;
    bool saving_ = false;
    bool unsaved_changes_ = false;
    bool save_failed_ = false;
    bool storage_format_in_progress_ = false;
    bool storage_mount_in_progress_ = false;
    bool settings_dirty_ = false;
    TickType_t settings_dirty_since_ = 0;
    uint32_t input_generation_ = 0;
    // Time of the connection that the user started, in microseconds
    int64_t wifi_connect_request_us_ = 0;
    size_t session_start_words_ = 0;
    size_t find_index_ = 0;
    std::shared_ptr<const std::string> recovered_content_;
    std::string recovered_project_id_;
    bool recovery_in_flight_ = false;
    std::function<bool(bool restore, const std::string& project_id, std::shared_ptr<const std::string>)> recovery_action_cb_;
    std::vector<EditorCore::Match> find_matches_;

    std::string current_project_id_;
    std::string current_project_path_;
    std::string current_project_name_;
    AppSettings settings_;
    // Decides when the WiFi is on. The periodic work of the UI task asks it.
    WiFiPolicy wifi_policy_;
    // The WiFi manager is on since the last tick
    bool wifi_policy_started_ = false;
    // The start that runs came from the schedule, not from a request
    bool wifi_policy_start_automatic_ = false;
    int current_orientation_ = -1;
    std::function<void(const std::string& id)> project_open_request_cb_;
    std::function<void(const std::string& id)> project_opened_cb_;
    std::function<void(const std::string& id)> project_archive_request_cb_;
    std::function<bool()> storage_format_request_cb_;
    std::function<bool()> storage_mount_request_cb_;
    std::function<void(bool)> usb_storage_request_cb_;
    ExportRequestCallback export_request_cb_;
    std::function<bool(const std::string& command)> export_command_request_cb_;
    std::function<bool()> logs_export_request_cb_;
    std::function<bool()> env_delete_request_cb_;
    std::function<void()> save_request_cb_;
    std::function<void()> sleep_request_cb_;
    std::function<void()> power_off_request_cb_;

    // Functions from other tasks that the UI task runs
    QueueHandle_t ui_call_queue_ = nullptr;
    std::function<void()> ui_call_pending_cb_;

    enum class ScreenType {
        Editor,
        Menu,
        Projects,
        NewProject,
        Export,
        Settings,
        Help,
        Recovery,
        FirstRun,
        Find,
        Diagnostics,
        Advanced,
        Storage,
        UsbStorage,
        Bluetooth,
        WiFi,
        Backup,
        AI,
        AIPrompt,
        PowerOff
    };
    ScreenType current_screen_ = ScreenType::Editor;
    EditorCore* editor_ = nullptr;

    // Screen instances
    ScreenEditor* editor_screen_;
    ScreenMenu* menu_screen_;
    ScreenProjects* projects_screen_;
    ScreenNewProject* new_project_screen_;
    ScreenExport* export_screen_;
    ScreenSettings* settings_screen_;
    ScreenHelp* help_screen_;
    ScreenRecovery* recovery_screen_;
    ScreenFirstRun* first_run_screen_;
    ScreenFind* find_bar_;
    ScreenDiagnostics* diagnostics_screen_;
    ScreenAdvanced* advanced_screen_;
    ScreenStorage* storage_screen_;
    ScreenUsbStorage* usb_storage_screen_;
    ScreenBluetooth* bluetooth_ = nullptr;
    bool keyboard_connected_ = false;
    ScreenWiFi* wifi_screen_;
    ScreenBackup* backup_screen_;
    ScreenAI* ai_screen_;
    ScreenAIPrompt* ai_prompt_;
    ScreenMagicBar* magic_bar_;
    DialogPowerOff* power_off_dialog_;
    // The dialogs of the cloud backup. They are on the top layer, above the backup screen.
    TokenInputDialog* token_dialog_ = nullptr;
    RepoConfigDialog* repo_dialog_ = nullptr;
    // The question before the backup is turned off
    ConfirmDialog* backup_confirm_dialog_ = nullptr;
    // The question about the ".env" file after the import of its keys
    ConfirmDialog* env_delete_dialog_ = nullptr;
    // The target that the user chose. The setup of the backup continues with it after the
    // dialog of the token.
    BackupProvider pending_backup_provider_ = BackupProvider::GITHUB_REPO;
    // True from the moment that the user selects a target until the setup ends
    bool backup_setup_pending_ = false;
    lv_obj_t* toast_ = nullptr;
    lv_obj_t* toast_label_ = nullptr;
    lv_timer_t* toast_timer_ = nullptr;

    // An event of the task of an AI request. The UI task deletes the event.
    struct AIEvent {
        enum class Type {
            Delta,      // A part of the text of the answer is in `text`
            Complete    // The request ended. `error` is NONE when it succeeded
        };
        Type type;
        // The number of the request that made the event
        uint32_t request_id = 0;
        std::string text;
        AIError error = AIError::NONE;
    };

    // The queue holds the events of one request. It is long, so that a busy UI task does not
    // lose a part of the answer.
    QueueHandle_t ai_event_queue_ = nullptr;
    // The number of the AI request that the UI task accepts, and the rule of its time limit
    // (`ai_request.h`). Only the UI task changes it.
    ai_request::State ai_request_;

    struct WiFiEvent;

    QueueHandle_t wifi_event_queue_ = nullptr;

    // Helper methods
    void createProject(const std::string& name);
    void ensureProjectOpen();
    // The editor has text that has no project, and the card is available: make a project
    // for the text. The app then saves the text.
    void ensureProjectForLooseText();
    // Make the first project when the device has no project and the user starts to type
    void ensureFirstProject();
    // Give the new project a name that no other project has
    std::string uniqueProjectName() const;
    void refreshProjectList();
    // Read the project and load the manuscript. The function does not change the screen.
    bool openProjectInternal(const std::string& id);
    void handleExport(const std::string& type);
    // Write the open document to the exports folder. The storage task does the write.
    void exportToCard(const char* extension);
    void startSendToComputer();
    // Stop the send and go back to the list. The user pressed Esc or touched **Stop**.
    void cancelSendToComputer();
    // The send task reported the result of "Send to Computer". Runs on the UI task.
    void handleSendResult(uint32_t session, const SendResult& result);
    // The send task reported how many characters it typed. Runs on the UI task.
    void updateSendProgress(uint32_t session, size_t sent, size_t total);
    void handleRecovery(bool restore);
    // Put the decision of the user in the queue of the storage task. The function returns
    // false when the request cannot start; the recovery screen stays then.
    bool requestRecoveryAction(bool restore);
    // Set the changed settings for the card. The write comes 1 second after the last change.
    void markSettingsDirty();
    void showAIPrompt();
    void hideAIPrompt();
    void submitAIPrompt();
    ai_context::Scope ai_scope_ = ai_context::Scope::Prompt;
    void changeAIScope(bool first);
    // `input` goes to the request without a copy.
    void startAIPromptRequest(std::string input);
    void invalidateAISuggestion();
    // Put an event of an AI request in the queue of the UI task. Any task can call the
    // function. It deletes the event when the request is not valid anymore.
    void enqueueAIEvent(uint32_t request_id, AIEvent* event);
    // Stop the AI request that runs, and discard its events. Runs on the UI task.
    void cancelAIRequest();
    void clearAIEventQueue();
    void enqueueWiFiEvent(WiFiEvent* event);
    // Set the Wi-Fi screen from the state of the Wi-Fi manager
    void updateWiFiScreen();
    // Show the state of the backup on the backup screen
    void updateBackupScreen();
    // The keys of the backup screen
    void handleBackupKeyEvent(const KeyEvent& event);
    // Put the text of the open document in the queue of the backup. Only the UI task calls the
    // function: it reads the text of the editor.
    //  - ESP_ERR_INVALID_STATE: no project is open, or the backup is off or has no target.
    //  - ESP_ERR_INVALID_SIZE: the text is too large for a backup.
    //  - ESP_ERR_NO_MEM: the device has no memory for a copy of the text.
    esp_err_t queueCurrentDocumentForBackup();
    // Set the target and the switch of the backup from the settings
    void applyBackupSettings();
    // The user selected a target on the backup screen. The backup needs a token first.
    void configureBackup(BackupProvider provider);
    // Open the dialog for a new GitHub token
    void promptForBackupToken();
    // A token is present. Continue the setup with the dialog of the repository, or with a Gist.
    void finishBackupConfiguration();
    // "Sync now": the upload starts without the quiet period
    void syncBackupNow();
    // The user selected the switch of the backup. A question comes before the backup is off.
    void toggleBackupEnabled();
    void setBackupEnabled(bool enabled);
    // A dialog of the backup is open, or the question about the ".env" file: it gets each key
    bool dialogVisible() const;
    void handleDialogKey(const KeyEvent& event);
    // "Delete" of the question about the ".env" file. The storage task removes the file.
    void deleteEnvFile();
    // Close the dialogs of the backup
    void closeBackupDialogs();
    // The Wi-Fi manager reported a change of the connection. Runs on the UI task.
    void handleWiFiStatus(bool connected, const std::string& ssid);
    void handlePowerOffConfirm();
    void handlePowerOffCancel();
    void updateHUD();
    void updateFindMatches();
    void jumpToFindMatch(int direction);
    void adjustBrightness(int delta);
    // Write the level of the backlight. Each write of the backlight of this class goes
    // through this function.
    void writeBacklight(int percent);
#if CONFIG_SCRIBE_DIM_DOZE
    // The last level that `writeBacklight` wrote
    int backlight_level_ = 50;
#endif
    void showToastInternal(const char* message, uint32_t duration_ms);
    // A screen changed one setting: the new value goes in the settings, then the settings are
    // dirty and they apply.
    void changeSetting(const std::string& setting, int value, bool absolute, const std::string& value_str);
    void applySettings();
    void applyDisplayOrientation();
};
