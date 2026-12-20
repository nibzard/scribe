#pragma once
#include "key_pipeline.h"
#include "sdkconfig.h"

namespace BleKeyboard {
#if CONFIG_BT_NIMBLE_ENABLED && !CONFIG_SCRIBE_BLE_PROBE && !CONFIG_SCRIBE_WOKWI_SIM
constexpr bool available = true;
#else
constexpr bool available = false;
#endif
enum class State { Off, Starting, Idle, Scanning, Results, Connecting, Connected, Searching,
                   Failed, Unsupported, Unavailable };
struct Device {
    char name[33] = {};
    int rssi = 0;
};
struct Status {
    static constexpr int capacity = 8;
    State state = State::Off;
    bool enabled = false;
    bool paired = false;
    char name[33] = {};
    int count = 0;
    Device devices[capacity] = {};
    unsigned generation = 0;
};
enum class Action { Scan, Select, Forget, Cancel };

// Called by the UI task after Wi-Fi has initialized. The callback runs on the BLE host.
void init(KeyCallback callback, bool radioReady);
Status status();
bool enable(bool on);
bool request(Action action, int index = -1, unsigned generation = 0);
void suspend();
void resume();
}
