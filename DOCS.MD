# Scribe Documentation

This is a living document that evolves with the firmware. It is written for both
users (how to use the device) and developers (how it works and where to change it).
For local agent workflow rules, see `AGENTS.md`.

## Table of Contents
1. Introduction
2. User Guide
   2.1 Editor Basics
   2.1.1 Editor Shortcuts (Reference)
   2.2 Projects
   2.3 Settings
   2.4 Wi-Fi
   2.5 Export
   2.6 Send to Computer (USB HID)
   2.7 GitHub Backup
   2.8 Help + Diagnostics
   2.9 Recovery + First Run
   2.10 Advanced
3. Developer Guide
   3.1 Build + Flash (PowerShell)
   3.1.1 Host Tests and Host Benchmark
   3.2 AI Prompt + Magic Bar Flow (Jan 2026)
   3.3 Warnings + LVGL API Fixes
   3.4 UI and Settings Fixes (Jan 2026)
   3.5 Editor Font Pipeline + Text Rendering (Jan 2026)
   3.6 Codebase Map (Full Coverage)
   3.7 Strings + Localization
   3.8 Power, Audio, and IMU Services
   3.9 Bug-Fix Pass (December 2026)
   3.10 Repository Host, Tracker, and Tools
   3.11 Step 10: Unused and Incomplete Paths
   3.12 Step 11: Tasks, Retry Rules, and Cancellation
   3.13 Step 12: Power, Sleep, and Wake
   3.14 Step 13: Repository, Patches, and the Configuration Check
4. Chapter 1: USB Storage + .env Import

## 1. Introduction
Scribe is a distraction-free writing device built for the M5Stack Tab5.
This document captures the current behavior and implementation details
so onboarding and handoff are easy.

## 2. User Guide
This section collects end-user flows and UI behaviors.

### 2.1 Editor Basics
- The editor screen is the default writing surface with a TextView-backed document.
- In Typewriter/Centered mode the active line stays vertically centered; the view can scroll past the end to keep it centered, while Normal mode clamps to content bounds.
- Cursor movement, selection, undo/redo, and find are handled through keybindings.
- The editor viewport resizes to the current display resolution when the device rotation changes.
- The Magic Bar shows the AI result. Enter inserts it into the document. Esc discards it.
- Find/search opens an overlay and highlights matches.

Key files:
- Editor UI: `components/scribe_ui/ui_screens/screen_editor.cpp`
- TextView widget: `components/scribe_ui/widgets/text_view.cpp`
- Keybindings: `components/scribe_input/keybinding.cpp`
- Selection model: `components/scribe_editor/selection.cpp`
- Editor core: `components/scribe_editor/editor_core.cpp`
- Line layout (the rows of the display): `components/scribe_editor/line_layout.cpp`
- Find screen: `components/scribe_ui/ui_screens/screen_find.cpp`

### 2.1.1 Editor Shortcuts (Reference)
- Canonical shortcut list: `SPECS.md` (see the shortcuts section).
- Keep this doc in sync with `SPECS.md` when keybindings change.

Common shortcuts (see `components/scribe_input/keybinding.cpp`):
- Find: Ctrl+F
- Undo: Ctrl+Z
- Redo: Ctrl+Shift+Z or Ctrl+Y
- Save: Ctrl+S
- Select all: Ctrl+A
- Copy, cut, paste: Ctrl+C, Ctrl+X, Ctrl+V
- AI prompt: Meta/Cmd/Win+P
- Brightness: Ctrl+Shift+Up/Down
- Move by page: Page Up, Page Down. Select by page: Shift+Page Up, Shift+Page Down
- Jump by word: Ctrl+Left, Ctrl+Right. Select word by word: Ctrl+Shift+Left, Ctrl+Shift+Right
- Export: Ctrl+E
- Switch project: Ctrl+O
- New project: Ctrl+N
- Settings: Ctrl+,
- Power off: Ctrl+Q

### 2.2 Projects
- Projects screen lists the documents. Enter opens the project that has the focus.
- New Project flow prompts for name and creates a new document entry.
- Delete, Ctrl+D, or Cmd+D archives a project after a confirmation. The folder moves to
  `/sdcard/Scribe/Archive/`.
- The screen has no rename function and no restore screen. To restore a project, copy its
  folder from `Archive/` to `Projects/` in USB storage mode. The Projects screen lists the
  project again.
- The device saves the open document before it opens another project.

Key files:
- Projects screen: `components/scribe_ui/ui_screens/screen_projects.cpp`
- New Project screen: `components/scribe_ui/ui_screens/screen_new_project.cpp`
- Project library: `components/scribe_storage/project_library.cpp`

### 2.3 Settings
- Bluetooth keyboard is available from the menu and Advanced. A long press in the
  editor opens pairing when no Bluetooth keyboard is connected. Enabling the service
  without a saved peer starts a 30-second scan. Choose a device or select Pair new
  keyboard to scan again. The list
  accepts touch, arrows, Tab, Shift+Tab, Enter and Esc. Manage holds Turn off and
  Forget keyboard. Both require confirmation. Turning off preserves the bond. Pair only in a trusted location because
  Just Works does not authenticate the initial pairing.
- The Bluetooth screen lives in `components/scribe_ui/ui_screens/screen_bluetooth.*`.
- Settings screen controls editor preferences, keyboard layout, and device options.
- Margin size, font size, and brightness are applied immediately to the editor.
- The three writing fonts (Montserrat, DejaVu Sans, Ubuntu) show the accented letters of the
  languages that use the Latin alphabet, and `€`. A character outside this set shows a box.
- Typewriter mode toggles centered-line scrolling vs normal scrolling and applies immediately.
- Autosave interval controls the idle time before background autosave (1/2/3/5/10/15/30/60 minutes).
- The settings list auto-scrolls to keep the focused item visible when navigating with keys or touch (landscape included).

Key files:
- Settings screen: `components/scribe_ui/ui_screens/screen_settings.cpp`
- Settings storage: `components/scribe_storage/settings_store.cpp`
- Editor screen application: `components/scribe_ui/ui_screens/screen_editor.cpp`

### 2.4 Wi-Fi
- The Wi-Fi worker handles start and stop requests. NimBLE builds keep the shared ESP32-C6 powered for the keyboard. Wi-Fi-only builds power it down when Wi-Fi stops.
- Wi-Fi screen scans for networks, prompts for credentials, and shows status.
- Connect flow uses the Wi-Fi manager to start/stop connections.

Key files:
- Wi-Fi screen: `components/scribe_ui/ui_screens/screen_wifi.cpp`
- Wi-Fi manager: `components/scribe_services/wifi_manager.cpp`
- UI wiring: `components/scribe_ui/ui_app.cpp`

### 2.5 Export
- Export screen lets you export documents to SD card and list/delete exports.
- Exports are written into the Scribe exports directory on the SD card.
- The file name is `NAME_YYYYMMDD_HHMMSS.ext`. Two exports in the same second get the suffixes
  `_2`, `_3`, and so on. An export does not overwrite an older export.
- The device saves the open document before it writes the file.

Key files:
- Export screen: `components/scribe_ui/ui_screens/screen_export.cpp`
- Export logic: `components/scribe_export/export_sd.cpp`
- Storage paths: `components/scribe_storage/storage_manager.cpp`

### 2.6 Send to Computer (USB HID)
- Send to Computer types the current document over USB HID to the host.
- The mode uses a HID-only descriptor distinct from USB storage mode.
- The device saves the open document before it shows the instructions.
- The device types at 80 characters per second with the key codes of a US keyboard. The
  instructions ask the user to set the US layout on the computer.
- Curly quotation marks, long dashes, and the ellipsis go out as ASCII characters.
- A character without a key on a USB keyboard is not sent. The last message gives the count.
  A byte of a broken UTF-8 sequence is also a character without a key.
- Esc or the Stop button stops the typing. The last message gives how many characters went out.
- The result of a send that the user stopped earlier changes no screen. The rules of what the
  screen shows after a send are in `components/scribe_export/send_outcome.h`.

Key files:
- HID typing flow: `components/scribe_export/send_to_computer.cpp`
- The loop that types the text, with no I/O: `components/scribe_export/send_text.cpp`
- The decision for the screen after a send, with no I/O: `components/scribe_export/send_outcome.h`
- HID device setup: `components/scribe_export/usb_hid_device.cpp`
- Export screen entry point: `components/scribe_ui/ui_screens/screen_export.cpp`

### 2.7 GitHub Backup
- Backup screen queues uploads to GitHub/Gist using stored tokens.
- Tokens are imported from `.env` or stored via secrets.
- Set the token first, then the target (a GitHub repository or a Gist). The switch of the
  backup appears only when the device has both. The button “Sync now” appears only when the
  backup is on.
- A save gives the text to the backup. The upload starts 15 seconds after the last change of
  the document, and 5 minutes after the first change at the latest.
- The device is offline: the text waits. The device counts no failure.
- An upload that fails gets a wait: 30 seconds for a problem of the network, of GitHub, or of
  the rate limit; 15 minutes for a problem of the token or of the target. Each new failure
  makes the wait twice as long, up to 30 minutes. A new token or a new target ends the wait.
- “Sync now” gives one upload without a wait to each text that waits. A text that changes after
  the request waits for its 15 seconds. The rules after a failure apply also to that upload.
- `SPECS.md` section 6.8 has the limits and the name of the conflict file.

Key files:
- Backup screen: `components/scribe_ui/ui_screens/screen_backup.cpp`
- Backup service: `components/scribe_services/github_backup.cpp`
- Token import: `components/scribe_services/env_importer.cpp`
- Secrets store: `components/scribe_secrets/secrets_nvs.cpp`

### 2.8 Help + Diagnostics
- Help screen surfaces usage tips and shortcuts.
- Diagnostics screen shows the facts of the device in a list: one row for each fact, then the
  row “Back”. The list is 560 px wide and 600 px tall at the default scale of the interface,
  and it takes the height down to the line with the keys at the other scales.
- The Up and Down keys (and Tab and Shift+Tab) move the selection through the rows. Enter
  selects the row: a row with a fact exports the diagnostics report, and “Back” closes the
  screen. Esc closes the screen.
- A touch on “Back” closes the screen. A touch on a row with a fact moves the selection there.
  A drag scrolls the list.
- The rows are the chip, the processor, the flash, the internal memory, PSRAM (or “PSRAM: not
  available”), the card, the battery, the power of the battery, Wi-Fi, the clock in UTC, the time
  since the boot, the audio path, the sensor of movement, the temperature of the chip, the memory
  for direct memory access (DMA), the memory of LVGL, and the version of ESP-IDF.
- The row of the battery shows the voltage only when the monitor of the battery measures it.
  Without a value from the monitor, the voltage is an estimate.
- The row of the battery power shows the power and the current of the battery, for example
  “Battery power: -947 mW, current -123 mA”, or “Battery power: no value”. The monitor sits
  between the battery and the device: on the battery, the power is that of the device. On USB,
  it is not. The report has the same line.
- The diagnostics report has the same facts and more: the state of the clock (a time server set
  it in this session, or not), the largest free block of each memory, the addresses of the
  device in the network (when it has them), and the settings. The report has no token and no key.

Key files:
- Help screen: `components/scribe_ui/ui_screens/screen_help.cpp`
- Diagnostics screen: `components/scribe_ui/ui_screens/screen_diagnostics.cpp`
- The reader of the facts: `components/scribe_services/diagnostics_facts.cpp`
- The text of the report: `main/diagnostics_text.cpp`

### 2.9 Recovery + First Run
- Recovery screen offers repair actions and recovery options after failures.
- First Run screen introduces initial setup steps on fresh devices.

Key files:
- Recovery screen: `components/scribe_ui/ui_screens/screen_recovery.cpp`
- Recovery logic: `components/scribe_storage/recovery.cpp`
- First Run screen: `components/scribe_ui/ui_screens/screen_first_run.cpp`

### 2.10 Advanced
- Advanced screen has these rows: Wi-Fi, Bluetooth keyboard, Storage, USB storage, Cloud backup, AI assistance,
  Diagnostics, Back.

Key files:
- Advanced screen: `components/scribe_ui/ui_screens/screen_advanced.cpp`
- USB storage screen: `components/scribe_ui/ui_screens/screen_usb_storage.cpp`

## 3. Developer Guide
This section collects system architecture notes, key files, and config.

### 3.1 Build + Flash (PowerShell)
Use the ESP-IDF environment described in `LESSONS_LEARNED.md`. The following pattern
is the known-good flow on this machine:

```powershell
$python="C:\Users\korisnik\.espressif\python_env\idf5.5_py3.11_env\Scripts\python.exe"
$idf_path="C:\esp\v5.5.2\esp-idf"
$idf_exports=& $python "$idf_path\tools\activate.py" --export
. $idf_exports
idf.py -p COM5 build flash
```

If COM5 is busy, stop any `idf.py monitor` sessions and retry.

An old `sdkconfig` file wins over a change of `sdkconfig.defaults`. After `git pull`, the
configuration stops with the list of the values that differ (`tools/check_sdkconfig.py`,
section 3.14). Delete `sdkconfig` and run the build again. The configuration also compares
the files of `managed_components/` with their manifests (`tools/check_managed_components.py`).

The simulator has its own configuration file. `README.md` has the rules of the configuration.

```bash
idf.py -B build-wokwi -D SDKCONFIG=build-wokwi/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.wokwi" build
```

### 3.1.1 Host Tests and Host Benchmark

Host tests need no device. Twenty-five test programs with 561 tests run in about one minute.

```bash
make -C test run
```

The CI workflow builds the same tests with CMake. Set `IDF_PATH` to the directory of
ESP-IDF, or pass the path of `unity.c` with `-D UNITY_SRC=<path>` and the path of `cJSON.c`
with `-D CJSON_SRC=<path>`.

The CI also runs the tests of the four tools in `tools/` (102 tests) and the check of the managed
components (section 3.14):

```bash
python3 -m unittest tools/test_forgejo.py tools/test_unused_code.py tools/test_check_managed_components.py tools/test_check_sdkconfig.py
python3 tools/check_managed_components.py
```

```bash
cmake -S test -B build-host-tests
cmake --build build-host-tests
ctest --test-dir build-host-tests --output-on-failure
```

Run these commands in a clean clone before a push. A development tree has `sdkconfig`,
`build-wokwi/sdkconfig` and the folders of the builds. The checkout of the CI has none of
them.

#### Tests of the screens

`test_ui_screens` runs the screens of the firmware on LVGL 9.4.0, without a display. LVGL draws
in the memory, and a pointer stands in for the touch screen (`test/ui/ui_test_support.h`). The
configuration of LVGL is in `test/ui/lv_conf.h`. Its values are those of the device: a test
compares them with `sdkconfig.defaults` and with the configuration of the two builds. A clean
checkout has no build: there the test compares the memory limit of `sdkconfig.defaults` only.
Thus the memory limit is the limit of the device (128 KiB for the objects): when a screen needs
more, the test fails before the device stops in an assert.

`tearDown` of each test fails when a draw asked LVGL for a temporary buffer. No screen of Scribe
needs one. A list that clips its children at rounded corners needs a block of the pool at each
redraw, and LVGL stops in an endless loop when the pool has no block that is large enough (see
"Part 4" in section 3.11). When the pool has no block, the test stops with the state of the pool.

The tests cover the keyboard layout (US is the default, the menu item, the list of the layouts,
the row of the first-run screen), the Settings screen (the lists on the first open and on the
next opens, with keys and with the touch screen), the menu, the first-run screen at each scale
of the interface and on the small display of the simulator, the Back item of the Advanced
settings (with the keys and with the touch screen, at each scale of the interface), the
Diagnostics screen (the rows at each scale of the interface, the keys, the touch screen, and the
facts that the reader gives), the strings of the user interface (each key of the sources is in the
file, no key of the file appears twice, each key of the file has a reader, and each character has
a glyph in each font at each scale), the memory that each screen
needs, and the lists of the interface (no source makes a temporary layer, and no list clips its
children at the corners), and the text rows (`Theme::createTextRow()`): the look of a row next to
a row from `lv_list_add_button()`, the memory that each needs, and the colors after a change of
the theme. `test/test_ui_screens.cpp` has 53 tests.

`ui_test::pixel(x, y)` and `ui_test::pixels(area)` read the color of the pixels of the screen
after a draw (`test/ui/ui_test_support.h`).

```bash
make -C test ui                                   # build and run
SCRIBE_UI_SHOTS=/tmp/shots make -C test ui        # also write a PPM image of some screens
SCRIBE_UI_TREE=1 make -C test ui                  # also print the objects with their coordinates
make -C test ui LVGL_DIR=/path/to/lvgl            # another directory with LVGL
```

`make -C test run` and `make -C test` do not build these tests. The target needs LVGL, which the
component manager puts in `managed_components/lvgl__lvgl` at `idf.py reconfigure`. To see an
image, convert the PPM file: `convert name.ppm name.png` (ImageMagick).

With CMake, the build makes `test_ui_screens` when LVGL is in its default directory. A checkout
of the sources of the repository has no managed components: give the directory of a checkout of
the tag `v9.4.0` of LVGL. The CI does this.

```bash
git clone --depth 1 --branch v9.4.0 https://github.com/lvgl/lvgl.git /path/to/lvgl
cmake -S test -B build-host-tests -DLVGL_DIR=/path/to/lvgl
```

The screens that the tests compile are in the list `UI_SCREEN_NAMES` of `test/Makefile` and in
`SCRIBE_UI_SCREEN_NAMES` of `test/CMakeLists.txt`. Change the two lists together. The Wi-Fi
screen, the backup screen, the storage screen, the AI screens, the Bluetooth screen, and the
Magic Bar are not in the lists: they call the services of the device directly. The Diagnostics
screen is in the lists because a test stands in for `readDeviceFacts()`
(`test/ui/ui_test_support.cpp`).

The storage tests run the storage code of the device on a card that is a folder under
`/tmp` (`SCRIBE_BASE_PATH`). The headers in `test/host/` stand in for the ESP-IDF headers.
`test/host/fat_card.h` is the card: it has the file rule of FAT (a rename onto a file that
exists fails), it makes one file function fail (`failCall`, `shortWrite`, `shortRead`), and
it cuts the power before one call (`powerCut`). The card keeps a journal of every call
(`calls()`). A test calls `openCard()` in `setUp()` and `closeCard()` in `tearDown()`.
The storage code calls the C library through `components/scribe_storage/file_io.h`; the
card puts its hooks in that table. A test with `test_known_gap_` in its name pins a defect
of `docs/plans/remediation.md` until its step lands; no test has that name today.

