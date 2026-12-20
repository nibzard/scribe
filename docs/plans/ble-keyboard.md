# Implementation plan — Bluetooth keyboard

**Spec:** `docs/specs/ble-keyboard.md`
**Branch:** `feat/ble-keyboard`
**Date:** 2026-12-20

## Status

| Phase | State | Commit |
|---|---|---|
| 0 — Radio path spike | In progress. The gate passed. The keyboard tests wait for the heap of the P4; see the findings below. The probe is on the local branch `test/ble-probe`. | — |
| 1 — `KeyPipeline` | Done. Host tests and the device build pass. The USB check on the device is open. | `refactor(input): extract KeyPipeline from KeyboardHost` |
| 2 — Component and HOGP helpers | Not started. Waits for Phase 0. | — |
| 3 — Service | Not started | — |
| 4 — Screen, setting, strings | Not started | — |
| 5 — Lifecycle | Not started | — |
| 6 — Validation, docs | Not started | — |

---

## Phase 0 findings (2026-12-20)

Hardware: one M5Tab5, stock C6 firmware (`ESP32C6-WiFi-SDIO-Interface-V1.4.1`), Wi-Fi on
and associated. Probe: local branch `test/ble-probe`, `main/ble_probe.cpp`.

1. **The gate passed.** The boot log shows `transport: capabilities: 0xd`,
   `Features supported are: * WLAN, - HCI over SDIO, - BLE only`. The NimBLE host on the P4
   synchronizes with the controller of the C6 through ESP-Hosted: `GATE PASSED: HCI SYNC OK`.
   Risk R1 is not a problem on this unit. No C6 firmware update is necessary.
2. **The Bluetooth stack starts after the Wi-Fi init.** With the BLE host up before
   `WiFiManager::init()`, the C6 does not answer the Wi-Fi init RPC: the SDIO write fails
   with `0x107` (timeout), and ESP-Hosted restarts the P4 (`Unrecoverable host sdio state`).
   The device then restarts in a loop. The SDIO clock (40 MHz or 20 MHz) and the receive
   mode (streaming or packet) change nothing. With the Wi-Fi first, the same RPC passes.
   Open: a Wi-Fi stop and start while the BLE stack runs (the power-lifecycle branch).
3. **The internal heap of the P4 is nearly full.** With the Wi-Fi up, 22 KB of internal
   heap is free (largest block 19 KB). The P4 has 387 KB of internal heap at boot; LVGL,
   USB, the SDIO buffers, and lwIP use it. `nimble_port_init` fails without
   `CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL=y` (the buffers of the host go to the PSRAM).
   With BLE up, 16 KB of internal heap is free. This is the heap blocker of the power plan.
4. **The SDIO read task asserts under a burst of advertising reports.** The task takes a
   buffer from the pool of ESP-Hosted and falls back to a DMA-capable `malloc`
   (`sdio_drv.c:878`). With 16 KB free, the fallback fails: `assert failed: sdio_read_task
   (rxbuff)`. A scan with a 100 % duty cycle crashes in 2 s. A scan with a 14 % duty cycle
   (window 11.25 ms, interval 80 ms) ran 3 minutes, then crashed. The heap (finding 3) is
   the cause, not the scan.
5. **The duplicate filter of the controller hides the scan response.** With the filter on,
   the C6 reports the advertisement of a connectable device and drops its scan response.
   The name and the HID service UUID of a keyboard are in the scan response. The service
   scans with the filter off and with a low duty cycle.
6. **The host task of NimBLE needs a larger stack.** The low-water mark was 1300 bytes of
   4096 during a scan. Phase 2 sets `CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE=5120`.
7. **The K380 was not on the air.** In 6.5 minutes of scanning, no packet had the HID
   service UUID (`12 18`) or the keyboard appearance (`19 c1 03`). The keyboard was
   probably not in pairing mode. The test waits for a check of the LED and of a phone.

What the keyboard tests need before they run: more internal heap (finding 3 and 4). The
candidates are `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y` and a lower
`CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL`. Both change the Wi-Fi and belong to the power plan.

Serial capture of this Mac: `/tmp/scribe_serial_reset.py PORT SECONDS OUTFILE [noreset]`
resets the chip with the reset class of esptool, opens the port again when the USB device
comes back, and writes the file as the bytes come. The opening of the port resets the
device. `esptool.py --port PORT --chip esp32p4 --after no_reset read_mac` keeps the chip in
the bootloader: no application, thus no boot chime, while a build runs.

---

## Rules for every phase

