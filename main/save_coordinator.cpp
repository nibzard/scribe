// ABOUTME: The decisions of the save logic of the app: when a save starts, what a command
// ABOUTME: that waits for a save does, and what a save result means. Pure logic, no I/O.

#include "save_coordinator.h"

void SaveCoordinator::setTiming(uint32_t repeat_window, uint32_t retry) {
    repeat_window_ = repeat_window;
    retry_ = retry;
}

void SaveCoordinator::clearForced() {
    forced_ = SaveCommand::None;
    forced_param_.clear();
}

bool SaveCoordinator::autosaveDue(uint32_t now) const {
    // The tick counter wraps. The difference of the two times is correct across the wrap.
    return static_cast<int32_t>(now - (last_edit_time_ + autosave_delay_)) >= 0;
}

void SaveCoordinator::documentOnCard(uint64_t revision, uint32_t now) {
    last_saved_revision_ = revision;
    last_seen_revision_ = revision;
    // The results of the saves of the earlier document have no effect
    ++generation_;
    inflight_saves_ = 0;
    clearPending();
    clearForced();
    failed_ = SaveCommand::None;
    failed_param_.clear();
    last_edit_time_ = now;
}

bool SaveCoordinator::textChanged(uint64_t revision, uint32_t now) {
    if (revision == last_seen_revision_) {
        return false;
    }
    last_seen_revision_ = revision;
    last_edit_time_ = now;
    return true;
}

bool SaveCoordinator::isDirty(uint64_t revision, bool has_project, size_t loose_text_length) const {
    if (revision != last_saved_revision_) {
        return true;
    }
    return !has_project && loose_text_length > 0;
}

SaveStep SaveCoordinator::userSave(bool storage_ready) {
    if (!storage_ready) {
        // The app tells the user. The autosave writes the text when the card is ready.
        return SaveStep::Nothing;
    }
    return SaveStep::QueueSave;
}

SaveStep SaveCoordinator::autosave(bool storage_ready, bool dirty, uint32_t now) {
    if (!dirty || inflight_saves_ > 0 || !autosaveDue(now)) {
        return SaveStep::Nothing;
    }
    if (!storage_ready) {
        // The save can start later, for example when the card is available again. The next
        // attempt comes after the retry time.
        last_edit_time_ = now - (autosave_delay_ - retry_);
        return SaveStep::RetrySaveLater;
    }
    return SaveStep::QueueSave;
}

SaveStep SaveCoordinator::command(SaveCommand action, const std::string& param, bool storage_ready,
                                  bool dirty, bool has_project, uint32_t input_generation,
                                  uint32_t now) {
    // The save before this command failed a short time ago, and the user repeats the
    // command. The command goes on without the save.
    if (forced_ == action && forced_param_ == param && input_generation != forced_generation_ &&
        static_cast<int32_t>(now - forced_at_) < static_cast<int32_t>(repeat_window_)) {
        clearForced();
        clearPending();
        return SaveStep::RunCommand;
    }

    if (dirty && has_project) {
        // The text must be on the card before the command runs
        pending_ = action;
        pending_param_ = param;
        if (inflight_saves_ == 0) {
            if (!storage_ready) {
                clearPending();
                failed_ = action;
                failed_param_ = param;
                return SaveStep::CommandFailed;
            }
            return SaveStep::QueueSave;
        }
        // A save is in progress. Its result starts the command.
        return SaveStep::Nothing;
    }

    if (inflight_saves_ > 0) {
        // A save is in progress. Its result starts the command.
        pending_ = action;
        pending_param_ = param;
        return SaveStep::Nothing;
    }

    if (dirty && action == SaveCommand::PowerOff) {
        // The text has no project. It cannot go to the card, and it is lost at power off.
        forced_ = action;
        forced_param_ = param;
        forced_at_ = now;
        forced_generation_ = input_generation;
        failed_ = action;
        failed_param_ = param;
        return SaveStep::CommandFailed;
    }

    // The text is on the card, or the command keeps the text in the memory
    clearPending();
    return SaveStep::RunCommand;
}

void SaveCoordinator::saveQueued(bool user_requested) {
    (void)user_requested;
    ++inflight_saves_;
}

SaveStep SaveCoordinator::saveNotQueued(bool user_requested, uint32_t now) {
    if (user_requested && pending_ != SaveCommand::None) {
        // The save before the command could not start. The command does not run.
        failed_ = pending_;
        failed_param_ = pending_param_;
        clearPending();
        return SaveStep::CommandFailed;
    }
    if (!user_requested) {
        // The autosave tries again after a short time
        last_edit_time_ = now - (autosave_delay_ - retry_);
        return SaveStep::RetrySaveLater;
    }
    // A save at the request of the user: the app tells the user
    return SaveStep::Nothing;
}

SaveResult SaveCoordinator::saveResult(uint32_t generation, bool success, bool user_requested,
                                       uint64_t revision, uint64_t editor_revision, uint32_t now) {
    SaveResult result;
    if (generation != generation_) {
        // The save wrote a document that the editor does not show anymore
        result.ignored = true;
        return result;
    }

    if (inflight_saves_ > 0) {
        --inflight_saves_;
    }
    if (success && revision > last_saved_revision_) {
        last_saved_revision_ = revision;
    }

    if (!success) {
        // The autosave tries again after a short time
        last_edit_time_ = now - (autosave_delay_ - retry_);
        if (pending_ != SaveCommand::None) {
            failed_ = pending_;
            failed_param_ = pending_param_;
            clearPending();
            result.step = SaveStep::CommandFailed;
        }
        return result;
    }

    // Compare after recording the completed snapshot. The pre-completion dirty
    // flag also includes edits already present in this save.
    const bool dirty = editor_revision != last_saved_revision_;
    if (user_requested && pending_ == SaveCommand::None && !dirty) {
        result.show_saved_toast = true;
    }

    if (pending_ != SaveCommand::None && inflight_saves_ == 0) {
        if (dirty) {
            // The user typed during the save. The new text goes to the card first.
            result.step = SaveStep::QueueSave;
            return result;
        }
        result.step = SaveStep::RunCommand;
        result.command = pending_;
        result.param = pending_param_;
        clearPending();
    }
    return result;
}

CommandFailure SaveCoordinator::takeCommandFailure(uint32_t input_generation, uint32_t now) {
    CommandFailure failure;
    failure.command = failed_;
    failure.param = failed_param_;
    switch (failed_) {
        case SaveCommand::Sleep:
            // Light sleep keeps the memory. The text is still in the editor after the wake,
            // and the next save writes it.
            failure.run_now = true;
            break;
        case SaveCommand::EnterUsbStorage:
            // USB drive mode needs the card. The text stays in the editor.
            failure.write_error = true;
            break;
        case SaveCommand::None:
            break;
        default:
            // The user can repeat the command. The repeat goes on without the save.
            failure.arm_repeat = true;
            forced_ = failed_;
            forced_param_ = failed_param_;
            forced_at_ = now;
            forced_generation_ = input_generation;
            break;
    }
    failed_ = SaveCommand::None;
    failed_param_.clear();
    return failure;
}
