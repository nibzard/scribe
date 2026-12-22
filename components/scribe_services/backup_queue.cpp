#include "backup_queue.h"

#include <algorithm>
#include <new>
#include <utility>

bool BackupQueue::isValidProjectId(const std::string& project_id) {
    if (project_id.empty() || project_id.size() > kMaxProjectIdLength ||
        project_id == "." || project_id == "..") {
        return false;
    }
    for (char ch : project_id) {
        // The id is one part of a path: no slash, and no control character.
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7F || c == '/') {
            return false;
        }
    }
    return true;
}

uint32_t BackupQueue::hashBytes(const char* data, size_t length) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < length; ++i) {
        hash ^= static_cast<unsigned char>(data[i]);
        hash *= 16777619u;
    }
    hash ^= static_cast<uint32_t>(length) * 2654435761u;
    return hash;
}

int64_t BackupQueue::retryDelayMs(BackupError error, int failures) {
    const bool transient = error == BackupError::NETWORK || error == BackupError::SERVER ||
                           error == BackupError::RATE_LIMITED;
    int64_t delay = transient ? kRetryNetworkMs : kRetryConfigMs;
    for (int i = 1; i < failures && delay < kRetryMaxMs; ++i) {
        delay *= 2;
    }
    return std::min(delay, kRetryMaxMs);
}

bool BackupQueue::isDue(const Item& item, int64_t now) {
    if (now < item.retry_at_ms) {
        return false;
    }
    if (now - item.first_change_ms >= kForceAfterMs) {
        return true;
    }
    return now - item.last_change_ms >= kQuietPeriodMs;
}

bool BackupQueue::remembers(const std::string& project_id, uint32_t hash, size_t length) const {
    return project_id == uploaded_.project_id && hash == uploaded_.hash && length == uploaded_.length;
}

void BackupQueue::erase(const Item* item) {
    for (auto it = items_.begin(); it != items_.end(); ++it) {
        if (it->get() == item) {
            items_.erase(it);
            return;
        }
    }
}

BackupQueue::Result BackupQueue::queue(const std::string& project_id,
                                       std::shared_ptr<const std::string> content, int64_t now) {
    if (!content) {
        return Result::INVALID_ARG;
    }
    if (!isValidProjectId(project_id)) {
        return Result::INVALID_ARG;
    }
    if (content->size() > kMaxContentBytes) {
        return Result::INVALID_SIZE;
    }
    // An empty document does not change the backup. GitHub keeps the last text.
    if (content->empty()) {
        return Result::OK;
    }

    const uint32_t hash = hashBytes(content->data(), content->size());
    // An upload of this project runs with other text. GitHub gets that text, thus this text
    // must go after it, although GitHub has it from the last upload.
    const bool other_text_goes_up = in_flight_ && in_flight_->project_id == project_id;
    if (!other_text_goes_up && remembers(project_id, hash, content->size())) {
        // GitHub has this text from the last upload. Text that was different does not need an
        // upload now.
        for (const auto& item : items_) {
            if (item->project_id == project_id) {
                erase(item.get());
                break;
            }
        }
        return Result::OK;
    }

    for (const auto& item : items_) {
        if (item->project_id != project_id) {
            continue;
        }
        if (item->hash == hash && item->content->size() == content->size()) {
            return Result::OK;  // The same text waits already.
        }
        // The new text replaces the text that waits. The new text was not in a conflict.
        item->content = std::move(content);
        item->hash = hash;
        item->last_change_ms = now;
        item->conflicted = false;
        return Result::OK;
    }

    if (items_.size() >= kMaxQueuedProjects) {
        return Result::NO_MEM;
    }
    auto* created = new (std::nothrow) Item();
    if (!created) {
        return Result::NO_MEM;
    }
    std::shared_ptr<Item> item(created);
    item->project_id = project_id;
    item->content = std::move(content);
    item->hash = hash;
    item->first_change_ms = now;
    item->last_change_ms = now;
    items_.push_back(std::move(item));
    return Result::OK;
}

