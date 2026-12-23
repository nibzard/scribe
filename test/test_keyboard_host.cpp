// ABOUTME: Host tests for the tasks of the USB keyboard host (components/scribe_input/keyboard_host.*).
// ABOUTME: The tests run the two tasks step by step on a fake USB host library and a fake clock.

#include <unity.h>
#include "keyboard_host.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <memory>
#include <vector>

// -------------------------------------------------------------------------------------------------
// The fake FreeRTOS, the fake clock, the fake USB host library, and the fake HID driver.
//
// A task of the firmware is a function with an endless loop. A test calls that function for
// one step. The step ends in two cases. The task waits without a time limit, or the task
// deletes itself. A wait with a time limit makes the clock move. The first wait of a step
// returns its timeout to the task, so that the task handles that result. The second wait of
// a step ends the step.
// -------------------------------------------------------------------------------------------------

namespace fake {

// The task waits in a call that has no time limit.
struct Blocked {};
// The task deleted itself.
struct Ended {};

constexpr const char* kLibTask = "usb_lib";
constexpr const char* kKbdTask = "kbd_host";
// One tick of the system is 10 ms in the configuration of the device.
constexpr int64_t kTickUs = 10 * 1000;

// A task that the firmware made. `xTaskCreate` puts the function and its argument here.
struct Task {
    TaskFunction_t function = nullptr;
    void* arg = nullptr;
    int created = 0;   // The calls of `xTaskCreate` that succeeded, from the start of the test
    int deleted = 0;   // The calls of `vTaskDelete(nullptr)` in the task, from the start of the test
    bool alive = false;  // The task exists: it did not delete itself after `xTaskCreate`
    bool returned = false;  // The function returned, which a task of FreeRTOS does not do
};

// A device on the port. The handle of the driver is a pointer to this struct.
struct Device {
    hid_host_dev_params_t params = {};
    hid_host_interface_event_cb_t callback = nullptr;
    void* callback_arg = nullptr;
    bool listed = true;          // False after the second call of `hid_host_device_close`
    bool close_started = false;  // The first call of `hid_host_device_close` came
};

struct Event {
    enum class Kind { Connect, Report, Disconnect } kind;
    Device* device = nullptr;
    std::array<uint8_t, 8> report = {};
};

struct State {
    // The USB host library
    bool host_installed = false;
    bool host_install_fails = false;
    int lib_unblocks = 0;  // The calls of `usb_host_lib_unblock` that no task took
    int devices_freed = 0;  // The calls of `usb_host_device_free_all`
    std::deque<uint32_t> lib_flags;  // The flags that the library returns, one for each call

    // The HID driver
    bool hid_installed = false;
    std::deque<Event> events;  // The events that wait for the task of the keyboard
    int handle_events_failures = 0;  // The calls of `hid_host_handle_events` that give an error
    std::array<uint8_t, 8> current_report = {};  // The report of the event that runs

    // The tasks
    Task lib_task;
    Task kbd_task;
    const char* task_create_fails_for = nullptr;  // The name of a task that cannot be made
    bool tasks_run_on_delay = true;  // `vTaskDelay` gives the time to the tasks that wait

