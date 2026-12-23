# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Git hosting and tracker

- The host is Forgejo at `https://git.aor.fyi` (`git@git.aor.fyi:nibzard/scribe`). GitHub is a read-only mirror.
- Before a push, run `git ls-remote --get-url origin`. It must print `git@git.aor.fyi:nibzard/scribe`. If it prints `github.com`, stop and ask.
- Do not push, commit, or open a pull request, an issue or a release on GitHub. The `gh` CLI reads the mirror only.
- Issues, pull requests and releases go through `python3 tools/forgejo.py` (`issue`, `pr`, `release`). The token is in the environment variable `FORGEJO_TOKEN` (scopes `write:issue` and `write:repository`). Without a token, a command stops and prints the address of the page for a browser.
- The pull requests before 2026-12-20 are on GitHub only. The new pull requests are on Forgejo.
- The host tests run on the GitHub mirror after each push (`.github/workflows/host-tests.yml`). Forgejo has no runner for Actions.

## Build

ESP-IDF v5.5.2 is at `~/esp/esp-idf` (see `FLASH.md` for the path on Windows). Source the export script first:

```bash
source ~/esp/esp-idf/export.sh
```

**Build for hardware (ESP32-P4 + M5Tab5):**
```bash
idf.py build
idf.py flash
idf.py monitor
```

**Build for Wokwi simulation:**
```bash
idf.py -B build-wokwi -D SDKCONFIG=build-wokwi/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.wokwi" build
wokwi-cli .
```

**Rules of the configuration:**
- An existing `sdkconfig` file wins over every file in `SDKCONFIG_DEFAULTS`. Delete `sdkconfig` when you change a value in `sdkconfig.defaults`.
- The simulator has its own file, `build-wokwi/sdkconfig`. Without `-D SDKCONFIG`, the simulator build reads the configuration of the device and runs the device code.
- The build stops with a message when the configuration file and `SDKCONFIG_DEFAULTS` do not agree.
- The build also stops when `sdkconfig` has a value that differs from the defaults, and it lists the values. An old `sdkconfig` stays after `git pull`. Delete `sdkconfig` and build again. `SCRIBE_SKIP_SDKCONFIG_CHECK=1` turns this check off for one command.
- A build directory keeps the `-D` values of its first configuration. `idf.py -B build-wokwi build` alone gives the same firmware.

**Rules of the managed components:**
- The repository tracks `managed_components/`. A clean checkout needs no download.
- Four files of two components have a local patch: `docs/patches/managed-components.patch`. A change of one of these files goes in the patch and in the table of `tools/check_managed_components.py`.
- Do not edit another file of `managed_components/`. The configuration compares each file with the manifest of the registry (`CHECKSUMS.json`) and stops the build at a difference.
- After a restore of a component without the patch, the build stops. Run `git restore managed_components/<component>` and build again. `DOCS.MD` section 3.14 has the details and the command for a tree without git.

**Tests:**
```bash
make -C test run                # host tests: editor, input, fonts, storage, Send to Computer, the backup, the save logic, and the diagnostics report. No device necessary.
cmake -S test -B build-host-tests && cmake --build build-host-tests   # the same tests with CMake. Needs IDF_PATH.
ctest --test-dir build-host-tests --output-on-failure
make -C test ui                 # the tests of the screens, on LVGL without a display. They need managed_components/ (after `idf.py reconfigure`), or LVGL_DIR=<path>.
make -C test benchmark          # the benchmark of the editor. `run` and the CI do not build it: run it after a change to `EditorCore`.
python3 -m unittest tools/test_forgejo.py tools/test_unused_code.py tools/test_check_managed_components.py tools/test_check_sdkconfig.py   # the tests of the tools in `tools/`.
```
Add a new host test to `test/Makefile` and to the host branch of `test/CMakeLists.txt`. The CI workflow builds the tests with CMake. A test that reads files of the repository gets the root path from `SCRIBE_ROOT`; the working directory of a test changes.

