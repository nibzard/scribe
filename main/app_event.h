#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <cstdint>
#include <string>
#include "key_event.h"

// Event types for the communication between tasks. The UI task is the only reader of the
// queue.
enum class EventType : uint8_t {
    KEY_EVENT,          // Keyboard input
    MENU_OPEN,          // Open the Esc menu
    HUD_TOGGLE,         // Toggle the HUD (Space hold)
    SAVE_REQUEST,       // Save now (Ctrl+S, or text that must go to the card)
    PROJECT_SWITCH,     // Open a project after a save. `data` is a `std::string` with the id
    PROJECT_ARCHIVE,    // Archive a project after a save. `data` is a `std::string` with the id
    SLEEP_ENTER,        // Enter sleep after a save
    POWER_OFF,          // Power off after a save
    POWER_OFF_EXECUTE,  // The storage task wrote the files and released the card
    // Run a command of the Export screen after a save. `data` is a `std::string` with the
    // command: "send_to_computer", "sd_md", or "sd_txt"
    EXPORT_COMMAND,

    // A save ended. `int_param`: bit 0 = success, bit 1 = the user asked for the save.
    // `param2` is the generation of the document. `u64_param` is the revision of the text
    // that the save wrote.
    STORAGE_SAVE_DONE,
    // A save did not start: a complete text of a save that did not end is on the card, and
    // the user did not decide. `param2` is the generation of the save. The UI task shows the
    // recovery screen for the open project.
    STORAGE_RECOVERY_PENDING,
    // The storage task put the recovered text in the place of the manuscript, or it could
    // not. `int_param`: 1 = the recovered text is the manuscript now. On a failure, the
    // candidates are still on the card and the user can repeat the restore.
    STORAGE_RECOVERY_RESTORED,
    // The storage task moved the recovered text to the snapshots folder, or it could not.
    // `int_param`: 1 = the text is in the snapshots folder.
    STORAGE_RECOVERY_DISCARDED,
    STORAGE_MOUNT_RESULT,   // A mount that the user requested ended. `int_param`: 1 = mounted
    STORAGE_FORMAT_STATUS,  // Format progress. `data` is a `StorageFormatStatus`
    EXPORT_DONE,            // The export to the SD card ended. `int_param`: 1 = success
    LOGS_EXPORT_DONE,       // The diagnostics report is on the card. `int_param`: 1 = success

    USB_STORAGE_REQUEST,    // Enter or exit USB drive mode. `int_param`: 1 = enter
    USB_STORAGE_STATUS,     // A computer connected or disconnected. `int_param`: 1 = connected
    USB_STORAGE_ENTERED,    // USB drive mode started. `int_param`: 1 = success
    // USB drive mode ended and the storage task mounted the card again.
    // `int_param`: 1 = the firmware can use the card. `param2`: an `EnvImportOutcome`.
    USB_STORAGE_EXITED,
    // The storage task removed the ".env" file from the card. `int_param`: 1 = the file is gone
    ENV_FILE_DELETED,

    // The storage task checked the card after a sleep. `int_param`: 0 = the card is fine,
    // 1 = the card was mounted again, 2 = the firmware cannot use the card
    CARD_CHECK_RESULT,
    BATTERY_LOW,        // Low battery warning

    // The periodic timer of the UI task fired. The UI task does its periodic work.
    UI_TICK,
    // A function that `UIApp::runOnUi` queued is waiting. The UI task runs it.
    UI_CALL,
};

// Result of the read of a ".env" file after USB drive mode
enum class EnvImportOutcome : uint32_t {
    NotFound = 0,
    Imported,       // Each supported key of the file is in the secure storage
    ImportedPartly, // A key is in the storage, and a key is not valid. The file must stay
    Empty,          // The file has no supported key
    NoKeyValid,     // The file has supported keys, and no key is valid
    Error,          // The function could not open the file
};

struct StorageFormatStatus {
    bool done = false;
    bool success = false;
    std::string status;
    std::string detail;
};

struct Event {
    EventType type;
    KeyEvent key_event{};
    void* data = nullptr;   // A heap object for this event type. The UI task deletes it.
    int int_param = 0;
    uint32_t param2 = 0;
    uint64_t u64_param = 0;
};

// Global queue handle (set in app_main)
extern QueueHandle_t g_event_queue;