    // The clock
    int64_t now_us = 0;
};

State state;
std::vector<std::unique_ptr<Device>> devices;
hid_host_driver_event_cb_t driver_callback = nullptr;
void* driver_callback_arg = nullptr;

const char* current_task = "test";
int waits_left_in_step = 0;
bool in_scheduler = false;

void reset() {
    state = State{};
    devices.clear();
    driver_callback = nullptr;
    driver_callback_arg = nullptr;
    current_task = "test";
    waits_left_in_step = 0;
    in_scheduler = false;
}

Task& task(const char* name) {
    return std::strcmp(name, kLibTask) == 0 ? state.lib_task : state.kbd_task;
}

// The handle of the driver points to an incomplete type. The fake device is behind it.
hid_host_device_handle_t toHandle(Device* dev) {
    return reinterpret_cast<hid_host_device_handle_t>(dev);
}

Device* toDevice(hid_host_device_handle_t handle) {
    return reinterpret_cast<Device*>(handle);
}

// Runs a task from its first line until the step ends (see the comment at the top).
void runStep(const char* name) {
    Task& t = task(name);
    const int saved_waits = waits_left_in_step;
    const char* caller = current_task;
    waits_left_in_step = 1;
    current_task = name;
    try {
        t.function(t.arg);
        t.returned = true;
    } catch (const Blocked&) {
    } catch (const Ended&) {
    }
    current_task = caller;
    waits_left_in_step = saved_waits;
}

// Gives the event of the driver to the firmware, as the driver does in `hid_host_handle_events`.
void deliver(const Event& event) {
    Device* device = event.device;
    switch (event.kind) {
        case Event::Kind::Connect:
            driver_callback(toHandle(device), HID_HOST_DRIVER_EVENT_CONNECTED, driver_callback_arg);
            break;
        case Event::Kind::Report:
            state.current_report = event.report;
            device->callback(toHandle(device), HID_HOST_INTERFACE_EVENT_INPUT_REPORT,
                             device->callback_arg);
            break;
        case Event::Kind::Disconnect:
            // The driver closes the interface. That call tells the user through the callback.
            hid_host_device_close(toHandle(device));
            break;
    }
}

}  // namespace fake

extern "C" {

BaseType_t xTaskCreate(TaskFunction_t function, const char* const name, uint32_t, void* parameters,
                       UBaseType_t, TaskHandle_t* created_task) {
    if (fake::state.task_create_fails_for != nullptr &&
        std::strcmp(fake::state.task_create_fails_for, name) == 0) {
        return pdFAIL;
    }
    fake::Task& task = fake::task(name);
    task.function = function;
    task.arg = parameters;
    task.alive = true;
    ++task.created;
    if (created_task != nullptr) {
        *created_task = &task;
    }
    return pdPASS;
}

void vTaskDelay(TickType_t ticks) {
    fake::state.now_us += static_cast<int64_t>(ticks) * fake::kTickUs;
    if (!fake::state.tasks_run_on_delay || fake::in_scheduler) {
        return;
    }
    // The scheduler gives the time to the tasks that wait. Each task runs one step.
    fake::in_scheduler = true;
    for (const char* name : {fake::kLibTask, fake::kKbdTask}) {
        fake::Task& task = fake::task(name);
        if (task.function == nullptr || !task.alive || std::strcmp(name, fake::current_task) == 0) {
            continue;
        }
        fake::runStep(name);
    }
    fake::in_scheduler = false;
}

void vTaskDelete(TaskHandle_t handle) {
    // The firmware passes nullptr only: a task deletes itself.
    (void)handle;
    fake::Task& task = fake::task(fake::current_task);
    ++task.deleted;
    task.alive = false;
    throw fake::Ended{};
}

int64_t esp_timer_get_time(void) {
    return fake::state.now_us;
}

esp_err_t usb_host_install(const usb_host_config_t*) {
    if (fake::state.host_installed) {
        return ESP_ERR_INVALID_STATE;
    }
    if (fake::state.host_install_fails) {
        return ESP_FAIL;
    }
    fake::state.host_installed = true;
    return ESP_OK;
}

esp_err_t usb_host_uninstall(void) {
    if (!fake::state.host_installed) {
        return ESP_ERR_INVALID_STATE;
    }
    fake::state.host_installed = false;
    return ESP_OK;
}

esp_err_t usb_host_lib_handle_events(TickType_t timeout_ticks, uint32_t* event_flags_ret) {
    if (!fake::state.host_installed) {
        return ESP_ERR_INVALID_STATE;
    }
    if (event_flags_ret != nullptr) {
        *event_flags_ret = 0;
    }
    // The task of the library waits without a time limit.
    if (timeout_ticks != portMAX_DELAY) {
        return ESP_ERR_TIMEOUT;
    }
    if (fake::state.lib_unblocks > 0) {
        --fake::state.lib_unblocks;
        return ESP_OK;
    }
    if (!fake::state.lib_flags.empty()) {
        if (event_flags_ret != nullptr) {
            *event_flags_ret = fake::state.lib_flags.front();
        }
        fake::state.lib_flags.pop_front();
        return ESP_OK;
    }
    throw fake::Blocked{};
}

esp_err_t usb_host_lib_unblock(void) {
    ++fake::state.lib_unblocks;
    return ESP_OK;
}

esp_err_t usb_host_device_free_all(void) {
    ++fake::state.devices_freed;
    return ESP_OK;
}

esp_err_t hid_host_install(const hid_host_driver_config_t* config) {
    if (fake::state.hid_installed) {
        return ESP_ERR_INVALID_STATE;
    }
    fake::state.hid_installed = true;
    fake::driver_callback = config->callback;
    fake::driver_callback_arg = config->callback_arg;
    return ESP_OK;
}

esp_err_t hid_host_uninstall(void) {
    fake::state.hid_installed = false;
    return ESP_OK;
}

esp_err_t hid_host_device_open(hid_host_device_handle_t hid_dev_handle,
                               const hid_host_device_config_t* config) {
    fake::Device* device = fake::toDevice(hid_dev_handle);
    device->callback = config->callback;
    device->callback_arg = config->callback_arg;
    return ESP_OK;
}

esp_err_t hid_host_device_close(hid_host_device_handle_t hid_dev_handle) {
    fake::Device* device = fake::toDevice(hid_dev_handle);
    if (!device->listed) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!device->close_started) {
        // The first call stops the interface and tells the user through the callback. The
        // user calls the function again from that callback.
        device->close_started = true;
        device->callback(toHandle(device), HID_HOST_INTERFACE_EVENT_DISCONNECTED, device->callback_arg);
        return ESP_OK;
    }
    // The second call removes the interface.
    device->listed = false;
    device->callback = nullptr;
    return ESP_OK;
}