A storage test (`test_storage_*`, `test_file_utils`) runs the storage code on a card that is a folder under `/tmp`. The headers in `test/host/` stand in for the ESP-IDF headers. `test/host/fat_card.h` is the card: `openCard()` in `setUp()`, `closeCard()` in `tearDown()`, then `failCall()`, `shortWrite()`, `shortRead()` or `powerCut()` before the call. The storage code calls the C library through `scribe::fileIo()` in `components/scribe_storage/file_io.h`; a new file function in the storage code goes through that table. A test with `test_known_gap_` in its name pins a defect of `docs/plans/remediation.md` until the step that fixes it lands; no test has that name today.

The tests of the screens (`test/test_ui_screens.cpp`) run the screens of `scribe_ui` on LVGL without a display. A pointer stands in for the touch screen, and a test reads the objects and their coordinates (`test/ui/ui_test_support.h`). `UI_SCREEN_NAMES` in `test/Makefile` and `SCRIBE_UI_SCREEN_NAMES` in `test/CMakeLists.txt` name the screens that the tests compile: change the two lists together. `SCRIBE_UI_SHOTS=<folder>` writes an image of some screens; `convert name.ppm name.png` shows one. `SCRIBE_UI_TREE=1` prints the objects with their coordinates. Each test fails in `tearDown` when one of its draws asks LVGL for a temporary buffer (see "LVGL lists" under Important Design Constraints).

Dead code: `python3 tools/unused_code.py build/scribe.map --name <text>` lists the functions with that text that the linker drops. A function in the list has no caller in that build. Before you remove one, look for a host test that needs it and for a step of `docs/plans/remediation.md` that will use it. `DOCS.MD` section 3.11 has the limits of the list and the decisions of the candidates.

## Architecture

Scribe is firmware for a distraction-free writing device on ESP32-P4 + M5Tab5 hardware.

### Task Model (FreeRTOS)

| Task | Work |
|------|------|
| `ui_task` | Owns LVGL and `EditorCore`. Reads `g_event_queue`, runs the periodic work and the queued UI calls, then `lv_timer_handler()`. |
| `storage_task` (`main/storage_task.cpp`) | Does all work on the SD card: save, export, library flush, mount, format, check after sleep, USB drive mode, power off. |
| `kbd_host` | Reads the USB keyboard and puts `KeyEvent` values in `g_event_queue`. |
| `wifi_mgr` | Runs the Wi-Fi logic: scan, connect, reconnect. The system event task only posts messages to it. |
| `backup_sync` | Uploads the cloud backup to GitHub. |
| `ai_gen` | Runs one AI request. There is one task for each request. |
| `send_task` | Types the document to a computer (USB HID device mode). |

Other tasks: `imu_task` (IMU samples), `audio_play` (sound playback), `lvgl_tick` (simulator only). The main task reads the battery.

Queues and helpers:
- `g_event_queue`: `Event` values for the UI task (`main/app_event.h`). The UI task is the only reader. `postEvent()` and `postResultEvent()` in `main/app_event.h` put an event in it.
- `g_storage_queue` (`main/storage_task.cpp`): `StorageRequest` pointers for the storage task. The UI task is the only writer (`queueStorageRequest()` in `main/storage_task.h`), and the storage task is the only reader.
- `UIApp::runOnUi(fn)`: runs a function on the UI task. Use it when another task must change the screen. `runOnUiWaiting` waits for a free place in the queue.

### Component Ownership

