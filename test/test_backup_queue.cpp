// Unit tests for the queue of the cloud backup: components/scribe_services/backup_queue.h
// The tests play the task of the backup and GitHub. They give the time, they tell whether the
// device has a network, and they bring the result of each upload.

#include <unity.h>
#include "backup_queue.h"

#include <cstring>
#include <memory>
#include <string>
#include <vector>

void setUp(void) {}
void tearDown(void) {}

namespace {

using Error = BackupError;
using Item = BackupQueue::Item;
using Outcome = BackupQueue::Outcome;
using Result = BackupQueue::Result;
using Status = BackupStatus;
using UploadResult = BackupQueue::UploadResult;

constexpr int64_t kSecond = 1000;
constexpr int64_t kMinute = 60 * kSecond;
constexpr int64_t kHour = 60 * kMinute;
constexpr int64_t kQuiet = BackupQueue::kQuietPeriodMs;

// An arbitrary time after the start of the device
constexpr int64_t kStart = kHour;

std::shared_ptr<const std::string> text(const char* s) {
    return std::make_shared<const std::string>(s);
}

// A result that says why GitHub did not take the text
UploadResult failure(Error error) {
    UploadResult result;
    result.error = error;
    return result;
}

// The queue with a clock, the network, and the texts that went to GitHub.
struct Fake {
    BackupQueue queue;
    int64_t now = kStart;
    bool online = true;
    std::vector<std::string> uploads;  // The text of each upload, in order
    Status last = Status::IDLE;        // The result of the last upload, as the owner keeps it

    Result save(const char* project, const char* s) {
        return queue.queue(project, text(s), now);
    }

    // True when an upload starts now. The text that goes out stays the same during the upload,
    // as in the task of the backup.
    bool attempt() {
        item = queue.nextDue(now, online);
        if (!item) {
            return false;
        }
        uploading = item->content;
        uploads.push_back(*uploading);
        return true;
    }

    // True when no upload starts now
    bool waits() { return queue.nextDue(now, online) == nullptr; }

    // The upload of `attempt` ends with `result`. `at_target` is false when the user changed
    // the target or the token during the upload. `enabled` is false when the user turned the
    // backup off during the upload.
    Outcome end(UploadResult result = UploadResult{}, bool at_target = true, bool enabled = true) {
        TEST_ASSERT_NOT_NULL(item.get());  // An upload must start with `attempt`
        Outcome out = queue.applyResult(item, uploading, result, at_target, enabled, now);
        if (out.recorded) {
            last = out.status;
        }
        item.reset();
        uploading.reset();
        return out;
    }

    // One upload that starts and ends now
    Outcome upload(UploadResult result = UploadResult{}) {
        TEST_ASSERT_TRUE(attempt());
        return end(result);
    }

    Status status() const { return queue.status(last); }

    // The one item of the queue
    const Item& only() {
        TEST_ASSERT_EQUAL(1, queue.items().size());
        return *queue.items().front();
    }

    std::shared_ptr<Item> item;  // The item of the upload that runs
    std::shared_ptr<const std::string> uploading;  // The text of that upload
};

// A result of a conflict that GitHub did not solve: GitHub refused to replace the file, and the
// second file did not get the text.
uint32_t hashOf(const char* s) {
    return BackupQueue::hashBytes(s, std::strlen(s));
}

UploadResult refusedConflict() {
    UploadResult result = failure(Error::OTHER);
    result.conflict_detected = true;
    return result;
}

}  // namespace

// ============================================================================
// The rules
// ============================================================================

void test_the_hash(void) {
    // FNV-1a, then the length
    TEST_ASSERT_EQUAL_HEX32(2166136261u, BackupQueue::hashBytes("", 0));
    TEST_ASSERT_EQUAL_HEX32(2050707613u, BackupQueue::hashBytes("a", 1));
    TEST_ASSERT_EQUAL_HEX32(1900803752u, BackupQueue::hashBytes("ab", 2));
    TEST_ASSERT_EQUAL_HEX32(4543918u, BackupQueue::hashBytes("ba", 2));
    TEST_ASSERT_EQUAL_HEX32(1619096828u, BackupQueue::hashBytes("one", 3));
    // Two texts with the same bytes in another order have different hashes.
    TEST_ASSERT_NOT_EQUAL(BackupQueue::hashBytes("ab", 2), BackupQueue::hashBytes("ba", 2));
    // The length is in the hash.
    TEST_ASSERT_NOT_EQUAL(BackupQueue::hashBytes("a", 1), BackupQueue::hashBytes("a\n", 2));
    // A byte above 127 counts as that byte, not as a negative number: the bytes of "é" in
    // UTF-8, then a byte that is in no sequence.
    TEST_ASSERT_EQUAL_HEX32(0x22F31BA3u, BackupQueue::hashBytes("\xC3\xA9", 2));
    TEST_ASSERT_EQUAL_HEX32(0xE43CFBFFu, BackupQueue::hashBytes("\xFF", 1));
}

void test_the_wait_after_a_failure(void) {
    // A failure of the network, of GitHub, or of a rate limit: 30 seconds, then twice as long,
    // and 30 minutes at the most.
    const int64_t transient[] = {30, 60, 120, 240, 480, 960, 1800, 1800};
    for (const Error error : {Error::NETWORK, Error::SERVER, Error::RATE_LIMITED}) {
        for (size_t i = 0; i < 8; ++i) {
            TEST_ASSERT_EQUAL_INT64(transient[i] * kSecond,
                                    BackupQueue::retryDelayMs(error, static_cast<int>(i) + 1));
        }
    }
    // A failure that a new attempt cannot correct soon: 15 minutes, then 30 minutes.
    const int64_t configuration[] = {900, 1800, 1800};
    for (const Error error : {Error::AUTH, Error::NOT_FOUND, Error::TOO_LARGE, Error::OTHER}) {
        for (size_t i = 0; i < 3; ++i) {
            TEST_ASSERT_EQUAL_INT64(configuration[i] * kSecond,
                                    BackupQueue::retryDelayMs(error, static_cast<int>(i) + 1));
        }
    }
    // The first wait, also when the queue counts no failure.
    TEST_ASSERT_EQUAL_INT64(30 * kSecond, BackupQueue::retryDelayMs(Error::NETWORK, 0));
    TEST_ASSERT_EQUAL_INT64(15 * kMinute, BackupQueue::retryDelayMs(Error::AUTH, 0));
    TEST_ASSERT_EQUAL_INT64(15 * kMinute, BackupQueue::retryDelayMs(Error::NONE, 1));
}