esp_err_t hid_host_handle_events(uint32_t timeout) {
    if (!fake::state.hid_installed) {
        return ESP_ERR_INVALID_STATE;
    }
    if (fake::state.handle_events_failures > 0) {
        --fake::state.handle_events_failures;
        return ESP_FAIL;
    }
    if (!fake::state.events.empty()) {
        const fake::Event event = fake::state.events.front();
        fake::state.events.pop_front();
        fake::deliver(event);
        return ESP_OK;
    }
    // The task of the keyboard waits for a report without a time limit.
    if (timeout == portMAX_DELAY) {
        throw fake::Blocked{};
    }
    if (fake::waits_left_in_step == 0) {
        throw fake::Blocked{};
    }
    --fake::waits_left_in_step;
    fake::state.now_us += static_cast<int64_t>(timeout) * fake::kTickUs;
    return ESP_ERR_TIMEOUT;
}

esp_err_t hid_host_device_get_params(hid_host_device_handle_t hid_dev_handle,
                                     hid_host_dev_params_t* dev_params) {
    *dev_params = fake::toDevice(hid_dev_handle)->params;
    return ESP_OK;
}

esp_err_t hid_host_device_get_raw_input_report_data(hid_host_device_handle_t, uint8_t* data,
                                                    size_t data_length_max, size_t* data_length) {
    *data_length = std::min<size_t>(fake::state.current_report.size(), data_length_max);
    std::memcpy(data, fake::state.current_report.data(), *data_length);
    return ESP_OK;
}

esp_err_t hid_host_device_start(hid_host_device_handle_t) {
    return ESP_OK;
}

esp_err_t hid_host_get_device_info(hid_host_device_handle_t, hid_host_dev_info_t* dev_info) {
    *dev_info = {};
    return ESP_OK;
}

esp_err_t hid_class_request_set_idle(hid_host_device_handle_t, uint8_t, uint8_t) {
    return ESP_OK;
}

esp_err_t hid_class_request_set_protocol(hid_host_device_handle_t, hid_report_protocol_t) {
    return ESP_OK;
}

}  // extern "C"

// -------------------------------------------------------------------------------------------------
// The tests
// -------------------------------------------------------------------------------------------------