`test_save_coordinator` builds the decisions of the save logic of the app
(`main/save_coordinator.h`): a command that waits for a save, a result of an earlier
document, a queue that is full, the retry after a failed save. The logic has no FreeRTOS
and no I/O; `app_main.cpp` reports what happened and does what the decision says.

`test_diagnostics_report` builds the text of the diagnostics report (`main/diagnostics_text.h`)
from facts that the test sets: the sections of the report, the state of the clock, the memory
(internal, DMA, PSRAM, and LVGL), the temperature of the chip or the absence of a value, the
state of the card, the charge and the voltage of the battery (measured or an estimate), the name
of the network and the addresses only when the device has them, and the labels of the settings.
One test compares the complete text of a report where everything is on.
`main/diagnostics_report.cpp` adds the settings to the facts of the device; it does not make
the text. `readDeviceFacts()` (`components/scribe_services/diagnostics_facts.h`) reads the facts
of the device, for the report and for the Diagnostics screen.

`test_storage_request` builds the types of the requests of the storage task
(`main/storage_request.h`) and the numbers that the storage task sends in the events of the
results: the two bits of the result of a save, the status of a format without its text, the
three results of the check of the card after a sleep, the delay of the autosave, and the
outcome of an import of the `.env` file. The UI task and the storage task agree on these
definitions: a test keeps each one.

`test_editor_agreement` makes 80,000 random edits (16 seeds, ASCII and UTF-8) in `EditorCore`.
After each operation, it compares the text, the counts, the cursor, the selection, the undo
history and the snapshots with a plain-string reference. After each edit that the view gets,
it compares the rows of the view with a new wrap of the text. A second test makes the text of
the snapshots on another thread during the edits. Set `SCRIBE_AGREEMENT_SEED` to the number of
a seed to run that seed only. The message of a failure has the seed and the step.

`test_send_text` runs the loop of "Send to Computer" (`components/scribe_export/send_text.h`)
on a fake of the device that types. The fake can stop the send and can make one key fail. The
characters of the text go through the key map of each keyboard layout: US, UK, German, French,
and Croatian. The tests at the end keep the decision for the Export screen after a send
(`components/scribe_export/send_outcome.h`): a complete send, a send with characters that
have no key, a send that the user stopped, a result after the stop, and a send that failed.

`test_backup_queue` runs the rules of the cloud backup
(`components/scribe_services/backup_queue.h`). The test gives the time, the state of the
network, and the result of each upload: when a text is due, the wait after a failure, "Sync
now", a conflict, a new target or token during an upload, and the text that went up.

`test_ai_request` builds the number and the time limit of an AI request
(`components/scribe_services/ai_request.h`). A copy of the rules of `UIApp` shows what the
Magic Bar sees: each new request and each cancel gets the next number, the events of an older
number are stale, and a request ends at the limit of two minutes. One test changes the number
on one thread while another thread reads it: run it under ThreadSanitizer to see a race.

`test/test_ai_context.cpp` checks the transmitted text using synthetic manuscripts.
`test/test_file_utils.cpp` exercises the SD exporter, including a failed copy.

Run ThreadSanitizer on the agreement test with `setarch x86_64 -R`. Without it, the sanitizer
stops on this machine with "unexpected memory mapping".

#### Host benchmark

Run `make -C test benchmark` for seven samples of 500 edits per workload. The program builds
with `-O2`. The median excludes the setup of a run: the load, the placement of the cursor, one
edit with its undo, and the first wrap. Pin the program to one core of an idle machine
(`taskset -c 2 make -C test benchmark`). Display timing is separate: the rows "with the view"
include the wrap of the screen after each edit, but no paint.

Compare runs of one session only, with the variants one after another. The first run of a new
program is slower. The placement of the code in a program moves the time of the rows with the
view by more than 10 %. The editor sources of `main` give 2,722–2,734 µs for "view, append,
1,000-character paragraph" in one build of the program and 2,389–2,395 µs in a second build.
The second build has one counter more in `LineLayout::rebuild()`, a function that the timed
region does not call. Thus count the instructions when two builds differ by less than 15 %
(`valgrind --tool=callgrind`).

The plan asks for a long word that is at least two times faster, and for a median regression
of at most 5 % on the other workloads. Five matched runs with the first program of the
benchmark (`test/bench_editor.cpp` at `48875c3`: five workloads), on one core, with the four
source trees one after another. The numbers are in µs (microseconds) for 500 inserts of one
character: the range of the medians of the five runs. Each run takes the median of seven runs.
Each of the seven runs loads the document and then times the 500 inserts, thus the first
insert is in the time:

| Workload | `91c921b` | `505b6c8` | `905d6c3` (`main` then) | `23297f4` (step 8) |
|---|---|---|---|---|
| End of a 1,000-character word | 5,460–5,522 | 5,318–5,332 | 27–28 | 27–28 |
| End of a 100,000-character word | 427,252–428,585 | 418,584–419,155 | 49–50 | 49–53 |
| End of 2,000 paragraphs | 1,283–1,297 | 1,293–1,299 | 150–161 | 149–151 |
| Near the start of 2,000 paragraphs | 2,129–2,142 | 2,122–2,140 | 1,026–1,039 | 1,023–1,032 |
| End of 2,000 paragraphs, a save holds a snapshot | 1,152–1,158 | 1,124–1,125 | 30–31 | 30–31 |

The long word is about 8,500 times faster, and no workload is slower than at `91c921b`. The
commit `48875c3` made the long words and the count of lines fast. The editor sources did not
change from that commit to `main` at `905d6c3`. Step 8 keeps the speed. The editor sources of
`23297f4` and of `905d6c3` run the same instructions on six workloads of the current program
(4,682,444,051 and 4,682,446,381). In one comparison with the same program, each of the 32
rows differs by at most 9 %.

The current program has more workloads. Rows of the host with the editor sources of
`23297f4`, in µs for 500 operations (the range of the medians of 3 runs):

| Workload | Without the view | With the view |
|---|---|---|
| Append, 1,000-character word | 27 | 2,546–2,553 |
| Append, 100,000-character word | 29–30 | 192,196–192,636 |
| Append at the end of 2,000 lines | 125–139 | 792–797 |
| Append near the start of 2,000 lines | 1,002–1,014 | 4,693–4,702 |
| Append near the start of 65,536 lines | | 307,547–310,310 |
| Backspace, 1,000-character line | 370–372 | |
| Backspace, 100,000-character line | 43,172–43,220 | 235,007–235,251 |
| Enter and Backspace, 100,000-character line | 43,327–43,475 | |
| Word right, 100,000-character word | 205,458–206,775 | |
| Word right, ordinary paragraph | 20–22 | |
| Line down, 2,000 lines | 49–50 | |
| Line down, 65,536 lines | 49 | |

Each edit wraps the paragraph that holds the edit again. An edit in a paragraph of 100,000
characters costs about 385 µs with the view. A removal counts the characters from the start of
the line, thus a Backspace at the end of that paragraph costs about 86 µs without the view.

The copy on write has a cost only when a save holds a snapshot. 500 appends at the end of an
add buffer, in µs:

| Add buffer | Without a save | A save holds a snapshot |
|---|---|---|
| 64 KB | 28 | 46–47 |
| 1 MB | 23–24 | 500–536 |
| 4,000,000 bytes | 23–24 | 4,616–4,719 |

The row with a save holds a new snapshot after each 100 edits. Thus 5 of the 500 appends copy
the add buffer. One copy costs about 3.6 µs for 64 KB, 100 µs for 1 MB, and 930 µs for
4,000,000 bytes.

The first append after a load or after one large edit makes the text cache of the editor grow,
and that edit copies the text. The undo stack discards its oldest half at 5,000 commands or at
512 KB of text; that discard costs about 40 µs and is not in these rows. One insert of one
character, in µs (the range of the medians of 3 runs):

| The edit before the append | Time |
|---|---|
| The load of the document of 2,000 paragraphs (104,000 bytes) | 2 |
| One edit of 64 KB | 1 |
| One edit of 1 MB | 98–103 |
| One edit of 4,000,000 bytes | 1,762–1,902 |
| 3,900,000 bytes in edits of 100 bytes | 0 |
| 3,900,000 bytes in edits of 1,000 bytes | 0 |

After many small edits the cache grew with the edits, thus the append copies nothing. These
numbers come from the host. The Tab5 is slower. Measure the latency of typing on the device
(UX12) before a change of the design of the snapshots.

Two rows of these tables read slower on the host at `a1c9614` (2026-12-22, the program of
`a1c9614`, five matched runs with the editor sources of `4fce4eb` and of `a1c9614`, one after
the other): "a save holds a snapshot" for 4,000,000 bytes at 8,267–13,965 µs (4,767–8,485 µs
at `4fce4eb`), and "one edit of 4,000,000 bytes" at 3,026–4,814 µs (1,771–2,826 µs). The rows
do the same work. In a program that runs the row alone, callgrind counts 4,843,465 and
4,831,580 instructions for the first row, and 893,849 and 893,822 for the second. The
difference is in the page faults of the host. The measured part makes 4,825 faults against
1,923 before, and 1,980 against 1,004 before. One fault costs 1 to 2 µs.

The second row has one cause. `fb10fd8` removed the copy of the text of an edit that is
too large for the undo stack. The copy left 4 MB of the heap that the next edit used for one
of its two buffers, thus that buffer made no page fault. Now both buffers come from new
pages, and the kernel maps a page at its first write. In one process, a variant of `a1c9614`
with the copy again reads 2,247–2,473 µs and makes 1,004 faults. `4fce4eb` reads
2,358–2,506 µs with 1,004 faults, and `a1c9614` reads 3,341–3,688 µs with 1,981 faults.

The first row has another cause: `fb10fd8` no longer makes a second copy of the text of each
undo command. The old `insert()` built the command with one copy of the text, and the old
`push()` copied the command into the stack. The row makes no edit that is too large for the
undo stack, thus the cause of the second row does not apply to it. A variant of `a1c9614` with
the second copy again (`stack_.push_back(cmd)`) reads 4,726–5,017 µs in the whole program,
where `4fce4eb` reads 4,786–4,934 µs and `a1c9614` reads 8,343–8,981 µs. A program that counts
the faults gives 1,923 for the variant and for `4fce4eb`, and 4,825 for `a1c9614`. In the
second row, the variant reads like `a1c9614` (3,134–3,345 µs). The path from the second copy
to the faults is not known. Alone, `4fce4eb`, `a1c9614` and the variant make 977 to 1,923
faults and read 4.4 to 9 ms. The device has no lazy pages, thus the difference does not reach
the device.

The other rows are equal or faster, with two exceptions. The rows "line down" read 48–52 µs
against 41–49 µs in two comparisons, and 36–38 µs against 46–49 µs in a third build of the
program: the row moves with the placement of the code. The rows with the view read up to 5 %
more. The placement of the code moves these rows by more than 10 % (see above), and the
machine had a load of 4 to 7. When a row with large copies changes, count the page faults of
the measured part (`getrusage(RUSAGE_SELF).ru_minflt`) and its instructions
(`valgrind --tool=callgrind --collect-atstart=no`, with `CALLGRIND_TOGGLE_COLLECT` at the
start and at the end of the part).

### 3.2 AI Prompt + Magic Bar Flow (Jan 2026)
Refactor summary:
- Removed the always-visible AI input field from the Magic Bar UI.
- Added a centered AI prompt popup that appears on Cmd+P / Win+P.
- Tab or a tap on the scope label cycles through the available scopes. The initial scope
  is the selection, otherwise the current paragraph when it is a proper subset of the
  draft, otherwise prompt only. The label shows the scope and word count.
- A full manuscript requires an explicit choice. The prompt limit is 2 KiB and the
  context limit is 16 KiB. Oversized requests stay in the dialog without sending.
- AI responses stream into the Magic Bar preview; Enter inserts, Esc discards.

Key behavior details:
- Key combo: Meta/Cmd/Win + P opens the prompt. With AI off, the device shows a toast:
  “AI is off. Add an API key in Settings to turn it on.”
- Prompt UI handles: Enter to send, Esc to cancel, Backspace to delete, printable input.
- Magic Bar is now preview-only (no input field or style selector).
- Switching documents cancels generation and invalidates queued replies. The service
  synchronizes cancellation with request teardown. No remote service runs in host tests.

Key files:
- `components/scribe_services/ai_context.h` selects byte ranges and validates request size.
- Prompt UI: `components/scribe_ui/ui_screens/screen_ai_prompt.cpp`
- Prompt UI header: `components/scribe_ui/ui_screens/screen_ai_prompt.h`
- Prompt wiring + payload building: `components/scribe_ui/ui_app.cpp`
- Key event meta handling: `components/scribe_input/key_event.h`
- USB HID meta modifier mapping: `components/scribe_input/keyboard_host.cpp`
- Keybinding update: `components/scribe_input/keybinding.cpp`
- Magic Bar preview refactor: `components/scribe_ui/ui_screens/screen_magic_bar.cpp`
- Strings: `assets/strings/en.json`
- Shortcut docs: `SPECS.md`

### 3.3 Warnings + LVGL API Fixes
- TinyTTF font caches are compiled only when `LV_USE_TINY_TTF` is enabled. The option is
  off since step 10 (section 3.11).
- Updated LVGL spinner usage to match current API: create first, then set params.
- Storage request initialization switched to explicit assignment to avoid build errors.

Key files:
- Fonts: `components/scribe_ui/theme/fonts.cpp`
- Spinner: `components/scribe_ui/ui_screens/screen_storage.cpp`
- Storage request init: `main/app_main.cpp`

### 3.4 UI and Settings Fixes (Jan 2026)
User-facing updates and the related code touched in this pass:
- Cursor drift fix: TextView now uses LVGL text measurement and wrapping to keep the caret aligned with proportional fonts and spaces.
- Editor margins: added three margin sizes in Settings and applied via TextView insets.
- Brightness setting + shortcut: settings entry plus Ctrl+Shift+Up/Down adjustment; brightness reapplies on wake.
- Font size picker first-open bug fixed. Large font sizes worked through TinyTTF then.
  The firmware has no TrueType engine today (section 3.11).
- Recovery dialog buttons now respond to touch.
- Projects menu delete (archive) shortcut; menu height now fits list content. The screen has
  no rename function.
- HR keyboard layout enabled in Settings cycling. The keyboard types the non-ASCII characters
  of all five layouts since December 2026.
- HUD "Saved" glyph replaced with plain text to avoid missing-glyph box.
- Wi-Fi UI now supports scan, list, password prompt, and connect status updates.
- Settings picker lists (font size/font family/etc.) now render immediately on first open; picker overlays force a layout refresh + invalidate after unhide to avoid the 1px line state.
- Editor writing surface and viewport resize to the current display resolution on orientation change (portrait/landscape).
- Settings list keeps the selected row in view after list rebuilds (auto-sleep changes), so bottom items remain reachable in landscape.

Key files:
- TextView + cursor metrics: `components/scribe_ui/widgets/text_view.cpp`
- Editor layout + margins: `components/scribe_ui/ui_screens/screen_editor.cpp`
- Settings UI: `components/scribe_ui/ui_screens/screen_settings.cpp`
- Settings storage: `components/scribe_storage/settings_store.h`
- HUD/toast strings: `assets/strings/en.json`
- Recovery dialog: `components/scribe_ui/ui_screens/screen_recovery.cpp`
- Projects/menu: `components/scribe_ui/ui_screens/screen_projects.cpp`, `components/scribe_ui/ui_screens/screen_menu.cpp`
- Wi-Fi screen + wiring: `components/scribe_ui/ui_screens/screen_wifi.cpp`, `components/scribe_ui/ui_app.cpp`

### 3.5 Editor Font Pipeline + Text Rendering (Jan 2026)
What changed in this pass:
- Editor fonts use precompiled LVGL fonts. TinyTTF was disabled for editor fonts
  (stability on ESP32-P4). Step 10 of `docs/plans/remediation.md` removed its code in
  December 2026 (section 3.11).
- Added a generator script to precompile fonts with `lv_font_conv` and include them in the build.
- Fixed TextView snapshot rendering: draw tasks outlive the callback, so text must be backed by stable storage (cache the snapshot text).

Generator script:
- `tools/generate_editor_fonts.js` does the generation. `tools/generate_editor_fonts.ps1` calls
  it. The scripts need Node.js and npm. The script downloads `lv_font_conv` 1.5.3 into a
  temporary directory.
- Sizes of the editor fonts: 14,16,18,20,22,24,28,32,36,40,44,48,56,64,72. `Theme::getEditorFont`
  picks the nearest size.
- Each font has two files in `components/scribe_ui/theme/generated/`:
  - `scribe_font_<family>_<size>.c` has the characters of ASCII, 0x20-0x7F.
  - `scribe_font_<family>_<size>_latin.c` has the other characters that a document can have:
    the letters of Latin-1 Supplement and Latin Extended-A, each character that the keyboard
    layouts type, common punctuation (dashes, quotation marks, `€`), and the characters without
    a width. The script reads the characters of the keyboard layouts from
    `components/scribe_input/keymap.cpp`.
- The Latin fonts of Montserrat also have the sizes of the fonts that LVGL builds in. The script
  reads them from `sdkconfig.defaults` (`CONFIG_LV_FONT_MONTSERRAT_<size>`).
- A font file has the options of its generation in the comment at its start. The paths are
  relative to the root of the repository.

Commands:

```bash
node tools/generate_editor_fonts.js
```

```powershell
powershell -ExecutionPolicy Bypass -File tools\generate_editor_fonts.ps1
```

The script writes the new files to a temporary directory. It replaces the old files only when
each conversion succeeded. CMake collects the files of `theme/generated/` when it configures the
project. Run `idf.py reconfigure` after you add a font file.

Fonts and the fallback chain (December 2026):
- The fonts of ASCII have no glyph for a character such as `š`, `é`, or `€`. Before this change,
  the display showed a box.
- `fonts.cpp` makes a copy of each font (the fonts of the editor and the fonts that LVGL builds
  in) with a fallback chain: the Latin font of the same family at the nearest size, then the
  Latin font of DejaVu Sans at the nearest size. DejaVu Sans has each character of the Latin
  fonts.
- LVGL draws a glyph of a fallback on the baseline of the font of the label. The height of the
  line does not change.
