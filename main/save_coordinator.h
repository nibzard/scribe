#pragma once

// ABOUTME: The decisions of the save logic of the app: when a save starts, what a command
// ABOUTME: that waits for a save does, and what a save result means. Pure logic, no I/O.

#include <cstddef>
#include <cstdint>
#include <string>

// A command of the user that must wait until the open document is on the card
enum class SaveCommand : uint8_t {
    None,
    OpenProject,
    ArchiveProject,
    ExportCommand,
    EnterUsbStorage,
    Sleep,
    PowerOff
};

// What the app does after a decision of the coordinator
enum class SaveStep : uint8_t {
    Nothing,
    // Put a save in the queue, then call `saveQueued` or `saveNotQueued`
    QueueSave,
    // Run the command of the result now
    RunCommand,
    // The save before a command did not end well. The result says what the command does.
    CommandFailed,
    // A save cannot start now. The coordinator set the next attempt `retry` ticks later.
    RetrySaveLater,
};

// What a command does after the save before it failed
struct CommandFailure {
    // The command that waited for the save
    SaveCommand command = SaveCommand::None;
    std::string param;
    // The command keeps the text in the memory (sleep): it runs now
    bool run_now = false;
    // The user can repeat the command within the window, and it runs without the save
    bool arm_repeat = false;
    // The text stays in the memory and the command does not run: tell the user that the
    // write failed. Else the unsaved warning comes.
    bool write_error = false;
};

// The decision after the storage task reported a save
struct SaveResult {
    // The save wrote a document that the editor does not show anymore
    bool ignored = false;
    // A save at the request of the user ended, and nothing else waits: say "Saved"
    bool show_saved_toast = false;
    SaveStep step = SaveStep::Nothing;
    SaveCommand command = SaveCommand::None;
    std::string param;
    CommandFailure failure;
};

// The state of the saves of the open document. Only the UI task uses it. The app reports
// what happened and does what the returned step says.
//
// Every save carries the generation of the document. A result of an earlier generation is
// ignored, thus a stale result cannot clear the unsaved flag of a newer document.
class SaveCoordinator {
public:
    // The durations in ticks of the FreeRTOS tick counter
    void setTiming(uint32_t repeat_window, uint32_t retry);
    void setAutosaveDelay(uint32_t ticks) { autosave_delay_ = ticks; }

    // The document in the editor is the document on the card: a project opened, a format
    // ended, a restore ended. Results of earlier saves have no effect from here.
    void documentOnCard(uint64_t revision, uint32_t now);

    // The periodic work saw a revision. Returns true when the revision is new.
    bool textChanged(uint64_t revision, uint32_t now);

    // The text in the editor is not the text on the card. Text without a project is never
    // on the card.
    bool isDirty(uint64_t revision, bool has_project, size_t loose_text_length) const;

    // Ctrl+S. `storage_ready` is true when a save can start now (a project is open, the card
    // is there, no recovery waits).
    SaveStep userSave(bool storage_ready);

    // The periodic autosave.
    SaveStep autosave(bool storage_ready, bool dirty, uint32_t now);

    // A command that needs the open document on the card. `input_generation` changes with
    // every new input of the user; it tells a repeat of the user from the first command.
    SaveStep command(SaveCommand action, const std::string& param, bool storage_ready,
                     bool dirty, bool has_project, uint32_t input_generation, uint32_t now);

    // The app put the save in the queue of the storage task.
    void saveQueued(bool user_requested);

    // The app could not put the save in the queue (the queue is full, no memory). A save
    // before a command fails the command; an autosave tries again later.
    SaveStep saveNotQueued(bool user_requested, uint32_t now);

    // The storage task reported a save.
    SaveResult saveResult(uint32_t generation, bool success, bool user_requested,
                          uint64_t revision, uint64_t editor_revision, uint32_t now);

    // The command failed after the save. The coordinator arms the repeat window when the
    // command needs it, and forgets the command.
    CommandFailure takeCommandFailure(uint32_t input_generation, uint32_t now);

    bool hasPendingCommand() const { return pending_ != SaveCommand::None; }
    SaveCommand pendingCommand() const { return pending_; }
    const std::string& pendingParam() const { return pending_param_; }
    void clearPending() { pending_ = SaveCommand::None; pending_param_.clear(); }
    bool isSaving() const { return inflight_saves_ > 0; }
    uint32_t generation() const { return generation_; }
    uint64_t savedRevision() const { return last_saved_revision_; }

private:
    void clearForced();
    bool autosaveDue(uint32_t now) const;

    uint64_t last_saved_revision_ = 0;
    uint64_t last_seen_revision_ = 0;
    int inflight_saves_ = 0;
    uint32_t generation_ = 0;

    SaveCommand pending_ = SaveCommand::None;
    std::string pending_param_;

    // The command whose save failed a short time ago. The same command a second time runs
    // without the save.
    SaveCommand forced_ = SaveCommand::None;
    std::string forced_param_;
    uint32_t forced_at_ = 0;
    uint32_t forced_generation_ = 0;

    uint32_t last_edit_time_ = 0;
    uint32_t autosave_delay_ = 0;
    uint32_t repeat_window_ = 0;
    uint32_t retry_ = 0;

    // The command of the last CommandFailed decision, for `takeCommandFailure`
    SaveCommand failed_ = SaveCommand::None;
    std::string failed_param_;
};