- Prose in code and docs uses ASD-STE100 English. Each new code file starts with two lines
  `ABOUTME: ` (see `CLAUDE.md` of the user).
- Comments and names describe the code as it is. No "new", "v2", "BLE version of".
- Host tests go into `test/Makefile` and into the host branch of `test/CMakeLists.txt`.
  `make -C test run` and `ctest --test-dir build-host-tests --output-on-failure` pass with
  no output that is not a test result.
- Delete `sdkconfig` after a change of `sdkconfig.defaults`. The old file wins over the
  defaults (`CLAUDE.md`, "Rules of the configuration").
- Run a full build in a new build directory after a change of a header
  (`LESSONS_LEARNED.md:120-121`).
- One commit for each phase. Conventional Commits (`AGENTS.md`). No hook-bypass flags.
- The M5Tab5 is connected only when a phase needs it. Phases 1 and 2 need no device.

```
Phase 0  Radio path spike (gate)  ----+
                                      +--> Phase 3  Service  --> Phase 4  Screen  --> Phase 5  Lifecycle --> Phase 6  Validation, docs
Phase 1  KeyPipeline (refactor)  -----+
Phase 2  Component + HOGP helpers ----+  (after Phase 0 says go)
```

Phase 0 decides. When the C6 firmware has no BLE controller (spec risk R1), flash the
development unit over serial (spec section 8, decision 4) and continue. Phase 1 is correct
without Bluetooth and can merge on its own.

---

## Phase 0 — Radio path spike (gate)

**Needs the device.** **Merges no code.** The output is a report in the pull request:
the features of the C6, the GATT tables of the two keyboards, the heap numbers, and the
SDIO errors, if any.

### Steps
1. Add the block of spec section 4.2 to `sdkconfig.defaults`. Add
   `# CONFIG_BT_ENABLED is not set` to `sdkconfig.wokwi`. Delete `sdkconfig`. Build for
   the device. The link succeeds only when `CONFIG_BT_NIMBLE_TRANSPORT_UART=n` is set.
2. Add a temporary probe to `main/app_main.cpp` after `nvs_flash_init()`
   (`app_main.cpp:1348-1354`). The probe is a local change and is not committed.
   - Start: `nimble_port_init()`, `ble_hs_cfg` with the values of spec section 4.5,
     `ble_store_config_init()`, `nimble_port_freertos_init(probe_task)`.
   - `probe_task`: `ble_hs_util_ensure_addr(0)`, `ble_hs_id_infer_auto(0, &own_addr_type)`,
     log the address of the device, then `ble_gap_disc(own_addr_type, 10000, ...)` with an
     active scan.
   - The `BLE_GAP_EVENT_DISC` callback logs the name, the address, the address type, the
     RSSI, and a flag from `advertisementIsKeyboard` (Phase 2 has the function; a copy in
     the probe is fine).
   - After `BLE_GAP_EVENT_DISC_COMPLETE`: log `esp_get_free_heap_size()`,
     `esp_get_minimum_free_heap_size()`, and the high-water mark of the `nimble_host` task.
     Then `nimble_port_stop()`, `nimble_port_deinit()`, `nimble_port_freertos_deinit()`.
3. Flash and read the boot log. Find `transport: Features supported are:`. The next lines
   must have `- HCI over SDIO` and `- BLE only`
   (`esp_hosted/host/drivers/transport/transport_drv.c:361-373`).
   - Present: go to step 4.
   - Absent: the C6 firmware has no BLE controller (R1). Build the slave firmware of
     ESP-Hosted 1.4.x for the ESP32-C6 (`managed_components/espressif__esp_hosted/slave/`
     with its `sdkconfig.defaults.esp32c6`, which has `CONFIG_BT_ENABLED=y` and
     `CONFIG_BT_CONTROLLER_ONLY=y`). Flash it over serial: hold GPIO 9 low during the
     reset (the C6 has no boot button). Then repeat step 3. This is decision 4 of the
     spec: flash the development unit and continue. Write in the report of the pull
     request that each stock unit needs this update.
4. Put the K380 in pairing mode. Run the probe. Confirm: the keyboard is in the log, the
   flag is true, the address type is public or random. Power the keyboard off and on. Run
   the probe again. The address is the same (else R7).
