#include "space_hold_detector.h"
#include <esp_log.h>
#include <esp_timer.h>

static const char* TAG = "SCRIBE_SPACE_HOLD";

SpaceHoldDetector::SpaceHoldDetector() : hold_timer_(nullptr) {
}

SpaceHoldDetector::~SpaceHoldDetector() {
    if (hold_timer_) {
        esp_timer_delete(hold_timer_);
    }
}

void SpaceHoldDetector::init() {
    const esp_timer_create_args_t timer_args = {
        .callback = &holdTimerCallback,
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "space_hold",
        .skip_unhandled_events = false
    };

    esp_timer_create(&timer_args, &hold_timer_);
    ESP_LOGI(TAG, "Space hold detector initialized");
}

bool SpaceHoldDetector::processEvent(const KeyEvent& event) {
    if (event.key != KeyEvent::Key::SPACE) {
        return false;
    }

    if (event.pressed) {
        // A new press always starts the hold time. Thus a lost release event cannot block
        // the Space key.
        hold_deadline_us_.store(esp_timer_get_time() + kHoldDurationUs);
        state_.store(kPressed);
        stopHoldTimer();
        startHoldTimer();
        return true;
    }

    // The release. Only the first change from kPressed to kIdle is a tap. When the hold time
    // ended first, the state is kHoldExpired: the release does nothing.
    uint8_t expected = kPressed;
    if (!state_.compare_exchange_strong(expected, kIdle)) {
        return true;
    }

    stopHoldTimer();
    if (tap_cb_) {
        tap_cb_();
    }
    return true;
}

void SpaceHoldDetector::startHoldTimer() {
    if (hold_timer_) {
        esp_timer_start_once(hold_timer_, kHoldDurationUs);
    }
}

void SpaceHoldDetector::stopHoldTimer() {
    if (hold_timer_) {
        esp_timer_stop(hold_timer_);
    }
}

void SpaceHoldDetector::holdTimerCallback(void* arg) {
    SpaceHoldDetector* detector = static_cast<SpaceHoldDetector*>(arg);

    // The callback of an earlier press can run after a new press started the timer again.
    // That callback is for the earlier press: the hold time of the new press did not end.
    if (esp_timer_get_time() < detector->hold_deadline_us_.load()) {
        return;
    }

    // The release can come at the same moment. Only one of the two changes wins.
    uint8_t expected = kPressed;
    if (!detector->state_.compare_exchange_strong(expected, kHoldExpired)) {
        return;
    }

    if (detector->hud_cb_) {
        detector->hud_cb_();
    }
}