namespace {

constexpr uint8_t kA = 0x04;  // The usage of the letter A in the boot protocol
constexpr int kOneSecondInTicks = 100;

using Report = std::array<uint8_t, 8>;

// The key events that the host gave to its callback.
struct Key {
    bool pressed;
    bool repeat;
    KeyEvent::Key key;
};

std::vector<Key> keys;

KeyboardHost& host() {
    return KeyboardHost::getInstance();
}

}  // namespace

// The host is a singleton. A test needs a host with a new state. `KeyboardHost` names this
// struct as a friend, thus the struct is in the global namespace.
struct KeyboardHostTestPeer {
    static void reset() {
        KeyboardHost& h = host();
        // A copy of a pipeline is not safe: its tracker calls back the pipeline that the
        // copy was made from. The reset is the way to make the state new.
        h.pipeline_.reset();
        h.connected_ = false;
        h.running_ = false;
        h.initialized_ = false;
        h.hid_device_handle_ = nullptr;
        h.device_subclass_ = 0;
        h.device_proto_ = 0;
        h.report_len_warned_ = false;
        h.keyboard_task_exists_ = false;
        h.lib_task_state_ = KeyboardHost::LibTaskState::Gone;
        h.events_error_warned_ = false;
    }
};

namespace {

// Puts a boot keyboard on the port. The task of the keyboard sees it at its next step.
fake::Device& plugKeyboard(uint8_t protocol = HID_PROTOCOL_KEYBOARD) {
    auto device = std::make_unique<fake::Device>();
    device->params.addr = static_cast<uint8_t>(fake::devices.size() + 1);
    device->params.iface_num = 0;
    device->params.sub_class = HID_SUBCLASS_BOOT_INTERFACE;
    device->params.proto = protocol;
    fake::devices.push_back(std::move(device));
    fake::state.events.push_back({fake::Event::Kind::Connect, fake::devices.back().get(), {}});
    return *fake::devices.back();
}

// Puts a report of the keyboard in the queue of the driver.
void sendReport(fake::Device& device, const Report& report) {
    fake::state.events.push_back({fake::Event::Kind::Report, &device, report});
}

// The keyboard leaves the port.
void unplugKeyboard(fake::Device& device) {
    fake::state.events.push_back({fake::Event::Kind::Disconnect, &device, {}});
}

// Runs one step of a task. The function returns false when the firmware did not make the
// task, or when the task ended.
bool runTask(const char* name) {
    fake::Task& task = fake::task(name);
    if (task.function == nullptr || !task.alive) {
        return false;
    }
    fake::runStep(name);
    return true;
}

// The boot keyboard of `startWithKeyboard`.
fake::Device* keyboard = nullptr;

// Installs the host, starts it, and puts a boot keyboard on the port. The task of the
// keyboard opens the keyboard.
void startWithKeyboard() {
    TEST_ASSERT_EQUAL(ESP_OK, host().init());
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    keyboard = &plugKeyboard();
    // The task of the keyboard opens the keyboard at its first step.
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_TRUE(host().isConnected());
}

int repeats() {
    int count = 0;
    for (const Key& key : keys) {
        if (key.repeat) {
            ++count;
        }
    }
    return count;
}

}  // namespace

void setUp() {
    fake::reset();
    keys.clear();
    KeyboardHostTestPeer::reset();
    host().setCallback([](const KeyEvent& event) {
        keys.push_back({event.pressed, event.repeat, event.key});
    });
}

void tearDown() {}