5. Repeat step 4 with the MX Keys Mini.
6. Extend the probe: connect to the keyboard, `ble_gattc_disc_all_svcs` and
   `ble_gattc_disc_all_chrs` for each service. Log the full table. Confirm that the HID
   service `0x1812` has Protocol Mode `0x2A4E` and Boot Keyboard Input Report `0x2A22`
   (else R3). Try a write to Protocol Mode and a subscription to `0x2A22` before and after
   `ble_gap_security_initiate`. Record when the keyboard refuses a request.
7. Read the whole log. `SDIO read/write error` or `CMD53 timeout` means R2: set
   `CONFIG_ESP_HOSTED_SDIO_CLOCK_FREQ_KHZ=20000`, delete `sdkconfig`, and repeat.
8. Record: free heap and minimum free heap before and after the stack, the stack
   high-water mark of `nimble_host`, the flash size delta of the binary.

### Acceptance
- The log shows "HCI over SDIO" and "BLE only".
- The two keyboards appear in a scan with the HID service UUID.
- The two keyboards have the Boot Keyboard Input Report.
- At least 100 KB of internal heap is free with the stack on.
- No SDIO error in the log, or the clock is at 20 MHz and the errors are gone.
- The report is in the pull request.

### After the phase
Remove the probe. Keep the lines of `sdkconfig.defaults` for Phase 2.

---

## Phase 1 — `KeyPipeline` (refactor, no behavior change)

**Needs no device for the tests.** A 5-minute check on the device confirms the USB keyboard
at the end, or with Phase 3.

### Files
- New: `components/scribe_input/key_pipeline.h`, `key_pipeline.cpp`
- Change: `components/scribe_input/keyboard_host.h`, `keyboard_host.cpp`,
  `CMakeLists.txt` (SRCS)
- New test: `test/test_key_pipeline.cpp`; `test/Makefile`; `test/CMakeLists.txt`

### Steps
1. Create `KeyPipeline` with the code of `KeyboardHost`: `parseHIDReport`
   (`keyboard_host.cpp:233-245`), `handleKey` (`:247-268`), `emitAutoRepeat` (`:270-283`),
   the function `copyText` (`:9-15`), and the members `tracker_`, `mapper_`, `repeater_`,
   `repeat_usage_`, `repeat_text_`, `repeat_modifiers_`, `repeat_press_modifiers_`,
   `report_len_warned_`.
2. The API takes the time as a parameter, as `KeyRepeater::onKey` does. Thus the host
   tests inject the time and the file has no `esp_timer.h`.
   ```cpp
   class KeyPipeline {
   public:
       using KeyCallback = std::function<void(const KeyEvent&)>;
       void setCallback(KeyCallback callback);
       // A report of 8 bytes or more in the boot protocol. Byte 0 has the modifiers.
       void ingestReport(const uint8_t* report, size_t len, int64_t now_us);
       // The task loop of the transport calls this function every 10 ms.
       void pollRepeat(int64_t now_us);
       // Forgets the held keys and the repeat. The function sends no event.
       void reset();
   };
   ```
3. Move the alias `KeyCallback` from `keyboard_host.h:32` to `key_pipeline.h`. The name
   is a different type from `KeyReportTracker::KeyCallback` (`key_report_tracker.h:22`).
   A comment on each alias tells the difference.
4. `KeyboardHost` owns a `KeyPipeline`. `setCallback` calls `pipeline_.setCallback`.
   `hidHostCallback` calls `pipeline_.ingestReport(report, len, esp_timer_get_time())`.
   The task loop calls `pipeline_.pollRepeat(esp_timer_get_time())`. `closeKeyboardDevice`
   (`keyboard_host.cpp:177-194`) calls `pipeline_.reset()`. Remove the moved members and
   the lambda of the constructor (`keyboard_host.cpp:18-22`).
5. Add `key_pipeline.cpp` to the SRCS of `scribe_input/CMakeLists.txt` and to
   `INPUT_SRCS` in `test/Makefile:25-27` and `test/CMakeLists.txt:46-52`.
6. Write `test_key_pipeline.cpp` with Unity:
   - A report with `A` makes one press. The report without `A` makes one release.
   - A modifier in byte 0 is in each event.
   - `pollRepeat` makes no event before 500 ms. It makes a repeat event at 500 ms and
     every 35 ms after that. The event has `repeat = true`.
   - A modifier that comes during the repeat changes the text of the next repeat event.
   - A release stops the repeat. `reset` stops the repeat and forgets a held key.
   - A modifier key alone (usage `0xE0` or more) makes no event.
   - A report with the ErrorRollOver value makes no event and changes no state.
7. Run `make -C test run` and the CMake path. Build the device firmware in a new build
   directory.