void test_when_a_text_is_due(void) {
    Item item;
    item.first_change_ms = 1000;
    item.last_change_ms = 8000;
    // The quiet period starts with the last change.
    TEST_ASSERT_FALSE(BackupQueue::isDue(item, 8000 + kQuiet - 1));
    TEST_ASSERT_TRUE(BackupQueue::isDue(item, 8000 + kQuiet));
    // A wait after a failure comes first.
    item.retry_at_ms = 60000;
    TEST_ASSERT_FALSE(BackupQueue::isDue(item, 59999));
    TEST_ASSERT_TRUE(BackupQueue::isDue(item, 60000));
    // Five minutes after the first change, the text is due in each case.
    item.retry_at_ms = 0;
    item.last_change_ms = 300000;
    TEST_ASSERT_FALSE(BackupQueue::isDue(item, 1000 + BackupQueue::kForceAfterMs - 1));
    TEST_ASSERT_TRUE(BackupQueue::isDue(item, 1000 + BackupQueue::kForceAfterMs));
    // A wait after a failure stops also that upload.
    item.retry_at_ms = 900000;
    TEST_ASSERT_FALSE(BackupQueue::isDue(item, 1000 + BackupQueue::kForceAfterMs));
}

void test_the_project_id(void) {
    const std::string longest(BackupQueue::kMaxProjectIdLength, 'a');
    TEST_ASSERT_TRUE(BackupQueue::isValidProjectId("book"));
    TEST_ASSERT_TRUE(BackupQueue::isValidProjectId("2026-12-20-a1b2"));
    TEST_ASSERT_TRUE(BackupQueue::isValidProjectId(longest));
    // The queue refuses the characters that a path cannot hold. The library has the stricter
    // rule for the ids of projects (letters, digits, "_" and "-").
    TEST_ASSERT_TRUE(BackupQueue::isValidProjectId("a b"));
    TEST_ASSERT_FALSE(BackupQueue::isValidProjectId(""));
    TEST_ASSERT_FALSE(BackupQueue::isValidProjectId(longest + "a"));
    TEST_ASSERT_FALSE(BackupQueue::isValidProjectId("a/b"));
    TEST_ASSERT_FALSE(BackupQueue::isValidProjectId("a\nb"));
    TEST_ASSERT_FALSE(BackupQueue::isValidProjectId(std::string("a\0b", 3)));
    TEST_ASSERT_FALSE(BackupQueue::isValidProjectId("a\x1F"));
    TEST_ASSERT_FALSE(BackupQueue::isValidProjectId("a\x7F"));
}

// ============================================================================
// The quiet period
// ============================================================================

// A new text waits for the quiet period after its save.
void test_a_new_text_waits_for_the_quiet_period(void) {
    Fake f;
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", "one"));
    TEST_ASSERT_TRUE(f.queue.pending());
    TEST_ASSERT_FALSE(f.queue.empty());
    TEST_ASSERT_EQUAL(Status::QUEUED, f.status());
    f.now = kStart + kQuiet - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("one", f.uploads.back().c_str());
    TEST_ASSERT_EQUAL(Status::SYNCING, f.status());
    TEST_ASSERT_TRUE(f.queue.syncing());
}

// New text starts the quiet period again. The same text does not.
void test_new_text_starts_the_quiet_period_again(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + 10 * kSecond;
    f.save("book", "two");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + 10 * kSecond + kQuiet - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + 10 * kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("two", f.uploads.back().c_str());
    TEST_ASSERT_EQUAL(1, f.uploads.size());

    Fake g;
    g.save("book", "one");
    g.now = kStart + 10 * kSecond;
    TEST_ASSERT_EQUAL(Result::OK, g.save("book", "one"));
    TEST_ASSERT_EQUAL(1, g.queue.items().size());
    g.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(g.attempt());
}

// A save of the text that waits does not start the quiet period again.
void test_the_same_waiting_text_does_not_start_the_quiet_period_again(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + 10 * kSecond;
    f.save("book", "two");
    f.now = kStart + 12 * kSecond;
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", "two"));
    f.now = kStart + 10 * kSecond + kQuiet - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + 10 * kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("two", f.uploads.back().c_str());
}

// Text that changes all the time goes to GitHub after five minutes.
void test_text_that_changes_goes_after_five_minutes(void) {
    Fake f;
    f.save("book", "v0");
    for (int i = 1; i <= 29; ++i) {
        f.now = kStart + i * 10 * kSecond;
        f.save("book", ("v" + std::to_string(i)).c_str());
    }
    f.now = kStart + BackupQueue::kForceAfterMs - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + BackupQueue::kForceAfterMs;
    TEST_ASSERT_TRUE(f.attempt());
    // The latest text goes.
    TEST_ASSERT_EQUAL_STRING("v29", f.uploads.back().c_str());
}

// New text that comes during the upload after five minutes waits for its own quiet period.
void test_new_text_during_the_upload_after_five_minutes_waits(void) {
    Fake f;
    f.save("book", "v0");
    for (int i = 1; i <= 30; ++i) {
        f.now = kStart + i * 10 * kSecond;
        f.save("book", ("v" + std::to_string(i)).c_str());
    }
    // Five minutes after the first change: "v30" goes up.
    TEST_ASSERT_TRUE(f.attempt());
    f.now = kStart + 301 * kSecond;
    f.save("book", "v31");
    f.now = kStart + 302 * kSecond;
    TEST_ASSERT_TRUE(f.end().at_target);
    TEST_ASSERT_EQUAL_STRING("v31", f.only().content->c_str());
    // The quiet period of "v31" started at 301 seconds.
    f.now = kStart + 301 * kSecond + kQuiet - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + 301 * kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("v31", f.uploads.back().c_str());
}

// ============================================================================
// A network that comes and goes
// ============================================================================

// Without a network no upload starts, and the text waits. The wait costs no failure.
void test_without_a_network_the_text_waits(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.online = false;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + kHour;
    TEST_ASSERT_TRUE(f.waits());
    TEST_ASSERT_TRUE(f.queue.pending());
    TEST_ASSERT_EQUAL(Status::QUEUED, f.status());
    // The network comes back: the upload starts without a wait.
    f.online = true;
    TEST_ASSERT_TRUE(f.attempt());
    const Outcome out = f.end();
    TEST_ASSERT_TRUE(out.recorded);
    TEST_ASSERT_TRUE(out.at_target);
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_EQUAL(Status::SUCCESS, f.status());
}

