#pragma once

#include <atomic>
#include <cstdint>

namespace ai_request {

// Longest time for one request, in milliseconds. The AI service limits each wait for data, but a
// stream that sends data without an end can run longer.
constexpr int64_t kLimitMs = 120000;

// The number of the request that the UI task accepts, and the rule of its time limit.
//
// The UI task changes the state. The task of the request only reads the number: the functions of
// the request run there, and each of them puts an event in the queue of the UI task with that
// number. Thus the number is atomic, and only the UI task reads and changes the other members.
//
// Each new request and each cancel gets the next number. An event of an older number is stale,
// and the UI task deletes it. This is how the UI stops the events of a request after a cancel,
// also when one is on the way from the task of the request.
class State {
public:
    // The number of the request that the UI task accepts now
    uint32_t current() const { return id_.load(); }

    // True when an event of the request `request_id` belongs to the request that the UI task
    // accepts now. Any task can call the function.
    bool isCurrent(uint32_t request_id) const { return request_id == id_.load(); }

    // End the request that runs, if there is one. Each event that is on the way is stale after
    // this, and the time limit stops.
    void cancel() {
        ++id_;
        running_ = false;
    }

    // The service took the request at `now_ms`, in milliseconds. The time limit starts.
    void started(int64_t now_ms) {
        start_ms_ = now_ms;
        running_ = true;
    }

    // The request ended. The time limit stops.
    void ended() { running_ = false; }

    // True when the service took the request and it did not end.
    bool running() const { return running_; }

    // True when the request did not end in the time of the limit.
    bool timedOut(int64_t now_ms) const { return running_ && now_ms - start_ms_ >= kLimitMs; }

private:
    std::atomic<uint32_t> id_{0};
    // True from `started()` to `ended()`. The start time alone cannot say this: a request can
    // start at the first millisecond after a reset.
    bool running_ = false;
    int64_t start_ms_ = 0;
};

}  // namespace ai_request
