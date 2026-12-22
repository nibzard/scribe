# Spec — Bluetooth keyboard (BLE HID over GATT)

**Status:** Approved 2026-12-20. Section 8 has the decisions.
**Date:** 2026-12-20
**Branch:** `feat/ble-keyboard-service`
**Implementation plan:** `docs/plans/ble-keyboard.md`
**Related:** `SPECS.md` sections 2.6, 3.8, 3.13, 6.2, 6.3; `feat/wifi-chip-power-lifecycle` (in progress)

This directory (`docs/specs/`, `docs/plans/`) is a home for feature documents that are
too long for `SPECS.md`. When the feature ships, its behavior and copy move into `SPECS.md`
and its implementation notes move into `DOCS.MD` section 3.

---

## Implementation notes

The product firmware now includes the Bluetooth screen and keyboard service. Use
`README.md` for current pairing steps and `DOCS.MD` section 3.6.5 for the runtime
design. The original design below records the targets and alternatives. These
implementation decisions supersede its proposed paths and settings.

- The UI lives in `screen_bluetooth.*` and uses `settings.bluetooth` and `ble.*`.
  Bluetooth defaults to off. The switch and selected peer are local NVS preferences
  in `scribe_kbd`. Removing an SD card does not move the pairing to another device.
- The service in `components/scribe_input/ble_keyboard.cpp` uses the NimBLE host
  task for all GATT procedures, key mapping and repeat. A callout wakes the task
  for held keys and reconnect deadlines. The UI receives ordinary KeyEvent values.
- The host has a 10 KiB stack. Two bond slots allow safe replacement of the selected
  peer. Only the selected peer is eligible for automatic reconnect. Successful
  subscription removes the old peer. The shared link remains under Wi-Fi ownership.
- The separately built serial probe is for diagnostics and excludes the editor
  service. Wokwi excludes both.

## 0. Summary