| Component | Responsibility | Dependencies |
|-----------|---------------|--------------|
| `scribe_editor` | Piece table editor core, undo/redo, selection, line layout. Pure logic, no LVGL/IO. | scribe_utils |
| `scribe_input` | USB HID host keyboard → normalized `KeyEvent`, key repeat, keybinding dispatcher. | usb, usb_host_hid |
| `scribe_ui` | LVGL screens, TextView renderer, HUD, toasts, keyboard forms (`key_input`), dialogs (`ui_dialog`). | lvgl, scribe_services |
| `scribe_storage` | SD card, library, settings file, autosave (atomic rename), snapshots, recovery after a failed save. | fatfs, json |
| `scribe_export` | "Send to Computer" (USB HID device), USB drive mode (USB MSC), SD export. | tinyusb, scribe_input |
| `scribe_services` | Power, battery, RTC, Wi-Fi, AI, GitHub backup, audio, IMU, `.env` import. | Various |
| `scribe_secrets` | NVS token/key storage. | nvs |
| `scribe_utils` | String and file helpers, localization (`Strings` from `assets/strings/en.json`). | json |
| `scribe_hw` | M5Tab5 I2C devices (INA226, RX8130), IO expander. | i2c |
| `sensor_bmi270` | Driver of the IMU. | i2c |

### Data Flow

1. USB key press → `kbd_host` → `KeyEvent` → `g_event_queue`
2. `ui_task` receives the `KeyEvent` → keybinding dispatcher → `EditorCore` change → UI update
3. The document is saved when the autosave interval passes without an edit, and before a command that needs the text on the card (switch project, new project, archive, export, Send to Computer, USB drive mode, sleep, power off): `EditorCore::createSnapshot()` → `StorageRequest` → `g_storage_queue`. `main/save_coordinator.h` makes these decisions; `app_main.cpp` does what they say.
4. `storage_task` writes `autosave.tmp`, then puts the file in place of `manuscript.md` → updates `library.json` and the session state → the UI task gets `STORAGE_SAVE_DONE`
5. A save also gives the text to the GitHub backup, which uploads it on its own task
6. A project that opens runs `checkProjectRecovery()` (`recovery.h`) before the manuscript is read: the files of a stopped save go in a known state, and a complete `autosave.new` brings the recovery screen. A save returns `ESP_ERR_INVALID_STATE` while that file waits for the decision; restore and discard run on `storage_task`.

### Important Design Constraints

- **LVGL threading**: All LVGL calls must happen on `ui_task`. Never call LVGL from `storage_task`, the Wi-Fi worker, the backup task, or an AI task. Use `UIApp::runOnUi`.
- **Non-blocking I/O**: All work on the card runs on `storage_task`. Use the queues for cross-task communication. A slow network never delays the UI or a save: Wi-Fi, backup, and AI each have a task. Exceptions: the UI task reads the manuscript when a project opens, makes or archives a project, and writes the settings (`DOCS.MD` section 3.12 has the list).
- **Piece table snapshots**: `EditorSnapshot` copies only the piece list (not the buffers), enabling safe concurrent saves.
- **Save protocol**: A save writes `autosave.tmp`, gives the complete file the name `autosave.new`, then puts it in place of `manuscript.md`. After a power loss, `recovery.cpp` puts the files in a known state, and the recovery screen offers the new text.
- **LVGL lists**: Make each list with `Theme::createList()`, not with `lv_list_create()`. The default theme of LVGL gives a list a clip at rounded corners. That clip needs a temporary buffer from the pool of LVGL, and LVGL stops in an endless loop when the pool has no block for it. The tests of the screens fail when a draw asks for a temporary buffer. Give no object a transform, a blend mode, a layer opacity, or a bitmap mask.
- **Rows of one text**: Make a row that shows one text (with an icon or without) with `Theme::createTextRow()`. The row has the look of a row from `lv_list_add_button()` and costs about 310 bytes of the pool of LVGL, where that row costs about 800. Use `lv_list_add_button()` for a row with a switch, a value, or more than one control.

### Storage Layout

```
/sdcard/Scribe/
  library.json          # project list, last_opened
  settings.json         # theme, font size, Wi-Fi, AI, backup
  .env                  # optional. The user puts keys and tokens here. USB drive mode imports it,
                        # then the device asks whether it must delete the file
  Projects/{id}/
    project.json        # metadata, backup state
    manuscript.md       # the document
    snapshots/          # manuscript.md.~1 ... ~3, and the files of a recovery
  Archive/{id}/...      # archived projects
  Logs/                 # diagnostics report, session state
  Exports/              # exported documents
  strings/en.json       # optional override of the UI strings
```