### Acceptance
- All host tests pass with pristine output.
- The code of `KeyboardHost` has no key logic. `rg 'tracker_|mapper_|repeater_' components/scribe_input/keyboard_host.cpp` has no hit.
- The device: the USB keyboard types, the repeat works, Caps Lock and the dead keys of the
  HR layout work, Esc opens the menu.

### Commit
`refactor(input): extract KeyPipeline from KeyboardHost`

---

## Phase 2 — `scribe_ble` component and HOGP helpers

### Files
- New component: `components/scribe_ble/CMakeLists.txt`, `ble_keyboard.h`,
  `ble_keyboard.cpp`, `hogp.h`, `hogp.cpp`
- New test: `test/test_hogp.cpp`; `test/Makefile`; `test/CMakeLists.txt`
- Change: `sdkconfig.defaults`, `sdkconfig.wokwi`, `main/CMakeLists.txt` (REQUIRES),
  `components/scribe_ui/CMakeLists.txt` (REQUIRES)

### Steps
1. `sdkconfig.defaults`: the block of spec section 4.2. `sdkconfig.wokwi`:
   `# CONFIG_BT_ENABLED is not set`. Delete both `sdkconfig` files.
2. `hogp.h` has the constants of the profile (values from
   `ble_svc_hid.h:29-41`): `kHidService 0x1812`, `kHidInfo 0x2A4A`, `kReportMap 0x2A4B`,
   `kControlPoint 0x2A4C`, `kReport 0x2A4D`, `kProtocolMode 0x2A4E`,
   `kBootKeyboardInput 0x2A22`, `kBootKeyboardOutput 0x2A32`, `kCccd 0x2902`,
   `kAppearanceKeyboard 961`. The file has no NimBLE include.
3. `hogp.cpp` has two functions without I/O:
   - `bool bootReport(const uint8_t* data, size_t len, uint8_t out[8])`: true and a copy
     of the first 8 bytes when `len >= 8`, else false.
   - `bool advertisementIsKeyboard(const uint8_t* data, size_t len)`: walks the
     structures of the advertisement (length, type, data). Returns true when the type is
     `0x02` or `0x03` (16-bit service UUID list) and the list has `0x1812`, or when the
     type is `0x19` (appearance) and the value is 961.
4. `ble_keyboard.h`:
   - `SCRIBE_BLE_AVAILABLE` from the three options of spec section 4.2.
   - `class BleKeyboard` as a singleton: `init`, `setEnabled`, `isEnabled`,
     `setKeyCallback(KeyPipeline::KeyCallback)`, `setStatusCallback`, `startPairing`,
     `selectDevice`, `forget`, `getState`, `getPairedName`, `getDevices`.
   - `enum class State { Off, Starting, Idle, Searching, Pairing, Connecting, Ready }` and
     `struct DiscoveredKeyboard { uint8_t addr[6]; std::string name; int8_t rssi; }`.
   - `struct Status { State state; std::string name; }`.
   In this phase the methods return `ESP_ERR_NOT_SUPPORTED` when `SCRIBE_BLE_AVAILABLE`
   is 0 and `ESP_ERR_NOT_FINISHED` otherwise. Phase 3 has the bodies.
5. `CMakeLists.txt` of the component: `REQUIRES bt nvs_flash esp_hosted scribe_input
   scribe_utils scribe_hw`. The `bt` component is in the list in each build. The NimBLE
   includes are inside `#if SCRIBE_BLE_AVAILABLE`.
6. Add `scribe_ble` to the REQUIRES of `main` and of `scribe_ui`.
7. `test/test_hogp.cpp`: `bootReport` with 8, 20, and 7 bytes. `advertisementIsKeyboard`
   with a list that has `0x1812`, with the appearance 961, with the appearance 962
   (mouse), and with an empty list. Add `BLE_DIR` and `-I$(BLE_DIR)` to `test/Makefile`,
   a rule for `test_hogp`, and `add_scribe_test` in `test/CMakeLists.txt`.
8. Build for the device and for Wokwi. Confirm that `build-wokwi/sdkconfig` has
   `CONFIG_BT_ENABLED` off.

### Acceptance
- Both builds link.
- `make -C test run` passes with `test_hogp`.
- The Wokwi firmware has no NimBLE symbol: `grep -c nimble_port_init build-wokwi/scribe.elf` gives 0.
- The device binary grows by the size of NimBLE. Record the number.

### Commit
`feat(ble): add scribe_ble component and HOGP helpers`

---

## Phase 3 — `BleKeyboard` service

**Needs the device.**