Scribe targets the Logitech MX Mechanical Mini and MX Keys Mini over Bluetooth LE.
The MX Mechanical Mini passed the radio probe. The [original K380 Y-R0056](https://support.logi.com/hc/en-us/articles/360023464473-K380-Technical-Specifications)
requires Bluetooth Classic, which the ESP32-C6 does not support. The flows below
describe the planned product. The opt-in probe only tests input over serial.

The ESP32-P4 has no radio. The BLE controller is the ESP32-C6 of the M5Tab5, the same chip
that does Wi-Fi. The P4 talks to the C6 over the SDIO link of ESP-Hosted. The host stack on
the P4 is NimBLE. ESP-Hosted 1.4.0, the version in the project, carries the HCI traffic of
NimBLE over that link.

The firmware gets a second key pipeline for the Bluetooth keyboard, next to the pipeline of
the USB keyboard. Both pipelines make `KeyEvent` values for the UI task. The editor, the
key map, the key bindings, and the screens do not change.

The feature is off by default. The device remembers one keyboard.

---

## 1. Goal and non-goals

### Goal
- The user types on an MX Mechanical Mini or an MX Keys Mini with no cable and no receiver.
- The device keeps the pairing after a restart and after sleep.
- The keyboard connects again by itself when it is on.
- Typing latency stays below the target of `SPECS.md` section 1 (20 ms on average).
- With the feature off, the firmware starts no Bluetooth stack, no task, and gives no power
  to the C6 for Bluetooth.

### Non-goals (not in this version)
- Classic Bluetooth keyboards and mice. The C6 controller is BLE only.
- BLE mice, media keys, and consumer control keys. `KeyEvent` has no such key.
- A keyboard that supports the report protocol only (section 4.4 explains the boot protocol).
- Entry of a passkey on the device.
- More than one paired keyboard at a time. "Pair new keyboard" replaces the paired
  keyboard (section 2.2).
- A keyboard with a private address that changes (RPA, resolvable private address).
- A Bluetooth keyboard that wakes the device.
- The LED state of the keyboard (Caps Lock) sent from the device.
- An update of the C6 firmware from the device (section 7, risk R1).

---

## 2. User experience

### 2.1 Where the user finds the feature
The Advanced screen gets a row "Bluetooth keyboard" after the row "Wi-Fi" (the row is in
`components/scribe_ui/ui_screens/screen_advanced.cpp:59`). The row opens the screen
"Bluetooth keyboard".

The screen has, from top to bottom:
- The title.
- The status line (section 2.3).
- The switch On / Off.
- The list of the keyboards that the device found during a pairing.
- The buttons "Pair new keyboard", "Forget keyboard", and "Back".

The keys on the screen are the keys of the Wi-Fi screen: Up, Down, Tab, and Shift+Tab move
the selection. Enter selects. Esc goes back. The selected row stays in view (the Settings
screen does this in `screen_settings.cpp:465-478`; the Wi-Fi screen does not).

### 2.2 Pairing
1. The user turns the switch on. The status line shows "Not connected" or
   "Searching for the paired keyboard..." when a keyboard is paired.
2. The user holds an Easy-Switch key for three seconds until its LED flashes rapidly.
3. The user selects "Pair new keyboard". The device scans for 30 seconds. The list shows
   each keyboard with its name and its signal strength.
4. The user selects a keyboard. The device connects and pairs. The pairing is "Just Works":
   the device asks for no code.
5. The status line shows "Connected to {name}". The device shows the toast
   "Keyboard connected: {name}".
6. When the device finds no keyboard, the list shows "No keyboard found". The user can
   start a new search.

**Change the keyboard.** "Pair new keyboard" is available when a keyboard is paired. The
device disconnects the paired keyboard, then scans (steps 3 to 5). When the new pairing is
complete, the device forgets the old keyboard. The user does not select "Forget keyboard"
first. "Forget keyboard" is for the case where the user wants no keyboard.

### 2.3 Status line
| State of the keyboard | Text |
|---|---|
| The switch is off | Bluetooth keyboard is off |
| No keyboard is paired | No keyboard paired |
| Paired, not in range | Searching for the paired keyboard... |
| Paired, connecting | Connecting to {name}... |
| Connected | Connected to {name} |
| Pairing in progress | Pairing with {name}... |

The device shows no toast when the keyboard disconnects. A keyboard disconnects when it
sleeps, and a toast each time would be noise. The status line has the information.

### 2.4 Behavior with the other parts of the device

| Situation | Behavior |
|---|---|
| A USB keyboard and a Bluetooth keyboard are on | Both keyboards type. The keyboard layout setting applies to both. Each keyboard has its own Caps Lock state and its own key repeat. |
| "Send to Computer" runs | The Bluetooth keyboard stays on. Esc on the Bluetooth keyboard stops the sending. The USB keyboard host stops as today (`components/scribe_export/send_to_computer.cpp:190`). |
| USB drive mode runs | The Bluetooth keyboard stays on. Esc on the Bluetooth keyboard returns to the screen. |
| Sleep | Before the device sleeps, the firmware stops the Bluetooth keyboard. After the wake, the firmware starts it, and the keyboard connects again. |
| Power off | The firmware stops the Bluetooth keyboard. The pairing stays in the memory. |
| Wi-Fi is off and the Bluetooth keyboard is on | The C6 has power. The Wi-Fi and the Bluetooth keyboard share the C6 and the SDIO link (section 4.7). |
| The switch goes off | The firmware disconnects the keyboard, stops the Bluetooth stack, and removes the power of the C6 when Wi-Fi is off too. The pairing stays. |

A Bluetooth keyboard does not wake the device. The power button and the touch screen wake
the device, as today. The firmware shows no text for the sleep, because the display is off.
The string `power.sleeping` ("Press any key to wake") had no reader. It left `en.json` and
`SPECS.md` on 2026-12-22. `DOCS.MD` section 3.13 has the wake sources.

---

## 3. Exact on-screen copy

The firmware shows the text of `assets/strings/en.json`. `{name}` is the name of the
keyboard. The keys follow the pattern of the `wifi.*` keys.

Settings row:
- `settings.bluetooth` → **Bluetooth keyboard**

Screen, pairing, and errors:
- `bluetooth.status_off` → **Bluetooth keyboard is off**
- `bluetooth.status_no_keyboard` → **No keyboard paired**
- `bluetooth.status_searching` → **Searching for the paired keyboard...**
- `bluetooth.status_disconnected` → **Not connected**
- `bluetooth.status_connected` → **Connected to {name}**
- `bluetooth.connecting` → **Connecting to {name}...**
- `bluetooth.pairing` → **Pairing with {name}...**
- `bluetooth.pair` → **Pair new keyboard**
- `bluetooth.searching` → **Searching... Press a pairing key on the keyboard.**
- `bluetooth.searching_timer` → **{seconds} seconds left**
- `bluetooth.no_keyboards` → **No keyboard found**
- `bluetooth.connected_toast` → **Keyboard connected: {name}**
- `bluetooth.forget` → **Forget keyboard**
- `bluetooth.forget_confirm` → **Forget {name}?<br><br>Press a pairing key on the keyboard to connect it again.**
- `bluetooth.forget_yes` → **Forget**
- `bluetooth.forget_no` → **Cancel**
- `bluetooth.pair_failed` → **The device cannot pair with {name}. Try again.**
- `bluetooth.connect_failed` → **The device cannot connect to {name}.**
- `bluetooth.unsupported` → **The device cannot use {name}. The keyboard has no boot protocol. Try another keyboard.**
- `bluetooth.busy` → **A pairing or a connection is in progress. Try again in a moment.**
- `bluetooth.unavailable` → **The Bluetooth keyboard cannot start. Check the Wi-Fi module.**

The copy uses three dots (`...`) as the `wifi.*` keys do. The fonts show a box for an
ellipsis outside ASCII.

---

## 4. Technical design

### 4.1 Radio path
```
NimBLE host (P4)  --ble_transport_to_ll_*_impl-->  ESP-Hosted HCI  --SDIO-->  C6 controller (VHCI)
```
- ESP-Hosted 1.4.0 fills the hooks of the NimBLE transport layer in
  `managed_components/espressif__esp_hosted/host/drivers/bt/vhci_drv.c`: `ble_transport_ll_init`
  (line 134), `ble_transport_to_ll_acl_impl` (line 140), `ble_transport_to_ll_cmd_impl` (line 173).
  The receive path is `hci_rx_handler` (lines 47-119).
- ESP-Hosted links its sources with `WHOLE_ARCHIVE`, thus its definitions replace the weak
  stubs of `hci_stub_drv.c:56-68` (`CMakeLists.txt:40-44`, `:81`).
- On the C6, the slave firmware runs the BLE controller and the VHCI interface
  (`slave/main/slave_bt.c:199-229`).
- At boot, the P4 logs the features of the C6 (`host/drivers/transport/transport_drv.c:361-373`).
  The log "HCI over SDIO" and "BLE only" shows that the C6 firmware has the BLE controller.

### 4.2 Configuration
Add to `sdkconfig.defaults`:

```
# Bluetooth LE keyboard. The BLE controller is the ESP32-C6 over the ESP-Hosted SDIO link.
CONFIG_BT_ENABLED=y
CONFIG_BT_CONTROLLER_DISABLED=y
CONFIG_BT_NIMBLE_ENABLED=y
CONFIG_BT_BLUEDROID_ENABLED=n
# The ESP-IDF build selects the UART transport when the controller is off. The UART transport
# and ESP-Hosted define the same functions, thus the link fails when this option is on.
CONFIG_BT_NIMBLE_TRANSPORT_UART=n
CONFIG_ESP_HOSTED_ENABLE_BT_NIMBLE=y
CONFIG_ESP_HOSTED_NIMBLE_HCI_VHCI=y
# The pairing must survive a restart. Without this option the bonds are in the RAM only.
CONFIG_BT_NIMBLE_NVS_PERSIST=y
CONFIG_BT_NIMBLE_MAX_BONDS=1
# The internal RAM of the P4 is nearly full when the Wi-Fi is up (about 22 KB free). The
# Bluetooth controller is on the C6, thus the buffers of the host need no DMA memory and
# can live in the PSRAM.
CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL=y
# The low-water mark of the host task was 1300 bytes of 4096 in a scan.
CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE=5120
CONFIG_BT_NIMBLE_ROLE_PERIPHERAL=n
CONFIG_BT_NIMBLE_ROLE_BROADCASTER=n
```

Facts behind the options:
- `BT_CONTROLLER_DISABLED` is the only choice on the ESP32-P4 (`components/bt/Kconfig:37-53`).
- `BT_NIMBLE_TRANSPORT_UART` is on by default when the controller is off
  (`components/bt/host/nimble/Kconfig.in:1356`). The example of ESP-Hosted sets it off for
  the same reason.
- `BT_NIMBLE_NVS_PERSIST` is off by default (`Kconfig.in:278`).
- `BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL` is the default (`Kconfig.in:2-35`). With it,
  `nimble_port_init` fails after the Wi-Fi is up: the internal heap has 22 KB free, and the
  host needs about 60 KB for its buffers. Phase 0 measured this.
- The host task of NimBLE has a stack of 4096 bytes by default (`Kconfig.in:58`). The
  low-water mark in a scan was 1300 bytes (Phase 0), thus the stack is 5120 bytes.

`sdkconfig.wokwi` gets `# CONFIG_BT_ENABLED is not set`. The simulator has no C6.

The header `ble_keyboard.h` defines `SCRIBE_BLE_AVAILABLE` from `CONFIG_BT_ENABLED`,
`CONFIG_BT_NIMBLE_ENABLED`, and `CONFIG_ESP_HOSTED_ENABLE_BT_NIMBLE`. The pattern is
`SCRIBE_WIFI_AVAILABLE` in `components/scribe_services/wifi_manager.h:21-25`. When the macro
is 0, every method returns `ESP_ERR_NOT_SUPPORTED`.

### 4.3 Component layout and the key pipeline
The transport-agnostic parts of the key path are `KeyReportTracker`, `KeyTextMapper`, and
`KeyRepeater`. They have no USB code and they have host tests. The USB-bound parts are the
two callbacks of `KeyboardHost` and its task loop.

Today `KeyboardHost` owns the chain and keeps it private: `parseHIDReport`
(`keyboard_host.h:85`), `handleKey` (`keyboard_host.cpp:247`), and `emitAutoRepeat`
(`keyboard_host.cpp:270`). The task loop of the USB host polls `emitAutoRepeat` every 10 ms
(`keyboard_host.cpp:301-325`).

The change:
```
components/scribe_input/key_pipeline.h/.cpp   NEW. tracker + mapper + repeater, transport-free.
components/scribe_input/keyboard_host.*       Uses KeyPipeline. USB adapter only.
components/scribe_ble/                        NEW component.
  CMakeLists.txt
  hogp.h/.cpp            UUID constants and pure helpers of HID over GATT.
  ble_keyboard.h/.cpp    The service: NimBLE, GAP, GATT, bonding, reconnect, worker task.
components/scribe_services/hosted_link.h/.cpp  NEW. Power and transport of the C6 (section 4.7).
```

`KeyPipeline` has this API:
```cpp
class KeyPipeline {
public:
    using KeyCallback = std::function<void(const KeyEvent&)>;
    void setCallback(KeyCallback callback);
    // A report of 8 bytes or more in the boot protocol. Byte 0 has the modifiers.
    void ingestReport(const uint8_t* report, size_t len, int64_t now_us);
    // The task loop of each transport calls this function every 10 ms.
    void pollRepeat(int64_t now_us);
    // Forgets the held keys and the repeat. The function sends no event.
    void reset();
};
```

The time is a parameter, as in `KeyRepeater::onKey`. Thus the host tests inject the time,
and the file has no `esp_timer.h`. Each transport passes `esp_timer_get_time()`.

`KeyboardHost` and `BleKeyboard` each own a `KeyPipeline`. `app_main.cpp` gives both
pipelines the same callback that posts `KEY_EVENT` to `g_event_queue`
(`main/app_main.cpp:1629-1639`). Each pipeline has its own `KeyTextMapper`, thus its own
Caps Lock and dead-key state (`keymap.h:77-78`).

### 4.4 HID over GATT: discovery and the boot protocol
After a connection, the device does these steps in order. Each step is a GATT request with
a callback. A failure ends the connection with an error.

| Step | Request | UUID |
|---|---|---|
| 1 | Find the HID service | `0x1812` |
| 2 | Read the characteristics of the service | `ble_gattc_disc_all_chrs` |
| 3 | Write 0 (boot protocol) to Protocol Mode, when the keyboard has it | `0x2A4E` |
| 4 | Write 1 (exit suspend) to HID Control Point, when the keyboard has it | `0x2A4C` |
| 5 | Subscribe to the Boot Keyboard Input Report | `0x2A22` |

The UUIDs are in `~/esp/esp-idf/components/bt/host/nimble/nimble/nimble/host/services/hid/include/services/hid/ble_svc_hid.h:29-41`.

In the boot protocol, the notification is the same report of 8 bytes as a USB keyboard:
byte 0 has the modifiers, byte 1 is 0, and bytes 2 to 7 have the keys. The device passes
the report to `KeyPipeline::ingestReport` with no change.

When the keyboard has the Report characteristic (`0x2A4D`) and no Boot Keyboard Input
Report, the device shows `bluetooth.unsupported` and ends the connection. The report
protocol needs a parser of the Report Map (`0x2A4B`). That parser is a later version.

A report in the boot protocol fits in the default MTU of 23 bytes. The device does not
request a larger MTU.

### 4.5 Security and bonding
- The pairing is "Just Works" with bonding: `sm_bonding = 1`, `sm_mitm = 0`, `sm_sc = 1`,
  `sm_io_cap = BLE_SM_IO_CAP_NO_IO`, `sm_our_key_dist = ENC | ID`,
  `sm_their_key_dist = ENC | ID` (fields of `ble_hs_cfg`, `host/ble_hs.h:274-402`).
- With `BLE_SM_IO_CAP_NO_IO`, the event `BLE_GAP_EVENT_PASSKEY_ACTION` has the action
  `BLE_SM_IOACT_NONE`. The host must call `ble_sm_inject_io(conn, BLE_SM_IOACT_NONE)` to
  accept the pairing.
- The event `BLE_GAP_EVENT_REPEAT_PAIRING` deletes the old bond and returns 0. The keyboards
  can then pair again after a reset.
- The store is `ble_store_config` with the NVS back end (`CONFIG_BT_NIMBLE_NVS_PERSIST`).
  The bonds are in the default `nvs` partition, namespace `nimble_bond`
  (`nimble/host/store/config/src/ble_store_nvs.c:44`). `nvs_flash_init()` runs at boot
  before everything else (`main/app_main.cpp:1348-1354`).
- `ble_hs_cfg.store_status_cb = ble_store_util_status_rr` and `BT_NIMBLE_MAX_BONDS = 1`
  give the behavior of section 2.2: a new pairing removes the old bond.
- "Forget keyboard" calls `ble_store_util_delete_peer`, ends the connection, and removes the
  stored name (section 5).

### 4.6 State machine and tasks

| From | Event | To |
|---|---|---|
| Off | The setting goes on | Starting |
| Starting | The host is in sync, and no keyboard is paired | Idle |
| Starting | The host is in sync, and a keyboard is paired | Searching |
| Idle, Searching, Ready | The user selects "Pair new keyboard". The device ends the connection of the paired keyboard. | Pairing |
| Pairing | 30 seconds with no selection | Idle when no keyboard is paired, else Searching |
| Pairing | The user selects a keyboard | Connecting |
| Searching | The scan finds the paired keyboard | Connecting |
| Connecting | The link is up, the encryption is on, and the subscription is done | Ready |
| Connecting | An error or a timeout of 30 seconds | Idle when no keyboard is paired, else Searching. The UI gets the error. |
| Ready | The link is lost | A wait of 1 second, then Searching |
| Any | The setting goes off, or the device sleeps | Off |

The scan has no duplicate filter in the controller. With the filter, the C6 reports the
advertisement of a connectable device and drops its scan response, and the name and the
HID service UUID of a keyboard are in the scan response (Phase 0).

The scan has a low duty cycle: a window of 11.25 ms and an interval of 80 ms (14 percent).
A scan with a high duty cycle sends a burst of reports. The SDIO read task of ESP-Hosted
cannot buffer the burst when the internal heap is low, and it asserts (risk R10).

In `Pairing`, the scan restarts every 12 seconds, thus every device comes back in the next
cycle. In `Searching`, the scan has a window of 15 ms and an interval of 1200 ms.
`Ready` cancels the scan.

Tasks:
| Task | Work |
|---|---|
| `nimble_host` | The task of the NimBLE host. All GAP and GATT callbacks run here. A notification copies its report into the queue of the worker. |
| `ble_kbd` | The worker task of the service, 4096 bytes, priority 4. It runs the start and the stop of the stack and the commands of the UI (pair, forget, enable, disable). It calls `ingestReport` for each report of the queue and `pollRepeat` every 10 ms. The task exists only while the feature is on. |

One task touches the `KeyPipeline`: the worker. Thus the pipeline has no lock, and a
notification wakes the worker at once, because the worker waits on its queue.

The UI task calls `setEnabled`, `startPairing`, `forget`, and `selectDevice`. These methods
only post a command to the worker. The service reports its state with a status callback.
`UIApp` puts the callback data in its own queue of pointers, as for the Wi-Fi
(`ui_app.h:427-429`, `ui_app.cpp:257`, `:1465-1482`). The UI task reads that queue. The
service never calls LVGL.

### 4.7 Power and transport of the C6: the contract with Wi-Fi
The Wi-Fi and the Bluetooth keyboard share the C6, its power switch, and the ESP-Hosted
transport. The firmware gives the link one owner: `hosted_link`.
```cpp
// components/scribe_services/hosted_link.h
esp_err_t hosted_link_acquire();   // Power on, 20 ms, esp_hosted_init(). Counts the users.
void hosted_link_release();        // One user less. The last user stops the transport and powers off.
```
`acquire` does what `WiFiManager::prepareRemoteWiFiHardware` does today
(`wifi_manager.cpp:68-92`): `IOExpander::setWlanPower(true)`,
`setWifiAntennaExternal(false)`, and `esp_hosted_init()`.

Rules:
1. `WiFiManager` and `BleKeyboard` call `acquire` before they use the link and `release`
   when they stop.
2. The Bluetooth stack stops before the last `release`: `nimble_port_stop`, then
   `nimble_port_deinit`, then `hosted_link_release`.
3. The C6 has power when Wi-Fi is on or the Bluetooth keyboard is on.
4. The Bluetooth stack starts after the Wi-Fi init. With the BLE host up before
   `WiFiManager::init()`, the C6 does not answer the Wi-Fi init RPC, and ESP-Hosted
   restarts the P4 in a loop (Phase 0, risk R9). `UIApp::applySettings` starts the service
   after `WiFiManager::init`, and `BleKeyboard::start` waits until the Wi-Fi stack is up.

Status of the two branches:
- On `main`, `WiFiManager` powers the C6 in its own code and nothing stops the transport.
  `BleKeyboard` uses `hosted_link`. There is no conflict.
- On `feat/wifi-chip-power-lifecycle`, `WiFiManager::powerOffModule` calls
  `esp_hosted_deinit` and powers the C6 off when Wi-Fi stops. That stops the link under a
  running Bluetooth stack. When that branch merges, `powerOnModule` and `powerOffModule`
  become `hosted_link_acquire` and `hosted_link_release`.

### 4.8 Sleep and wake
`app_main.cpp` stops the Bluetooth keyboard in the sleep action, before
`PowerManager::enterSleep()` (`app_main.cpp:413-416`, `:627-634`). The wake callback of the
UI (`ui_app.cpp:376-378`) starts it again. `PowerManager` does not know the service. The
stop is a command to the worker task. The sleep path waits for the stop for at most
500 ms. Phase 5 measures the duration and keeps the wait when the stop is fast.

The firmware stops the stack before the sleep because the P4 does not service the SDIO link
during the light sleep. The state of the transport after the wake is not known. A stop and a
start give a known state.

### 4.9 Memory and latency budget
- Measured on 2026-12-20 (Phase 0): with the Wi-Fi up, 22 KB of internal heap is free, and
  the largest block is 19 KB. After `nimble_port_init` and the sync, 16 KB is free. The
  NimBLE host uses about 5 KB of internal heap when its buffers are in the PSRAM (its task
  stack and some structures).
- The target was 100 KB of free internal heap with the keyboard on. The target is not met.
  The heap of the P4 is the blocker of this feature (risk R10). The heap belongs to the
  power plan; the candidates are `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y` and a lower
  `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL`.
- Target: a notification becomes a `KeyEvent` in 2 ms, and the connection interval is 15 ms
  or less. The device connects with an interval of 7.5 to 15 ms and accepts the requests of
  the keyboard (`BLE_GAP_EVENT_CONN_UPDATE_REQ` returns 0).

### 4.10 Diagnostics
The report of the Diagnostics screen (`main/diagnostics_report.cpp`) gets these lines:
- `Bluetooth keyboard: on` or `off`
- `Paired keyboard: {name}` or `none`
- `Keyboard connected: yes` or `no`
- `C6 BLE controller: yes` or `no` (from the features of the transport at boot)

The report has no address and no key of the pairing.

---

## 5. Data model

### 5.1 `settings.json`
One new field. The version of the file goes from 9 to 10.

| Field of `AppSettings` | Default | JSON key | Type |
|---|---|---|---|
| `ble_keyboard_enabled` | `false` | `ble_keyboard_enabled` | bool |

The field follows `wifi_enabled` in `components/scribe_storage/settings_store.h:44`, the
load in `settings_store.cpp:174-177`, and the save in `settings_store.cpp:267`.
`UIApp::applySettings` (`ui_app.cpp:2763`) passes the value to the service.

### 5.2 NVS
| Namespace | Owner | Content |
|---|---|---|
| `nimble_bond` | ESP-IDF NimBLE | The bond: the address, the long-term key, the identity resolving key |
| `scribe_ble` | `scribe_ble` | `kbd_name`: the name of the paired keyboard, 32 bytes at most |

The `nvs` partition is 24 KB (`partitions.csv:2`). The namespaces `scribe_secrets`,
`scribe_backup`, and `nimble_bond` share it. One bond is about 0.5 to 1 KB. The partition
is large enough for one keyboard. A larger partition is a change of the partition table,
thus it is not in this version.

---

## 6. Tests

### Host tests (`test/`)
| Test | Covers |
|---|---|
| `test_key_pipeline` (new) | A report becomes a press and a release. `pollRepeat` repeats a held key after 0.5 s and then every 35 ms. A modifier during a repeat changes the repeated character. `reset` stops the repeat. An unknown key and a modifier key make no event. |
| `test_hogp` (new) | `bootReport` accepts a notification of 8 bytes and rejects a shorter one. `advertisementIsKeyboard` accepts an advertisement with the service UUID `0x1812`, with the appearance 961 (keyboard), and rejects the others. |
| `test_key_report_tracker` (exists) | Unchanged. |

Each new test goes into `test/Makefile` (`TESTS`, a rule, `INPUT_SRCS`) and into the host
branch of `test/CMakeLists.txt` (`add_scribe_test`).

### On-device tests (Phase 0 and Phase 6 of the plan)
1. The boot log shows "HCI over SDIO" and "BLE only".
2. Pair an MX Mechanical Mini, type 10 minutes, restart the device, type again with no new pairing.
3. Pair an MX Keys Mini, same test.
4. Sleep and wake 20 times. The keyboard connects again each time in 5 seconds or less.
5. Wi-Fi on and Bluetooth keyboard on at the same time. A backup uploads while the user types.
6. "Send to Computer" with the Bluetooth keyboard: Esc on the Bluetooth keyboard stops the
   sending.
7. USB drive mode: Esc on the Bluetooth keyboard returns.
8. The device forgets the keyboard. The status line shows "No keyboard paired".
9. Latency: the log has the time from the notification to the post of the `KeyEvent`.

---

## 7. Risks

| ID | Risk | Evidence | Mitigation |
|---|---|---|---|
| R1 | The C6 firmware of the M5Tab5 has no BLE controller. | The Tab5 ships with `ESP32C6-WiFi-SDIO-Interface-V1.4.1`. The Draftling project (same board) found that a C6 image without the BLE controller has no "HCI over SDIO" in its features. | Phase 0 reads the boot log. When the feature is absent: build the slave firmware of ESP-Hosted 1.4.x for the ESP32-C6 with `CONFIG_BT_ENABLED=y` (the slave defaults have it) and flash it. The C6 has no boot button: hold GPIO 9 low during the reset. A firmware update of the C6 from the device is a separate spec. |
| R2 | The SDIO link is unstable with the HCI traffic. | Phase 0: the clock (40 MHz or 20 MHz) and the receive mode (streaming or packet) change nothing. The SDIO failures had the causes R9 and R10. | Closed for the clock. Phase 6 watches the log for SDIO errors. |
| R3 | A target keyboard has no boot protocol. | Not verified. | Phase 0 reads the GATT table of each keyboard. When a keyboard has Report `0x2A4D` only, the Report Map parser moves into this version. |
| R4 | The C6 is powered off by the Wi-Fi stop of the power-lifecycle branch. | `WiFiManager::powerOffModule` calls `esp_hosted_deinit` (uncommitted change). | Section 4.7: `hosted_link` is the one owner. The Wi-Fi branch adopts it when it merges. |
| R5 | The stack uses more internal heap than expected. | Phase 0: 22 KB of internal heap is free with the Wi-Fi up. `nimble_port_init` fails with the internal allocation mode. | `BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL=y`. The host uses about 5 KB of internal heap. `BT_NIMBLE_ROLE_PERIPHERAL` and `BROADCASTER` are off. |
| R6 | The first key is lost when the keyboard wakes and the device is not in a scan window. | The scan has a duty cycle. | Fast scan for 5 s after the start. The low-duty scan has a window of 15 ms every 1.2 s. Phase 6 measures the time to connect. |
| R7 | A private address (RPA) of the keyboard breaks the reconnect. | Unknown for the two keyboards. | Phase 0 compares the address before and after a restart of each keyboard. An RPA needs `ble_hs_pvcy_rpa_config` and is a later version. |
| R8 | The stop of the stack before the sleep is slow and delays the sleep. | Not measured. | Phase 5 measures. The sleep path waits for 500 ms at most. |
| R9 | The Bluetooth stack starts before the Wi-Fi init. | Phase 0: the C6 does not answer the Wi-Fi init RPC (`sdmmc_send_cmd returned 0x107`), and ESP-Hosted restarts the P4 in a loop. The device plays the boot chime at each start. | Rule 4 of section 4.7: the stack starts after the Wi-Fi init. Phase 5 tests a Wi-Fi stop and start while the stack runs. |
| R10 | The SDIO read task asserts when a burst of reports needs more DMA buffers than the pool has. | Phase 0: `assert failed: sdio_read_task (rxbuff)` and `esp_dma_capable_malloc: Not enough heap memory`. After 2 s with a scan at 100 percent duty, after 3 min with a scan at 14 percent duty. 16 KB of internal heap was free. | The heap of the P4 must grow (the power plan). The scan keeps a low duty cycle. Blocking for Phase 3. |

---

## 8. Decisions and open questions

### Decisions (2026-12-20)
1. **Host stack: NimBLE** with a GATT client in the project. Appendix A has the comparison.
2. **One paired keyboard at a time.** The user changes the keyboard with "Pair new
   keyboard" (section 2.2). The device forgets the old keyboard when the new pairing is
   complete. A list of paired keyboards is not in this version.
3. **The firmware stops the stack before the sleep** (section 4.8).
4. **The firmware of the C6.** Phase 0 of the plan reads the features of the stock C6
   firmware. When it has no BLE controller, the development units get a slave firmware
   with the controller over serial (risk R1). An update of the C6 from the device is a
   separate spec. It starts when Phase 0 shows that the stock firmware needs it.

### Open questions
- **Closed on 2026-12-22: the text `power.sleeping` says "Press any key to wake".** No source
  read the string. It left `en.json` and `SPECS.md`, and the tests of the screens now refuse a
  string without a reader. The power button and the touch screen wake the device. Draftling
  reports that the touch interrupt on GPIO 23 is not a wake source on the ESP32-P4. The check
  of the sleep and the wake is in `TODO.md` (step 12 of `DOCS.MD` section 3.13).
- **The wake model of the UI task.** The Wi-Fi branch changes it (`UI_TICK`, `UI_CALL`).
  The queue of the Bluetooth events needs a wake of the UI task after that change, or the
  UI reacts 250 ms late. Phase 5 does the change when the branch merges.
- **A private address (RPA).** Phase 0 compares the address of each keyboard before and
  after a restart. A keyboard with a changing address is a later version (risk R7).
- **A Wi-Fi stop and start while the Bluetooth stack runs.** Phase 0 found R9 for the first
  Wi-Fi init. The power-lifecycle branch stops and starts the Wi-Fi driver while the stack
  runs. Phase 5 tests that on that branch.
- **The heap of the P4 (R10).** The Bluetooth keyboard needs more internal heap than the
  device has with the Wi-Fi up. The power plan owns the heap.

---

## Appendix A — Alternative: Bluedroid and `espressif/esp_hid`

| | NimBLE + GATT client (this spec) | Bluedroid + `espressif/esp_hid` |
|---|---|---|
| Code in the project | About 600 lines: scan, connect, bond, discovery of 5 characteristics, boot reports, reconnect | About 250 lines: start, connect, events to reports |
| Report descriptor parsing | Boot protocol only in this version | The component parses the Report Map: all keyboards |
| Heap | About 60 to 80 KB | Bluedroid needs more. Not measured. |
| Dependencies | `bt` (NimBLE) and `esp_hosted`, both in the project | `bt` (Bluedroid) and a new managed component |
| Evidence on this board | The example `host_nimble_bleprph_host_only_vhci` of ESP-Hosted (peripheral role) | Draftling runs it on the M5Tab5 with ESP-Hosted 3.1 on the P4 and on the C6 |
| ESP-Hosted option | `ESP_HOSTED_ENABLE_BT_NIMBLE` | `ESP_HOSTED_ENABLE_BT_BLUEDROID` |

`esp_hidh_api.h` of ESP-IDF 5.5.2 is the Classic Bluetooth HID host
(`BT_HID_HOST_ENABLED` depends on `BT_CLASSIC_ENABLED`, `bluedroid/Kconfig.in:213-225`). It
cannot connect to a BLE keyboard.

The NimBLE path is the recommendation: it has no new dependency, it has the smaller heap,
and the boot report needs no parser. When R3 shows that a target keyboard has no boot
protocol, the Bluedroid path with `esp_hid` is the faster route to a parser.

## Appendix B — References

ESP-IDF v5.5.2 (`~/esp/esp-idf`):
- `components/bt/Kconfig`, `components/bt/host/nimble/Kconfig.in`
- `components/bt/host/nimble/nimble/nimble/host/include/host/ble_gap.h`,
  `ble_gatt.h`, `ble_hs.h`, `ble_sm.h`, `ble_store.h`
- `components/bt/host/nimble/nimble/porting/nimble/src/nimble_port.c`
- `components/bt/host/nimble/nimble/nimble/host/store/config/src/ble_store_nvs.c`
- `examples/bluetooth/nimble/blecent` — GATT client with bonding and subscriptions
- Names in 5.5.2: `ble_gap_terminate`, `ble_gap_security_initiate`,
  `ble_gattc_register_for_notification`, `ble_gattc_unregister_for_notification`,
  `ble_gattc_disc_all_dscs`. The names `ble_gap_disconnect` and `ble_gattc_subscribe` do
  not exist.

ESP-Hosted 1.4.0 (`managed_components/espressif__esp_hosted/`):
- `Kconfig:855-913` (menu "Bluetooth Support"), `host/drivers/bt/vhci_drv.c`,
  `host/drivers/bt/hci_stub_drv.c`, `host/api/include/esp_hosted_bt_config.h`
- `examples/host_nimble_bleprph_host_only_vhci/sdkconfig.defaults`
- `slave/sdkconfig.defaults.esp32c6`, `slave/main/slave_bt.c`

Prior art on the M5Tab5:
- Draftling, `docs/tab5-esp-hosted.md`:
  https://github.com/clackups/draftling/blob/main/docs/tab5-esp-hosted.md

Project:
- `components/scribe_input/keyboard_host.cpp`, `key_report_tracker.h`, `keymap.h`
- `components/scribe_services/wifi_manager.cpp`, `power_manager.cpp`
- `components/scribe_ui/ui_screens/screen_wifi.cpp`, `screen_settings.cpp`
- `main/app_main.cpp`, `main/app_event.h`