BackupQueue::Result BackupQueue::requestSyncNow() {
    if (items_.empty()) {
        return Result::NOT_FOUND;
    }
    // The request is for the text that waits now. A text that the queue gets later has no mark.
    // An item whose upload already runs does not get the mark, so a failure still backs off.
    for (const auto& item : items_) {
        if (item != in_flight_) {
            item->sync_now = true;
        }
    }
    return Result::OK;
}

std::shared_ptr<BackupQueue::Item> BackupQueue::nextDue(int64_t now, bool online) {
    // The device is offline most of the time. The text waits for a network.
    if (items_.empty() || !online) {
        return nullptr;
    }
    for (const auto& candidate : items_) {
        // The mark of "Sync now" gives one upload without a wait. The rules apply again after
        // that upload, also when it failed.
        if (candidate->sync_now || isDue(*candidate, now)) {
            candidate->sync_now = false;
            in_flight_ = candidate;
            in_flight_generation_ = clear_generation_;
            return candidate;
        }
    }
    return nullptr;
}

BackupQueue::Outcome BackupQueue::applyResult(const std::shared_ptr<Item>& item,
                                             const std::shared_ptr<const std::string>& uploaded,
                                             const UploadResult& result, bool target_is_current,
                                             bool enabled, int64_t now) {
    Outcome outcome;
    const bool orphaned = (item != in_flight_) || (in_flight_generation_ != clear_generation_);
    in_flight_ = nullptr;
    if (!enabled || orphaned) {
        erase(item.get());
        return outcome;
    }
    if (result.error != BackupError::NONE && !target_is_current) {
        // The user changed the target or the token during a failed upload. Do not poison
        // the new target with the old target's failure, backoff, or conflict state.
        item->failures = 0;
        item->retry_at_ms = 0;
        item->first_change_ms = now;
        return outcome;
    }
    outcome.recorded = true;

    const bool same_text = item->content == uploaded;
    if (result.error == BackupError::NONE) {
        outcome.status = result.conflict_copy_saved ? BackupStatus::CONFLICT : BackupStatus::SUCCESS;
        item->conflicted = false;
        if (target_is_current) {
            // The text that went up is on GitHub at the current target. The item can hold
            // newer text that waits, thus the hash comes from the text of the upload.
            uploaded_.project_id = item->project_id;
            uploaded_.hash = hashBytes(uploaded->data(), uploaded->size());
            uploaded_.length = uploaded->size();
            outcome.at_target = true;
        }
        if (same_text && target_is_current) {
            erase(item.get());
        } else {
            // The item holds newer text that came during the upload, or the user changed the
            // target or the token during the upload. That text is not at the current target:
            // it goes to GitHub when the task of the backup comes back.
            item->failures = 0;
            item->retry_at_ms = 0;
            item->first_change_ms = now;
        }
        return outcome;
    }

    ++item->failures;
    item->retry_at_ms = now + retryDelayMs(result.error, item->failures);
    if (result.conflict_detected) {
        item->conflicted = true;
    }
    outcome.status = BackupStatus::FAILED;
    outcome.error = result.error;
    if (!result.retry && same_text) {
        // A new attempt with the same text cannot succeed.
        erase(item.get());
    }
    return outcome;
}

BackupStatus BackupQueue::status(BackupStatus last_result) const {
    if (syncing()) {
        return BackupStatus::SYNCING;
    }
    if (items_.empty()) {
        return last_result;
    }
    // Text waits. A failure shows until the next attempt ends.
    for (const auto& item : items_) {
        if (item->failures > 0) {
            return BackupStatus::FAILED;
        }
    }
    return BackupStatus::QUEUED;
}

void BackupQueue::clear() {
    items_.clear();
    ++clear_generation_;
}

void BackupQueue::clearRetries() {
    for (const auto& item : items_) {
        item->failures = 0;
        item->retry_at_ms = 0;
    }
}

void BackupQueue::targetChanged() {
    // The other target does not have the text of the last upload.
    uploaded_ = Uploaded{};
    for (const auto& item : items_) {
        // A new file on GitHub: no conflict is possible.
        item->conflicted = false;
    }
}