### Files
- New: `components/scribe_services/hosted_link.h`, `hosted_link.cpp`
- Change: `components/scribe_services/CMakeLists.txt` (SRCS, REQUIRES `esp_hosted`)
- Change: `components/scribe_ble/ble_keyboard.h`, `ble_keyboard.cpp`
- Change: `main/app_main.cpp` (the callback of the keys)

### Steps
1. `hosted_link`. `hosted_link_acquire()` has the body of
   `WiFiManager::prepareRemoteWiFiHardware` (`wifi_manager.cpp:68-92`): the init of the IO
   expander, `setWlanPower(true)`, `setWifiAntennaExternal(false)`, 20 ms, then
   `esp_hosted_init()`. A mutex and a count protect the function. `hosted_link_release()`
   decrements the count. The last user calls `esp_hosted_deinit()` and
   `setWlanPower(false)`. `WiFiManager` does not change in this phase (spec section 4.7).
2. Lifecycle of the stack on the worker task `ble_kbd` (4096 bytes, priority 4, created
   in `init`, waits on its queue):
   - Start: the worker waits until `WiFiManager` has its stack up (spec section 4.7,
     rule 4, risk R9). Then `hosted_link_acquire()`, `nimble_port_init()`, the fields of `ble_hs_cfg`
     (spec section 4.5, `store_status_cb = ble_store_util_status_rr`, `sync_cb`),
     `ble_store_config_init()`, `nimble_port_freertos_init(hostTask)`.
   - Stop: `ble_gap_terminate` when a connection is open, `nimble_port_stop()`,
     `nimble_port_deinit()`, `nimble_port_freertos_deinit()`, `hosted_link_release()`.
   - `hostTask`: `nimble_port_run()`. The `nimble_host` task runs `ble_hs_start` and then
     `sync_cb`.
3. One task touches the `KeyPipeline`. The GAP callback (`nimble_host`) copies each
   notification into the queue of the worker. The worker calls `ingestReport` and, every
   10 ms, `pollRepeat(esp_timer_get_time())`. Thus the pipeline has no lock.
4. `sync_cb`: `ble_hs_util_ensure_addr(0)`, `ble_hs_id_infer_auto(0, &own_addr_type)`,
   log the address with the tag `SCRIBE_BLE`. Then the state of spec section 4.6: a bond
   exists (`ble_store_util_bonded_peers`) gives `Searching`, no bond gives `Idle`.
5. The GAP event handler:
   - `CONNECT`: `Connecting`, then `ble_gap_security_initiate(conn)`.
   - `ENC_CHANGE` with status 0: start the GATT chain (step 7).
   - `PASSKEY_ACTION` with `BLE_SM_IOACT_NONE`: `ble_sm_inject_io(conn, BLE_SM_IOACT_NONE)`.
   - `REPEAT_PAIRING`: delete the old bond (`ble_store_util_delete_peer`), return 0.
   - `CONN_UPDATE_REQ`: return 0 (the device accepts the parameters of the keyboard).
   - `NOTIFY_RX` from the handle of `0x2A22`: `hogp::bootReport`, then the queue of the
     worker.
   - `SUBSCRIBE` with `cur_notify = 1`: `Ready`. Write the name to NVS (namespace
     `scribe_ble`, key `kbd_name`). Post the status.
   - `DISCONNECT`: `pipeline_.reset()`, cancel the repeat, wait 1 s, then `Searching`.
   - `DISC`: when the state is `Pairing`, add the keyboard to the list when
     `advertisementIsKeyboard` is true, and post the list. When the state is `Searching`
     and the address is the bonded address, `ble_gap_connect`.
6. `startPairing()`: the worker ends the connection of the paired keyboard when there is
   one (spec section 2.2, "Change the keyboard"), cancels a scan that runs, sets
   `Pairing`, and calls `ble_gap_disc(own_addr_type, 12000, ...)` with the parameters of
   spec section 4.6: active, no duplicate filter in the controller, window 11.25 ms,
   interval 80 ms. `DISC_COMPLETE` starts the next cycle until the 30 s are over. Then the
   state is `Idle` when no keyboard is paired, else `Searching`, and the worker posts an
   empty list.
7. The GATT chain, each step in the callback of the step before:
   `ble_gattc_disc_svc_by_uuid(0x1812)` → `ble_gattc_disc_all_chrs(start, end)` → write
   0 to `0x2A4E` when present → write 1 to `0x2A4C` when present →
   `ble_gattc_register_for_notification(conn, val_handle of 0x2A22)`.
   An error in a callback ends the connection and posts `Failed` with the text of spec
   section 3 (`pair_failed`, `connect_failed`, or `unsupported`).