// A failure of the network makes the next attempt wait 30 seconds, then twice as long, and 30
// minutes at the most. The text stays in the queue, and the status is FAILED.
void test_a_failure_of_the_network_waits_longer_each_time(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    // The wait after each failure, in seconds
    const int64_t waits[] = {30, 60, 120, 240, 480, 960, 1800, 1800};
    const UploadResult dropped = failure(Error::NETWORK);
    for (size_t i = 0; i < 8; ++i) {
        TEST_ASSERT_TRUE(f.attempt());
        TEST_ASSERT_EQUAL_STRING("one", f.uploads.back().c_str());
        const int64_t failed_at = f.now + kSecond;  // The upload takes one second
        f.now = failed_at;
        const Outcome out = f.end(dropped);
        TEST_ASSERT_TRUE(out.recorded);
        TEST_ASSERT_FALSE(out.at_target);
        TEST_ASSERT_EQUAL(Status::FAILED, out.status);
        TEST_ASSERT_EQUAL(Error::NETWORK, out.error);
        TEST_ASSERT_EQUAL(static_cast<int>(i) + 1, f.only().failures);
        TEST_ASSERT_EQUAL(Status::FAILED, f.status());
        // The next attempt starts when the wait is over, and not before.
        f.now = failed_at + waits[i] * kSecond - 1;
        TEST_ASSERT_TRUE(f.waits());
        f.now = failed_at + waits[i] * kSecond;
    }
    // The last upload is a success, and the queue counts no failure.
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_TRUE(f.end().at_target);
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_EQUAL(Status::SUCCESS, f.status());
    TEST_ASSERT_EQUAL(9, f.uploads.size());
}

// A failure that a new attempt cannot correct soon waits 15 minutes.
void test_a_failure_of_the_configuration_waits_15_minutes(void) {
    for (const Error error : {Error::AUTH, Error::NOT_FOUND}) {
        Fake f;
        f.save("book", "one");
        f.now = kStart + kQuiet;
        const Outcome out = f.upload(failure(error));
        TEST_ASSERT_EQUAL(Status::FAILED, out.status);
        TEST_ASSERT_EQUAL(error, out.error);
        TEST_ASSERT_EQUAL(Status::FAILED, f.status());
        const int64_t due = f.now + 15 * kMinute;
        f.now = due - 1;
        TEST_ASSERT_TRUE(f.waits());
        f.now = due;
        TEST_ASSERT_TRUE(f.attempt());
    }
}

// A new token or a new target removes the wait after a failure: the user corrected the cause.
void test_a_new_token_or_target_removes_the_wait_after_a_failure(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.upload(failure(Error::AUTH));
    f.now = kStart + kQuiet + kSecond;
    TEST_ASSERT_TRUE(f.waits());
    f.queue.clearRetries();
    TEST_ASSERT_EQUAL(0, f.only().failures);
    TEST_ASSERT_TRUE(f.attempt());
}

// New text that comes during a successful attempt after a failure starts with no failure: the
// next failure has the first wait again, and the status shows that text waits.
void test_new_text_during_a_successful_retry_starts_without_a_failure(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.upload(failure(Error::NETWORK));
    f.now = kStart + kQuiet + 30 * kSecond;
    TEST_ASSERT_TRUE(f.attempt());
    f.now = kStart + kQuiet + 30 * kSecond + kSecond;
    f.save("book", "two");
    f.now = kStart + kQuiet + 30 * kSecond + 2 * kSecond;
    TEST_ASSERT_EQUAL(Status::SUCCESS, f.end().status);
    TEST_ASSERT_EQUAL(0, f.only().failures);
    TEST_ASSERT_EQUAL(Status::QUEUED, f.status());
    // The upload of the new text fails: the first wait, 30 seconds.
    const int64_t due = kStart + kQuiet + 30 * kSecond + kSecond + kQuiet;
    f.now = due;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL(Status::FAILED, f.end(failure(Error::NETWORK)).status);
    TEST_ASSERT_EQUAL(1, f.only().failures);
    f.now = due + 30 * kSecond - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = due + 30 * kSecond;
    TEST_ASSERT_TRUE(f.attempt());
}

// ============================================================================
// The result of an upload
// ============================================================================

// A success removes the text from the queue. The queue remembers the upload, and the same text
// needs no new upload.
void test_a_success_removes_the_text_and_remembers_the_upload(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    const Outcome out = f.upload();
    TEST_ASSERT_TRUE(out.recorded);
    TEST_ASSERT_TRUE(out.at_target);
    TEST_ASSERT_EQUAL(Status::SUCCESS, out.status);
    TEST_ASSERT_EQUAL(Error::NONE, out.error);
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_FALSE(f.queue.pending());
    TEST_ASSERT_FALSE(f.queue.syncing());
    TEST_ASSERT_EQUAL(Status::SUCCESS, f.status());

    TEST_ASSERT_EQUAL_STRING("book", f.queue.uploaded().project_id.c_str());
    TEST_ASSERT_EQUAL_HEX32(1619096828u, f.queue.uploaded().hash);
    TEST_ASSERT_EQUAL(3, f.queue.uploaded().length);

    // The device saves the same text again: GitHub has it.
    f.now = kStart + kMinute;
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", "one"));
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_EQUAL(Result::NOT_FOUND, f.queue.requestSyncNow());
    // A change starts a new upload.
    f.save("book", "one more");
    TEST_ASSERT_FALSE(f.queue.empty());
}

// The same text that waits for an upload needs no upload: GitHub has it from the last upload.
void test_the_last_uploaded_text_does_not_wait_again(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.upload();
    // The user types, then goes back to the text that GitHub has.
    f.now = kStart + kMinute;
    f.save("book", "two");
    f.now = kStart + kMinute + kSecond;
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", "one"));
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_TRUE(f.waits());
}

// A conflict with a change on GitHub ends with the status CONFLICT when the second file got the
// text.
void test_a_conflict_copy_gives_the_status_conflict(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    UploadResult copied;
    copied.conflict_copy_saved = true;
    const Outcome out = f.upload(copied);
    TEST_ASSERT_TRUE(out.at_target);
    TEST_ASSERT_EQUAL(Status::CONFLICT, out.status);
    TEST_ASSERT_EQUAL(Status::CONFLICT, f.status());
    TEST_ASSERT_TRUE(f.queue.empty());
}

// GitHub refused to replace the file, and the second file did not get the text. The next
// attempt writes the second file only.
void test_a_conflict_without_a_copy_makes_the_next_attempt_write_the_second_file(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    const Outcome out = f.upload(refusedConflict());
    TEST_ASSERT_EQUAL(Status::FAILED, out.status);
    TEST_ASSERT_TRUE(f.only().conflicted);

    // The wait after the failure is over. The text is the same, and the flag is set.
    f.now = kStart + kQuiet + BackupQueue::retryDelayMs(Error::OTHER, 1);
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_TRUE(f.item->conflicted);
    UploadResult copied;
    copied.conflict_copy_saved = true;
    TEST_ASSERT_EQUAL(Status::CONFLICT, f.end(copied).status);
    TEST_ASSERT_TRUE(f.queue.empty());
}