- The bitmaps of the Latin fonts are compressed. `sdkconfig.defaults` sets
  `CONFIG_LV_USE_FONT_COMPRESSED=y`, and `fonts.cpp` stops the build when the option is off.
  An existing `sdkconfig` wins over `sdkconfig.defaults`: delete the file after the update.
- The Latin fonts add about 2.0 MB to the binary (4.9 MB to 6.9 MB). Fonts that are not
  compressed would add about 4.9 MB.

Key files touched:
- Font selection and the fallback chain: `components/scribe_ui/theme/fonts.cpp`
- Precompiled font headers and manifest: `components/scribe_ui/theme/generated/`
- Font generator: `tools/generate_editor_fonts.js`, `tools/generate_editor_fonts.ps1`
- TextView draw cache for snapshot text: `components/scribe_ui/widgets/text_view.cpp`

### 3.6 Codebase Map (Full Coverage)
This section is a coverage map of the current codebase. Each area lists the main
responsibilities and the core files to start with.

#### 3.6.1 Application Entry + Tasks
- `main/app_main.cpp`:
  - Initializes NVS, storage, services, UI, editor, and task loops.
  - Makes the event queue (`g_event_queue`) and the queue of the storage task
    (`initStorageQueue()` in `main/storage_task.h`).
  - Starts the tasks. `ui_task` owns LVGL and the editor. `kbd_host` reads the keyboard.
    `storage_task` does the work on the SD card. Section 3.12 lists the exceptions. `wifi_mgr`,
    `backup_sync`, `ai_gen`, and `send_task` each run in the background. The main task reads
    the battery.
  - Saves the open document before a command that needs the text on the card. The command
    waits for the save (`requestAction()` and the pending command of `SaveCoordinator`).
    Section 3.12 has the rules of the saves, the retries, and the cancellation.
- `main/app_event.h` + `main/app_event.cpp`: Central event types and payloads for inter-task
  routing, and the functions that put an event in the queue of the UI task.
- `main/storage_task.h` + `main/storage_task.cpp`: the storage task. It makes the queue of
  the requests, takes one request at a time, and sends the result of each request to the UI
  task as an event. Section 3.12 has the table of the requests and of their results.
- `main/storage_request.h` + `main/storage_request.cpp`: the types of the requests that the
  UI task puts in the queue of the storage task (`StorageRequest`, `StorageRequestType`) and
  the numbers in the events of the results. The UI task and the storage task agree on these
  definitions; `test_storage_request` keeps them.
- `main/diagnostics_report.h` + `main/diagnostics_report.cpp`: Build the diagnostics report
  from the facts of the device (`components/scribe_services/diagnostics_facts.h`) and the
  settings, and write it to `Logs/` on the card.
- `main/diagnostics_text.h` + `main/diagnostics_text.cpp`: the text of the report, made from
  facts that have no dependency on the hardware. The host tests compare the text.
- `main/app_build_info.h`: Reads the firmware version from the app description of the binary.
  The version is `PROJECT_VER` in `CMakeLists.txt`.

#### 3.6.2 Editor Core (Text Model)
- `components/scribe_editor/editor_core.*` handles cursor, selection, editing, undo/redo, find and snapshots.
  Word counts use the edited span and one character on either side. Plain inserts
  advance the column by code points. Loads and edits allow up to 4 MiB and 131,072
  hard lines. Soft wrapping also uses memory, so capacity depends on the layout.
- `components/scribe_editor/piece_table.*`: Piece-table backing store and snapshots.
  A snapshot holds a share of each buffer of the table (`SnapshotShare`). The table appends to
  its add buffer in place only when no snapshot holds a share. The share count has a
  release/acquire order, because the storage task releases a snapshot on its own task. Do not
  use `use_count()` to synchronize: it is an approximate count without an order.
- `components/scribe_editor/undo_stack.*`: Undo/redo stack with text ops.
- `components/scribe_editor/selection.*`: Selection range utilities.
- Tests: `test/test_editor_core.cpp`, `test/test_piece_table.cpp`, `test/test_undo_stack.cpp`,
  `test/test_line_layout.cpp`.

#### 3.6.3 Storage + Recovery
- `components/scribe_storage/storage_manager.*`:
  - SD card mount/unmount, directory setup, format + verify, USB MSC handoff.
  - Defines Scribe path constants (Projects/Archive/Exports/etc).
- `components/scribe_storage/project_library.*` persists the library and project metadata.
  Duplicate IDs and FAT case aliases stay in the library but block folder access until
  corrected. Project creation reserves an unused directory with mkdir. A failed
  creation rolls back its own files and restores pending library edits.
- `components/scribe_storage/file_io.h` splits large transfers at 128 KiB and yields
  between chunks. Short transfers stop the write before promotion.
- `components/scribe_storage/autosave.*`: Background saves, snapshot rotation, atomic save path.
- `components/scribe_storage/file_utils.*`: File helpers. A helper writes to a new file first,
  then puts it in place of the old file.
- `components/scribe_storage/settings_store.*`: `settings.json` (theme, font size, Wi-Fi, AI,
  backup).
- `components/scribe_storage/session_state.*`: Cursor + scroll persistence per project.
- `components/scribe_storage/recovery.*`: Puts the files of a project in a known state after
  a failed save or a power loss. The recovery screen offers a complete `autosave.new` file.
  There is no edit journal.

#### 3.6.4 UI System (LVGL)
- `components/scribe_ui/ui_app.*`: Screen routing, editor binding, async queues, and app-level UI state.
- `components/scribe_ui/display_driver.*` is the headless fallback of the simulator: it
  completes LVGL flushes without panel output and has no other control. The physical Tab5
  uses the panel through `components/scribe_ui/mipi_dsi_display.*`.
- `components/scribe_ui/touch_controller.*`: Touch controller auto-detect (GT911/ST7123).
- `components/scribe_ui/theme/*`: Theme colors, fonts, and generated font assets.
- `components/scribe_ui/widgets/*` contains TextView and toast UI elements.
  `ui_screens/screen_editor.cpp` owns the HUD and the independent save warning.
  Retry attempts a save or opens storage for remount. Details opens storage.
  The warning moves away from the caret without changing the wrap width.
- `components/scribe_ui/key_input.*`: Focus and key handling for forms.
- `components/scribe_ui/ui_dialog.*`: The layer and the parts of a dialog. The layer stops
  clicks on the screen behind a dialog.
- `components/scribe_ui/ui_screens/*`: Screen implementations (Editor, Menu, Projects, Settings, Export, AI, etc).
- `components/scribe_ui/Kconfig`: UI-related build-time settings.

#### 3.6.5 Input + Keyboard
- `components/scribe_input/ble_keyboard.*` starts NimBLE after Wi-Fi initialization
  when enabled. The NimBLE task manages scanning, encrypted connections, GATT discovery
  and a dedicated KeyPipeline. The UI exchanges commands and status snapshots with
  the host. Both transports use the UI event queue in `main/app_main.cpp`.
- `components/scribe_input/ble_hid.h` limits the descriptor search to the boot input
  characteristic and filters notifications by handle and length. Only eight-byte
  reports on the subscribed connection enter the pipeline. The firmware does not
  log keystrokes. Tests live in `test/test_ble_hid.cpp`.
- The NVS namespace `scribe_kbd` stores the enabled flag and selected peer. NimBLE
  stores the bond. A second bond slot lets a replacement finish subscribing before
  the old peer is removed. Reconnection uses the saved identity and bounded retries.
  Sleep stops the host and wake restarts it. Wi-Fi owns the shared C6 transport.
- The optional hardware probe in `main/ble_probe.cpp` scans for `MX MCHNCL`, cancels discovery
  before connecting, and requests boot keyboard notifications. The probe logs reports
  over serial for two minutes and does not save a bond. Use test keystrokes only.
  It does not send keys to the editor. The default firmware excludes the probe.
  Build it separately with
  `idf.py -B build-probe -D SDKCONFIG=build-probe/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.ble-probe" build`.
- `components/scribe_input/key_pipeline.*` maps boot reports to key events and tracks
  repeat state. The USB host waits indefinitely when no key can repeat.
- `components/scribe_input/key_event.*`: Normalized key event model + HID mapping.
- `components/scribe_input/keymap.*`: Layout mapping (US, UK, DE, FR, HR) with UTF-8 characters.
- `components/scribe_input/keybinding.*`: High-level shortcut mapping to app actions.
- `components/scribe_input/keyboard_host.*`: the USB host keyboard driver. The task `kbd_host`
  comes with the first `start()` and never ends. The task `usb_lib` comes with `start()` and
  ends with `stop()` (section 3.13). `test_keyboard_host` runs the two tasks on stand-ins of
  FreeRTOS and of the USB host.
- `components/scribe_input/keyboard_host_control.*`: the functions `keyboard_host_start()`,
  `keyboard_host_stop()`, and `keyboard_host_is_running()` for the other components.
- `components/scribe_input/space_hold_detector.*`: F1/HUD emulation via Space hold.
- `components/scribe_input/key_repeater.*`: Auto-repeat of a held key.
- `components/scribe_input/key_report_tracker.*`: Compares each USB key report with the report
  before it.
- Tests: `test/test_keybinding.cpp`, `test/test_keymap.cpp`, `test/test_key_report_tracker.cpp`,
  `test/test_fonts.cpp` (the fonts have each character that the layouts type).

#### 3.6.6 Services (AI, Wi-Fi, Backup, Power, Audio, IMU)
- `components/scribe_services/ai_assist.*`: OpenAI Responses API streaming, prompt building, cancelation.
- `components/scribe_services/ai_request.h`: the number of the AI request and the rule of its
  time limit. Pure logic. The task of the request reads the number; the UI task changes it.
- `components/scribe_services/env_importer.*`: `.env` parsing for AI + GitHub tokens.
- `components/scribe_services/wifi_manager.*`: Wi-Fi scan/connect (local or remote ESP-WiFi-Remote).
- `components/scribe_services/github_backup.*`: GitHub/Gist requests and the task of the backup.
- `components/scribe_services/backup_queue.*`: the rules of the backup (when a text is due, the
  wait after a failure, "Sync now", conflicts). `BackupQueue` has no I/O. `GitHubBackup` owns
  one queue and calls it under its mutex.