### Key Files

- `main/app_main.cpp`: Entry point, task creation, event routing, save logic.
- `main/app_event.h`: `Event` and `EventType` values for the queues, and the functions that put an event in the queue of the UI task (`main/app_event.cpp`).
- `main/storage_task.h`: The queue and the task for each operation on the SD card. The handlers of the requests are in `main/storage_task.cpp`. All LVGL calls stay on `ui_task`: the task sends the results as events.
- `components/scribe_ui/ui_app.cpp`: Screen manager, LVGL lifecycle.
- `components/scribe_editor/piece_table.cpp`: Core data structure.
- `components/scribe_storage/autosave.cpp`: Atomic save logic.
- `components/scribe_storage/file_io.h`: The table of the C library file functions of the storage code. The host tests put hooks in it.
- `main/storage_request.h`: The types of the requests of the storage task and the numbers in the events of its results. The UI task and the storage task agree on them; `test_storage_request` keeps them.
- `main/save_coordinator.h`: The decisions of the save logic (when a save starts, what a command that waits does, what a result means). Pure logic with host tests.
- `components/scribe_services/diagnostics_facts.h`: The facts of the device (`DeviceFacts`) for the Diagnostics screen and the diagnostics report. `readDeviceFacts()` reads them on the UI task. The header has no dependency on the hardware: the tests of the screens give their own facts.
- `main/diagnostics_text.h`: The text of the diagnostics report, made from the facts of the device and the settings (`DiagnosticsFacts`). Pure logic with host tests. `main/diagnostics_report.cpp` adds the settings.
- `SPECS.md`: Product spec (UX copy, keybindings, data model). Use for strings/behavior questions.
- `docs/plans/remediation.md`: Reliability and writing-experience plan in numbered steps. The issues on Forgejo are the execution tracker. `ISSUES.md` is an index of them.

### Localization

UI strings in `assets/strings/en.json`. Use `Strings::getInstance().get("key.id")`. Overrideable at `/sdcard/Scribe/strings/en.json`. Use ASCII text, the accented Latin letters, and common punctuation. The fonts show a box for each other character outside ASCII.

Rules of the string table. `make -C test ui` checks both:
- Each key of `en.json` appears one time. A block that appears twice loads, but tools see only the last block.
- Each key of `en.json` has a reader: a source under `main/` or `components/` has the key between quotes. A string without a reader leaves `en.json` and `SPECS.md`.

### Fonts

- The generated fonts are in `components/scribe_ui/theme/generated/`. A file `scribe_font_<family>_<size>.c` has the characters of ASCII. A file `scribe_font_<family>_<size>_latin.c` has the other characters that a document can have.
- `fonts.cpp` gives each font a fallback chain: the Latin font of the same family at the nearest size, then the Latin font of DejaVu Sans. Always get a font through `Theme::getEditorFont()` or `Theme::getUIFont()`. The copy with the chain comes from there.
- The list of the setting "Font size" and the steps of Left and Right come from the generated table: `Theme::getEditorFontSizeCount()` and `Theme::getEditorFontSize()`. Do not write the sizes in a second table. Each family has the same sizes, from the smallest: `test_fonts` proves it.
- The Latin fonts have compressed bitmaps. `sdkconfig.defaults` sets `CONFIG_LV_USE_FONT_COMPRESSED=y`.
- The TrueType files in `assets/fonts/` are the source of the generator. The firmware does not embed them and has no engine for TrueType fonts: TinyTTF is off.
- `tools/generate_editor_fonts.js` makes the fonts: `node tools/generate_editor_fonts.js`. It needs Node.js and npm. Run it when a keyboard layout types a new character, when a size changes, or when `sdkconfig.defaults` enables another size of the font that LVGL builds in.
- `CMakeLists.txt` of `scribe_ui` collects the `*.c` files with a glob. Run `idf.py reconfigure` after you add a font file.

### Wokwi Simulation

