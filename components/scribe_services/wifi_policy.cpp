// ABOUTME: Decides when the device has WiFi on: on demand only, or also by schedule for the backup.
// ABOUTME: Pure logic with no I/O. The UI task asks it on every tick and gives it the events.
#include "wifi_policy.h"

void WiFiPolicy::setMode(Mode mode) {
    if (mode == mode_) {
        return;
    }
    mode_ = mode;
    // A choice of the user gives the automatic attempts a new start.
    failures_ = 0;
    not_before_ms_ = 0;
}

void WiFiPolicy::hold(Holder holder) {
    holder_[static_cast<int>(holder)] = true;
}

void WiFiPolicy::release(Holder holder) {
    holder_[static_cast<int>(holder)] = false;
}

bool WiFiPolicy::held(Holder holder) const {
    return holder_[static_cast<int>(holder)];
}

bool WiFiPolicy::anyHolder() const {
    for (int i = 0; i < kHolderCount; i++) {
        if (holder_[i]) {
            return true;
        }
    }
    return false;
}

bool WiFiPolicy::automaticAllowed(int64_t now_ms) const {
    if (mode_ != Mode::Auto || !backup_usable_ || gaveUp()) {
        return false;
    }
    if (now_ms < not_before_ms_) {
        return false;
    }
    return last_auto_start_ms_ < 0 || now_ms - last_auto_start_ms_ >= kMinIntervalMs;
}

bool WiFiPolicy::wantConnection(int64_t now_ms, bool backup_pending) const {
    if (starting_ || connected_) {
        return false;
    }
    if (anyHolder()) {
        return true;
    }
    return backup_pending && automaticAllowed(now_ms);
}

bool WiFiPolicy::wantStop(int64_t now_ms, bool backup_pending) {
    if (anyHolder()) {
        // A request keeps the WiFi on, with no time limit. The request is work: the grace
        // period starts when the last request releases the connection.
        last_work_ms_ = now_ms;
        return false;
    }
    if (starting_) {
        // A failed automatic attempt ends here: the WiFi manager would try again on its
        // own, and the policy sets the wait. A start that does not connect in time ends too.
        return auto_failed_ || now_ms - start_ms_ >= kStartTimeoutMs;
    }
    if (!connected_) {
        return false;
    }
    if (backup_pending && backup_usable_) {
        // Work goes on: the grace period starts when the work ends.
        last_work_ms_ = now_ms;
        return false;
    }
    const int64_t since_work = last_work_ms_ > connected_ms_ ? last_work_ms_ : connected_ms_;
    return now_ms - since_work >= kGraceMs;
}

void WiFiPolicy::onStart(int64_t now_ms, bool automatic) {
    starting_ = true;
    start_automatic_ = automatic;
    auto_failed_ = false;
    start_ms_ = now_ms;
    if (automatic) {
        last_auto_start_ms_ = now_ms;
    }
}

void WiFiPolicy::onConnected(int64_t now_ms) {
    starting_ = false;
    start_automatic_ = false;
    auto_failed_ = false;
    connected_ = true;
    connected_ms_ = now_ms;
    last_work_ms_ = now_ms;
    // A success ends the backoff.
    failures_ = 0;
    not_before_ms_ = 0;
}

void WiFiPolicy::onAttemptFailed(int64_t now_ms) {
    if (!start_automatic_) {
        // A request keeps the WiFi on. The WiFi manager tries again, and the request shows
        // the failure.
        return;
    }
    if (failures_ < 3) {
        not_before_ms_ = now_ms + kBackoffMs[failures_];
    }
    failures_++;
    auto_failed_ = true;
}

void WiFiPolicy::onStopped() {
    starting_ = false;
    start_automatic_ = false;
    auto_failed_ = false;
    connected_ = false;
    connected_ms_ = 0;
    last_work_ms_ = 0;
}

int64_t WiFiPolicy::nextAutomaticMs(int64_t now_ms, bool backup_pending) const {
    if (!backup_pending || mode_ != Mode::Auto || !backup_usable_ || gaveUp()) {
        return -1;
    }
    if (starting_ || connected_) {
        return 0;
    }
    int64_t wait_ms = 0;
    if (now_ms < not_before_ms_) {
        wait_ms = not_before_ms_ - now_ms;
    }
    if (last_auto_start_ms_ >= 0) {
        const int64_t since_start = now_ms - last_auto_start_ms_;
        if (since_start < kMinIntervalMs && kMinIntervalMs - since_start > wait_ms) {
            wait_ms = kMinIntervalMs - since_start;
        }
    }
    return wait_ms;
}
