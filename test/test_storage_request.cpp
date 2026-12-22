// ABOUTME: Host tests for the requests of the storage task and the numbers in the results.
// ABOUTME: The UI task and the storage task agree on these definitions: each test keeps one.

#include <unity.h>
#include "storage_request.h"
#include "env_importer.h"

#include <memory>
#include <string>

void setUp() {}
void tearDown() {}

// ---- The requests ----------------------------------------------------------------------------

void test_the_save_is_the_type_of_a_request_that_names_no_type(void) {
    StorageRequest req;
    TEST_ASSERT_EQUAL(StorageRequestType::Save, req.type);
}

void test_a_new_request_has_its_type_and_no_data(void) {
    StorageRequest* pointer = nullptr;
    TEST_ASSERT_TRUE(makeRequest(StorageRequestType::ExportLogs, pointer));
    TEST_ASSERT_NOT_NULL(pointer);
    std::unique_ptr<StorageRequest> req(pointer);
    TEST_ASSERT_EQUAL(StorageRequestType::ExportLogs, req->type);

    // A new request is not a save at the request of the user, and its snapshot is empty.
    TEST_ASSERT_FALSE(req->user_requested);
    TEST_ASSERT_EQUAL_UINT32(0, req->generation);
    TEST_ASSERT_TRUE(req->snapshot.project_id.empty());
    TEST_ASSERT_EQUAL_UINT64(0, req->snapshot.revision);
    TEST_ASSERT_NULL(req->recovery_preview.get());
    TEST_ASSERT_TRUE(req->text.empty());
    TEST_ASSERT_TRUE(req->extension.empty());
    TEST_ASSERT_TRUE(req->project_id.empty());
    TEST_ASSERT_EQUAL(0, static_cast<int>(req->cursor_pos));
}

void test_a_request_keeps_the_data_that_the_ui_task_puts_in_it(void) {
    // The fields that `handleSaveRequest` on the storage task reads.
    StorageRequest* pointer = nullptr;
    TEST_ASSERT_TRUE(makeRequest(StorageRequestType::Save, pointer));
    std::unique_ptr<StorageRequest> req(pointer);
    req->snapshot.project_id = "abc123";
    req->snapshot.revision = 42;
    req->snapshot.word_count = 17;
    req->snapshot.cursor_pos = 9;
    req->user_requested = true;
    req->generation = 7;

    TEST_ASSERT_EQUAL_STRING("abc123", req->snapshot.project_id.c_str());
    TEST_ASSERT_EQUAL_UINT64(42, req->snapshot.revision);
    TEST_ASSERT_TRUE(req->user_requested);
    TEST_ASSERT_EQUAL_UINT32(7, req->generation);
}

// ---- The results -----------------------------------------------------------------------------

void test_the_result_of_a_save_has_the_success_in_bit_0(void) {
    // A save of the autosave: the user sees no message, and the HUD leaves the state "saving".
    TEST_ASSERT_EQUAL(0, saveDoneParam(false, false));
    TEST_ASSERT_EQUAL(1, saveDoneParam(true, false));
    TEST_ASSERT_FALSE(saveDoneSucceeded(0));
    TEST_ASSERT_TRUE(saveDoneSucceeded(1));
}

void test_the_result_of_a_save_has_the_request_of_the_user_in_bit_1(void) {
    // Ctrl+S that failed: the user hears it.
    TEST_ASSERT_EQUAL(2, saveDoneParam(false, true));
    TEST_ASSERT_FALSE(saveDoneUserRequested(0));
    TEST_ASSERT_FALSE(saveDoneUserRequested(1));
    TEST_ASSERT_TRUE(saveDoneUserRequested(2));
}

void test_the_two_bits_of_the_result_of_a_save_are_independent(void) {
    for (int success = 0; success < 2; ++success) {
        for (int user = 0; user < 2; ++user) {
            const int param = saveDoneParam(success != 0, user != 0);
            TEST_ASSERT_EQUAL(success != 0, saveDoneSucceeded(param));
            TEST_ASSERT_EQUAL(user != 0, saveDoneUserRequested(param));
        }
    }
    TEST_ASSERT_EQUAL(3, saveDoneParam(true, true));
}

void test_the_status_of_a_format_without_text_has_the_end_in_bit_0_and_the_success_in_bit_1(void) {
    // The storage task could not make the text of the status. The UI task still ends the format.
    TEST_ASSERT_EQUAL(0, formatStatusParam(false, false));  // "Formatting" and "Verifying"
    TEST_ASSERT_EQUAL(1, formatStatusParam(true, false));   // the format or the verification failed
    TEST_ASSERT_EQUAL(3, formatStatusParam(true, true));    // the card is ready

    TEST_ASSERT_FALSE(formatStatusDone(0));
    TEST_ASSERT_FALSE(formatStatusSucceeded(0));
    TEST_ASSERT_TRUE(formatStatusDone(1));
    TEST_ASSERT_FALSE(formatStatusSucceeded(1));
    TEST_ASSERT_TRUE(formatStatusDone(3));
    TEST_ASSERT_TRUE(formatStatusSucceeded(3));
}

void test_the_other_results_are_1_for_a_success_and_0_for_a_failure(void) {
    // Mount, export, export of the logs, USB drive mode, the ".env" file, and the two
    // decisions about a recovered text.
    TEST_ASSERT_EQUAL(1, successParam(true));
    TEST_ASSERT_EQUAL(0, successParam(false));
    TEST_ASSERT_TRUE(succeeded(1));
    TEST_ASSERT_FALSE(succeeded(0));
}