// A wait of the task that ends without a report is a normal result while the user holds a
// key. The task must stay: it polls the repeat of the key, and it gets the release.
void test_a_held_key_keeps_the_task_and_gets_its_repeats(void) {
    startWithKeyboard();
    fake::state.now_us = 1000000;
    sendReport(*keyboard, Report{0, 0, kA, 0, 0, 0, 0, 0});
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_EQUAL(1, keys.size());
    TEST_ASSERT_TRUE(keys[0].pressed);
    TEST_ASSERT_FALSE(keys[0].repeat);

    // 0.8 s pass without a report. Each step is one wait of the task that ends after 10 ms.
    for (int step = 0; step < 80; ++step) {
        TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    }
    // The first repeat comes 0.5 s after the press, then one repeat comes each 35 ms.
    TEST_ASSERT_INT_WITHIN(2, 8, repeats());
    TEST_ASSERT_EQUAL(0, fake::task(fake::kKbdTask).deleted);
    TEST_ASSERT_TRUE(host().isRunning());

    // The release comes after the hold, and the task is there to get it.
    sendReport(*keyboard, Report{});
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_EQUAL(2 + repeats(), keys.size());
    TEST_ASSERT_FALSE(keys.back().pressed);
    TEST_ASSERT_EQUAL(0, fake::task(fake::kKbdTask).deleted);
}

// A session of "Send to Computer" and a session of the USB drive mode stop the host and
// start it again. Each session must leave one task of each kind, not one task more.
void test_stop_and_start_leave_one_task_of_each_kind(void) {
    keys.clear();
    TEST_ASSERT_EQUAL(ESP_OK, host().init());
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    TEST_ASSERT_TRUE(runTask(fake::kLibTask));
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));

    for (int session = 0; session < 5; ++session) {
        TEST_ASSERT_EQUAL(ESP_OK, host().stop());
        TEST_ASSERT_FALSE(host().isRunning());
        TEST_ASSERT_EQUAL(ESP_OK, host().start());
        TEST_ASSERT_TRUE(host().isRunning());
        TEST_ASSERT_TRUE(runTask(fake::kLibTask));
        TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    }

    // The task of the keyboard stays. The task of the library leaves at each stop.
    TEST_ASSERT_EQUAL(1, fake::task(fake::kKbdTask).created);
    TEST_ASSERT_EQUAL(0, fake::task(fake::kKbdTask).deleted);
    TEST_ASSERT_EQUAL(6, fake::task(fake::kLibTask).created);
    TEST_ASSERT_EQUAL(5, fake::task(fake::kLibTask).deleted);
    TEST_ASSERT_FALSE(fake::task(fake::kLibTask).returned);
    TEST_ASSERT_FALSE(fake::task(fake::kKbdTask).returned);
}

// `stop` closes the keyboard. A key that is down sends its release, so that no key stays
// down on the screen.
void test_stop_closes_the_keyboard_and_releases_the_keys_that_are_down(void) {
    startWithKeyboard();
    sendReport(*keyboard, Report{0, 0, kA, 0, 0, 0, 0, 0});
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_EQUAL(1, keys.size());

    TEST_ASSERT_EQUAL(ESP_OK, host().stop());
    TEST_ASSERT_EQUAL(2, keys.size());
    TEST_ASSERT_FALSE(keys[1].pressed);
    TEST_ASSERT_FALSE(host().isConnected());
    TEST_ASSERT_FALSE(host().isRunning());
    // The driver removed the interface: the close needs two calls.
    TEST_ASSERT_FALSE(keyboard->listed);
}

// A second `start` and a second `stop` change nothing.
void test_a_second_start_or_stop_changes_nothing(void) {
    TEST_ASSERT_EQUAL(ESP_OK, host().init());
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    TEST_ASSERT_EQUAL(1, fake::task(fake::kLibTask).created);
    TEST_ASSERT_EQUAL(1, fake::task(fake::kKbdTask).created);

    TEST_ASSERT_EQUAL(ESP_OK, host().stop());
    TEST_ASSERT_EQUAL(ESP_OK, host().stop());
    TEST_ASSERT_EQUAL(1, fake::task(fake::kLibTask).created);
    TEST_ASSERT_EQUAL(1, fake::task(fake::kLibTask).deleted);
}

// A `stop` before the first `start` makes no task and gives no error.
void test_a_stop_before_the_first_start_does_nothing(void) {
    TEST_ASSERT_EQUAL(ESP_OK, host().init());
    TEST_ASSERT_EQUAL(ESP_OK, host().stop());
    TEST_ASSERT_EQUAL(0, fake::task(fake::kLibTask).created);
    TEST_ASSERT_EQUAL(0, fake::task(fake::kKbdTask).created);
}