// A failure without a conflict keeps the flag: GitHub did not take the second file yet.
void test_a_failure_without_a_conflict_keeps_the_flag(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.upload(refusedConflict());
    f.queue.clearRetries();
    TEST_ASSERT_EQUAL(Status::FAILED, f.upload(failure(Error::NETWORK)).status);
    TEST_ASSERT_TRUE(f.only().conflicted);
}

// New text makes the next attempt try to replace the file again: the new text was not in the
// conflict.
void test_new_text_after_a_conflict_clears_the_flag(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.upload(refusedConflict());
    TEST_ASSERT_TRUE(f.only().conflicted);
    f.now = kStart + kQuiet + kSecond;
    f.save("book", "two");
    TEST_ASSERT_FALSE(f.only().conflicted);
}

// A success ends the conflict of newer text that came during the upload.
void test_a_success_ends_the_conflict_of_the_text_that_waits(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.upload(refusedConflict());
    f.queue.clearRetries();
    TEST_ASSERT_TRUE(f.attempt());
    f.now = kStart + kQuiet + kSecond;
    f.save("book", "two");
    UploadResult copied;
    copied.conflict_copy_saved = true;
    TEST_ASSERT_EQUAL(Status::CONFLICT, f.end(copied).status);
    TEST_ASSERT_FALSE(f.queue.empty());
    TEST_ASSERT_FALSE(f.only().conflicted);
}

// A success ends the conflict also when the token changed during the upload: the text waits
// for the new token, and its next attempt tries to replace the file again.
void test_a_success_ends_the_conflict_when_the_token_changes_during_the_upload(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.upload(refusedConflict());
    f.now = kStart + kQuiet + BackupQueue::retryDelayMs(Error::OTHER, 1);
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_TRUE(f.item->conflicted);
    // The user sets a new token during the upload. A new token removes the wait after a
    // failure, and the token of the upload is not current at the end.
    f.queue.clearRetries();
    TEST_ASSERT_TRUE(f.only().conflicted);
    const Outcome out = f.end(UploadResult{}, false);
    TEST_ASSERT_EQUAL(Status::SUCCESS, out.status);
    TEST_ASSERT_FALSE(out.at_target);
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
    TEST_ASSERT_FALSE(f.only().conflicted);
}

// A new target has no file to conflict with.
void test_a_new_target_ends_the_conflict(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.upload(refusedConflict());
    TEST_ASSERT_TRUE(f.only().conflicted);
    f.queue.targetChanged();
    TEST_ASSERT_FALSE(f.only().conflicted);
}

// A failure without a chance removes the text: a new attempt with the same text cannot succeed.
void test_a_failure_without_a_chance_removes_the_text(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    UploadResult too_large = failure(Error::TOO_LARGE);
    too_large.retry = false;
    const Outcome out = f.upload(too_large);
    TEST_ASSERT_TRUE(out.recorded);
    TEST_ASSERT_FALSE(out.at_target);
    TEST_ASSERT_EQUAL(Status::FAILED, out.status);
    TEST_ASSERT_EQUAL(Error::TOO_LARGE, out.error);
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_FALSE(f.queue.pending());
    TEST_ASSERT_TRUE(f.queue.uploaded().project_id.empty());
}

// The upload fails, and a new attempt with the same text cannot succeed. New text that came
// during the upload can succeed: it stays, with the wait after the failure.
void test_new_text_during_an_upload_without_a_chance_stays(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    f.now = kStart + kQuiet + kSecond;
    f.save("book", "two");
    f.now = kStart + kQuiet + 2 * kSecond;
    UploadResult too_large = failure(Error::TOO_LARGE);
    too_large.retry = false;
    TEST_ASSERT_EQUAL(Status::FAILED, f.end(too_large).status);
    TEST_ASSERT_EQUAL_STRING("two", f.only().content->c_str());
    // TOO_LARGE is a failure of the configuration: the wait is 15 minutes.
    const int64_t waits_until = kStart + kQuiet + 2 * kSecond + 15 * kMinute;
    f.now = waits_until - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = waits_until;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("two", f.uploads.back().c_str());
    f.end();
    TEST_ASSERT_TRUE(f.queue.empty());
}

// ============================================================================
// Changes during an upload
// ============================================================================

// New text comes during an upload. The upload puts the old text on GitHub. The new text goes
// after a quiet period, and it needs no wait after a failure.
void test_new_text_during_an_upload_goes_after_a_quiet_period(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    f.now = kStart + kQuiet + kSecond;
    f.save("book", "two");
    f.now = kStart + kQuiet + 2 * kSecond;
    const Outcome out = f.end();
    TEST_ASSERT_TRUE(out.at_target);
    TEST_ASSERT_EQUAL(Status::SUCCESS, out.status);
    TEST_ASSERT_FALSE(f.queue.empty());
    TEST_ASSERT_EQUAL_STRING("two", f.only().content->c_str());
    TEST_ASSERT_EQUAL(0, f.only().failures);
    // The quiet period started with the last change, during the upload.
    const int64_t due = kStart + kQuiet + kSecond + kQuiet;
    f.now = due - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = due;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("two", f.uploads.back().c_str());
    f.end();
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_EQUAL(2, f.uploads.size());
}

// The user changes the target during an upload. The text is on the old target only: it does not
// count as an upload for the new target.
void test_an_upload_to_the_old_target_does_not_count_for_the_new_target(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    f.now = kStart + kQuiet + kSecond;
    f.queue.targetChanged();
    const Outcome out = f.end(UploadResult{}, false);
    TEST_ASSERT_TRUE(out.recorded);
    TEST_ASSERT_FALSE(out.at_target);
    TEST_ASSERT_EQUAL(Status::SUCCESS, out.status);
    // The new target does not have the text.
    TEST_ASSERT_TRUE(f.queue.uploaded().project_id.empty());
    f.now = kStart + kQuiet + 2 * kSecond;
    f.save("book", "one");
    TEST_ASSERT_FALSE(f.queue.empty());
    f.now = kStart + kQuiet + 2 * kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_TRUE(f.end().at_target);
}

