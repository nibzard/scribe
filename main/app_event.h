#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <cstdint>
#include <string>
#include "key_event.h"
#include "env_importer.h"  // EnvImportOutcome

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

// The text of a format status, when the storage task could make it. The outcome is also in
// `int_param` (`formatStatusParam` in storage_request.h), thus the UI task can end the format
// when this payload is null.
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

// ---- The functions that put an event in the queue -----------------------------------------
// The definitions are in `app_event.cpp`. The UI task is the only reader of the queue.

// Put an event in the queue of the UI task. The function does not wait. Call it from a
// callback, or from a task that must not wait for the UI task.
void postEvent(EventType type, int int_param = 0, uint32_t param2 = 0, uint64_t u64_param = 0);

// Put an event in the queue that only wakes the UI task. The UI task runs its periodic
// work and the calls of `runOnUi` after each event, so the event needs no data. A full
// queue drops the event without a log line: the next tick comes at once, and a queued
// call runs at the next event.
void postWakeEvent(EventType type);

// Like `postEvent`, but the function waits for a free place. The UI task must receive the
// result. Call it from the storage task only: the UI task never waits for the storage task.
void postResultEvent(EventType type, int int_param = 0, uint32_t param2 = 0,
                     uint64_t u64_param = 0);

// An event with a `std::string` for the UI task. The UI task deletes the string. The
// function returns false when the queue is full and it drops the event.
bool postStringEvent(EventType type, const std::string& value);

// Take the `std::string` of an event and delete it.
bool takeStringParam(const Event& event, std::string& out);