// The app starts the host also when `init` failed. Without the USB host library, a task of
// the host has nothing to do: the task of the library would ask the library without a stop.
void test_start_without_an_installed_host_makes_no_task(void) {
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, host().start());
    TEST_ASSERT_FALSE(host().isRunning());
    TEST_ASSERT_EQUAL(0, fake::task(fake::kLibTask).created);
    TEST_ASSERT_EQUAL(0, fake::task(fake::kKbdTask).created);

    fake::state.host_install_fails = true;
    TEST_ASSERT_EQUAL(ESP_FAIL, host().init());
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, host().start());
    TEST_ASSERT_EQUAL(0, fake::task(fake::kLibTask).created);
    TEST_ASSERT_EQUAL(0, fake::task(fake::kKbdTask).created);
}

// A task that the system cannot make gives an error. The next `start` tries again and
// makes the task that is missing.
void test_a_task_that_the_system_cannot_make_does_not_stop_the_next_start(void) {
    TEST_ASSERT_EQUAL(ESP_OK, host().init());

    fake::state.task_create_fails_for = fake::kKbdTask;
    TEST_ASSERT_EQUAL(ESP_ERR_NO_MEM, host().start());
    TEST_ASSERT_FALSE(host().isRunning());
    TEST_ASSERT_EQUAL(0, fake::task(fake::kKbdTask).created);
    TEST_ASSERT_EQUAL(0, fake::task(fake::kLibTask).created);

    fake::state.task_create_fails_for = fake::kLibTask;
    TEST_ASSERT_EQUAL(ESP_ERR_NO_MEM, host().start());
    TEST_ASSERT_FALSE(host().isRunning());
    TEST_ASSERT_EQUAL(1, fake::task(fake::kKbdTask).created);
    TEST_ASSERT_EQUAL(0, fake::task(fake::kLibTask).created);

    fake::state.task_create_fails_for = nullptr;
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    TEST_ASSERT_TRUE(host().isRunning());
    TEST_ASSERT_EQUAL(1, fake::task(fake::kKbdTask).created);
    TEST_ASSERT_EQUAL(1, fake::task(fake::kLibTask).created);
}

// Between `stop` and the next `start`, the task of the keyboard sees the events of the
// driver: a keyboard that comes on the port opens. The host gives no key then. A repeat of
// a key that was down also does not come.
void test_a_stopped_host_opens_a_keyboard_but_gives_no_key(void) {
    TEST_ASSERT_EQUAL(ESP_OK, host().init());
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    TEST_ASSERT_EQUAL(ESP_OK, host().stop());

    fake::Device& keyboard = plugKeyboard();
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_TRUE(host().isConnected());
    sendReport(keyboard, Report{0, 0, kA, 0, 0, 0, 0, 0});
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_EQUAL(0, keys.size());

    // The next `start` gives the keys of the keyboard again.
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    sendReport(keyboard, Report{0, 0, kA, 0, 0, 0, 0, 0});
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_EQUAL(1, keys.size());
    TEST_ASSERT_TRUE(keys[0].pressed);
}

// An error of `hid_host_handle_events` is no reason to end the task: no task of the
// keyboard would come back. The task waits one tick and tries again.
void test_an_error_of_the_driver_does_not_end_the_task(void) {
    startWithKeyboard();
    fake::state.handle_events_failures = 1;
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_EQUAL(0, fake::task(fake::kKbdTask).deleted);
    TEST_ASSERT_FALSE(fake::task(fake::kKbdTask).returned);

    sendReport(*keyboard, Report{0, 0, kA, 0, 0, 0, 0, 0});
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_EQUAL(1, keys.size());
}

// The keyboard leaves the port. The driver tells the host, and the host closes the
// keyboard and releases the keys that are down.
void test_a_keyboard_that_leaves_the_port_closes(void) {
    startWithKeyboard();
    sendReport(*keyboard, Report{0, 0, kA, 0, 0, 0, 0, 0});
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_EQUAL(1, keys.size());

    unplugKeyboard(*keyboard);
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_EQUAL(2, keys.size());
    TEST_ASSERT_FALSE(keys[1].pressed);
    TEST_ASSERT_FALSE(host().isConnected());
    TEST_ASSERT_FALSE(keyboard->listed);
    TEST_ASSERT_TRUE(host().isRunning());
}