// Each project has its own text. A change of the project during an upload does not touch the
// upload.
void test_each_project_has_its_own_text(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kSecond;
    f.save("notes", "a note");
    f.now = kStart + kQuiet;
    // The text of the first project is due first.
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("book", f.item->project_id.c_str());
    // The user changes the project and types in it.
    f.now = kStart + kQuiet + kSecond;
    f.save("notes", "a longer note");
    f.end();
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
    TEST_ASSERT_EQUAL_STRING("notes", f.queue.items().front()->project_id.c_str());
    // The quiet period of the second project started with its last change.
    f.now = kStart + kQuiet + kSecond + kQuiet - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + kQuiet + kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("a longer note", f.uploads.back().c_str());
    f.end();
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_EQUAL(2, f.uploads.size());
    TEST_ASSERT_EQUAL_STRING("notes", f.queue.uploaded().project_id.c_str());
}

// Two projects with the same text: each project needs its own upload.
void test_two_projects_with_the_same_text_each_go_up(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kSecond;
    f.save("notes", "one");
    f.now = kStart + kQuiet;
    f.upload();
    f.now = kStart + kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("notes", f.item->project_id.c_str());
    f.end();
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_EQUAL(2, f.uploads.size());
}

// The text of another project is on GitHub. A new save of that text during the upload of the
// first project does not put it in the queue.
void test_the_uploaded_text_of_another_project_does_not_wait_during_an_upload(void) {
    Fake f;
    f.save("notes", "a note");
    f.now = kStart + kQuiet;
    f.upload();  // GitHub has the note
    f.now = kStart + kMinute;
    f.save("book", "one");
    f.now = kStart + kMinute + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());  // "one" goes up
    f.now = kStart + kMinute + kQuiet + kSecond;
    TEST_ASSERT_EQUAL(Result::OK, f.save("notes", "a note"));
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
    TEST_ASSERT_EQUAL_STRING("book", f.only().project_id.c_str());
    f.end();
    TEST_ASSERT_TRUE(f.queue.empty());
}

// The queue remembers one upload. The same text of the first project goes to GitHub again
// after a change of the project. That is one upload more, and no text is lost.
void test_the_queue_remembers_one_upload(void) {
    Fake f;
    f.save("book", "same words");
    f.now = kStart + kSecond;
    f.save("notes", "other words");
    f.now = kStart + kQuiet;
    f.upload();
    f.now = kStart + kSecond + kQuiet;
    f.upload();
    TEST_ASSERT_EQUAL(2, f.uploads.size());
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_EQUAL_STRING("notes", f.queue.uploaded().project_id.c_str());

    f.now = kStart + kMinute;
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", "same words"));
    TEST_ASSERT_FALSE(f.queue.empty());
    f.now = kStart + kMinute + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("same words", f.uploads.back().c_str());
}

// ============================================================================
// Sync now, off, and a new target
// ============================================================================

// Sync now starts the upload without the quiet period. Without a network, the text waits for the
// network. When nothing waits, there is nothing to upload.
void test_sync_now_starts_the_upload_at_once(void) {
    Fake f;
    TEST_ASSERT_EQUAL(Result::NOT_FOUND, f.queue.requestSyncNow());
    f.save("book", "one");
    TEST_ASSERT_TRUE(f.waits());
    TEST_ASSERT_EQUAL(Result::OK, f.queue.requestSyncNow());

    f.online = false;
    TEST_ASSERT_FALSE(f.attempt());
    TEST_ASSERT_EQUAL(Status::QUEUED, f.status());
    f.online = true;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("one", f.uploads.back().c_str());

    TEST_ASSERT_TRUE(f.end().at_target);
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_EQUAL(Result::NOT_FOUND, f.queue.requestSyncNow());
}

// Sync now with two projects: each text goes without a quiet period.
void test_sync_now_uploads_each_project(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kSecond;
    f.save("notes", "a note");
    f.now = kStart + 2 * kSecond;
    f.queue.requestSyncNow();
    TEST_ASSERT_EQUAL(Status::SUCCESS, f.upload().status);
    f.now = kStart + 3 * kSecond;
    TEST_ASSERT_EQUAL(Status::SUCCESS, f.upload().status);
    TEST_ASSERT_EQUAL(2, f.uploads.size());
    TEST_ASSERT_TRUE(f.queue.empty());
}

// Off removes the text that waits. An upload that runs ends without a result, and its text
// does not stay.
void test_off_removes_the_text_and_the_result_of_a_running_upload(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kSecond;
    f.save("notes", "a note");
    f.queue.clear();
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_FALSE(f.queue.pending());
    TEST_ASSERT_EQUAL(Result::NOT_FOUND, f.queue.requestSyncNow());

    // The user turns the backup off during an upload. Off clears the text, and the queue
    // counts the upload until its result comes.
    f.save("book", "one");
    f.now = kStart + kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    f.queue.clear();
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_TRUE(f.queue.pending());  // The upload runs
    TEST_ASSERT_EQUAL(Status::SYNCING, f.status());
    f.end(UploadResult{}, true, false);
    TEST_ASSERT_FALSE(f.queue.pending());

    // The result of an upload that ends while the queue is off gives no result to the UI.
    // The text of that upload does not stay.
    f.now = kStart + 2 * kQuiet;
    f.save("book", "one");
    f.now = kStart + 3 * kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
    const Outcome out = f.end(UploadResult{}, true, false);
    TEST_ASSERT_FALSE(out.recorded);
    TEST_ASSERT_FALSE(out.at_target);
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_FALSE(f.queue.pending());
    TEST_ASSERT_FALSE(f.queue.syncing());
    // The device does not count the upload.
    TEST_ASSERT_TRUE(f.queue.uploaded().project_id.empty());
    TEST_ASSERT_EQUAL(Status::IDLE, f.queue.status(Status::IDLE));
}

// A failed upload of "Sync now" gets the wait after the failure. The device does not ask GitHub
// at each poll of the task of the backup.
void test_a_failed_sync_now_waits_before_the_next_attempt(void) {
    Fake f;
    f.save("book", "one");
    TEST_ASSERT_EQUAL(Result::OK, f.queue.requestSyncNow());
    TEST_ASSERT_EQUAL(Status::FAILED, f.upload(failure(Error::AUTH)).status);
    TEST_ASSERT_EQUAL(Status::FAILED, f.status());
    // The task of the backup comes back after each poll. No upload starts before the end of
    // the wait after a failure of the token: 15 minutes.
    f.now = kStart + 2 * kSecond;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + 15 * kMinute - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + 15 * kMinute;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL(2, f.uploads.size());
}