8. The scan for the reconnect has a window of 15 ms and an interval of 1200 ms, with no
   duplicate filter (spec section 4.6, risk R10). `Ready` cancels the scan.
9. `selectDevice(index)`: the worker cancels the scan and calls `ble_gap_connect` with the
   address of the list, a timeout of 30 s, an interval of 7.5 to 15 ms, latency 0, and a
   supervision timeout of 4 s.
10. `forget()`: the worker ends the connection, `ble_store_util_delete_peer`, erases
    `kbd_name`, sets `Idle`.
11. `app_main.cpp`: the lambda that posts `KEY_EVENT` (`app_main.cpp:1629-1639`) becomes a
    named function. The USB pipeline and the BLE service get the same function.
12. On the device, with the log at level debug:
    - Enable, pair the K380, type in the editor: letters, Shift, Ctrl, AltGr on the HR
      layout, Caps Lock, the arrows, Esc, a held key.
    - Restart the device. Press a key on the keyboard. The status is `Ready` in 5 s.
    - Disable and enable 10 times. The free heap is the same at each cycle.
    - Wi-Fi on and the keyboard on. Type while a backup uploads.
    - Repeat the pairing with the MX Keys Mini.

### Acceptance
- The K380 and the MX Keys Mini type in the editor. A 10-minute session has no lost key and
  no stuck key.
- After a restart, the keyboard connects again with no new pairing.
- 10 cycles of enable and disable: the free heap changes by less than 1 KB.
- `rg 'lv_' components/scribe_ble/` has no hit.
- The log has no SDIO error. (Else R2: the clock at 20 MHz.)

### Commit
`feat(ble): BleKeyboard service with pairing, boot reports, and reconnect`

---

## Phase 4 — Settings, screen, strings

### Files
- Change: `components/scribe_storage/settings_store.h`, `settings_store.cpp`
- Change: `assets/strings/en.json`, `SPECS.md` (2.6, 3.8)
- New: `components/scribe_ui/ui_screens/screen_bluetooth.h`, `screen_bluetooth.cpp`
- Change: `components/scribe_ui/ui_screens/screen_advanced.cpp`, `ui_app.h`, `ui_app.cpp`,
  `scribe_ui/CMakeLists.txt`

### Steps
1. Strings. Add `settings.bluetooth` and the `bluetooth.*` keys of spec section 3 to
   `en.json`, in the `wifi` style. Add the row "Bluetooth keyboard" to the two lists of
   `SPECS.md` 2.6 and 3.8.
2. Setting. Add `bool ble_keyboard_enabled = false;` after `wifi_enabled`
   (`settings_store.h:44`). Read and write the key `ble_keyboard_enabled` next to
   `wifi_enabled` (`settings_store.cpp:174-177`, `:267`). The version of the file is 10.
3. `ScreenBluetooth` has the structure of `ScreenWiFi` (`screen_wifi.cpp`): title, status
   label, switch, list, buttons. Differences:
   - The list has the found keyboards during a pairing. It shows `bluetooth.no_keyboards`
     when the scan ends with no keyboard.
   - The selected row stays in view: copy `ensureSelectionVisible` of
     `screen_settings.cpp:465-478`.
   - "Forget keyboard" opens a `ConfirmDialog` on a layer of `UiDialog::createOverlay`.
     The text is `bluetooth.forget_confirm` with the name. Cancel has the focus.
   - No field for a password. The pairing is "Just Works".
   - The button "Pair new keyboard" is active in `Idle`, `Searching`, and `Ready`. It is
     not active in `Off`, `Pairing`, and `Connecting`.
   - Callbacks: `BackCallback`, `ToggleCallback(bool)`, `PairCallback()`,
     `ForgetCallback()`, `SelectCallback(int index)`.