void test_a_number_that_is_not_1_is_not_a_success(void) {
    // The UI task reads `int_param == 1`. A result with another number ends the wait as a failure.
    TEST_ASSERT_FALSE(succeeded(2));
    TEST_ASSERT_FALSE(succeeded(-1));
}

void test_the_check_of_the_card_after_a_sleep_has_three_results(void) {
    TEST_ASSERT_EQUAL(CardCheck::Ok, cardCheckResult(0));
    TEST_ASSERT_EQUAL(CardCheck::MountedAgain, cardCheckResult(1));
    TEST_ASSERT_EQUAL(CardCheck::NoCard, cardCheckResult(2));
    // The three values are the numbers that the storage task sends.
    TEST_ASSERT_EQUAL(0, static_cast<int>(CardCheck::Ok));
    TEST_ASSERT_EQUAL(1, static_cast<int>(CardCheck::MountedAgain));
    TEST_ASSERT_EQUAL(2, static_cast<int>(CardCheck::NoCard));
    // A number that the storage task does not send is not a missing card: the UI task shows
    // no message for it.
    TEST_ASSERT_EQUAL(CardCheck::Ok, cardCheckResult(99));
}

void test_the_autosave_delay_is_one_minute_or_more(void) {
    TEST_ASSERT_EQUAL_UINT32(60000, autosaveDelayMs(1));
    TEST_ASSERT_EQUAL_UINT32(300000, autosaveDelayMs(5));
    TEST_ASSERT_EQUAL_UINT32(1800000, autosaveDelayMs(30));
    // A value that is not positive is one minute.
    TEST_ASSERT_EQUAL_UINT32(60000, autosaveDelayMs(0));
    TEST_ASSERT_EQUAL_UINT32(60000, autosaveDelayMs(-3));
}

// ---- The ".env" file after USB drive mode ----------------------------------------------------

void test_an_env_file_with_each_key_on_the_device_is_imported(void) {
    EnvImportResult result;
    result.found = true;
    result.keys_found = 2;
    result.ai_key_set = true;
    result.github_token_set = true;
    TEST_ASSERT_EQUAL(EnvImportOutcome::Imported, envImportOutcomeOf(result));
    // The UI task offers to delete the file only after this outcome.
}

void test_an_env_file_with_a_key_that_is_not_valid_is_imported_partly(void) {
    EnvImportResult result;
    result.found = true;
    result.keys_found = 2;
    result.github_token_set = true;
    result.error = "OpenAI key invalid";
    TEST_ASSERT_EQUAL(EnvImportOutcome::ImportedPartly, envImportOutcomeOf(result));
    // The file stays: the user must correct it.
}

void test_an_env_file_without_a_usable_key_names_what_is_wrong(void) {
    EnvImportResult empty;
    empty.found = true;
    TEST_ASSERT_EQUAL(EnvImportOutcome::Empty, envImportOutcomeOf(empty));

    EnvImportResult invalid;
    invalid.found = true;
    invalid.keys_found = 1;
    invalid.error = "GitHub token invalid";
    TEST_ASSERT_EQUAL(EnvImportOutcome::NoKeyValid, envImportOutcomeOf(invalid));

    EnvImportResult unreadable;
    unreadable.found = false;
    unreadable.error = "Failed to open .env: EIO";
    TEST_ASSERT_EQUAL(EnvImportOutcome::Error, envImportOutcomeOf(unreadable));
}

void test_a_card_without_an_env_file_reports_no_file(void) {
    // `importEnvFile()` could not open the file because the card has no file of that name.
    // It reports that like a file that it could not read: `found` is false. The difference is
    // `error`, which is empty. The toast is "No .env found", not "Couldn't read .env".
    EnvImportResult missing;
    TEST_ASSERT_FALSE(missing.found);
    TEST_ASSERT_TRUE(missing.error.empty());
    TEST_ASSERT_EQUAL(EnvImportOutcome::NotFound, envImportOutcomeOf(missing));
}

void test_an_env_file_that_is_too_large_is_an_error(void) {
    // The function could open the file and read no line of it: it found no key, and it says
    // why. The user must hear the cause, not that the file has no supported key.
    EnvImportResult too_large;
    too_large.found = true;
    too_large.error = "The .env file is too large";
    TEST_ASSERT_EQUAL(EnvImportOutcome::Error, envImportOutcomeOf(too_large));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_save_is_the_type_of_a_request_that_names_no_type);
    RUN_TEST(test_a_new_request_has_its_type_and_no_data);
    RUN_TEST(test_a_request_keeps_the_data_that_the_ui_task_puts_in_it);
    RUN_TEST(test_the_result_of_a_save_has_the_success_in_bit_0);
    RUN_TEST(test_the_result_of_a_save_has_the_request_of_the_user_in_bit_1);
    RUN_TEST(test_the_two_bits_of_the_result_of_a_save_are_independent);
    RUN_TEST(test_the_status_of_a_format_without_text_has_the_end_in_bit_0_and_the_success_in_bit_1);
    RUN_TEST(test_the_other_results_are_1_for_a_success_and_0_for_a_failure);
    RUN_TEST(test_a_number_that_is_not_1_is_not_a_success);
    RUN_TEST(test_the_check_of_the_card_after_a_sleep_has_three_results);
    RUN_TEST(test_the_autosave_delay_is_one_minute_or_more);
    RUN_TEST(test_an_env_file_with_each_key_on_the_device_is_imported);
    RUN_TEST(test_an_env_file_with_a_key_that_is_not_valid_is_imported_partly);
    RUN_TEST(test_an_env_file_without_a_usable_key_names_what_is_wrong);
    RUN_TEST(test_a_card_without_an_env_file_reports_no_file);
    RUN_TEST(test_an_env_file_that_is_too_large_is_an_error);
    return UNITY_END();
}