// "Sync now" again starts a new attempt without the wait.
void test_sync_now_again_starts_a_new_attempt_without_a_wait(void) {
    Fake f;
    f.save("book", "one");
    f.queue.requestSyncNow();
    TEST_ASSERT_EQUAL(Status::FAILED, f.upload(failure(Error::NETWORK)).status);
    f.now = kStart + kSecond;
    TEST_ASSERT_TRUE(f.waits());
    TEST_ASSERT_EQUAL(Result::OK, f.queue.requestSyncNow());
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("one", f.uploads.back().c_str());
}

// "Sync now" gives one upload without a wait to each text that waits. The failure of one upload
// does not stop the other.
void test_sync_now_gives_one_upload_to_each_project(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kSecond;
    f.save("notes", "a note");
    f.queue.requestSyncNow();
    TEST_ASSERT_EQUAL(Status::FAILED, f.upload(failure(Error::NETWORK)).status);
    // "notes" did not have its upload: it goes now.
    f.now = kStart + 2 * kSecond;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("a note", f.uploads.back().c_str());
    TEST_ASSERT_TRUE(f.end().at_target);
    // Each text had one upload. The text that failed waits now.
    f.now = kStart + 3 * kSecond;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + kSecond + 30 * kSecond;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("one", f.uploads.back().c_str());
}

// New text that comes after the request of "Sync now" and before its upload goes with the
// request: the user wants the latest text on GitHub.
void test_new_text_before_a_sync_now_upload_goes_with_the_request(void) {
    Fake f;
    f.save("book", "one");
    f.queue.requestSyncNow();
    f.now = kStart + kSecond;
    f.save("book", "two");
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("two", f.uploads.back().c_str());
}

// Text that comes after "Sync now" waits for its quiet period.
void test_text_after_a_sync_now_waits_for_the_quiet_period(void) {
    Fake f;
    f.save("book", "one");
    f.queue.requestSyncNow();
    f.upload();
    f.now = kStart + kSecond;
    f.save("book", "two");
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + kSecond + kQuiet - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
}

// New text that comes during the upload of "Sync now" was not in the request: it waits for its
// quiet period.
void test_new_text_during_a_sync_now_upload_waits_for_the_quiet_period(void) {
    Fake f;
    f.save("book", "one");
    f.queue.requestSyncNow();
    TEST_ASSERT_TRUE(f.attempt());
    f.now = kStart + kSecond;
    f.save("book", "two");
    f.now = kStart + 2 * kSecond;
    TEST_ASSERT_TRUE(f.end().at_target);
    TEST_ASSERT_TRUE(f.waits());
    f.now = kStart + kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("two", f.uploads.back().c_str());
}

// A new target does not have the text of the last upload. The same text goes to the new target.
void test_a_new_target_gets_the_same_text_again(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.upload();
    f.queue.targetChanged();
    TEST_ASSERT_TRUE(f.queue.uploaded().project_id.empty());
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", "one"));
    TEST_ASSERT_FALSE(f.queue.empty());
}

// The user goes back to the text of the last upload during the upload of other text. GitHub
// gets the other text, thus the device must send the old text again.
void test_the_last_uploaded_text_during_an_upload_of_other_text_stays(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    f.upload();  // GitHub has "one"
    f.now = kStart + kMinute;
    f.save("book", "two");
    f.now = kStart + kMinute + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());  // "two" goes up
    // The user undoes the change during the upload. The save puts "one" in the queue.
    f.now = kStart + kMinute + kQuiet + kSecond;
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", "one"));
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
    TEST_ASSERT_EQUAL_STRING("one", f.only().content->c_str());
    TEST_ASSERT_TRUE(f.queue.pending());
    f.now = kStart + kMinute + kQuiet + 2 * kSecond;
    // GitHub has "two" now. The device has "one".
    TEST_ASSERT_TRUE(f.end().at_target);
    TEST_ASSERT_EQUAL_HEX32(hashOf("two"), f.queue.uploaded().hash);
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
    // "one" goes after its quiet period.
    const int64_t due = kStart + kMinute + kQuiet + kSecond + kQuiet;
    f.now = due - 1;
    TEST_ASSERT_TRUE(f.waits());
    f.now = due;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("one", f.uploads.back().c_str());
    TEST_ASSERT_TRUE(f.end().at_target);
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_EQUAL_HEX32(hashOf("one"), f.queue.uploaded().hash);
}

// ============================================================================
// A new target during an upload
// ============================================================================

// The user changes the target during an upload. The upload puts the text on the old target.
// The new target does not have the text: it goes there when the task of the backup comes back.
void test_a_new_target_during_an_upload_gets_the_text(void) {
    Fake f;
    f.save("book", "one");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    f.now = kStart + kQuiet + kSecond;
    f.queue.targetChanged();
    f.now = kStart + kQuiet + 2 * kSecond;
    const Outcome out = f.end(UploadResult{}, false);
    TEST_ASSERT_TRUE(out.recorded);
    TEST_ASSERT_FALSE(out.at_target);
    TEST_ASSERT_EQUAL(Status::SUCCESS, out.status);
    // The new target does not have the text.
    TEST_ASSERT_TRUE(f.queue.uploaded().project_id.empty());
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
    TEST_ASSERT_EQUAL_STRING("one", f.only().content->c_str());
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("one", f.uploads.back().c_str());
    TEST_ASSERT_TRUE(f.end().at_target);
    TEST_ASSERT_TRUE(f.queue.empty());
    TEST_ASSERT_EQUAL(2, f.uploads.size());
}

// ============================================================================
// The text that went up
// ============================================================================

// The queue remembers the text that went up. It does not remember newer text that waits.
void test_the_queue_remembers_the_text_that_went_up(void) {
    Fake f;
    f.save("book", "aaaa");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    // New text of the same length comes during the upload.
    f.now = kStart + kQuiet + kSecond;
    f.save("book", "baaa");
    f.now = kStart + kQuiet + 2 * kSecond;
    TEST_ASSERT_TRUE(f.end().at_target);
    TEST_ASSERT_EQUAL_STRING("book", f.queue.uploaded().project_id.c_str());
    TEST_ASSERT_EQUAL_HEX32(hashOf("aaaa"), f.queue.uploaded().hash);
    TEST_ASSERT_EQUAL(4, f.queue.uploaded().length);
    // The new text goes up after its quiet period. Then the queue remembers that text.
    f.now = kStart + kQuiet + kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_TRUE(f.end().at_target);
    TEST_ASSERT_EQUAL_HEX32(hashOf("baaa"), f.queue.uploaded().hash);
}