// A device that is not a keyboard, for example a mouse, stays closed.
void test_a_device_that_is_not_a_keyboard_stays_closed(void) {
    keys.clear();
    TEST_ASSERT_EQUAL(ESP_OK, host().init());
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    plugKeyboard(HID_PROTOCOL_MOUSE);
    TEST_ASSERT_TRUE(runTask(fake::kKbdTask));
    TEST_ASSERT_FALSE(host().isConnected());
    TEST_ASSERT_EQUAL(0, keys.size());
}

// The task of the library handles the flags of the library: it frees the devices when the
// last client is gone.
void test_the_task_of_the_library_frees_the_devices_of_a_lib_without_clients(void) {
    keys.clear();
    TEST_ASSERT_EQUAL(ESP_OK, host().init());
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    fake::state.lib_flags.push_back(USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS);
    fake::state.lib_flags.push_back(USB_HOST_LIB_EVENT_FLAGS_ALL_FREE);
    TEST_ASSERT_TRUE(runTask(fake::kLibTask));
    TEST_ASSERT_EQUAL(1, fake::state.devices_freed);
    TEST_ASSERT_EQUAL(0, fake::task(fake::kLibTask).deleted);
}

// `stop` waits for the task of the library. When that task does not leave in one second,
// `stop` gives an error and the task of the library is not gone. The next `start` waits
// again, then it makes one task.
void test_a_stop_that_waits_too_long_gives_an_error_and_the_next_start_waits_again(void) {
    keys.clear();
    TEST_ASSERT_EQUAL(ESP_OK, host().init());
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    TEST_ASSERT_TRUE(runTask(fake::kLibTask));

    // The task of the library gets no time: it cannot leave.
    fake::state.tasks_run_on_delay = false;
    const int64_t start_us = fake::state.now_us;
    TEST_ASSERT_EQUAL(ESP_ERR_TIMEOUT, host().stop());
    TEST_ASSERT_EQUAL(kOneSecondInTicks * fake::kTickUs, fake::state.now_us - start_us);
    TEST_ASSERT_EQUAL(0, fake::task(fake::kLibTask).deleted);

    // The task of the library gets its time. It leaves, and `start` makes one task.
    fake::state.tasks_run_on_delay = true;
    TEST_ASSERT_EQUAL(ESP_OK, host().start());
    TEST_ASSERT_TRUE(host().isRunning());
    TEST_ASSERT_EQUAL(1, fake::task(fake::kLibTask).deleted);
    TEST_ASSERT_EQUAL(2, fake::task(fake::kLibTask).created);
    TEST_ASSERT_EQUAL(1, fake::task(fake::kKbdTask).created);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_held_key_keeps_the_task_and_gets_its_repeats);
    RUN_TEST(test_stop_and_start_leave_one_task_of_each_kind);
    RUN_TEST(test_stop_closes_the_keyboard_and_releases_the_keys_that_are_down);
    RUN_TEST(test_a_second_start_or_stop_changes_nothing);
    RUN_TEST(test_a_stop_before_the_first_start_does_nothing);
    RUN_TEST(test_start_without_an_installed_host_makes_no_task);
    RUN_TEST(test_a_task_that_the_system_cannot_make_does_not_stop_the_next_start);
    RUN_TEST(test_a_stopped_host_opens_a_keyboard_but_gives_no_key);
    RUN_TEST(test_an_error_of_the_driver_does_not_end_the_task);
    RUN_TEST(test_a_keyboard_that_leaves_the_port_closes);
    RUN_TEST(test_a_device_that_is_not_a_keyboard_stays_closed);
    RUN_TEST(test_the_task_of_the_library_frees_the_devices_of_a_lib_without_clients);
    RUN_TEST(test_a_stop_that_waits_too_long_gives_an_error_and_the_next_start_waits_again);
    return UNITY_END();
}