- `wokwi.toml`: Simulator config (RFC2217 serial on port 4000). It loads the firmware from `build-wokwi/`.
- `diagram.json`: ESP32-P4 + ILI9341 SPI TFT circuit. The attribute `flashSize` of the board must cover the partition table.
- `sdkconfig.wokwi`: Sets `CONFIG_SCRIBE_WOKWI_SIM`. The firmware then uses the ILI9341 display and the SD card over SPI. Wi-Fi is off.
- The simulator and the device use the same partition table, `partitions.csv`.

When the display is blank in Wokwi: check that `build-wokwi/sdkconfig` has `CONFIG_SCRIBE_WOKWI_SIM=y`, then verify that the ESP32-P4 pin labels match `diagram.json`. Wokwi's ESP32-P4 support is evolving.

### Configuration

- `sdkconfig.defaults`: The complete configuration of the device: 16 MB flash, `partitions.csv` (12 MB for the application, 3 MB for data), LVGL with compressed fonts (`CONFIG_LV_USE_FONT_COMPRESSED`), PSRAM, Wi-Fi through ESP-Hosted, TinyUSB, FatFS, the TLS certificate bundle.
- `sdkconfig.hardware`: No override today. The file keeps the command `idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.hardware" build` in use.
- `sdkconfig.wokwi`: The override of the simulator: `CONFIG_SCRIBE_WOKWI_SIM=y`.
- `sdkconfig.usb-off`: The experiment for the power in the light sleep (`CONFIG_SCRIBE_USB_OFF_IN_SLEEP=y`): before the sleep, the firmware stops the USB keyboard host and cuts the power of the USB-A port. The option is off by default. `TODO.md` has the procedure.
- `sdkconfig.dim-doze`: The experiment for the power without input (`CONFIG_SCRIBE_DIM_DOZE=y`): after one minute the backlight is lower, and after three minutes it is off. The option is off by default. `TODO.md` has the procedure.
- `sdkconfig.pm`: The experiment for the power without input with the power management of ESP-IDF (`CONFIG_PM_ENABLE=y`, the tickless idle, and the dynamic frequency scaling): the display keeps the CPU at 360 MHz and blocks the automatic light sleep. The firmware is for a confirmation with the meter. `TODO.md` has the procedure.
- `partitions.csv`: Partition table of the device and of the simulator. The firmware does not use the `storage` partition today.
- `dependencies.lock`: Component manager locks (do NOT hand-edit).

### Common Patterns

**Creating a new screen:**
1. Add `screen_*.{cpp,h}` to `scribe_ui/ui_screens/`.
2. Register in `UIApp::showScreenName()` and `ui_app.h` enum.
3. Wire in keybinding callback in `app_main.cpp`.
4. Add strings to `en.json` per SPECS.md.
5. When the screen needs no device service, add it to `UI_SCREEN_NAMES` in `test/Makefile` and to `SCRIBE_UI_SCREEN_NAMES` in `test/CMakeLists.txt`. Add its test to `test/test_ui_screens.cpp`.

**Creating a form or a dialog:**
1. Put the textareas and buttons of the form in an array. Call `KeyInput::makeFocusable` and `KeyInput::addFocusHandler` for each object (`scribe_ui/key_input.h`).
2. Pass each key press to `KeyInput::handleFormKey`. Act on `Activate` and on `Cancel`.
3. Build a dialog with the `UiDialog` functions on a layer from `UiDialog::createOverlay` (`scribe_ui/ui_dialog.h`). The layer stops clicks on the screen behind the dialog.
4. Use `ConfirmDialog` for a question with two answers. Derive from `FormDialog` for a dialog with fields (`ui_screens/dialog_backup.h`).

**Adding a component dependency:**
Edit the `REQUIRES` or `PRIV_REQUIRES` list in the `CMakeLists.txt` of the component.

**Threading rule**: If you need to update the UI from a task that is not `ui_task`, post an `Event` to `g_event_queue` or call `UIApp::runOnUi`.