// The queue remembers the length of the text that went up also when the new text that waits
// has another length.
void test_the_queue_remembers_the_length_of_the_text_that_went_up(void) {
    Fake f;
    f.save("book", "aaaa");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    f.now = kStart + kQuiet + kSecond;
    f.save("book", "b");
    f.now = kStart + kQuiet + 2 * kSecond;
    f.end();
    TEST_ASSERT_EQUAL_HEX32(hashOf("aaaa"), f.queue.uploaded().hash);
    TEST_ASSERT_EQUAL(4, f.queue.uploaded().length);
    // The user goes back to the text that GitHub has: it needs no upload.
    f.now = kStart + kMinute;
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", "aaaa"));
    TEST_ASSERT_TRUE(f.queue.empty());
}

// The hash has 32 bits: two texts can have the same hash. "sqmcqq" and "jkbgq" have the same
// hash (a search of the host found them). The queue compares the length of the text also,
// thus the two texts stay two texts.
void test_two_texts_with_the_same_hash_and_other_lengths_stay_two_texts(void) {
    const char* a = "sqmcqq";
    const char* b = "jkbgq";
    TEST_ASSERT_EQUAL_HEX32(0x02B8B409u, BackupQueue::hashBytes(a, 6));
    TEST_ASSERT_EQUAL(BackupQueue::hashBytes(a, 6), BackupQueue::hashBytes(b, 5));

    // The same hash, another length: this is other text. It replaces the text that waits.
    Fake f;
    f.save("book", a);
    f.now = kStart + kSecond;
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", b));
    TEST_ASSERT_EQUAL_STRING(b, f.only().content->c_str());
    f.now = kStart + kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING(b, f.uploads.back().c_str());
    f.end();
    // GitHub has "b". The text "a" has the same hash: it is other text, thus it waits.
    f.now = kStart + kMinute;
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", a));
    TEST_ASSERT_EQUAL_STRING(a, f.only().content->c_str());
}

// GitHub has an older text than the device. The queue must not count the text of the device as
// on GitHub: a new save of that text would remove it from the queue.
void test_a_text_that_did_not_go_up_does_not_count_as_uploaded(void) {
    Fake f;
    f.save("book", "aaaa");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    f.now = kStart + kQuiet + kSecond;
    f.save("book", "baaa");
    f.now = kStart + kQuiet + 2 * kSecond;
    f.end();
    // The upload of the new text fails.
    f.now = kStart + kQuiet + kSecond + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL(Status::FAILED, f.end(failure(Error::NETWORK)).status);
    // Later the device saves the same text again: for example when the user presses "Sync
    // now".
    f.now = kStart + 5 * kMinute;
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", "baaa"));
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
    TEST_ASSERT_EQUAL(Result::OK, f.queue.requestSyncNow());
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("baaa", f.uploads.back().c_str());
    TEST_ASSERT_TRUE(f.end().at_target);
}

// ============================================================================
// The arguments and the limit
// ============================================================================

void test_the_arguments_of_a_new_text(void) {
    Fake f;
    TEST_ASSERT_EQUAL(Result::INVALID_ARG, f.queue.queue("book", nullptr, f.now));
    TEST_ASSERT_EQUAL(Result::INVALID_ARG, f.save("", "one"));
    TEST_ASSERT_EQUAL(Result::INVALID_ARG, f.save("a/b", "one"));
    TEST_ASSERT_EQUAL(Result::INVALID_SIZE, f.save("book", std::string(BackupQueue::kMaxContentBytes + 1, 'a').c_str()));
    TEST_ASSERT_TRUE(f.queue.empty());
    // A text at the limit goes in the queue. An empty document does not change the backup:
    // GitHub keeps the last text.
    TEST_ASSERT_EQUAL(Result::OK, f.save("book", std::string(BackupQueue::kMaxContentBytes, 'a').c_str()));
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
    TEST_ASSERT_EQUAL(Result::OK, f.save("notes", ""));
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
}

// The queue holds 16 projects. A project that waits makes room when its upload ended.
void test_the_queue_holds_16_projects(void) {
    Fake f;
    for (int i = 0; i < 16; ++i) {
        TEST_ASSERT_EQUAL(Result::OK, f.save(("p" + std::to_string(i)).c_str(), "text"));
    }
    TEST_ASSERT_EQUAL(Result::NO_MEM, f.save("p16", "text"));
    // The text of a project that waits still changes.
    TEST_ASSERT_EQUAL(Result::OK, f.save("p3", "new text"));
    TEST_ASSERT_EQUAL(16, f.queue.items().size());
    f.now = kStart + kQuiet;
    f.upload();
    TEST_ASSERT_EQUAL(Result::OK, f.save("p16", "text"));
    TEST_ASSERT_EQUAL(16, f.queue.items().size());
}

// The status shows a wait, an upload, and the result of the last upload.
void test_the_status(void) {
    Fake f;
    TEST_ASSERT_EQUAL(Status::IDLE, f.status());
    // Without text that waits, the status is the result of the last upload.
    TEST_ASSERT_EQUAL(Status::SUCCESS, f.queue.status(Status::SUCCESS));
    TEST_ASSERT_EQUAL(Status::FAILED, f.queue.status(Status::FAILED));
    f.save("book", "one");
    TEST_ASSERT_EQUAL(Status::QUEUED, f.status());
    f.now = kStart + kQuiet;
    f.attempt();
    TEST_ASSERT_EQUAL(Status::SYNCING, f.status());
    // Text that waits after a failure shows the failure until the next attempt ends.
    f.end(failure(Error::NETWORK));
    TEST_ASSERT_EQUAL(Status::FAILED, f.status());
    f.now = kStart + kQuiet + 30 * kSecond;
    f.attempt();
    TEST_ASSERT_EQUAL(Status::SYNCING, f.status());
    f.end();
    TEST_ASSERT_EQUAL(Status::SUCCESS, f.status());
}

void test_failed_upload_for_old_target_does_not_poison_new_target(void) {
    Fake f;
    f.save("p1", "draft");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());

    // User changes target/token while upload is in flight.
    f.queue.targetChanged();
    f.queue.clearRetries();

    UploadResult fail = refusedConflict();
    fail.error = Error::AUTH;
    fail.retry = false;
    Outcome out = f.end(fail, /*at_target=*/false);
    TEST_ASSERT_FALSE(out.recorded);
    TEST_ASSERT_EQUAL(1, f.queue.items().size());
    TEST_ASSERT_EQUAL(0, f.only().failures);
    TEST_ASSERT_EQUAL(0, f.only().retry_at_ms);
    TEST_ASSERT_FALSE(f.only().conflicted);

    // Item uploads cleanly to the new target after the quiet period.
    f.now += kQuiet;
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_FALSE(f.item->conflicted);
    f.end();
    TEST_ASSERT_TRUE(f.queue.empty());
}

