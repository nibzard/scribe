// ABOUTME: Host tests for the save coordinator: the decisions of the save logic of the app.
// ABOUTME: Each test plays the inputs of the app with a full queue, a stale result, or edits during a save.

#include <unity.h>
#include "save_coordinator.h"

#include <string>

static const uint32_t kDelay = 100;    // the autosave delay in ticks
static const uint32_t kRetry = 10;     // the retry after a failed save
static const uint32_t kWindow = 1000;  // the window of a repeated command
static const bool kReady = true;
static const bool kDirty = true;
static const bool kProject = true;

void setUp() {}
void tearDown() {}

static SaveCoordinator ready() {
    SaveCoordinator saves;
    saves.setTiming(kWindow, kRetry);
    saves.setAutosaveDelay(kDelay);
    saves.documentOnCard(1, 0);
    return saves;
}

void test_a_user_save_starts_when_the_storage_is_ready() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.userSave(kReady));
    TEST_ASSERT_FALSE(saves.isSaving());
    saves.saveQueued(true);
    TEST_ASSERT_TRUE(saves.isSaving());
    const SaveResult result = saves.saveResult(saves.generation(), true, true, 2, false, 0);
    TEST_ASSERT_FALSE(result.ignored);
    TEST_ASSERT_TRUE(result.show_saved_toast);
    TEST_ASSERT_FALSE(saves.isSaving());
    TEST_ASSERT_EQUAL(SaveStep::Nothing, result.step);
}

void test_a_user_save_does_nothing_when_the_storage_is_not_ready() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_EQUAL(SaveStep::Nothing, saves.userSave(false));
    // The app could not put the save in the queue: it tells the user, nothing stays busy
    TEST_ASSERT_EQUAL(SaveStep::Nothing, saves.saveNotQueued(true, 0));
    TEST_ASSERT_FALSE(saves.isSaving());
    TEST_ASSERT_FALSE(saves.hasPendingCommand());
}

void test_a_command_waits_for_its_save_and_runs_once() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.command(SaveCommand::ExportCommand, "sd_md", kReady, kDirty, kProject, 1, 0));
    TEST_ASSERT_TRUE(saves.hasPendingCommand());
    saves.saveQueued(true);
    const SaveResult result = saves.saveResult(saves.generation(), true, true, 2, false, 0);
    TEST_ASSERT_EQUAL(SaveStep::RunCommand, result.step);
    TEST_ASSERT_EQUAL(SaveCommand::ExportCommand, result.command);
    TEST_ASSERT_EQUAL_STRING("sd_md", result.param.c_str());
    TEST_ASSERT_FALSE(saves.hasPendingCommand());
    TEST_ASSERT_FALSE(result.show_saved_toast);  // the command is the outcome, not a toast
}

// The queue of the storage task is full. The command fails, and the user hears it. The same
// command a second time within the window runs without the save.
void test_a_command_fails_visibly_when_the_save_cannot_queue() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.command(SaveCommand::OpenProject, "p_a", kReady, kDirty, kProject, 1, 0));
    TEST_ASSERT_EQUAL(SaveStep::CommandFailed, saves.saveNotQueued(true, 0));
    TEST_ASSERT_FALSE(saves.hasPendingCommand());
    TEST_ASSERT_FALSE(saves.isSaving());
    const CommandFailure failure = saves.takeCommandFailure(1, 0);
    TEST_ASSERT_EQUAL(SaveCommand::OpenProject, failure.command);
    TEST_ASSERT_EQUAL_STRING("p_a", failure.param.c_str());
    TEST_ASSERT_FALSE(failure.run_now);
    TEST_ASSERT_FALSE(failure.write_error);
    TEST_ASSERT_TRUE(failure.arm_repeat);

    // The same command again: a new input from the user, within the window
    TEST_ASSERT_EQUAL(SaveStep::RunCommand, saves.command(SaveCommand::OpenProject, "p_a", kReady, kDirty, kProject, 2, 5));
    // After the window, the command waits for the save again
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.command(SaveCommand::OpenProject, "p_a", kReady, kDirty, kProject, 3, kWindow + 1));
}