- `components/scribe_services/power_manager.*`: Sleep/awake, auto-sleep, battery callbacks.
- `components/scribe_services/backlight_policy.*`: the level of the backlight after a time without
  input: Dim and Doze (issue #38). The rule has no I/O. The power manager asks it.
- `components/scribe_services/battery.*`: Battery percent/charging status via INA226.
- `components/scribe_services/rtc_time.*`: the clock of the device: the time of the real-time
  clock at the boot, then the time of a time server (SNTP). `isTimeSynced()` is true after a
  time server set the clock in the session.
- `components/scribe_services/soc_temperature.*`: the temperature of the chip through its sensor.
- `components/scribe_services/diagnostics_facts.*`: the facts of the device (`DeviceFacts`) for
  the Diagnostics screen and the diagnostics report. `readDeviceFacts()` reads the chip, the
  three memories (internal, for DMA, and the pool of LVGL), the temperature of the chip, the
  card, the battery, Wi-Fi, the audio path and the IMU in one call, on the UI task.
- `components/scribe_services/audio_manager.*`: ES8388 speaker + ES7210 mic support.
- `components/scribe_services/imu_manager.*`: BMI270 IMU init + polling.

#### 3.6.7 Export + USB Device Modes
- `components/scribe_export/export_sd.*`: Save document exports to SD and list/delete exports.
- `components/scribe_export/send_to_computer.*`: USB HID "type out document" mode.
- `components/scribe_export/send_text.*`: the loop that types a text (`sendText`). It has no
  I/O: `SendToComputer` is the `SendSink` that gives it the keys through USB.
- `components/scribe_export/send_outcome.h`: the decision for the Export screen after a send
  (`decideSendEnd()`) and the percent of the progress (`sendPercent()`). `UIApp` does the
  work on the screen.
- `components/scribe_export/usb_hid_device.*`: USB HID device descriptors + init/deinit.
- `components/scribe_export/usb_msc_device.*`: USB mass storage device mode and callbacks.

#### 3.6.8 Hardware Abstractions
- `components/scribe_hw/tab5_i2c.*`: Shared I2C bus + device helpers.
- `components/scribe_hw/tab5_io_expander.*`: IO expander control for Tab5 peripherals.
- `components/scribe_hw/tab5_ina226.*`: the driver of the battery monitor (INA226). The monitor
  is at the address 0x41 on the M5Tab5; 0x40 is the ES7210. `init()` accepts the two identifiers
  of the die (0x2260 and 0x2261). `readCurrent()` gives the current through the shunt after
  `configure()`. `test_ina226` runs the driver on a fake I2C bus.
- `components/scribe_hw/tab5_rx8130.*`: RX8130 RTC access.
- `components/sensor_bmi270/*`: Vendor BMI270 driver sources and headers.

#### 3.6.9 Secrets + Utilities
- `components/scribe_secrets/secrets_nvs.*`: NVS-backed storage for tokens/keys.
- `components/scribe_utils/localization.h` + `components/scribe_utils/strings.cpp`: String
  table loader for `assets/strings/en.json`.
- `components/scribe_utils/string_utils.h`: Small string helpers (trim, etc).
- `components/scribe_utils/utf8.h`: UTF-8 character helpers.

#### 3.6.10 Assets + Tooling
- `assets/strings/en.json`: UI copy and user-facing strings.
- `assets/fonts/*`: Source fonts for generator script.
- `components/scribe_ui/theme/generated/*`: Precompiled LVGL fonts.
- `tools/generate_editor_fonts.js`: The font generator (Node.js). It needs `lv_font_conv`, which
  it installs into a temporary directory.
- `tools/generate_editor_fonts.ps1`: Wrapper of the generator for PowerShell.
- `tools/check_managed_components.py`: Compares the files of `managed_components/` with their
  manifests, with the table of the local patches, and with `dependencies.lock`.
- `tools/check_sdkconfig.py`: Compares `sdkconfig` with the files of `SDKCONFIG_DEFAULTS`.
- `tools/forgejo.py`, `tools/unused_code.py`: The tool of the tracker and the tool that lists
  the functions without a caller (section 3.10).
- `docs/patches/managed-components.patch`: The local patches of two managed components
  (section 3.6.13).

#### 3.6.11 Build, Config, and Integration
- `CMakeLists.txt`: Project name and version (`PROJECT_VER`). After `project()` it runs two
  checks and stops the build with the lines of the tool when a check finds a problem:
  `tools/check_managed_components.py` on the files of `managed_components/`, and
  `tools/check_sdkconfig.py` on the configuration. The environment variable
  `SCRIBE_SKIP_SDKCONFIG_CHECK` turns the second check off for one command.
- `main/CMakeLists.txt` + component `CMakeLists.txt`: ESP-IDF component wiring.
- `sdkconfig.defaults`: The complete configuration of the device. `sdkconfig` is the current
  configuration of the device build. An old `sdkconfig` wins over a change of this file: the
  check of the configuration stops the build when a value differs (section 3.14).
- `sdkconfig.hardware`: No override today. The file keeps the build command of a hardware
  variant in use.
- `sdkconfig.wokwi`: The override for the simulator (`CONFIG_SCRIBE_WOKWI_SIM=y`, and the
  Bluetooth is off). The simulator build uses `build-wokwi/sdkconfig`.
- `sdkconfig.ble-probe`: The hardware test of the Bluetooth keyboard (`CONFIG_SCRIBE_BLE_PROBE=y`).
  It has its own build folder and its own `sdkconfig` (section 3.6.5).
- `sdkconfig.usb-off`: The measurement of the power in the light sleep with a USB keyboard
  (`CONFIG_SCRIBE_USB_OFF_IN_SLEEP=y`). The firmware stops the USB keyboard host and cuts the
  power of the USB-A port before the sleep. It has its own build folder and its own `sdkconfig`
  (section 3.13).
- `sdkconfig.dim-doze`: The measurement of the power without input: Dim and Doze
  (`CONFIG_SCRIBE_DIM_DOZE=y`). After one minute without input, the backlight is lower. After
  three minutes, it is off. It has its own build folder and its own `sdkconfig` (section 3.13).
- `sdkconfig.pm`: The measurement of the power without input with the power management of
  ESP-IDF (`CONFIG_PM_ENABLE`, `CONFIG_PM_DFS_INIT_AUTO`, `CONFIG_FREERTOS_USE_TICKLESS_IDLE`).
  The display keeps the CPU at 360 MHz and blocks the automatic light sleep, thus the
  firmware is for a confirmation with the meter. It has its own build folder and its own
  `sdkconfig` (section 3.13).
- `partitions.csv`: Partition layout for flash. The device and the simulator use the same file.
- `wokwi.toml` + `diagram.json` + `sdkconfig.wokwi`: Wokwi simulation config.
- `dependencies.lock`: Managed component lockfile. `tools/check_managed_components.py` compares
  the hash of each component with it.

#### 3.6.12 Tests + CI + Meta
- Unit tests live in `test/` (CMake + Makefile included). Run them with `make -C test run`.
  Twenty-five test programs cover the editor, the piece table, undo/redo, line layout, the
  editor against a plain-string reference, the keybindings, the key maps, the key report
  tracker, the generated fonts, the Bluetooth keyboard, the key pipeline, the tasks of the
  USB keyboard host, the loop of "Send to Computer", the Wi-Fi policy, the backlight of Dim
  and Doze, the queue of the cloud backup, the AI context, the number and the time limit of an
  AI request, the save logic of the app, the text of the diagnostics report, the requests of
  the storage task, and the storage code on a host card.
- Repo meta: `README.md`, `SPECS.md`, `DEVICE-SPECS.md`, `TODO.md`,
  `CONTRIBUTING.md`, `SECURITY.md`, `CODE_OF_CONDUCT.md`, `LICENSE`.
- Logs and local build output: `build/`. The logs `idf_*.log` of a build are local artifacts.
  `.gitignore` has the rule `/idf_*.log` since 2026-12-22. The seven logs at the root of the
  repository left it on that date.

#### 3.6.13 Managed Components and Vendor Code
- `managed_components/`: The 34 components of the registry in `dependencies.lock`. The
  repository tracks them: a clean checkout has all the sources of the firmware, and the build
  needs no download. Keep it so. Do not edit a file of this folder without a patch in
  `docs/patches/`.
- Four files of two components have a local patch (section 3.14): `handle()` in
  `espp__i2c/include/i2c_master.hpp`; the file `i2c_compat.hpp` and the two functions
  `lcd_io_handle()` and `lcd_panel_handle()` in `espp__m5stack-tab5`; and the clock of the
  display, 73 MHz for the panel ST7123, in `espp__m5stack-tab5/src/video.cpp`.
- `tools/check_managed_components.py` compares each file with the manifest of the registry
  (`CHECKSUMS.json`) and with the hash of the patch. The configuration runs it at each build.
- `M5Tab5-UserDemo/`: Upstream sample and demo code of the M5Stack Tab5 (459 files, 22 MB).
  The build does not read it. It is a reference for the board.

### 3.7 Strings + Localization
- UI strings live in `assets/strings/en.json`.
- The string table is loaded at runtime and accessed by UI screens.
- Update string keys in the JSON and the referring screen code together.
- The fonts of the user interface have the accented Latin letters and the punctuation of the
  Latin fonts (see 3.5). A string with a character outside that set shows a box. Use ASCII text
  for all other characters.
- The string loader changes `✓` to the check mark of LVGL (`LV_SYMBOL_OK`). The fonts of the user
  interface have no glyph for `✓`. The loader also changes `…` to `...`.
- A file at `/sdcard/Scribe/strings/en.json` on the card overrides the built-in strings.
- Each key of `en.json` appears one time, and each key has a reader. The file had the block
  `editor` twice (the loader kept each child) and 14 strings without a reader until 2026-12-22.
  Two tests of the screens check the file in each direction: no key appears twice, and each
  key is between quotes in a source under `main/` or `components/`. When a behavior leaves
  the firmware, remove its string and its line in `SPECS.md`.

Key files:
- String table: `assets/strings/en.json`
- String loader: `components/scribe_utils/strings.cpp`
- String API: `components/scribe_utils/localization.h`

### 3.8 Power, Audio, and IMU Services
- Power manager handles sleep/wake, auto-sleep, and backlight reapply.
- Audio manager initializes the codecs and plays PCM samples (stereo, 16-bit, 48 kHz).
- IMU manager wraps BMI270 init and reads samples for the orientation of the display.

Key files:
- Power manager: `components/scribe_services/power_manager.cpp`
- Audio manager: `components/scribe_services/audio_manager.cpp`
- IMU manager: `components/scribe_services/imu_manager.cpp`
- BMI270 driver: `components/sensor_bmi270/`

### 3.9 Bug-Fix Pass (December 2026)
A code audit found 52 defects. This pass fixed them and added tests. `CHANGELOG.md` has the
list. `CLAUDE.md` has the rules that the code follows. The notes below are the parts that are
easy to get wrong.

Six changes need a check on the device: the characters of Send to Computer, touch in
landscape, the names of the two landscape modes, the wake from sleep with a key, the speed of
typing, and Send to Computer after USB storage mode.

Saves:
- A save writes `autosave.tmp` and calls `fsync`. Then the file gets the name `autosave.new`.
  The old manuscript gets the name `manuscript.md.old`, the new file goes in place of
  `manuscript.md`, and the device deletes `manuscript.md.old`.
- A failed save deletes `autosave.tmp`. The recovery screen offers only `autosave.new`, which
  is a complete file. An identical copy can be removed after a full byte comparison.
- Restore accepts one decision at a time. The storage task compares the file with the
  preview before moving the manuscript to snapshots. An empty preview is valid only
  after a successful read. Failed promotion attempts to restore the previous manuscript.
- `main/save_coordinator.cpp` records the successful snapshot revision before comparing
  it with the editor revision. A pending command waits for another save only if edits remain.
- The device saves the open document before these commands: switch project, new project,
  archive a project, export to the SD card, Send to Computer, USB storage, sleep, and power
  off. The command waits for the save. When the save fails, the user sees
  “The file is not saved. Repeat the command to continue without the save.”
- The storage task does every write on the card, with one exception: `UIApp::flushSettings()`
  writes `settings.json` on the UI task. The storage of a token (`setToken`) also runs on the
  UI task. It writes the NVS (non-volatile storage), not the card.
- `ProjectLibrary` has a mutex, because the UI task and the storage task both use it.

Editor and keyboard:
- `line_layout.*` breaks the text into the rows of the display. Up and Down move by row.
- Editing works by UTF-8 character, not by byte.
- The piece table compacts at 256 pieces. The undo stack keeps 5000 commands and 512 KiB of
  text at most.
- A held key repeats after 0.5 seconds (`key_repeater.*`). `key_report_tracker.*` reports
  each key press one time. Ctrl, Alt, and Meta do not type a character.

USB modes:
- The send task makes no LVGL call. It reports the result of a send through
  `UIApp::runOnUiWaiting`.
- After the import of a `.env` file, a question on the Advanced screen offers to delete the
  file (`UIApp::askDeleteEnvFile`). The storage task removes the file
  (`StorageRequestType::DeleteEnvFile`).
- USB storage mode stops the keyboard host and starts it again at the end.

Fonts:
- The fonts of ASCII have a fallback chain for the characters outside ASCII. See 3.5.
- The option `CONFIG_LV_USE_FONT_COMPRESSED` must be on. Delete `sdkconfig` after you get the
  change, or the build stops with a message.

Build:
- The device and the simulator each have a configuration file. See 3.1 and `README.md`.

Snapshots (step 8 of the plan):
- `PieceTable::ensureUniqueAddBuffer()` reads the count of the shares of the add buffer with
  `std::memory_order_acquire`. A `SnapshotShare` decrements the count with
  `std::memory_order_release`. A read of 0 means that no snapshot reads the buffer.
- `EditorCore::createSnapshot()` copies the list of pieces, not the buffers. The text for
  Send to Computer and for an AI request moves into its task with `std::move`. Give a buffer
  that nobody else needs.

Send to Computer (step 9 of the plan):
- `sendText()` in `components/scribe_export/send_text.cpp` makes one `SendResult` for a text.
  It returns the error: `None`, `Stopped`, `NoHost`, or `UsbError`. `result.complete` is true
  only when the loop typed each character.
- The loop checks `sink.stopped()` before each character. A key that does not go out ends the
  send. A Windows line break (`\r\n`) is one Enter.

GitHub backup (step 9 of the plan):
- The task of the backup is the only caller of `BackupQueue::nextDue()` and of
  `BackupQueue::applyResult()`. The UI task changes the queue through `queue()`,
  `requestSyncNow()`, `clear()`, `clearRetries()`, and `targetChanged()`, under the mutex of
  `GitHubBackup`.
- `applyResult()` gets the text that went up, not the text of the item: the item can hold
  newer text that came during the upload. The queue remembers the hash and the length of the
  text that went up.
- "Sync now" sets the mark `Item::sync_now` on each text that waits. `nextDue()` removes the
  mark when the upload starts. The mark gives one upload without a wait. Do not use one flag
  for the queue: a flag stays set after the queue is empty, and the next text loses its quiet
  period.

AI requests (step 9 of the plan):
- `AIAssist::requestSuggestion()` takes the text with a move. The caller selects the number of
  the request. The callbacks report that number, and `UIApp` discards the events of an old
  number. `UIApp::cancelAIRequest()` stops the request and makes the number higher.
- `components/scribe_services/ai_context.h` builds the text of the request from a scope:
  selection, paragraph, manuscript, or prompt only. A range that does not fit gives no text:
  the device sends no part of it.

Forms and dialogs:
- `KeyInput` (`components/scribe_ui/key_input.h`) moves the focus in a form with the arrow keys.
- `UiDialog` (`components/scribe_ui/ui_dialog.h`) makes a layer that stops clicks on the screen
  behind a dialog.
- `ConfirmDialog` asks a question with two answers. `FormDialog`
  (`ui_screens/dialog_backup.h`) is the base class of a dialog with fields.

### 3.10 Repository Host, Tracker, and Tools

**The host.** The repository is on Forgejo: `https://git.aor.fyi/nibzard/scribe`. Forgejo needs
a sign-in, also for its API. GitHub (`github.com/nibzard/scribe`) is a mirror: a push mirror
updates it in seconds after each push to Forgejo. The rules:

1. Push to `origin` only. Before a push, `git ls-remote --get-url origin` prints
   `git@git.aor.fyi:nibzard/scribe`.
2. Do not commit, push, or open an issue or a pull request on GitHub. A change on GitHub
   alone stops the mirror until the two hosts agree again. The `gh` CLI targets GitHub: use it
   to read the mirror only.
3. A branch or a tag that is deleted on Forgejo stays on GitHub. Do not rename the
   repository: the mirror uses its name.

**The tracker.** Issues, pull requests, and releases are on Forgejo. The migration of
December 2026 kept the numbers of the issues, of the labels, and of the releases. The 20 pull
requests before the migration are on GitHub only: they are history, thus read them there.

- `ISSUES.md` at the root is a short index. The tracker is the source of truth. A line has the
  form `#<number> - <title> - <address on Forgejo> - <state>`.
- `docs/plans/remediation.md` is the plan of the reliability work, in numbered steps.
  `REMEDIATION_PLAN.md` at the root is a link to that file.
- `TODO.md` at the root holds the items that have no issue. An item that needs work gets an
  issue.

**The tool.** `python3 tools/forgejo.py` talks to the API of Forgejo. Run it from the root of
the repository: it reads the address of the repository from the remote `origin`. Without a
command, it prints the list of the commands.

| Command | Work |
|---------|------|
| `issue list`, `issue show <n>` | Read the issues |
| `issue create --title <t> [--body-file <f>]` | Make an issue |
| `issue comment <n> --body-file <f>` | Add a comment |
| `issue edit <n>` | Change the title or the body |
| `issue close <n> [--body-file <f>]` | Close an issue, with a last comment |
| `label list` | The labels with their numbers |
| `pr list`, `pr show <n>` | Read the pull requests |
| `pr create --head <branch> --title <t>` | Make a pull request from a branch on the host |
| `pr merge <n> [--delete-branch]` | Merge with a merge commit |
| `release list`, `release create --tag <t> --title <t>` | The releases |
| `version` | Print the version of the host. This checks the address and the token |

- The token is in the environment variable `FORGEJO_TOKEN`. Make it in Forgejo under
  Settings > Applications > Generate token, with the scopes `write:issue` and
  `write:repository`. Do not put a token in a file of the repository.
- Without a token, a command sends nothing. It prints the address of the page for a browser
  and returns 2.
- The file of `--body-file` is text in UTF-8. `-` reads the standard input, thus no shell
  sees the text.
- `FORGEJO_URL` names another host. `FORGEJO_REPO` names another repository as `owner/name`.
- The tests are `python3 -m unittest tools/test_forgejo.py`. They use a small server on this
  computer and need no token. The tests of the remote of a repository make an empty repository
  with git in a temporary folder: the checkout of the test has any remote or none. The CI runs
  the tests on the GitHub mirror, where the remote of the checkout is not on the host.

**The CI.** Forgejo has no runner for Actions today. `.github/workflows/host-tests.yml` runs
on the GitHub mirror after each push: it builds the host tests with CMake and runs them
(section 3.1.1), then it tests the four tools in `tools/` and compares the files of
`managed_components/` with their manifests (section 3.14).

**The loop of the issues.** `loop.ps1` works on the issues without a person. In each turn
it reads `.PROMPT.md`, `.FLASH.md`, and `.MERGE.md` at the root, in that order, and gives each
to `codex exec`. The prompt of `.PROMPT.md` picks an issue and makes the change on a branch
with a pull request on Forgejo. The prompt of `.FLASH.md` builds and flashes the device as
`FLASH.md` says. The prompt of `.MERGE.md` reviews and merges the pull requests. The loop
stops when the file `.STOP` is at the root. `PROMPT.md` and `MERGE.md` are the first and the
last prompt in a short form, for a session by hand. `CONTRIBUTING.md` describes the flow.

### 3.11 Step 10: Unused and Incomplete Paths

Step 10 of `docs/plans/remediation.md` resolves the code that no path of the firmware reaches.

**The inventory.** The map of the link is the source. The compiler puts each function in a
section of its own, and the linker drops the sections that no code needs.
`python3 tools/unused_code.py` reads the dropped sections of a map. Run it after
`idf.py build`, from the root of the repository:

```bash
python3 tools/unused_code.py build/scribe.map                         # one line per component
python3 tools/unused_code.py build/scribe.map --component scribe_ui    # the functions of a component
python3 tools/unused_code.py build/scribe.map --name selectWord
python3 tools/unused_code.py build-wokwi/scribe.map --output /tmp/unused
```

A function in the list has no caller and no callback in that configuration. Three limits of the
list:

- The compiler puts an inline function of a header in each file that includes it. The linker
  keeps one copy and drops the others. Thus `utf8::*` and `scribe::fileIo()` are in the list
  of each file that does not use them, and they are not dead. A function is dead when no ELF
  has a copy: compare the list with `riscv32-esp-elf-nm --defined-only build/scribe.elf` and
  with the same command on `build-wokwi/scribe.elf`.
- A function can be live on the device and dropped in the simulator (Bluetooth, the touch
  screen), or the opposite.
- A host test can use a function that the firmware does not use. A test of the function alone
  is not a reason to keep it.

After part 1, 69 functions of the components of the repository were in no ELF. Each one has one
of four decisions. Part 3 gives four of them a use and removes one, part 5 gives one a use, and part 6
gives one a use: 62 are in no ELF
today.

**A planned step uses the function.**

| Candidate | Step | Use |
|-----------|------|-----|
| `EditorCore::selectWord()` | UX3 | A double tap selects a word. `test_editor_agreement` compares it with the reference. |
| `ProjectLibrary::updateProject(const ProjectInfo&)` | UX6 | Rename keeps the ID of the project. Two tests of `library.json` use it. |
| `Theme::isDark()`, `getDefaultThemeId()`, `getThemeIdByIndex()` | UX2 | The list of the four themes, and Paper for a new installation. `getCurrentThemeId()` has a use since part 6. |
| `WiFiManager::deinitWiFiStack()`, `powerOffModule()` | Step 12, #34 | The Wi-Fi chip gets power only when necessary. |
| `WiFiPolicy::nextAutomaticMs()` | Step 12, #34 | The time of the next automatic connection. |
| The close callbacks of `ScreenFirstRun`, `ScreenHelp`, `ScreenMenu`, `ScreenNewProject`, `ScreenProjects`, and `ScreenUsbStorage` | UX3, UX5 | Touch must exit each flow. Today only a key closes these screens. |

**The function stays, with a reason.**

| Candidate | Reason |
|-----------|--------|
| `AudioManager`: `init()`, `deinit()`, `play()`, `playTask()`, `playBlocking()`, `playBlockingMutable()`, `setSpeakerVolume()`, `ensureReady()` | The Tab5 has a speaker and two microphones. The audio path stays closed until a sound plays (PR #43, issue #35). No plan step plays a sound, and `SPECS.md` has no sound. `TODO.md` has the question for the owner of the repository. |
| `SecretsNVS::wipeAll()`, `clearGitHubToken()`, `clearOpenAIKey()`, and `eraseKey()` | Credential management. The plan keeps it. No screen calls it today. |
| `tab5::I2CDevice::read()`, `readReg16()`, `writeReg16()`, `updateRegBits()`; `tab5::IOExpander::resetDisplayAndTouch()`, `setChargeEnable()`, `setExt5VEnable()`, `setLcdReset()`, `setSpeakerEnable()`, `setUsb5VEnable()` | The interface of the hardware of the board. The Board Support Package controls the display and the touch screen, and the firmware does not use the other peripherals today. |
| `ProjectLibrary::updateProjectWordCount()` | A test marks the library dirty without a write to the card. |
| `keepManuscriptBeforeRestore()` | The tests of the restore in two steps. |
| `UndoStack::setLimits()` | The tests of the limits of the history. |
| `ScreenMenu::itemButton()`, `itemLabel()`; `ScreenSettings::rowKey()`, `rowValue()`, `rowButton()`; `getKeyboardLayout()` | The tests of the screens. |
| The destructors of the screens and of the dialogs; the move and the copy members of `SnapshotShare` | The compiler makes them. The screens live for the life of the firmware. |

**Removed.** None of these has a caller, and no planned step needs it.

| Removed | Note |
|---------|------|
| `usbHidSendReport()` | "Send to Computer" types through `send_text.cpp`. |
| `hide()` of 15 screens | `UIApp` changes the screen with `showScreen()`. `hide()` stays where a caller needs it: the find bar, the Magic Bar, the prompt of the AI, the three dialogs, and the Back key of Settings. |
| `ScreenSettings::goBack()`, `in_advanced_`, `updateCurrentValue()` | `goBack()` had a TODO for a return to the main settings. |
| `ScreenEditor::loadContent()`, `getContent()` | The text goes through `setText()` and `getText()`. |
| `ScreenAIPrompt::clearPrompt()` | No caller. |
| `TextView::scrollToLine()`, `setLineHeight()`, `lineToPos()` | The view scrolls to the caret, and the line height comes from the font. UX2 decides how the user sets the spacing. |
| `UIApp::stop()` and `running_` | The firmware does not stop the UI task. |
| `PowerManager::requestPowerOff()` | The dialog of the power off calls `powerOff()`. |
| `Battery::deinit()`, `isCritical()` | No caller. |
| The shake detector of `ImuManager` | No screen set its callback. The IMU gives the orientation of the display. |
| `Theme::getDefaultEditorFontId()`, `getEditorFontIndex()` | No caller. |
| `WiFiManager::disconnect()` | The user turns Wi-Fi off with `setEnabled(false)`, which stops the stack. |
| `WiFiPolicy::held()` | No caller. |
| `MIPIDSI::deinit()` | It used handles that do not exist. `deinitLvglPort()` stays. |
| The code of the ST7789 panel and the DSI code without the Board Support Package, in `mipi_dsi_display.cpp` | The device has the panel ST7123 through the Board Support Package. The simulator has the panel ILI9341 over SPI. |
| `DisplayDriver::setRotation()`, `getDimensions()`, `setBacklight()`, `displayOn()`, `deinit()`, `getDisplay()` | No caller. |
| `GitHubBackup::queueBackup(const std::string&, const std::string&)` | The callers pass a shared text. |
| `ProjectLibrary::setLastOpenedProject()` | `touchProjectOpened()` sets the last project. |
| `SessionState::clearEditorState()` | The firmware archives a project and does not delete it. The state file lets the project resume after a restore. |
| `EditorCore::findNext()`, `findPrev()` | The find bar uses `find()`, which gives each match. |
| `utf8::appendChar()`, `encode()` | No caller in the firmware, in the tests, or in the tools. `utf8::append()` stays: `f3a32c5` uses it in `send_text.cpp` to compare a character with the text of a key. |
| The three TrueType files in the binary, and the TinyTTF path of `fonts.cpp` | No code read the files. See "The TrueType fonts" below. |
| The second call of `Battery::init()` at boot | `PowerManager::init()` starts the battery monitor. |
| `soc_temperature::isAvailable()`, and `hasSpeaker()` and `hasMicrophones()` of `AudioManager` (part 3) | The Diagnostics screen and the report read the sensor in one call: the value or no value. The audio path opens when a sound plays, thus a line about the speaker and the microphones said nothing. `hasSpeaker()` and `hasMicrophones()` had one caller, the report. |

`HUDOverlay` is gone since `48875c3`: the HUD of the editor is in `screen_editor.cpp`.

**The display fallback of the simulator.** `components/scribe_ui/display_driver.*` has two
functions: `init()` makes the LVGL display with its draw buffers, and the flush callback
reports the end of each flush at once. No pixel leaves the device. The fallback has no control
for a flush to a panel, for the rotation, for the backlight, or for the power, and `init()`
logs that. When the panel of the simulator and the fallback both fail, `UIApp::init()` returns
`ESP_FAIL`: without a display, LVGL has no screen, and `app_main` does not start the UI tasks.
The device has no fallback.

**The TrueType fonts.** `assets/fonts/` has three TrueType files: Montserrat, DejaVu Sans, and
Ubuntu. `tools/generate_editor_fonts.js` reads them and makes the fonts of
`components/scribe_ui/theme/generated/`. Until step 10, `scribe_ui` also put the three files in
the binary, for TinyTTF of LVGL. TinyTTF was off since a store access fault in its font cache
on the ESP32-P4 (`LESSONS_LEARNED.md`, notes of 2026-01), thus the 1,284,718 bytes were data
that no code read. Step 10 removed these:

- The `EMBED_FILES` lines of `components/scribe_ui/CMakeLists.txt`.
- The TinyTTF code of `fonts.cpp`: the declarations of the blobs, `kEnableTinyTtf`, the caches,
  `createTinyTtfFont()`, and `refreshUiFonts()`.
- The three TinyTTF lines of `sdkconfig.defaults`. `CONFIG_LV_USE_TINY_TTF` is now off.
- The TrueType files of the host tests of the screens (`test/ui/embedded.S`). The tests embed
  the strings only.

The TrueType files stay in `assets/fonts/`: the generator reads them. The fonts that LVGL
builds in and the generated fonts draw each text of the firmware. The list of the setting
"Font size" has the sizes of the generated fonts and no other size
(`Theme::getEditorFontSize()` in `fonts.cpp`). Left and Right on the row go from one size to
the next (`Theme::stepEditorFontSize()`). A settings file of an older firmware can have another
size, above 72 px for example: the device uses the nearest size of the fonts
(`Theme::nearestEditorFontSize()`). UX2 evaluates a new family with the generator. A return to
TinyTTF needs a fix of the fault on a device first; its code is in the history of git.

**The result.** The two builds have no warning.

| Binary | Before step 10 | After part 1 | After part 2 | After part 3 | After part 4 | After part 5 | After part 6 | Difference |
|--------|----------------|--------------|--------------|--------------|--------------|--------------|--------------|------------|
| Device | 6,943,632 bytes | 6,942,688 bytes | 5,658,208 bytes | 5,661,408 bytes | 5,661,968 bytes | 5,662,912 bytes | 5,663,376 bytes | −1,280,256 bytes |
| Simulator | 6,828,640 bytes | 6,827,392 bytes | 5,542,912 bytes | 5,546,128 bytes | 5,546,176 bytes | 5,546,752 bytes | 5,548,080 bytes | −1,280,560 bytes |

Part 1 changes the binaries little: the linker dropped most of the removed functions before.
The gain is in the source: about 700 lines less, and each function that stays has a caller, a
test that needs it, or a reason in the tables above. Part 2 removes 1,284,480 bytes in each
binary: the TrueType files, with their alignment. After part 2 come the units for the
Diagnostics screen and its report: together they add 5,168 bytes to each binary.

The tests of the screens cover the Back item of the Advanced settings: with the keys (Down
around the list to Back, Up from the first item, then Enter) and with the touch screen, at each
scale of the interface.

**The Diagnostics screen.** The screen had an incomplete path too. Its row “Back” was the last
row of a list that only a touch could scroll, and no key moved the selection. Step 10 gives the
screen the keys of the Advanced settings: Up and Down move the selection, and Enter selects the
row (a fact exports the report, and “Back” closes the screen). The list is also wider. At the
default scale of the interface it was 380 px, and the rows “Internal RAM” and “PSRAM” did not
fit. The tests of the screens move the selection through the rows, select a fact row and the row
“Back”, and compare the text of each row with the place of the row at the scales 50, 75, 100,
125, and 150. The change adds 592 bytes to the binary of the device and 608 bytes to the
simulator.

**Part 3: the diagnostics report and the Diagnostics screen.** One reader gives the facts to the
screen and to the report (`readDeviceFacts()`), and `main/diagnostics_text.cpp` makes the text of
the report with no I/O. The report and the screen show facts that the device could give but did
not show:

- The state of the clock: `Clock: synchronized by a time server` or `Clock: not synchronized
  since the boot`. `isTimeSynced()` is true only after a time server set the clock in the
  session. After a boot, the board clock can have the correct time before that: the line
  `Timestamp:` shows the time of the device. A clock that no network set makes the connection to
  GitHub fail, and the line separates that defect from a defect of the token.
- The voltage of the battery, with its origin: `Cell voltage: 3.85 V (measured)` when the monitor
  of the battery gives it, and `(estimate)` when the device estimates it from the charge. The
  screen shows the voltage only when it is measured.
- The addresses of the device: `IP:` during a connection and `MAC:` after the first start of the
  driver of the Wi-Fi. The screen shows only the state of the Wi-Fi and the name of the network.
- The memory for DMA, the pool of LVGL (`LVGL memory: 96/128 KB (largest 20)`), and the
  temperature of the chip. A sensor without a value gives `SoC temperature: no value`: the
  sensor has a range of −10 to 80 degrees Celsius.

The screen has a row for each: the clock in UTC next to the time since the boot, and the pool of
LVGL next to the memory for DMA. `Charge: 77% (Charging)` has no space at its end. The lines
`Speaker:` and `Microphones:` are gone: the audio path opens when a sound plays, thus the two
lines said nothing. The string `diagnostics.export` is gone too: no code used it.

The rows of a list cost memory in the pool of LVGL, 128 KiB on the device, and the 17 rows of
the Diagnostics screen stay in the pool after the first visit. Part 6 makes each row a text row.
The test of the pool measures the screen after the other screens: the screen went from 16,128
bytes to 7,000 bytes on the host. The row “LVGL” of the screen shows the real number on the
device.

Part 3 adds 1,184 bytes to the binary of the device and 1,168 bytes to the simulator. These
checks need the device:

1. Open Settings, Advanced, Diagnostics. Read the rows: the clock in UTC, the battery with the
   voltage, the Wi-Fi, the pool of LVGL, the temperature of the chip, and the memory for DMA.
2. Read the row “LVGL”. When the first number is small (under 16 KB free), tell the number in an
   issue: the screens together are near the limit of the pool.
3. Turn Wi-Fi on and export the report. Read the lines `Clock`, `Cell voltage`, `IP`, `MAC`,
   `SoC temperature`, `DMA memory`, `LVGL memory`, and `Audio`.

**Part 4: the lists and the temporary buffer.** The default theme of LVGL 9.4.0 gives each
`lv_list` a clip at its rounded corners (`clip_corner`). For that clip, LVGL draws the bottom
rows and the top rows of the list in a temporary buffer of `width * radius * 4` bytes, and it
takes the buffer from the pool of 128 KiB at each redraw of the ends of the list. The radius is
10 pixels. Each of the eight lists of the firmware had the clip. A list is wider at a larger scale
of the interface, thus its buffer is larger:

| List | Width at scales 50, 100, 125, 150 | Buffer at scales 50, 100, 125, 150 |
|------|------------------------------------|--------------------------------------|
| Menu, Export | 300, 600, 750, 900 px | 12,000, 24,000, 30,000, 36,000 bytes |
| Projects, Settings, Advanced | 350, 700, 875, 1,050 px | 14,000, 28,000, 35,000, 42,000 bytes |
| Wi-Fi, Storage | 360, 720, 900, 1,080 px | 14,400, 28,800, 36,000, 43,200 bytes |
| Diagnostics | 560, 1,120, 1,180, 1,160 px | 22,400, 44,800, 47,200, 46,400 bytes |

`Theme::fitWidth()` gives the smaller of two widths: the width at the scale, and the width of
the display less its margins. The margins grow with the scale. Thus the list of the Diagnostics
screen is at its widest at scale 125: 1,180 px, and 47,200 bytes for the buffer. It is the
largest buffer of the firmware.

LVGL gives no error when the largest free block of the pool is smaller than the buffer: the
draw task waits for the buffer, and the task of the UI loops and draws nothing more. The task
watchdog does not reset the device (`CONFIG_ESP_TASK_WDT_PANIC` is off in `sdkconfig`). Before
part 4, the test of the pool stopped in this loop at the Diagnostics screen: the list asked for
22,400 bytes, and the largest free block of the pool was 21,200 bytes.

Each list has its rows from `lv_list_add_button()`, and no row reaches a corner of its list: at
scale 50, the rows of the list of the Diagnostics screen are 21 px from each side, and the radius
is 10 px. The clip removed no pixel of a row. Thus `Theme::createList()` makes each list and
removes the clip with `lv_obj_set_style_clip_corner(list, false)`. Eight screens use the
function: Menu, Projects, Export, Settings, Advanced, Diagnostics, Wi-Fi, and Storage. The lists
keep their radius and their border. The image changes where the clip was. Of the 27 images that
the tests write, 22 differ by 20 to 425 pixels: at the four corners of the border and in the
text of a row that the bottom edge of the list cuts. Each pixel differs by one step of the 565
format (4 to 9 levels in one channel). Before, the clip cut the arc of the border a second time.

Three tests keep the property:

- `test_no_source_makes_a_temporary_layer` reads the sources of `scribe_ui`. No line outside
  `theme.cpp` makes a list with `lv_list_create()` or sets a clip at rounded corners, a
  transform, a blend mode, a layer opacity, or a bitmap mask. The Wi-Fi and Storage screens need
  a service of the device and are not in the tests of the screens: this test covers them.
- `test_the_lists_do_not_clip_at_the_corners` reads the property on the six lists that the tests
  compile. Each list keeps its radius, does not clip, and has each row a radius or more from its
  sides. The test prints the buffer that a clip would ask.
- `tearDown` fails each test when a draw asked LVGL for a temporary buffer. The support of the
  tests puts its function in the table that gives the memory of a draw buffer
  (`lv_draw_buf_get_handlers()`, a header private to LVGL). No draw of the firmware asks for that
  memory for another purpose: the 48 tests ask zero times with the clip removed. With the clip
  back on, 34 tests fail with the count and the size of the layers. The 14 that pass draw no
  list: the tests of the first-run screen, of the strings, and of the sources.

`test_all_the_screens_together_leave_memory_in_the_pool` makes each screen that the tests
compile, with its limit:

| Screen | Limit | Screen | Limit |
|--------|-------|--------|-------|
| Editor with the HUD | 12 KiB | Diagnostics | 8 KiB |
| Menu | 16 KiB | Advanced settings | 12 KiB |
| Projects | 12 KiB | USB storage | 4 KiB |
| Form of a new project | 8 KiB | Dialog of power off | 4 KiB |
| Export | 8 KiB | A question with two answers | 6 KiB |
| Settings | 24 KiB | Help | 8 KiB |
| Recovery | 8 KiB | Prompt of the AI | 6 KiB |
| First run | 8 KiB | A message | 2 KiB |
| Find bar | 6 KiB | | |

The pointers of the host have 64 bits. Thus the screens together need more than the pool of
128 KiB on the host, and the test makes them in three groups. Each group gives its memory back.
Together the screens use 94,656 bytes on the host. The device has 32-bit pointers and needs
less, but it also has the screens that need its services. The row “LVGL” of the Diagnostics
screen shows the real number there.

Part 4 adds 560 bytes to the binary of the device and 48 bytes to the simulator. These checks
need the device:

1. Open each screen with a list (Menu, Projects, Export, Settings, Advanced, Diagnostics,
   Wi-Fi, Storage) at the scale of the interface and at the scales 100 and 150. Look at the four
   corners of the border and at the text of a row that the bottom edge of the list cuts. They
   must look as before. A difference of one step of the 565 format is expected.
2. Open a screen with a list after a session that visited many screens, and at scale 150. The
   screen must draw.
3. Read the row “LVGL” after step 2. The number must be near the number after the boot.

**Part 5: Shift+Page Up and Shift+Page Down.** The two keys extend the selection by a page. The
page is the page of Page Up and Page Down: one screen of rows less one. `EditorCore::
moveCursorPageSelect()` had no caller before; `KeybindingDispatcher` has the two callbacks
`setSelectPageUpCallback` and `setSelectPageDownCallback`, and `app_main.cpp` connects them.
`test_editor_core` and `test_editor_agreement` cover the function of the editor; a test of the
dispatcher covers the two keys. Part 5 adds 944 bytes to the binary of the device and 576 bytes
to the simulator. The keys need a check on the device: hold Shift and press
Page Up and Page Down in a document of three pages or more. The selection must start at the
cursor and end one screen of rows less one from it, and the text must stay as it was.

**Part 6: the text rows.** A row from `lv_list_add_button()` is a button with an image and a
label. Each row of the Diagnostics screen also had a style of its own for the selection. On the
host, 17 rows with the text of the screen cost 13,544 bytes of the pool. `Theme::createTextRow()`
makes a row of one text: a label, with the icon as the first characters of its text. Three styles
that all the rows share give the row the look of a row of a list in the default theme of LVGL:

- The padding, the width, the line under the row, and the color of a card.
- The color of the selection of the theme for a row with `LV_STATE_CHECKED`.
- Under a finger, colors that are darker, and a growth to the sides of the list.

The 17 text rows cost 5,312 bytes: 312 bytes for a row. The Diagnostics screen uses 7,000 bytes
on the host, and its limit in the test of the pool is 8 KiB. Three tests cover the rows:

- `test_a_text_row_has_the_look_of_a_row_of_a_list` puts a row from `lv_list_add_button()` and a
  text row in two lists. It compares the size, the padding, the colors, and the pixels of the two
  lists at rest and with a finger on the row. It does this on the display of the device and on the
  display of the simulator, with a dark theme and with a light theme, with an icon and without.
  Each pixel has the same color. The one difference is the text after an icon: it is one pixel
  more to the right, and the distance grows with the font.
- `test_a_text_row_costs_less_than_half_of_a_button_row` measures the pool.
- `test_the_text_rows_take_the_colors_of_the_theme` changes the theme and reads the rows that
  exist.

The first 50 ms in the life of a row cost 152 bytes more: the long mode of a label starts an
animation, and it ends when the layout gives the row its width. The test of the sources allows
`transform_width` in `theme.cpp` only: the growth of a row under a finger changes no pixel outside
the row, and it makes no temporary layer. `Theme::getCurrentThemeId()` has a use since this part:
a row makes the styles before the display has its theme.

Use `Theme::createTextRow()` for a row with one text and one icon, and for a list with many rows.
A row with a value, a switch, or two controls stays a row from `lv_list_add_button()`.

Part 6 adds 464 bytes to the binary of the device and 1,328 bytes to the simulator. These checks
need the device:

1. Open Settings, Advanced, Diagnostics. Each row shows its icon and its text on one line, with
   the line under the row. The text after an icon is one pixel more to the right than before at
   the default scale of the interface.
2. Put a finger on a row with a fact. The row gets darker and grows to the sides of the list.
   The selection moves to the row.

### 3.12 Step 11: Tasks, Retry Rules, and Cancellation

Step 11 of `docs/plans/remediation.md` gives each responsibility one place. The parts in the
first table have one job and little or no I/O. The tests of each part were written from the old
code before the move. Thus they show that the behavior did not change.

#### The parts of step 11

| Part | File | Host test |
|------|------|-----------|
| The types of the requests of the storage task, and the numbers in the events | `main/storage_request.h` | `test_storage_request` |
| The functions that put an event in the queue of the UI task | `main/app_event.cpp` | None. The functions need FreeRTOS. |
| The task that does the work on the card | `main/storage_task.cpp` | None. The task needs FreeRTOS and the card. |
| The decision at the end of a send | `components/scribe_export/send_outcome.h` | `test_send_text` |
| The number and the time limit of an AI request | `components/scribe_services/ai_request.h` | `test_ai_request` |
| The decisions of the save logic (step 8) | `main/save_coordinator.h` | `test_save_coordinator` |

`main/app_main.cpp` and `components/scribe_ui/ui_app.cpp` keep the other responsibilities: the
routing of the events, the work on the screens, and the calls to the services of the device.
They need LVGL and FreeRTOS, thus no host test builds them.

#### Tasks

| Task | Made in | Priority | Stack | Work |
|------|---------|----------|-------|------|
| `ui_task` | `app_main.cpp` | 5 | 16 KiB | Owns LVGL and the editor. The only reader of `g_event_queue`. |
| `storage_task` | `app_main.cpp` | 3 | 12 KiB | The work on the card. The only reader of `g_storage_queue`. |
| `kbd_host` | `keyboard_host.cpp`, at the first `start()` | 5 | 4 KiB | Reads the USB keyboard. The task never ends. |
| `usb_lib` | `keyboard_host.cpp`, at each `start()` | 4 | 3 KiB | Gives the events of the USB port to the library. `stop()` ends the task. |
| `nimble_host` | `ble_keyboard.cpp` | The configuration of NimBLE | The configuration of NimBLE | The Bluetooth host. |
| `wifi_mgr` | `wifi_manager.cpp` | 4 | 4 KiB | Scan, connect, and reconnect. |
| `backup_sync` | `github_backup.cpp` | 2 | 12 KiB | The upload of the cloud backup. |
| `ai_gen` | `ai_assist.cpp` | 4 | 12 KiB | One AI request. One task for each request. |
| `send_task` | `send_to_computer.cpp` | 3 | 4 KiB | One Send to Computer. One task for each send. |
| `imu_task` | `imu_manager.cpp` | 5 | 4 KiB | Reads the IMU. |
| `audio_play` | `audio_manager.cpp` | 5 | 4 KiB | Plays one sound. One task for each sound. |
| `lvgl_tick` | `ui_app.cpp` | 5 | 16 KiB | The tick of LVGL. The simulator only. |
| The main task | `app_main.cpp` | The configuration of FreeRTOS | The configuration of FreeRTOS | Reads the battery each 10 s. |

#### The loop of the UI task

The UI task blocks on `g_event_queue`. Each event starts one pass. A pass runs `handleEvent()`,
then `uiPeriodicWork()` and `UIApp::processAsyncEvents()`, then `lv_timer_handler()`. A timer
puts a `UI_TICK` event in the queue each 250 ms. Thus one pass runs at least four times in a
second, also when the user does nothing. The periodic work of a pass:

- It ends the power off when the storage task did not report in 3 s.
- It starts the autosave when the time without an edit passed.
- It looks at the orientation of the device (`updateAutoOrientation()`, from the IMU).
- It gives the Wi-Fi policy the chance to start or stop the Wi-Fi.
- It writes the settings 1 s after a change.
- It runs the calls that other tasks put in the queue with `runOnUi`.

#### Queues and waits

| From, to | Length | When the queue is full |
|----------|--------|------------------------|
| Keyboard to the UI task | 32 | The callback of the keyboard waits 50 ms, then drops the key. |
| Timer to the UI task (`postWakeEvent()`) | | The event is dropped. |
| Any task to the UI task (`postEvent()`, `postStringEvent()`) | | The event is dropped, with a log line. `postStringEvent()` returns false. |
| Storage task to the UI task (`postResultEvent()`) | | The call waits. Only the storage task calls it. The UI task never waits for the storage task, thus the two tasks cannot block each other. |
| UI task to the storage task | 8 | The request is deleted. The app acts as after a save that did not start. |
| AI service to the UI task | 64 | The end of a request waits 2 s, and a part of the answer waits 100 ms. Then the event is deleted. |
| Another task to the UI task (`runOnUi()`) | 16 | `runOnUi()` drops the call. `runOnUiWaiting(fn, ms)` waits up to `ms`, then returns false. |
| ESP-IDF to `wifi_mgr` | 32 | The system event task waits 50 ms, then drops the message. |

#### Operations on the card

`storage_task` does the operations in this table. It takes one request at a time, in the order
of the queue. A request that fails does not stop the next request. The UI task is the only
writer of the queue. `queueStorageRequest()` returns false and deletes a request that does not
fit. The functions in `app_event.h` send each result to the UI task.

| Operation | Request | Result | On a failure | Retry |
|-----------|---------|--------|--------------|-------|
| Save of the open document | `Save` | `STORAGE_SAVE_DONE` | The toast `storage.write_error` comes. The HUD shows "Save failed". | See "Saves and the commands that wait for a save". |
| A complete text of a save that did not end is on the card | `Save` | `STORAGE_SAVE_DONE`, then `STORAGE_RECOVERY_PENDING` | The recovery screen comes. | The next save starts after the decision of the user. |
| Export to the card | `Export` | `EXPORT_DONE` | The Export screen shows `export.failed`. | The user starts the export again. |
| Diagnostics report | `ExportLogs` | `LOGS_EXPORT_DONE` | The toast `diagnostics.export_failed` comes. | The user starts the export again. |
| Project list file | `FlushLibrary` | None | None. The list keeps the change in the memory. | The file goes to the card when a project opens, before USB drive mode, and before the power off. |
| Mount | `Mount` | `STORAGE_MOUNT_RESULT` | The toast `storage.read_error` comes. | The user opens **Storage** in the Advanced settings. That screen sends a `Mount` request when the card is not mounted. |
| Format | `Format` | Three events `STORAGE_FORMAT_STATUS` | The card is not mounted when the verification fails. The screen shows the failure. | The user starts the format again. |
| Check of the card after a sleep | `VerifyCard` | `CARD_CHECK_RESULT`: `Ok`, `MountedAgain`, or `NoCard` | The toast `storage.sd_missing_title` comes for `NoCard`. | The user opens **Storage** in the Advanced settings (see `Mount`). |
| USB drive mode: enter | `UsbEnter` | `USB_STORAGE_ENTERED` | The storage task mounts the card again. The toast `storage.write_error` comes. Sleep is allowed again. | The user starts the mode again. |
| USB drive mode: exit | `UsbExit` | `USB_STORAGE_EXITED`, with the outcome of the `.env` import | The storage prompt comes. The device keeps its text in the memory. | The user opens **Storage** in the Advanced settings (see `Mount`). |
| Delete the `.env` file | `DeleteEnvFile` | `ENV_FILE_DELETED` | The toast `usb_storage.env_delete_failed` comes. | The user can delete the file on the computer. |
| Restore a recovered text | `RestoreRecovered` | `STORAGE_RECOVERY_RESTORED` | The toast `storage.read_error` comes. The candidates stay on the card. | The user decides again. |
| Discard a recovered text | `DiscardRecovered` | `STORAGE_RECOVERY_DISCARDED` | The candidates stay on the card. The recovery screen stays, or it comes back. | The user decides again. |
| Power off | `PowerOff` | `POWER_OFF_EXECUTE` | No result comes. | The UI task ends the power off itself 3 s after the request. |

The device does not see that a card leaves. `isMounted()` stays true. The saves fail until a
request mounts the card again: the check after a sleep, or USB drive mode.

#### Saves and the commands that wait for a save

`SaveCoordinator` (`main/save_coordinator.h`) makes the decisions. Only the UI task uses it.
`app_main.cpp` reports what happened and does what the decision says.

A save starts in three cases:

1. The autosave: the text changed, and the time of the setting passed without an edit.
2. Ctrl+S.
3. A command needs the text on the card, and the document changed.

Every save carries the generation of the document. The UI task ignores a result of another
generation. Thus a result cannot clear the flag of a document that the editor does not show.

A save can start only when `storageCanSave()` is true: a project is open, the card is mounted,
the firmware does not give the card to a computer, no format runs, no recovered text waits for
a decision, and no power off waits. When a save cannot start, the autosave looks again 1 s
later. The user can also type: a new edit starts the time of the autosave again.

| Command | After a successful save | When the save did not start or failed |
|---------|-------------------------|----------------------------------------|
| Open a project, archive a project, export to the card | The command runs. The user typed during the save: a new save starts, then the command runs. | The toast `power.unsaved_warning` comes. The command does not run. The user can repeat the same command within 10 s: it runs without the save. |
| USB drive mode | The firmware gives the card to the computer. | The toast `storage.write_error` comes. |
| Sleep | The device sleeps. | The device sleeps at once. Light sleep keeps the text in the memory. |
| Power off | The session state goes to the card, then the device powers off. | The toast `power.unsaved_warning` comes. The window of 10 s applies here too. |

More rules:

- Text without a project is never on the card. A power off with such text does not run before
  the repeat of the user in the window of 10 s. The text is lost at that power off. Sleep runs
  always.
- A document that did not change needs no save. The command runs at once. An autosave that
  runs at that moment ends first.
- A second command during a save replaces the first command. The result of the save starts the
  last command only.
- Ctrl+S shows the toast `hud.saved` only when the document is clean after the save, and when
  no command waits.
- A failed save shows the toast `storage.write_error`. The HUD shows "Save failed" until a save
  of this document ends well. The autosave tries again 1 s after each failure.
- A full queue of the storage task acts as a save that did not start.

#### The exceptions: work on the card from the UI task

The functions in this table use the card on the UI task. The screen needs the result before it
changes. The editor does not draw during the call.

| Function in `UIApp` | Call on the card | Cost |
|--------------------|------------------|------|
| `openProjectInternal()` | `checkProjectRecovery()`, then `readWholeFile()` of the manuscript | A read of up to 4 MiB, and the moves of a stopped save |
| `reloadCurrentProject()` | The same, when the card comes back | The same |
| `checkCurrentProjectRecovery()` | `checkProjectRecovery()` | A compare of two files when a recovered text is on the card |
| `createProject()`, `ensureFirstProject()`, `ensureProjectForLooseText()` | `ProjectLibrary::createProject()` | One folder and one small file |
| `completeProjectArchive()` | `ProjectLibrary::archiveProject()` | The move of one folder, and the project list file |
| `flushSettings()` | `SettingsStore::save()` | One small file |

`flushSettings()` runs 1 s after a change of a setting. It runs also before a sleep, before
USB drive mode, after a format, and before a power off. When the write fails, the flag stays
set and the UI task tries again 1 s later. A failure during a power off loses the change.

#### Work that runs in the background

**Send to Computer** (`components/scribe_export/send_to_computer.cpp`). One task types the text
at 80 characters in a second. `switchToDeviceMode()` stops the USB keyboard host for the send.
The task waits 5 s for the computer to set up the device, and 1 s for each key report. The user
stops the send with Esc or **Stop**: `stop()` does not wait. The task releases the keys that are
down, then it ends. A new send waits 500 ms for a stopped send. The result waits up to 2 s for
a free place in the queue of the UI calls, then it goes to the UI task with `runOnUiWaiting()`.
The progress goes with `runOnUi()`, and a progress message can get lost. The decision for the
screen is in `decideSendEnd()` (`components/scribe_export/send_outcome.h`).

**The AI request** (`components/scribe_services/ai_assist.cpp`). One task runs each request.
The number of the request makes each event of an older request stale
(`components/scribe_services/ai_request.h`). The request ends when the service sends the end.
The UI task cancels the request in these cases:

- The user closes the Magic Bar (Esc) or inserts the suggestion.
- A new prompt replaces the request.
- The user opens another screen while the Magic Bar is visible.
- A project opens, the editor loses its project, the card comes back with another text, or a
  recovered text is restored (`invalidateAISuggestion()`).
- The limit of 120 s passes. The Magic Bar then shows the error of the network.

The service limits each wait for data to 10 s, and a stream without data to 60 s. The events
of a cancelled request are stale: the UI task deletes them when they arrive.

**The cloud backup** (`components/scribe_services/github_backup.cpp`). A save on the storage
task gives the text to `GitHubBackup::queueBackup()`. The task `backup_sync` polls its queue
each 2 s when the network is on, and each 5 s when it is off. The rules of the queue are in
`backup_queue.h`: a text is due 15 s after its change, and at the latest 5 min after the first
change of the series. The wait after a failure of the network starts at 30 s and doubles to
30 min. A failure of the configuration waits 15 min. "Sync now" starts one upload without the
quiet period. Each HTTP request has a timeout of 15 s. The queue holds 16 projects and texts of
up to 1 MiB.

**Wi-Fi** (`components/scribe_services/wifi_manager.cpp`, `wifi_policy.h`). The policy decides
when the Wi-Fi is on. Mode Off: only a request starts it. Mode Auto: also the schedule of the
backup, at most one automatic attempt in 30 min. Three failed automatic attempts stop the
attempts until the next boot. A connection without work ends 20 s after it came up. The
manager doubles the wait before a new connection attempt from 2 s to 5 min. A scan ends after
20 s.

**The battery** (`app_main.cpp`). The main task reads the battery each 10 s. A low battery
shows the toast `power.low_battery` one time. The toast can come again when the battery charges
to 25 percent or more.

#### Checks that need the device

The host tests keep the decisions, not the calls to FreeRTOS and to the card. These checks need
the device:

1. Type, then wait for the autosave, then pull the card out during the write. The toast
   `storage.write_error` must come, and the next save with the card in place must end well.
2. Pull the card out and type. The HUD must show "Save failed". Put the card back and wait
   for three autosaves. Write down what happens. Let the device sleep and wake: the check of
   the card mounts it again, and the text must go to the card after the wake.
3. Select **USB drive mode** when the card is missing. The toast `storage.sd_missing_title`
   must come.
4. Press the power button with text that has no project. The toast `power.unsaved_warning`
   must come. Press the button again in 10 s: the device must power off.
5. Open a project with a manuscript of 1 MiB or more. The editor must show the text. Measure
   the time from the selection to the editor: the UI task reads the manuscript, and the device
   does not answer the keys during the read.

### 3.13 Step 12: Power, Sleep, and Wake

Step 12 of `docs/plans/remediation.md` asks for a measurement of the current before each change
of the power use. The measurement needs the device and a USB-C (Universal Serial Bus, Type-C)
power meter (issue #32). This section has the facts of the code that the measurement and the
changes need. `TODO.md` has the table of the measurements.

#### The wake-ups without input

The device does not sleep while the editor is open. These sources wake the CPU (Central
Processing Unit) in that state. The numbers come from the code. The device must confirm them.

| Source | Wake-ups in a second | Cause |
|--------|----------------------|-------|
| System tick | 100 | `CONFIG_FREERTOS_HZ=100`. Tickless idle is off. With it on, the tick stops only in an automatic light sleep, and the display blocks that sleep (subsection "The power management of ESP-IDF"). |
| Task `lvgl` | about 50 | The task of esp_lvgl_port waits for the time of the next LVGL timer, then delays one tick more. The refresh timer of the display has a period of 33 ms (`CONFIG_LV_DEF_REFR_PERIOD`), thus a cycle has 4 ticks and two wake-ups. |
| Timer `LVGL tick` | 1/60 | The tick timer of esp_lvgl_port has a period of 60 s (`kPortTickPeriodMs`). LVGL reads the time through a callback, thus the timer has no work. |
| Task `ui_task` | 4 | `ui_tick_timer` puts a tick in `g_event_queue` each 250 ms (`kUiTickMs`). The queue wakes the task: the task does not poll. |
| Task `imu_task` | 4 | One read of the BMI270 each 250 ms. |
| Power manager | 1/60 | A timer looks for the automatic sleep each minute. |
| The main task | 0.1 | The battery each 10 s. |
| Task `kbd_host` | 0 | The task blocks in `hid_host_handle_events()`. It polls each 10 ms only while a key repeats. |
| Task `usb_lib` | 0 | The task blocks in `usb_host_lib_handle_events()`. |
| Task `storage_task`, task `wifi_mgr` | 0 | Each task blocks on its queue. |
| Task `backup_sync` | 0 | The task blocks on its queue when the queue is empty. It polls only when work is in the queue. |

On the device, the `lvgl` task calls `lv_timer_handler()`. The UI task does not call it. LVGL
gets its time from `esp_timer`, thus there is no task for the tick. The simulator has
`lv_tick_inc(5)`. The CPU runs at 360 MHz (`CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ=360`), and the
frequency never changes.

The state of issue #33: the UI loop is event-driven. The UI task blocks on its queue, and the
task `kbd_host` blocks in `hid_host_handle_events()`. The tick timer of the LVGL port has a
period of one minute. The system tick and the `lvgl` task cause most of the wake-ups. The
`lvgl` task needs a change in esp_lvgl_port or in LVGL: the display must refresh after a
change, not on a period. The system tick stays at 100 Hz while the device is on: the
tickless idle of ESP-IDF stops the tick only in an automatic light sleep, and the display
blocks that sleep (subsection "The power management of ESP-IDF", issue #37).

#### Sleep and wake

- **Sleep starts** from the menu (**Sleep**) or from the automatic sleep: 5, 15, or 30 minutes
  without input (`auto_sleep_5`, `auto_sleep_15`, `auto_sleep_30`). `auto_sleep_off` stops the
  automatic sleep. The UI task saves the document before the sleep.
- **The way into the sleep** is `enterSleep()` in `app_main.cpp`. The Bluetooth keyboard
  suspends. `PowerManager::enterSleep()` sets the backlight to 0, puts the display to sleep,
  sets the wake sources, and calls `esp_light_sleep_start()`. After the wake, the Bluetooth
  keyboard resumes, and the storage task checks the card (`VerifyCard`).
- **The USB keyboard host** stays on in the sleep in the default firmware. The option
  `CONFIG_SCRIBE_USB_OFF_IN_SLEEP` stops the host and cuts the power of the USB-A port
  (subsection "The USB keyboard host").
- **Dim and Doze** need the option `CONFIG_SCRIBE_DIM_DOZE`. Without input, the backlight goes
  down after one minute and off after three minutes (subsection "Dim and Doze"). The default
  firmware keeps the level of the user until the sleep.
- **The wake sources** are the power button (GPIO0) and the touch panel (GPIO23). A USB
  keyboard and a Bluetooth keyboard do not wake the device.
- **The way out of the sleep** is `PowerManager::wake()`: the display wakes, and the backlight
  goes to the level of the settings. The default level is 50 of 100.
- USB drive mode blocks the sleep (`PowerManager::setSleepBlocked(true)`).
- The firmware does not show a text in the sleep: the display is off. No screen reads the old
  string `power.sleeping` ("Press any key to wake"), thus the string is not in `en.json`.

The table of `DOCS.MD` section 3.12 has the storage task and its queues.

#### Power off

**Power off** in the menu asks for a confirmation. Then `startPowerOff()` writes the settings
and sends `PowerOff` to the storage task. The device powers off when the storage task reports
the end (`POWER_OFF_EXECUTE`) or after 3 s (`kPowerOffWaitMs`). `powerOffNow()` suspends the
Bluetooth keyboard and calls `PowerManager::powerOff()`: a pulse on the IO (Input Output)
expander, then `esp_deep_sleep_start()`.

#### The Wi-Fi chip

The firmware of the device has the Bluetooth keyboard (`CONFIG_BT_NIMBLE_ENABLED`), and the
Bluetooth keyboard needs the C6. `WiFiManager::init()` powers the chip at the boot
(`initWiFiStack()` calls `powerOnModule()`). The chip keeps its power until the power off:
`powerOffModule()` runs only in a build without Bluetooth, where the start and the stop of the
Wi-Fi give and cut the power.

In each build, the transport of esp_hosted stays up. A comment in `powerOnModule()` says that
its deinit and init do not make a clean cycle on this version: the device aborts on the init
after a power cut. "Wi-Fi off" is `esp_wifi_stop()`: the driver stays loaded. The policy Off/Auto
and **Sync now** limit the time of the Wi-Fi (section 3.12). Issue #34 needs a clean stop and
restart of the transport before the chip can lose its power.

#### The repeat of a held key (issue #29)

`KeyRepeater` makes the first repeat 0.5 s after the press (`kDelayUs`), then one repeat each
35 ms (`kPeriodUs`). `keyAutoRepeats()` in `keymap.cpp` lists the keys that make a repeat event:
letters, numbers, symbols, Enter, Tab, Backspace, Delete, and the navigation keys. Space, Esc,
the function keys, Insert, and the modifier keys make no repeat event.

`KeyEvent::canRepeat()` lists the events that the UI accepts as a repeat: text without Ctrl and
Meta, and the arrow keys, Home, End, Page Up, Page Down, Backspace, and Delete, also with Ctrl
or Shift. `UIApp::handleKeyEvent()` and the keybinding dispatcher refuse the other repeats.
Thus Enter and Tab do not repeat, and a shortcut runs one time for each press.

The repeat event has the modifiers of the last report of the keyboard. A held Shift+Right
extends the selection. A held Ctrl+Left jumps from word to word. A held Ctrl+Shift+Right
selects one word for each repeat (`EditorCore::moveCursorWordSelect()`). `SPECS.md` section 4.2
has the text for the user.

The table maps each line of "Done when" in the issue to the host tests that prove the line.

| Line of the issue | Host tests |
|-------------------|------------|
| Left, Right, Up, and Down repeat after a delay | `test_repeater_starts_after_delay`, `test_repeater_stops_on_release`, `test_repeater_last_key_wins`, `test_repeater_ignores_keys_that_do_not_repeat` (`test_key_report_tracker`). `test_pipeline_repeats_a_held_key`, `test_pipeline_repeats_a_held_arrow_with_its_modifiers`, `test_pipeline_reset_forgets_the_keys_and_the_repeat` (`test_key_pipeline`). |
| Shift and an arrow select by character and by line for each repeat | `test_held_key_repeats_only_text_and_movement`, `test_held_keys_select_and_jump_by_word` (`test_keybinding`). `test_modifier_changes_the_repeated_text` (`test_key_pipeline`). |
| Ctrl+Left and Ctrl+Right jump by word | `test_move_cursor_word`, `test_utf8_word_motion`, `test_word_motion_with_typographic_punctuation` (`test_editor_core`). `test_held_key_repeats_only_text_and_movement`, `test_held_keys_select_and_jump_by_word` (`test_keybinding`). |
| Ctrl+Shift+Left and Ctrl+Shift+Right select by word | `test_move_cursor_word_select`, `test_move_cursor_word_select_from_the_middle_of_a_word`, `test_utf8_word_select` (`test_editor_core`). `test_ctrl_shift_arrows_select_word_by_word`, `test_held_keys_select_and_jump_by_word` (`test_keybinding`). |
| The other shortcuts do not change | `test_held_key_repeats_only_text_and_movement` (`test_keybinding`): a command gets no repeat. |
| The task of the USB keyboard stays alive while a key repeats | `test_a_held_key_keeps_the_task_and_gets_its_repeats` (`test_keyboard_host`). |

No host test runs a screen with a held key. `UIApp::handleKeyEvent()` is the one entry of each
key event: it refuses the repeats that `KeyEvent::canRepeat()` refuses before it gives an event
to a screen. Thus each screen gets the same repeats. `TODO.md` has the checks on the device.

#### The USB keyboard host (issue #36)

`KeyboardHost` in `components/scribe_input/keyboard_host.{h,cpp}` has two tasks. The task
`kbd_host` asks the HID (Human Interface Device) driver for the reports and polls the repeat of
the held keys. The task `usb_lib` gives the events of the USB port to the USB host library.
`keyboard_host_control.*` has the C functions for the other components: `keyboard_host_start()`,
`keyboard_host_stop()`, and `keyboard_host_is_running()`.

- `init()` installs the USB host library and the HID driver one time. `start()` without
  `init()` gives `ESP_ERR_INVALID_STATE` and makes no task.
- `start()` makes the task `kbd_host` when that task is not there. The task never ends: the
  driver gives no way to wake a task that waits for events without a time limit.
- `start()` makes the task `usb_lib`, and `stop()` ends that task. `stop()` makes its wait
  return and waits up to one second. After that time, `stop()` gives `ESP_ERR_TIMEOUT`.
- `stop()` closes the keyboard. Each key that is down sends its release.
- Between `stop()` and the next `start()`, the library gets no event. A keyboard that comes on
  the port opens after the next `start()`. A report that the driver gives in that time gives
  no key.

The callers are `app_main.cpp` (`init()` and `start()` at the boot), the device mode
(`send_to_computer.cpp` and `usb_msc_device.cpp` stop the host before the install of TinyUSB and
start it at the end), and the option of the sleep in `power_manager.cpp`.

Before 2026-12-23, the task `kbd_host` ended at the first time-out of its wait. The defect came
with #29: a held key makes the wait 10 ms. Thus on a USB keyboard, one key that was down for
more than 10 ms stopped each key until a restart. `stop()` did not end the two tasks: the task
`usb_lib` never ended, and the task `kbd_host` ended only when a report came. Each `start()`
made two tasks more. `start()` also made the tasks without `init()`. `test_keyboard_host` has
13 tests for the lifecycle of the host. The tests failed first on the old code (9 of 13). No
USB keyboard was on the device: `TODO.md` has the checks.

**A limit that stays: a keyboard with a boot interface gives no key for 5 s after it
connects.** Most keyboards declare a boot interface. For that keyboard,
`openKeyboardDevice()` calls two class requests of the HID driver:
`hid_class_request_set_protocol()` and `hid_class_request_set_idle()`. The callback of
the driver calls the function (`hidDriverCallback()`), and that callback runs on the
task `kbd_host` inside `hid_host_handle_events()`. The first request waits up to 5 s for
the end of its control transfer (`DEFAULT_TIMEOUT_MS` in `hid_host.c`). The callback
that ends the wait is `ctrl_xfer_done()`. The USB host library calls that callback in
`usb_host_client_handle_events()` (`usb_host.c:948`), and that is the function that the
task is in. Thus the first request ends at its time-out. The log has the line "Control
Transfer Timeout" and the warning "Failed to set boot protocol". The second request is
refused at once: the first control transfer is still in flight for the library
(`usb_host_inflight` in `usb_host.c`). The log has the warning "Failed to set idle". In
these 5 s, the task `kbd_host` gives no key and no repeat. Then `hid_host_device_start()`
runs. A read of the code gives these facts. No device ran a USB keyboard.

The code sends the first request before it waits, but the firmware does not know whether
the keyboard accepted it. The check on the device says whether the keyboard types. Keep
the two requests. `KeyReportTracker::process()` reads the format of the boot protocol only
(at least 8 bytes, and byte 0 has the modifiers), and without the first request the
firmware does not ask for the boot protocol.

The example of ESP-IDF has the same sequence of calls in another place.
`hid_host_device_callback()` puts the handle in a queue, and the task of `app_main` opens
the keyboard (`examples/peripherals/usb/host/hid/main/hid_host_example.c`). The firmware
needs that structure: the open on a task that is not the client task of the USB host, and
one owner for the handle of the device. The two requests and the call from the callback
came on 2026-01-28 (`389f2d8`). The change needs a device (`TODO.md`, "Open work without
an issue").

**The option of the sleep.** `CONFIG_SCRIBE_USB_OFF_IN_SLEEP` is off by default. The file
`sdkconfig.usb-off` turns it on. With the option, `PowerManager::prepareForSleep()` stops the USB
keyboard host and cuts the power of the USB-A port (`IOExpander::setUsb5VEnable(false)`, the bit
`USB5V_EN` of the expander at 0x44). `resumeFromSleep()` gives the power back and starts the host.
A keyboard that stays in the port connects again after the wake. Its keys are lost until the log
says "Keyboard device opened". Build the firmware of the measurement with
`idf.py -B build-usb-off -D SDKCONFIG=build-usb-off/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.usb-off" build`.
The option is compiled and not measured: `TODO.md` has the procedure.

Three facts of ESP-IDF v5.5.2 limit the issue:

- A USB remote wakeup is not possible. `esp_sleep.h` has no USB wake source. Each light
  sleep stops the clock of the USB PHY (Physical Layer) or powers its domain down
  (`sleep_modes.c`, `sleep_usb.c`). The wake sources stay the power button and the touch
  panel.
- The USB host library and TinyUSB use the same controller and the same interrupt source on the
  ESP32-P4. TinyUSB takes the high-speed port (`TINYUSB_CONFIG_HIGH_SPEED`), and the host
  library takes controller 0. Thus the firmware stops the keyboard host before each session of
  the device mode.
- In the default firmware, the host and the USB-A port stay on in the light sleep. The stop of
  the host alone may save little: the CPUs are stopped, and each light sleep stops the USB PHY
  (the first fact). The saving is expected from the power of the port with a device in it. The
  measurement (#32) gives the numbers.

#### Dim and Doze (issue #38)

Dim and Doze are two levels of the backlight between the editor with input and the sleep. The
device stays awake. The times and the levels come from the design of the power of 2026-12-20,
and no measurement confirms them. The body of the issue on Forgejo has the text of another
issue (`ISSUES.md`).

| Level | Starts after | The backlight | It ends after |
|-------|--------------|---------------|---------------|
| Active | An input | The level of the user | 1 minute without input |
| Dim | 1 minute without input | 30 percent of the level of the user, 5 percent at the least | 3 minutes without input, or an input |
| Doze | 3 minutes without input | Off | An input |

- **The rule** is `BacklightPolicy::targetPercent()` (`backlight_policy.*`). The class has no
  I/O. Dim is never above the level of the user: a level of 3 stays 3, and a level of 0 stays 0.
  `test_backlight_policy` has 11 tests for the rule.
- **The option.** `CONFIG_SCRIBE_DIM_DOZE` is off by default. The file `sdkconfig.dim-doze`
  turns it on. The default firmware does one thing more than before: each write of the
  backlight in `ui_app.cpp` goes through `UIApp::writeBacklight()`. `nm` finds no symbol of
  `BacklightPolicy` in the default firmware.
- **The glue is under the option.** `PowerManager::backlightPercentAfterIdle()` reads the time
  without input and asks the rule. The periodic work of the UI task calls
  `UIApp::applyIdleBacklight()` after each event, and the callback of a touch calls it through
  `runOnUi`. The function writes the backlight when the level changes. Each key press
  resets the time of the activity before a handler takes the key (`handleKeyEvent()` in
  `app_main.cpp`): the detector of the held Space gives no key to the UI.
- **Dim and Doze follow the automatic sleep.** They are on when that sleep is on and is not
  blocked. With Auto-sleep Off, in USB drive mode, and in the sleep, the backlight stays at the
  level of the user.
- **An input gives the level of the user back.** A key acts normally: the first key in Doze
  goes into the document. A touch in Doze only turns the backlight on: the object under the
  finger does not get the press, and the touch ends without a click.
- **The refusal of a touch** is in the callback of the input device. It calls
  `lv_indev_stop_processing()` and `lv_indev_wait_release()` with `lv_indev_active()`. In that
  callback, `lv_event_get_indev()` gives the object under the finger.
- **Work on the screen keeps the level of the user.** During a "Send to Computer", an export,
  or a format of the card, the screen shows the progress. The backlight is at the level of the
  user then, and it comes back at once when a key starts that work in Dim or in Doze. The rule
  is the parameter `work_on_screen` of `BacklightPolicy::targetPercent()`.
- **Doze is the backlight off.** On the Tab5, `MIPIDSI::sleep()` changes one GPIO and puts no
  panel to sleep. A panel in sleep can save more power. That needs a test on the device.
- **Limits.** A screen that changes without input (an answer of the AI) can dim while the user
  reads. At the end of a send or of a format that lasts more than three minutes, the backlight
  goes off at once: the time without input does not start again at the end of that work
  (`TODO.md` has the question). The automatic sleep is not blocked during a "Send to
  Computer".

#### The power management of ESP-IDF (issue #37)

The issue asks for `CONFIG_PM_ENABLE`, the tickless idle, and the dynamic frequency scaling
(DFS). These options change nothing on the M5Tab5 while the display is on. The facts come from
the source of ESP-IDF v5.5.2 (2026-12-23). No device made a measurement.

- **The frequency follows the locks.** With the power management on, the CPU has its maximum
  frequency when a lock of the type `ESP_PM_CPU_FREQ_MAX` is held. `esp_pm_impl_init()`
  (`components/esp_pm/pm_impl.c`) creates one lock of that type for each core, "rtos0" and
  "rtos1". The idle hook releases the lock of a core, and the hook of the interrupts takes it
  again. Thus the CPU is at 360 MHz when a task runs, and the firmware needs no policy.
- **The display holds the lock.** `esp_lcd_new_panel_dpi()` creates a lock of that type, named
  `dsi_dpi`, and acquires it (`components/esp_lcd/dsi/esp_lcd_panel_dpi.c`). Only the function
  that deletes the panel releases it. The firmware creates the panel at the boot, and no code
  deletes it. The CPU stays at 360 MHz.
- **The display blocks the automatic light sleep.** `esp_lcd_new_dsi_bus()` acquires a lock of
  the type `ESP_PM_NO_LIGHT_SLEEP`, named `dsi_phy` (`esp_lcd_mipi_dsi_bus.c`). Only
  `esp_lcd_del_dsi_bus()` releases it.
- **The tickless idle does nothing without a sleep.** `portSUPPRESS_TICKS_AND_SLEEP()` is
  `vApplicationSleep()` in `pm_impl.c`. The function returns at once when the mode is not the
  light sleep. It steps the tick only after `esp_light_sleep_start()`. The system tick stays at
  100 Hz. The Kconfig help of ESP-IDF calls the feature "automatic light sleep".
- **The firmware does not ask for the automatic light sleep.** The sleep of the device is
  `PowerManager::enterSleep()`: the UI task saves the document before it, and the storage task
  checks the card after it.
- **`CONFIG_PM_ENABLE` alone changes nothing too.** The scaling starts when code calls
  `esp_pm_configure()`. No code of the firmware or of a component calls it.
  `CONFIG_PM_DFS_INIT_AUTO` makes ESP-IDF call it at the boot.
- **The cost.** The Kconfig help of `CONFIG_PM_ENABLE` says: "This option has run-time overhead
  (increased interrupt latency, longer time to enter idle state), and it also reduces accuracy
  of RTOS ticks and timers used for timekeeping."

The disassembly of the firmware proves the two locks. In the build with `CONFIG_PM_ENABLE`,
`esp_lcd_new_panel_dpi()` and `esp_lcd_new_dsi_bus()` each call `esp_pm_lock_create()` and
`esp_pm_lock_acquire()`. In the default build, they call neither.

The file `sdkconfig.pm` turns the three options on for a measurement with the meter. The
firmware builds with 0 warnings and is 7,072 bytes larger than the default firmware. It differs
from the default firmware in seven symbols of the configuration. `TODO.md` has the build
command and the checks. A design that saves power must stop the display: delete the panel and
the bus in Doze, and create them again at an input. That design needs the device.

#### The open changes of the power use

Each change needs the measurement before it and after it, at the same brightness and in the same
radio conditions.

| Issue | What the code has today | What the change needs |
|-------|-------------------------|-----------------------|
| #33 Event-driven UI loop | The UI task blocks on its queue, and the task `kbd_host` blocks in `hid_host_handle_events()`. The tick timer of the LVGL port has a period of one minute. | A refresh of the display after a change. The end of the wake-ups of the `lvgl` task without input. The system tick stays while the display is on (#37). |
| #34 Power to the Wi-Fi chip | Off, Auto, and "Sync now". The chip has power from the boot. | A way to cut and to restore the power of the C6 without a stop of the transport, or a decision to close the issue. The decision is in `TODO.md`. |
| #36 USB host and sleep | The Bluetooth keyboard suspends and resumes. The option `CONFIG_SCRIBE_USB_OFF_IN_SLEEP` (`sdkconfig.usb-off`) stops the USB keyboard host and cuts the power of the USB-A port before the sleep. The option is off by default. | The measurement of the light sleep with a USB keyboard, with and without the option. A USB remote wakeup is not possible in ESP-IDF v5.5.2. |
| #37 Tickless idle and frequency | `CONFIG_PM_ENABLE` is off. The CPU stays at 360 MHz. With the power management on, the display keeps that frequency and blocks the automatic light sleep (`sdkconfig.pm`). | A decision: close the issue, or a design that stops the display in Doze. |
| #38 Dim and Doze | The option `CONFIG_SCRIBE_DIM_DOZE` (`sdkconfig.dim-doze`) lowers the backlight after one minute without input and turns it off after three minutes. The option is off by default. | The measurement of the three levels. The test of the panel in sleep for Doze. |

`power_manager.cpp` has one line with `TODO`: the turn-off of the peripherals. The file has no
`TODO` on the CPU frequency: the light sleep stops the clock of the CPU, and the display keeps
the frequency at 360 MHz when the device is on (issue #37).

#### What the host tests verify and what the device must measure

The host tests verify the decisions: the repeat of a held key with its modifiers
(`test_key_pipeline`, `test_keybinding`), the selection word by word (`test_editor_core`), the
rules of the Wi-Fi policy (`test_wifi_policy`), and the lifecycle of the tasks of the USB
keyboard host (`test_keyboard_host`). The last test runs the two tasks step by step on stand-ins
of FreeRTOS and of the USB host. No test runs the real FreeRTOS, the USB host, the Bluetooth
keyboard, or the sleep. `test_backlight_policy` verifies the levels of Dim and Doze, and the
level of the user during work on the screen.

The tests of the screens verify the two functions of LVGL that the refusal of a touch in Doze
uses (`test_settings_a_refused_touch_does_not_click`). No host test compiles the glue of the
option: the tests of the screens do not compile `ui_app.cpp`, and the host build does not set
`CONFIG_SCRIBE_DIM_DOZE`. The firmware of `sdkconfig.dim-doze` builds with 0 warnings and has
the rule.

Issue #37 adds no test and no function: the options change nothing on the M5Tab5 with the
display on
(subsection "The power management of ESP-IDF"). The firmware of `sdkconfig.pm` builds with 0
warnings.

The Diagnostics screen shows the temperature of the SoC (System on a Chip), the battery in
percent, the state of the charge, the voltage of the cell, and the power and the current of the
battery. Before 2026-12-23, the firmware did not detect the monitor of the battery: it read the
address 0x40, and the monitor is at 0x41 on the M5Tab5 (`DEVICE-SPECS.md`). The code reads 0x41
now. No device was attached for a check, thus `TODO.md` has the checks of the monitor before
the table. The table in `TODO.md` lists the measurements with their conditions. Fill the table
before a change of one of the five issues.

### 3.14 Step 13: Repository, Patches, and the Configuration Check

Step 13 of `docs/plans/remediation.md` asks that a checkout of `main` builds the same firmware
on each machine without a manual step. Two files can be out of date without a sign in the build:
`sdkconfig`, and a file of `managed_components/`. The configuration runs two checks and stops
with the cause. This section has the checks, the patches, and the fonts. The release scenario at
the end of the plan needs a Tab5.

#### What a clean checkout has

- `managed_components/` is in the repository: the 34 components of `dependencies.lock`, 8165
  files, 213 MB on the disk. A clean checkout downloads nothing. The folder stays in the
  repository because four files of it have a local patch.
- `sdkconfig` is not in the repository. The first `idf.py build` makes it from
  `sdkconfig.defaults`. The simulator makes `build-wokwi/sdkconfig` from `sdkconfig.defaults`
  and `sdkconfig.wokwi`.
- Python 3 runs the two checks. They need no module.

#### The check of `sdkconfig`

ESP-IDF reads `sdkconfig.defaults` at each configuration, and `sdkconfig` after them. A value in
`sdkconfig` wins. Thus a change of `sdkconfig.defaults` has no effect on a checkout with an old
`sdkconfig`: after `git pull`, the firmware can have values that the repository does not have.

`tools/check_sdkconfig.py` compares each value of the defaults with the value in `sdkconfig`. It
counts 70 values for the device and 71 for the simulator.

- A symbol that `sdkconfig` does not have is not a difference. ESP-IDF gives it the value of the
  defaults at the configuration. The simulator has no Bluetooth, thus its file does not have the
  symbols of the Bluetooth.
- A number is the same in the decimal form and in the hexadecimal form.
- `CONFIG_X=n`, `CONFIG_X=`, and `# CONFIG_X is not set` are one value.
- A file of the defaults that does not exist is not read. ESP-IDF ignores it too.

The tool found eight values in a `sdkconfig` that kconfgen made from the `sdkconfig.defaults` of
`b9d9956` (2026-01-30). The next table has the values of that file and the values of 2026-12-22.

| Symbol | The file of January | `sdkconfig.defaults` |
|--------|---------------------|----------------------|
| `CONFIG_LV_USE_FONT_COMPRESSED` | not set | `y` |
| `CONFIG_LV_USE_TINY_TTF` | `y` | not set |
| `CONFIG_ESP_HOSTED_SDIO_CLOCK_FREQ_KHZ` | `40000` | `20000` |
| `CONFIG_ESP_HOSTED_SDIO_OPTIMIZATION_RX_NONE` | not set | `y` |
| `CONFIG_ESP_HOSTED_SDIO_OPTIMIZATION_RX_STREAMING_MODE` | `y` | not set |
| `CONFIG_BT_ENABLED` | not set | `y` |
| `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` | `16384` | `512` |
| `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` | not set | `y` |

The Latin fonts of the editor are compressed bitmaps. They need `CONFIG_LV_USE_FONT_COMPRESSED=y`,
and the first line of the table turns it off.

The repair has two steps:

1. Delete `sdkconfig`.
2. Run the build again. The build makes the file from the defaults.

A value that must stay goes in `sdkconfig.defaults`. Put the line in the file, delete `sdkconfig`,
and run the build again.

`SCRIBE_SKIP_SDKCONFIG_CHECK=1 idf.py build` turns the check off for one command. Use it for a
test with `menuconfig`: the values of `menuconfig` are in `sdkconfig` only.

#### The check of the managed components

The component manager puts a component back without the patch in two cases:

- A folder of the lock is not in the checkout. The manager makes it from the cache or from the
  registry.
- `.component_hash` of a folder is not the hash in `dependencies.lock`. The manager reads the
  component again.

The manager does not write a missing `.component_hash` again. ESP-IDF stops the configuration on
that file, and on a missing `CHECKSUMS.json`, before the tool of this repository runs. Its message
starts with `ERROR: File .component_hash or CHECKSUMS.json for component`. The repair is the same.

`tools/check_managed_components.py` runs at each configuration. It compares each file of each
component with the manifest of the registry (`CHECKSUMS.json`) and with the table of the patch in
the tool. It also compares `.component_hash` of each component with `dependencies.lock`. The tree
of 2026-12-22 has 34 components: 8093 files are as the registry has them, 4 files have the local
patch, and 143 files of the manifests are not in the checkout. The rules of `.gitignore` keep those
143 files out: 131 of LVGL, 10 of esp_hosted, one of esp_codec_dev, and one of espp__format. The
build needs none of them. The 34 hashes agree with the lock.

The build stops with the lines of the tool. CMake wraps each line at about 78 characters, thus a
command can continue on the next line.

| The start of the line | The cause | The repair |
|-----------------------|-----------|------------|
| `<component>/<file>: the patch is not applied.` | The manager made the component again. | `git restore managed_components/<component>` |
| `<component>/<file>: the file of the patch is missing.` | The same, for the new file of the patch. | The same. |
| `<component>: dependencies.lock has <name>, but the folder has no such component.` | The folder is not in the checkout. | `idf.py reconfigure`, then the repair of the line that comes. |
| `<component>: .component_hash is <hash>, but dependencies.lock has <hash>.` | The folder has another version than the lock. | The same. |
| `<component> has no .component_hash.` | The file is not in the folder. | `git restore managed_components/<component>` |
| `<component>/<file>: the file is not as the patch made it.` | An edit of a patched file, or an update of the component. | See "A change of a patched file". |
| `<component>/<file>: the file differs from CHECKSUMS.json.` | An edit of another file of the component. | `git restore managed_components/<component>` |
| `<component>/<file>: the file is not in CHECKSUMS.json and not in the table.` | A file that neither the registry nor the patch has. | Remove the file. |
| `<component>: the folder is not in dependencies.lock.` | The project does not need the component. | Remove the folder. |
| `<name> is a file. The folder holds the components only.` | A file at the root of the folder of the components. | Remove the file. |

In a tree with git, `git restore managed_components/<component>` puts the patched files back.

A tree without git (a download of a ZIP archive) applies the patch to the component, from the root
of the tree:

```bash
git apply --include='managed_components/<component>/*' --ignore-whitespace docs/patches/managed-components.patch
```

The complete patch without `--include` refuses to apply when the other component has the patch
already. `git apply` works in a folder without a repository. `--ignore-whitespace` is necessary
when the line ends of the patch differ from the line ends of the files.

#### The four local patches

The patches came with the commits `389f2d8` and `07302de` of 2026-01-28. Their message is "Work
in progress", thus the reason of each patch is not in the history of git. The next table has what
each patch does and who uses it.

| File | The change | The user in the firmware |
|------|-----------|--------------------------|
| `espp__i2c/include/i2c_master.hpp` | `handle()` gives the bus of the driver. | `tab5_i2c.cpp`, `audio_manager.cpp`, `imu_manager.cpp`, `touch_gt911.cpp`, `touch_st7123.cpp`, `app_main.cpp` |
| `espp__m5stack-tab5/include/i2c_compat.hpp` (a new file) | The class `I2c` of the old driver of espp, on the new driver of ESP-IDF. | `rtc.cpp`, `audio.cpp`, and `power.cpp` of the component |
| `espp__m5stack-tab5/include/m5stack-tab5.hpp` | The include of `i2c_compat.hpp` replaces the include of `i2c.hpp`. The functions `lcd_io_handle()` and `lcd_panel_handle()` give the panel to esp_lvgl_port. | `mipi_dsi_display.cpp` |
| `espp__m5stack-tab5/src/video.cpp` | `dpi_clock_freq_mhz = 73` for the panel ST7123. The registry has 100. | The branch `ST7123` of `M5StackTab5::initialize_lcd()` |

#### A change of a patched file

1. Make the change in the file of `managed_components/`.
2. Make the patch again. The folder `a` gets the two components as the registry has them, and the
   folder `b` gets them with the change:

   ```bash
   R=$PWD
   D=$(mktemp -d)
   mkdir -p "$D/a/managed_components" "$D/b/managed_components"
   cp -a managed_components/espp__i2c managed_components/espp__m5stack-tab5 "$D/b/managed_components/"
   cp -a "$D/b/managed_components/." "$D/a/managed_components/"
   (cd "$D/a" && git apply -R -p1 --ignore-whitespace "$R/docs/patches/managed-components.patch")
   (cd "$D" && git diff --no-index --no-prefix a/managed_components b/managed_components) > "$D/new.patch"
   cp "$D/new.patch" docs/patches/managed-components.patch
   ```

   `git diff --no-index` exits with code 1 because the two folders differ.
3. Put the SHA-256 of the changed file in `PATCHED_FILES` or in `NEW_FILES` of the tool
   (`sha256sum <file>`).
4. Run `python3 -m unittest tools/test_check_managed_components.py` and
   `python3 tools/check_managed_components.py`.

#### An update of a component

A new version of a patched component has no patch, and the configuration stops on its files. Do
not restore the folder: that puts the old version back.

1. Change the version of the component in `main/idf_component.yml` and run `idf.py reconfigure`.
   The manager extracts the new version and changes `dependencies.lock`. (`espp/i2c` is not in
   the file: it is a dependency of `espp/m5stack-tab5`.)
2. Apply the patch to the new files: the command for a tree without git, with the name of the
   component.
3. When git refuses the patch, the new version changed the lines near the change. Make the change
   by hand.
4. Make the patch again ("A change of a patched file") and put the new hashes in the two tables.
5. Run the tests of the tool, then build the two targets.

#### The licenses

14 components of Espressif and LVGL have a license file in their folder. The 20 components of espp
state `license: MIT` in `idf_component.yml` and have no license text. `TODO.md` has the question
for the owner.

#### The fonts: the glyph tests and the flash map

`test_fonts` reads the sources of the five keyboard layouts and the generated fonts. It proves
that DejaVu Sans has each character that the layouts type, in each size, and that each font of the
editor has its Latin font at the nearest size. The firmware has 92 generated font files: 15 sizes
in three families. The sizes 12 and 26 are the built-in fonts of LVGL (Montserrat), and they have
only the Latin file.

`riscv32-esp-elf-size -A` on the 92 objects of the build of 2026-12-23 gives the next table. The
fonts cost 3,197,332 bytes (3.05 MiB) of the 5,670,768 bytes of the application of the device:
56 percent. The three sizes 56, 64, and 72 cost 1,361,347 bytes together: 24 percent of the
application.

| Size | DejaVu Sans | Montserrat | Ubuntu |
|-----:|------------:|-----------:|-------:|
| 12 | – | 13,086 | – |
| 14 | 16,539 | 22,205 | 20,738 |
| 16 | 19,379 | 25,312 | 24,222 |
| 18 | 22,693 | 28,708 | 27,053 |
| 20 | 25,623 | 31,598 | 30,539 |
| 22 | 29,394 | 35,684 | 34,233 |
| 24 | 34,732 | 39,645 | 38,157 |
| 26 | – | 28,354 | – |
| 28 | 44,173 | 48,309 | 45,408 |
| 32 | 52,791 | 57,369 | 54,551 |
| 36 | 63,344 | 66,979 | 64,668 |
| 40 | 75,788 | 80,057 | 75,689 |
| 44 | 87,035 | 89,748 | 86,117 |
| 48 | 97,444 | 100,963 | 97,658 |
| 56 | 123,041 | 125,855 | 120,334 |
| 64 | 151,580 | 153,339 | 146,059 |
| 72 | 179,005 | 184,686 | 177,448 |
| Sum | 1,022,561 | 1,131,897 | 1,042,874 |

#### The logs of a build

Seven files `idf_*.log` at the root of the repository were tracked from 2026-01-28 to 2026-12-22:
the output of `idf.py build`, `flash`, and `monitor`. They are local artifacts now. `.gitignore`
has the rule `/idf_*.log`, and `FLASH.md` has the step for a checkout that still has the files.

#### What the host verified and what the device must do

The next tests ran in a clone of the repository with ESP-IDF v5.5.2 on 2026-12-22. "Exit 2" is the
stop of the configuration.

| The test | The result |
|---------|-----------|
| A fresh configure without `sdkconfig` | Exit 0. The build makes the file from the defaults. |
| `sdkconfig` with two changed values, and one in the hexadecimal form | Exit 2. The stop lists the two values. |
| The same file with `SCRIBE_SKIP_SDKCONFIG_CHECK=1` | Exit 0. |
| The simulator, a fresh configure | Exit 0. |
| A file of a component as the registry has it | Exit 2 with "the patch is not applied". `git restore managed_components/<component>` makes the configure pass. |
| A folder of a component removed | `idf.py reconfigure` makes the folder again, without the patch. Exit 2. `git restore` makes the configure pass. |
| A wrong `.component_hash` | The manager reads the component again. Exit 2. `git restore` makes the configure pass. |
| No `.component_hash` | ESP-IDF stops with its own message. `git restore` makes the configure pass. |
| A tree without git | The command with `--include` puts the patch on each component, and the tool passes. |
| The patch made again with the steps above | The result is the same file, byte for byte. |

#### A clean clone

A clone has no `sdkconfig` and no build folder, like the checkout of a new machine. The table has
the results of the clone of `3b41402`, the last commit with a change of the code (2026-12-23). The
build of the device took 2 min 7 s on the host, and the build of the simulator took 1 min 41 s.

| The step | The result |
|---------|-----------|
| `idf.py build` | Exit 0, 0 warnings. The build makes `sdkconfig` from the defaults. `scribe.bin` is 5,670,768 bytes. |
| The command of the simulator (`CLAUDE.md`) | Exit 0, 0 warnings. `scribe.bin` is 5,554,912 bytes. |
| `python3 tools/check_managed_components.py` | Exit 0: 34 components, and 4 files with the local patch. |
| The tests of the tools | 102 tests pass before the builds and after them. One test is skipped before the first build, because it needs `sdkconfig`. |
| The host tests with CMake (`ctest`) | 26 of 26 pass. |
| `make -C test run` | 25 test programs with 561 tests, 0 failures. |
| The build and the run of `test_ui_screens` (the target `ui`) | 53 tests, 0 failures. |
| `git status` at the end | The build changes no tracked file. |

At the first configure of a clone, CMake prints two warnings of ESP-IDF: one with no text, and
"Missing kconfig option. Re-run the build process." They come from `build.cmake` and
`project.cmake` of ESP-IDF, not from a file of this project. The compilers print no warning.

The host suites pass: 25 programs with 561 tests, the 53 tests of the screens, and the 102 tests of
the tools. The checks do not run on Windows. A checkout with CRLF line ends has no test.

The device has two checks. The fonts must show each letter of the five keyboard layouts on the
display (`TODO.md` has the line). The Tab5 must run the release scenario at the end of
`docs/plans/remediation.md`: two projects on a spare card, an interrupted save, a reopen and a
restore, an edit during an autosave, an export, USB drive mode, a disconnect of the Wi-Fi during a
backup, sleep and wake, and a reboot.

## 4. Chapter 1: USB Storage + .env Import

### 4.1 User Flow
1. Go to Settings -> Advanced -> USB storage.
2. Scribe unmounts `/sdcard`, starts USB MSC, and shows the USB storage screen.
3. Connect USB-C to your PC; the SD card appears as a removable drive.
4. Copy files as needed. Optionally place a `.env` file in `/Scribe` on the SD card.
5. Press Esc to exit, or unplug the USB cable to auto-exit.
6. Scribe remounts the SD card, imports keys from `/sdcard/Scribe/.env`, and reads the open
   project from the card again. The Advanced screen opens.
7. When each key of `.env` is on the device, Scribe asks “Delete .env from the card?”. Select
   **Delete** or **Keep the file**.

### 4.2 .env Import (User and Dev)
- Path: `/sdcard/Scribe/.env`
- Behavior: the import reads the file. It does not alter the file.
- Supported keys:
  - `OPENAI_API_KEY` -> stored via `AIAssist::setAPIKey`
  - `GITHUB_TOKEN` or `GITHUB_API_TOKEN` -> stored via `GitHubBackup::setToken`
- Parsing notes: ignores blank lines and `#` comments; supports optional
  `export KEY=...`; trims whitespace; strips surrounding single/double quotes.
- The file shows the keys in plain text.
- After a complete import, the device asks “Delete .env from the card?”. **Delete** removes
  the file. **Keep the file** changes nothing. The firmware never removes the file without
  this command.
- After an import with one invalid key, the file stays. The device shows “Some keys from
  .env are imported. One key is not valid.” The user must correct the file.

### 4.3 Safety and Handoff Behavior
- While USB MSC is active:
  - Storage writes are suspended. A save in this mode writes nothing and reports a failure,
    so the editor keeps the text as “Unsaved”. The device saves the document before it starts
    USB storage mode.
  - SD card is unmounted from the app before MSC starts.
  - Keyboard host is stopped; it restarts when MSC stops.
- On USB detach:
  - MSC stops, SD card remounts, keyboard host resumes.

### 4.4 Descriptor Handling
- HID device uses a custom HID-only device descriptor.
- MSC mode uses a custom MSC-only device descriptor.
- This avoids PID/interface mismatches when switching between HID and MSC.

### 4.5 Config Updates
- `CONFIG_TINYUSB_MSC_ENABLED=y`
- `CONFIG_TINYUSB_DESC_MSC_STRING="Scribe USB Storage"`
- `CONFIG_TINYUSB_MSC_BUFSIZE=8192`

### 4.6 Key Files (Developer Reference)
- USB MSC device wrapper:
  - `components/scribe_export/usb_msc_device.cpp`
  - `components/scribe_export/usb_msc_device.h`
- HID init/deinit:
  - `components/scribe_export/usb_hid_device.cpp`
  - `components/scribe_export/usb_hid_device.h`
- Storage suspend/remount helpers:
  - `components/scribe_storage/storage_manager.cpp`
  - `components/scribe_storage/storage_manager.h`
- .env importer:
  - `components/scribe_services/env_importer.cpp`
  - `components/scribe_services/env_importer.h`
- UI wiring + screen:
  - `components/scribe_ui/ui_app.cpp`
  - `components/scribe_ui/ui_app.h`
  - `components/scribe_ui/ui_screens/screen_usb_storage.cpp`
  - `components/scribe_ui/ui_screens/screen_usb_storage.h`
- Advanced menu entry:
  - `components/scribe_ui/ui_screens/screen_advanced.cpp`
- Events:
  - `main/app_event.h`
  - `main/app_event.cpp`
  - `main/app_main.cpp`
- Strings:
  - `assets/strings/en.json`
- Config:
  - `sdkconfig.defaults`
  - `sdkconfig.wokwi` (simulator only)
  - `sdkconfig` (generated by the build)