void test_status_stays_failed_when_another_project_succeeds(void) {
    Fake f;
    f.save("p1", "first");
    f.save("p2", "second");
    f.now = kStart + kQuiet;

    // p1 fails and enters backoff.
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("p1", f.item->project_id.c_str());
    f.end(failure(Error::NETWORK));
    TEST_ASSERT_EQUAL(Status::FAILED, f.status());

    // p2 succeeds, updating last_result to SUCCESS, while p1 is still in failure backoff.
    TEST_ASSERT_TRUE(f.attempt());
    TEST_ASSERT_EQUAL_STRING("p2", f.item->project_id.c_str());
    f.end();
    TEST_ASSERT_EQUAL(Status::SUCCESS, f.last);
    TEST_ASSERT_EQUAL(Status::FAILED, f.status());
}

void test_clear_during_upload_ignores_orphaned_result_after_reenable(void) {
    Fake f;
    f.save("p1", "draft");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());

    // Backup turned off (clears queue) and back on before upload finishes.
    f.queue.clear();
    Outcome out = f.end(UploadResult{}, /*at_target=*/true, /*enabled=*/true);
    TEST_ASSERT_FALSE(out.recorded);
    TEST_ASSERT_TRUE(f.queue.uploaded().project_id.empty());
}

void test_dot_project_ids_are_rejected(void) {
    TEST_ASSERT_FALSE(BackupQueue::isValidProjectId("."));
    TEST_ASSERT_FALSE(BackupQueue::isValidProjectId(".."));
}

void test_sync_now_does_not_skip_backoff_for_in_flight_failure(void) {
    Fake f;
    f.save("p1", "draft");
    f.now = kStart + kQuiet;
    TEST_ASSERT_TRUE(f.attempt());

    // Sync now requested while p1 is already uploading.
    TEST_ASSERT_EQUAL(Result::OK, f.queue.requestSyncNow());
    f.end(failure(Error::AUTH));
    // Must still wait 15 minutes instead of retrying immediately.
    TEST_ASSERT_TRUE(f.waits());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_the_hash);
    RUN_TEST(test_the_wait_after_a_failure);
    RUN_TEST(test_when_a_text_is_due);
    RUN_TEST(test_the_project_id);
    RUN_TEST(test_the_same_waiting_text_does_not_start_the_quiet_period_again);
    RUN_TEST(test_new_text_during_the_upload_after_five_minutes_waits);
    RUN_TEST(test_new_text_during_a_successful_retry_starts_without_a_failure);
    RUN_TEST(test_two_projects_with_the_same_text_each_go_up);
    RUN_TEST(test_the_uploaded_text_of_another_project_does_not_wait_during_an_upload);
    RUN_TEST(test_a_new_text_waits_for_the_quiet_period);
    RUN_TEST(test_new_text_starts_the_quiet_period_again);
    RUN_TEST(test_text_that_changes_goes_after_five_minutes);
    RUN_TEST(test_without_a_network_the_text_waits);
    RUN_TEST(test_a_failure_of_the_network_waits_longer_each_time);
    RUN_TEST(test_a_failure_of_the_configuration_waits_15_minutes);
    RUN_TEST(test_a_new_token_or_target_removes_the_wait_after_a_failure);
    RUN_TEST(test_a_success_removes_the_text_and_remembers_the_upload);
    RUN_TEST(test_the_last_uploaded_text_does_not_wait_again);
    RUN_TEST(test_the_last_uploaded_text_during_an_upload_of_other_text_stays);
    RUN_TEST(test_a_conflict_copy_gives_the_status_conflict);
    RUN_TEST(test_a_conflict_without_a_copy_makes_the_next_attempt_write_the_second_file);
    RUN_TEST(test_a_failure_without_a_conflict_keeps_the_flag);
    RUN_TEST(test_new_text_after_a_conflict_clears_the_flag);
    RUN_TEST(test_a_success_ends_the_conflict_of_the_text_that_waits);
    RUN_TEST(test_a_success_ends_the_conflict_when_the_token_changes_during_the_upload);
    RUN_TEST(test_a_new_target_ends_the_conflict);
    RUN_TEST(test_a_failure_without_a_chance_removes_the_text);
    RUN_TEST(test_new_text_during_an_upload_without_a_chance_stays);
    RUN_TEST(test_new_text_during_an_upload_goes_after_a_quiet_period);
    RUN_TEST(test_an_upload_to_the_old_target_does_not_count_for_the_new_target);
    RUN_TEST(test_each_project_has_its_own_text);
    RUN_TEST(test_the_queue_remembers_one_upload);
    RUN_TEST(test_sync_now_starts_the_upload_at_once);
    RUN_TEST(test_sync_now_uploads_each_project);
    RUN_TEST(test_a_failed_sync_now_waits_before_the_next_attempt);
    RUN_TEST(test_sync_now_again_starts_a_new_attempt_without_a_wait);
    RUN_TEST(test_sync_now_gives_one_upload_to_each_project);
    RUN_TEST(test_new_text_before_a_sync_now_upload_goes_with_the_request);
    RUN_TEST(test_text_after_a_sync_now_waits_for_the_quiet_period);
    RUN_TEST(test_new_text_during_a_sync_now_upload_waits_for_the_quiet_period);
    RUN_TEST(test_off_removes_the_text_and_the_result_of_a_running_upload);
    RUN_TEST(test_a_new_target_gets_the_same_text_again);
    RUN_TEST(test_a_new_target_during_an_upload_gets_the_text);
    RUN_TEST(test_the_queue_remembers_the_text_that_went_up);
    RUN_TEST(test_the_queue_remembers_the_length_of_the_text_that_went_up);
    RUN_TEST(test_two_texts_with_the_same_hash_and_other_lengths_stay_two_texts);
    RUN_TEST(test_a_text_that_did_not_go_up_does_not_count_as_uploaded);
    RUN_TEST(test_the_arguments_of_a_new_text);
    RUN_TEST(test_the_queue_holds_16_projects);
    RUN_TEST(test_the_status);
    RUN_TEST(test_failed_upload_for_old_target_does_not_poison_new_target);
    RUN_TEST(test_status_stays_failed_when_another_project_succeeds);
    RUN_TEST(test_clear_during_upload_ignores_orphaned_result_after_reenable);
    RUN_TEST(test_dot_project_ids_are_rejected);
    RUN_TEST(test_sync_now_does_not_skip_backoff_for_in_flight_failure);
    return UNITY_END();
}