4. `UIApp`, with the anchors of the Wi-Fi screen:
   - `ui_app.h`: the forward declaration (`:38`), `showBluetooth()` (`:216-217`),
     `Bluetooth` in `ScreenType` (`:344-364`), `ble_screen_` (`:383`),
     `struct BleKeyboardEvent` with a queue (`:427-429`), `enqueueBleKeyboardEvent`,
     `updateBluetoothScreen`, `handleBluetoothStatus`.
   - `ui_app.cpp`: the struct (`:219-228`), the queue (`:257`), `BleKeyboard::getInstance()
     .init()` and the status callback (`:406-414`), the creation of the screen (`:458`),
     the callbacks (`:662-708`), `showBluetooth()` (`:958-964`),
     `updateBluetoothScreen()` (`:966-979`), the queue in `processAsyncEvents()`
     (`:1465-1482`), the case in `handleKeyEvent` (`:2587-2595`).
   - The toggle callback: `settings_.ble_keyboard_enabled = enabled; markSettingsDirty();
     applySettings(); updateBluetoothScreen();` (the pattern of `ui_app.cpp:663-668`).
   - `applySettings()` (`:2763`): `BleKeyboard::getInstance().setEnabled(
     settings_.ble_keyboard_enabled)`. When the start fails, show the toast
     `bluetooth.unavailable` (the pattern of `:2784-2790`).
   - A status event with `Ready` shows the toast `bluetooth.connected_toast`.
   - `screen_advanced.cpp:59`: add the row after "Wi-Fi" with the symbol
     `LV_SYMBOL_BLUETOOTH`? LVGL 9 has no Bluetooth symbol. Use `LV_SYMBOL_KEYBOARD`.
     The item key is "bluetooth". `navigate_cb_("bluetooth")` opens the screen
     (`ui_app.cpp:612-615`).
5. `scribe_ui/CMakeLists.txt`: add `ui_screens/screen_bluetooth.cpp` to SRCS.
6. Build for the device and for Wokwi. In Wokwi, the screen shows
   `bluetooth.unavailable` when the switch goes on.

### Acceptance
- The flows of spec sections 2.1 to 2.3 work on the device with the K380.
- The strings are the strings of spec section 3. `Strings::get` returns no key name on
  the screen.
- `test_fonts` passes (the new strings are ASCII).
- After a restart, the switch is in the state of the setting.

### Commit
`feat(ui): Bluetooth keyboard screen, setting, and strings`

---

## Phase 5 — Lifecycle

### Files
- Change: `main/app_main.cpp` (sleep and wake), `main/diagnostics_report.cpp`
- Verify only: `components/scribe_export/send_to_computer.cpp`,
  `components/scribe_export/usb_msc_device.cpp`

### Steps
1. Sleep. In `runAction(PendingAction::Sleep)` (`app_main.cpp:413-416`), call
   `BleKeyboard::suspend()` before `PowerManager::enterSleep()`. `suspend` posts a command
   to the worker and waits for 500 ms at most. The worker does the stop of step 2 of Phase
   3 and keeps the state `Searching` as "wanted". In the wake callback of the UI
   (`ui_app.cpp:376-378`), call `BleKeyboard::resume()` when the setting is on. Measure
   the duration of the stop. When it is less than 50 ms, keep the wait. When it is more,
   log the duration and discuss the sleep path with Niko.
2. "Send to Computer". The Bluetooth keyboard stays on. On the device: start a send, press
   Esc on the Bluetooth keyboard. The send stops. When it does not stop, the screen of the
   send has no path for the key: add the path in `UIApp::handleKeyEvent`, not in the
   service.
3. USB drive mode. Enter the mode, press Esc on the Bluetooth keyboard. The device returns
   to the screen before.
4. Diagnostics. Add the four lines of spec section 4.10 to `diagnostics_report.cpp`. The
   service gives `isEnabled`, `getPairedName`, `isConnected`, and
   `hostedLinkHasBleController()`.
5. Wake model of the UI task. On `main`, `ui_task` polls `g_event_queue` every 5 ms and
   `processAsyncEvents()` reads the queue of the service. After the merge of
   `feat/wifi-chip-power-lifecycle`, `ui_task` waits with `portMAX_DELAY`. The queue of
   the Bluetooth events then needs a `UI_CALL` post after `enqueueBleKeyboardEvent`, as
   `runOnUi` does. Do this change when the branch merges.

### Acceptance
- 20 cycles of sleep and wake. The keyboard is `Ready` 5 s after each wake or less.
- The sleep starts 500 ms after the command at most.
- Esc on the Bluetooth keyboard stops a send and leaves the USB drive mode.
- The diagnostics report has the four lines and no address and no key.
- `nvs` has the namespace `scribe_ble` with `kbd_name` after a pairing.

### Commit
`feat(ble): stop before sleep, diagnostics, and lifecycle integration`

---

## Phase 6 — Validation, measurements, documentation

### Steps
1. The on-device tests of spec section 6, all nine.
2. Latency. Add the timestamp of the notification and the timestamp of the post of the
   `KeyEvent` to the log at level debug for one session. Compute the 50th and the 95th
   percentile. Target: 2 ms or less from the notification to the post, and a connection
   interval of 15 ms or less.