// A result of an earlier document has no effect: it cannot clear the unsaved flag of the
// document that the editor shows now.
void test_a_stale_result_cannot_clear_a_newer_document() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.userSave(kReady));
    saves.saveQueued(true);
    const uint32_t old_generation = saves.generation();

    // The user opens another project while the save runs
    saves.documentOnCard(50, 1);
    TEST_ASSERT_TRUE(saves.generation() != old_generation);
    TEST_ASSERT_FALSE(saves.isSaving());
    TEST_ASSERT_TRUE(saves.isDirty(51, kProject, 0));
    const SaveResult stale = saves.saveResult(old_generation, true, true, 99, false, 2);
    TEST_ASSERT_TRUE(stale.ignored);
    TEST_ASSERT_EQUAL(SaveStep::Nothing, stale.step);
    TEST_ASSERT_EQUAL(50, saves.savedRevision());
    TEST_ASSERT_TRUE(saves.isDirty(51, kProject, 0));
}

// The user typed during the save. The command waits for the new text.
void test_edits_during_a_save_make_the_command_wait_for_a_second_save() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.command(SaveCommand::ArchiveProject, "p_b", kReady, kDirty, kProject, 1, 0));
    saves.saveQueued(true);
    const SaveResult first = saves.saveResult(saves.generation(), true, true, 2, true, 0);
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, first.step);
    TEST_ASSERT_TRUE(saves.hasPendingCommand());
    saves.saveQueued(true);
    const SaveResult second = saves.saveResult(saves.generation(), true, true, 3, false, 0);
    TEST_ASSERT_EQUAL(SaveStep::RunCommand, second.step);
    TEST_ASSERT_EQUAL(SaveCommand::ArchiveProject, second.command);
    TEST_ASSERT_FALSE(saves.isSaving());
}

// The second save of a waiting command cannot start (the queue is full). The command fails.
void test_a_command_fails_when_its_second_save_cannot_queue() {
    SaveCoordinator saves = ready();
    saves.command(SaveCommand::ExportCommand, "sd_md", kReady, kDirty, kProject, 1, 0);
    saves.saveQueued(true);
    saves.saveResult(saves.generation(), true, true, 2, true, 0);  // typed during the save
    TEST_ASSERT_EQUAL(SaveStep::CommandFailed, saves.saveNotQueued(true, 0));
    TEST_ASSERT_FALSE(saves.hasPendingCommand());
    TEST_ASSERT_EQUAL(SaveCommand::ExportCommand, saves.takeCommandFailure(1, 0).command);
}

// A command while a save is in flight waits for that save. Nothing stays busy.
void test_a_command_waits_for_the_save_in_flight() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.userSave(kReady));
    saves.saveQueued(true);
    TEST_ASSERT_EQUAL(SaveStep::Nothing, saves.command(SaveCommand::Sleep, "", kReady, kDirty, kProject, 1, 0));
    TEST_ASSERT_TRUE(saves.hasPendingCommand());
    const SaveResult result = saves.saveResult(saves.generation(), true, true, 2, false, 0);
    TEST_ASSERT_EQUAL(SaveStep::RunCommand, result.step);
    TEST_ASSERT_EQUAL(SaveCommand::Sleep, result.command);
    TEST_ASSERT_FALSE(result.show_saved_toast);
    TEST_ASSERT_FALSE(saves.isSaving());
}

// A newer command takes the place of the one that waits. The first command has one outcome:
// it does not run.
void test_a_newer_command_takes_the_place_of_the_waiting_one() {
    SaveCoordinator saves = ready();
    saves.command(SaveCommand::OpenProject, "p_a", kReady, kDirty, kProject, 1, 0);
    saves.saveQueued(true);
    saves.command(SaveCommand::ArchiveProject, "p_b", kReady, kDirty, kProject, 2, 0);
    TEST_ASSERT_EQUAL(SaveCommand::ArchiveProject, saves.pendingCommand());
    const SaveResult result = saves.saveResult(saves.generation(), true, true, 2, false, 0);
    TEST_ASSERT_EQUAL(SaveCommand::ArchiveProject, result.command);
}

// The save before a command failed. Sleep keeps the text in the memory, thus sleep runs.
void test_sleep_runs_after_a_failed_save() {
    SaveCoordinator saves = ready();
    saves.command(SaveCommand::Sleep, "", kReady, kDirty, kProject, 1, 0);
    saves.saveQueued(true);
    const SaveResult result = saves.saveResult(saves.generation(), false, true, 2, true, 0);
    TEST_ASSERT_EQUAL(SaveStep::CommandFailed, result.step);
    const CommandFailure failure = saves.takeCommandFailure(1, 0);
    TEST_ASSERT_EQUAL(SaveCommand::Sleep, failure.command);
    TEST_ASSERT_TRUE(failure.run_now);
    TEST_ASSERT_FALSE(failure.arm_repeat);
    // A second call has nothing to report
    TEST_ASSERT_EQUAL(SaveCommand::None, saves.takeCommandFailure(1, 0).command);
}

