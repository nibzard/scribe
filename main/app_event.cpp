// ABOUTME: The functions that put an event in the queue of the UI task (`app_event.h`).
// ABOUTME: The UI task is the only reader of the queue. `app_main.cpp` calls these functions,
// ABOUTME: and the storage task sends the results of its requests with `postResultEvent()`.

#include "app_event.h"

#include <esp_log.h>
#include <new>

static const char* TAG = "SCRIBE_EVENTS";

void postEvent(EventType type, int int_param, uint32_t param2, uint64_t u64_param) {
    Event ev{};
    ev.type = type;
    ev.int_param = int_param;
    ev.param2 = param2;
    ev.u64_param = u64_param;
    if (xQueueSend(g_event_queue, &ev, 0) != pdTRUE) {
        ESP_LOGW(TAG, "The UI event queue is full. Event %d is dropped.", static_cast<int>(type));
    }
}

void postWakeEvent(EventType type) {
    Event ev{};
    ev.type = type;
    (void)xQueueSend(g_event_queue, &ev, 0);
}

void postResultEvent(EventType type, int int_param, uint32_t param2, uint64_t u64_param) {
    Event ev{};
    ev.type = type;
    ev.int_param = int_param;
    ev.param2 = param2;
    ev.u64_param = u64_param;
    if (xQueueSend(g_event_queue, &ev, portMAX_DELAY) != pdTRUE) {
        ESP_LOGE(TAG, "The result of event %d is not delivered.", static_cast<int>(type));
    }
}

bool postStringEvent(EventType type, const std::string& value) {
    std::string* param = new (std::nothrow) std::string(value);
    if (!param) {
        ESP_LOGW(TAG, "No memory for event %d.", static_cast<int>(type));
        return false;
    }
    Event ev{};
    ev.type = type;
    ev.data = param;
    if (xQueueSend(g_event_queue, &ev, 0) != pdTRUE) {
        delete param;
        ESP_LOGW(TAG, "The UI event queue is full. Event %d is dropped.", static_cast<int>(type));
        return false;
    }
    return true;
}

bool takeStringParam(const Event& event, std::string& out) {
    std::string* param = static_cast<std::string*>(event.data);
    if (!param) {
        return false;
    }
    out = std::move(*param);
    delete param;
    return true;
}