3. Memory. Record the free heap and the minimum free heap: feature off, feature on and
   `Idle`, on and `Ready`, during a pairing scan.
4. 30-minute typing session on the K380 with the HR layout. 100k word document open.
5. Documentation:
   - `SPECS.md`: 2.6 (the Advanced row), 3.8 (the row), a section for the `bluetooth.*`
     copy after 3.13, 6.2 (the tasks `nimble_host` and `ble_kbd`), 6.3 (the queue of the
     service), 7 (`scribe_ble/`, `hosted_link`), 10 (a line in the task list).
   - `DOCS.MD`: a user guide section "Bluetooth keyboard" in the style of 2.4 Wi-Fi, and
     the component in the codebase map 3.6.
   - `CLAUDE.md`: the task table, the component table, and the NVS namespaces.
   - `README.md`: one line in the highlights.
   - `CHANGELOG.md`: `### Added` under `## Unreleased`.
   - `LESSONS_LEARNED.md`: the UART transport trap, `BT_NIMBLE_NVS_PERSIST`, the boot
     protocol UUID `0x2A22`, `ble_sm_inject_io` for "Just Works", the SDIO clock, and the
     log line of the C6 features.
   - `ISSUES.md`, `TODO.md`: one line for the follow-ups of this plan, and one line for
     the copy of `power.sleeping` (spec section 8; the power plan owns it).
6. Full clean build for the device and for Wokwi. `make -C test run`. `ctest`. Review of
   the diff with the `code-review` command. Pull request with the body of
   `.codex/skills/feature-workflow/SKILL.md`.

### Acceptance
- All items of the checklist below are true.

### Commit
`docs: Bluetooth keyboard`

---

## Verification checklist (end of Phase 6)

- [ ] `sdkconfig.defaults` has the Bluetooth block. `sdkconfig.wokwi` has `CONFIG_BT_ENABLED` off.
- [ ] `make -C test run` and `ctest` pass with pristine output.
- [ ] `test_key_pipeline` and `test_hogp` are in both test files.
- [ ] The device build and the Wokwi build link in a new build directory.
- [ ] The K380 and the MX Keys Mini pair, type, and connect again after a restart.
- [ ] The keyboard connects again after sleep and wake in 5 s or less.
- [ ] Wi-Fi on and the keyboard on at the same time: a backup uploads while the user types.
- [ ] Esc on the Bluetooth keyboard stops "Send to Computer".
- [ ] Esc on the Bluetooth keyboard leaves the USB drive mode.
- [ ] "Forget keyboard" deletes the bond. The status line shows "No keyboard paired".
- [ ] With the feature off, no `ble_kbd` task exists and the C6 has no power when Wi-Fi is
      off too.
- [ ] 10 cycles of enable and disable: the free heap is stable.
- [ ] No LVGL call outside `ui_task`: `rg 'lv_' components/scribe_ble/` has no hit.
- [ ] The diagnostics report has the Bluetooth lines and no address and no key.
- [ ] `SPECS.md`, `DOCS.MD`, `CLAUDE.md`, `README.md`, `CHANGELOG.md`, and
      `LESSONS_LEARNED.md` have the changes of Phase 6 step 5.

---

## Follow-ups (not in this version)

| Topic | Starts from |
|---|---|
| Parser of the Report Map for keyboards without the boot protocol | Phase 0 step 6, when a target keyboard has `0x2A4D` only (R3) |
| Keyboards with a private address (RPA) | Phase 0 step 4, when the address changes. `ble_hs_pvcy_rpa_config`. |
| Entry of a passkey | `FormDialog` with a field of 6 digits, `BLE_SM_IO_CAP_KEYBOARD_ONLY` |
| Several paired keyboards | `BT_NIMBLE_MAX_BONDS` above 1, a list of paired keyboards, a rule for the reconnect |
| LED state of the keyboard | Write the Boot Keyboard Output Report `0x2A32` |
| Media keys and consumer control | A new kind of `KeyEvent`; the report map has a consumer page |
| An update of the C6 firmware from the device | Decision 4 of spec section 8, when R1 is true. Draftling has a tool that installs the firmware of the C6 over SDIO. |
| A larger `nvs` partition | When the bonds or the secrets do not fit in 24 KB |
| A Bluetooth keyboard that wakes the device | Needs a wake path from the C6 to the P4 and the power plan |