// USB drive mode needs the card. The command does not run, and the user hears that the
// write failed.
void test_usb_storage_does_not_run_after_a_failed_save() {
    SaveCoordinator saves = ready();
    saves.command(SaveCommand::EnterUsbStorage, "", kReady, kDirty, kProject, 1, 0);
    saves.saveQueued(true);
    TEST_ASSERT_EQUAL(SaveStep::CommandFailed, saves.saveResult(saves.generation(), false, true, 2, true, 0).step);
    const CommandFailure failure = saves.takeCommandFailure(1, 0);
    TEST_ASSERT_FALSE(failure.run_now);
    TEST_ASSERT_TRUE(failure.write_error);
    TEST_ASSERT_FALSE(failure.arm_repeat);
    // The repeat does not run without the save
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.command(SaveCommand::EnterUsbStorage, "", kReady, kDirty, kProject, 2, 5));
}

// Power off with text that has no project: the text is lost at power off. The user hears
// the unsaved warning, and a repeat within the window goes on.
void test_power_off_with_loose_text_warns_and_takes_the_repeat() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_EQUAL(SaveStep::CommandFailed, saves.command(SaveCommand::PowerOff, "", kReady, true, false, 1, 0));
    const CommandFailure failure = saves.takeCommandFailure(1, 0);
    TEST_ASSERT_EQUAL(SaveCommand::PowerOff, failure.command);
    TEST_ASSERT_FALSE(failure.run_now);
    TEST_ASSERT_FALSE(failure.write_error);
    TEST_ASSERT_TRUE(failure.arm_repeat);
    TEST_ASSERT_EQUAL(SaveStep::RunCommand, saves.command(SaveCommand::PowerOff, "", kReady, true, false, 2, 5));
}

// A clean document runs the command at once.
void test_a_clean_document_runs_the_command_at_once() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_EQUAL(SaveStep::RunCommand, saves.command(SaveCommand::Sleep, "", kReady, false, kProject, 1, 0));
    TEST_ASSERT_FALSE(saves.hasPendingCommand());
    TEST_ASSERT_FALSE(saves.isSaving());
}

// The autosave starts when the time without input passed and the text is dirty.
void test_the_autosave_starts_after_the_delay() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_TRUE(saves.textChanged(2, 5));  // the user typed at tick 5
    TEST_ASSERT_FALSE(saves.textChanged(2, 9));
    TEST_ASSERT_EQUAL(SaveStep::Nothing, saves.autosave(kReady, kDirty, 5 + kDelay - 1));
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.autosave(kReady, kDirty, 5 + kDelay));
    // Not dirty: no save
    TEST_ASSERT_EQUAL(SaveStep::Nothing, saves.autosave(kReady, false, 5 + kDelay));
    // A save is in flight: no second save
    saves.saveQueued(false);
    TEST_ASSERT_EQUAL(SaveStep::Nothing, saves.autosave(kReady, kDirty, 5 + kDelay));
}

// The card is not ready, or the queue is full: the autosave tries again after a short time.
void test_the_autosave_retries_after_a_short_time() {
    SaveCoordinator saves = ready();
    saves.textChanged(2, 0);
    TEST_ASSERT_EQUAL(SaveStep::RetrySaveLater, saves.autosave(false, kDirty, kDelay));
    TEST_ASSERT_EQUAL(SaveStep::Nothing, saves.autosave(kReady, kDirty, kDelay + kRetry - 1));
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.autosave(kReady, kDirty, kDelay + kRetry));
    // The queue is full
    TEST_ASSERT_EQUAL(SaveStep::RetrySaveLater, saves.saveNotQueued(false, kDelay + kRetry));
    TEST_ASSERT_EQUAL(SaveStep::Nothing, saves.autosave(kReady, kDirty, kDelay + 2 * kRetry - 1));
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.autosave(kReady, kDirty, kDelay + 2 * kRetry));
}

// A failed save makes the autosave try again after a short time.
void test_a_failed_save_brings_the_autosave_back_soon() {
    SaveCoordinator saves = ready();
    saves.textChanged(2, 0);
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.autosave(kReady, kDirty, kDelay));
    saves.saveQueued(false);
    const SaveResult result = saves.saveResult(saves.generation(), false, false, 2, true, kDelay);
    TEST_ASSERT_EQUAL(SaveStep::Nothing, result.step);
    TEST_ASSERT_FALSE(result.show_saved_toast);
    TEST_ASSERT_TRUE(saves.isDirty(2, kProject, 0));
    TEST_ASSERT_EQUAL(SaveStep::Nothing, saves.autosave(kReady, kDirty, kDelay + kRetry - 1));
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.autosave(kReady, kDirty, kDelay + kRetry));
}

// The saved toast comes for a save at the request of the user when no command waits and
// the text is on the card.
void test_the_saved_toast_comes_once() {
    SaveCoordinator saves = ready();
    saves.userSave(kReady);
    saves.saveQueued(true);
    // The user typed during the save: the text is not on the card, no toast
    TEST_ASSERT_FALSE(saves.saveResult(saves.generation(), true, true, 2, true, 0).show_saved_toast);
    saves.userSave(kReady);
    saves.saveQueued(true);
    // An autosave does not bring the toast
    TEST_ASSERT_FALSE(saves.saveResult(saves.generation(), true, false, 3, false, 0).show_saved_toast);
    saves.userSave(kReady);
    saves.saveQueued(true);
    TEST_ASSERT_TRUE(saves.saveResult(saves.generation(), true, true, 4, false, 0).show_saved_toast);
}

// The tick counter wraps: a due time near the wrap is still due.
void test_the_tick_counter_wrap_is_safe() {
    SaveCoordinator saves = ready();
    const uint32_t now = 0xFFFFFFF0u;
    saves.documentOnCard(1, now);
    saves.textChanged(2, now);
    TEST_ASSERT_EQUAL(SaveStep::Nothing, saves.autosave(kReady, kDirty, now + kDelay - 1));
    TEST_ASSERT_EQUAL(SaveStep::QueueSave, saves.autosave(kReady, kDirty, now + kDelay));
}

// Text without a project is never on the card: the document is dirty until a project opens.
void test_text_without_a_project_is_never_on_the_card() {
    SaveCoordinator saves = ready();
    TEST_ASSERT_FALSE(saves.isDirty(1, true, 0));
    TEST_ASSERT_TRUE(saves.isDirty(2, true, 0));
    TEST_ASSERT_TRUE(saves.isDirty(1, false, 3));
    TEST_ASSERT_FALSE(saves.isDirty(1, false, 0));
    saves.documentOnCard(7, 0);
    TEST_ASSERT_FALSE(saves.isDirty(7, true, 0));
    TEST_ASSERT_EQUAL(7, saves.savedRevision());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_user_save_starts_when_the_storage_is_ready);
    RUN_TEST(test_a_user_save_does_nothing_when_the_storage_is_not_ready);
    RUN_TEST(test_a_command_waits_for_its_save_and_runs_once);
    RUN_TEST(test_a_command_fails_visibly_when_the_save_cannot_queue);
    RUN_TEST(test_a_stale_result_cannot_clear_a_newer_document);
    RUN_TEST(test_edits_during_a_save_make_the_command_wait_for_a_second_save);
    RUN_TEST(test_a_command_fails_when_its_second_save_cannot_queue);
    RUN_TEST(test_a_command_waits_for_the_save_in_flight);
    RUN_TEST(test_a_newer_command_takes_the_place_of_the_waiting_one);
    RUN_TEST(test_sleep_runs_after_a_failed_save);
    RUN_TEST(test_usb_storage_does_not_run_after_a_failed_save);
    RUN_TEST(test_power_off_with_loose_text_warns_and_takes_the_repeat);
    RUN_TEST(test_a_clean_document_runs_the_command_at_once);
    RUN_TEST(test_the_autosave_starts_after_the_delay);
    RUN_TEST(test_the_autosave_retries_after_a_short_time);
    RUN_TEST(test_a_failed_save_brings_the_autosave_back_soon);
    RUN_TEST(test_the_saved_toast_comes_once);
    RUN_TEST(test_the_tick_counter_wrap_is_safe);
    RUN_TEST(test_text_without_a_project_is_never_on_the_card);
    return UNITY_END();
}
