# Changelog

All notable changes to this project will be documented in this file.

## Unreleased

A code audit found 52 defects. Each one has a change in the code. Seven changes need a check on
the device: the characters of Send to Computer, touch in landscape, the two landscape modes,
the wake from sleep with a key, the typing speed, Send to Computer after USB storage mode, and
the accented letters in the editor and in the screens.

### Added
- Host tests for the line layout, the keybindings, the key maps, the USB key report
  tracker, and the generated fonts. `make -C test run` runs eight test programs with 166
  tests. The CI workflow runs the same tests with CMake.
- Host tests for the storage code (step 1 of `docs/plans/remediation.md`): the file helpers,
  the save of a manuscript, the recovery, `settings.json`, the session state, and
  `library.json`. The tests run the code of the device on a card that is a folder under
  `/tmp` with the file rule of FAT. Each test makes one file function fail or cuts the
  power before one call, then checks the bytes on the card after a restart. Three test
  programs with 89 tests; a test with `test_known_gap_` in its name pins a defect that a
  later step of the plan fixes.
- `components/scribe_storage/file_io.h`: the storage code calls the C library file
  functions through one table. The device uses the C library; the host tests put hooks in
  the table. `SCRIBE_BASE_PATH` can be set at compile time for the host tests.
- `KeyInput` (`components/scribe_ui/key_input.h`): one focus model and one key handler for
  forms and dialogs. The keyboard works in every dialog.
- `UiDialog`, `ConfirmDialog`, and `FormDialog`. A dialog stops clicks on the screen behind
  it.
- Dialogs for the cloud backup: the token, the repository owner, the repository name, and
  the branch. The user can set the target of the backup on the device.
- Keybindings: Ctrl+C, Ctrl+X, Ctrl+V, Ctrl+S, and Ctrl+Y (a second redo key).
- Auto-repeat of a held key (`components/scribe_input/key_repeater.*`).
- `KeyReportTracker` (`components/scribe_input/key_report_tracker.*`): each key press and
  each key release is reported one time.
- `LineLayout` (`components/scribe_editor/line_layout.*`): the rows of the display for
  a text. The editor uses them for Up, Down, Page Up, and Page Down.
- File helpers in `components/scribe_storage/file_utils.*`: a write goes to a new file
  first, then the file moves over the old file.
- `main/diagnostics_report.*`: the export of the diagnostics report runs on the storage task.
- The Storage screen reads the SD card again when the device had no card at the boot.
- The build stops when `CONFIG_SCRIBE_WOKWI_SIM` and `SDKCONFIG_DEFAULTS` do not agree.
- Fonts for the characters outside ASCII in the editor and in the screens: the accented Latin
  letters, each character that the five keyboard layouts type, `€`, dashes, and quotation
  marks. `fonts.cpp` gives each font a fallback chain for them: the Latin font of the same
  family, then the Latin font of DejaVu Sans. The 47 generated files `*_latin.c` add about
  2.0 MB to the binary (4.9 MB to 6.9 MB). Their bitmaps are compressed:
  `CONFIG_LV_USE_FONT_COMPRESSED=y` in `sdkconfig.defaults`.
- `tools/generate_editor_fonts.js` generates the fonts. It reads the characters of the keyboard
  layouts from `keymap.cpp` and the sizes of the fonts of LVGL from `sdkconfig.defaults`.
  `tools/generate_editor_fonts.ps1` calls it. The scripts need Node.js and npm. A run that
  fails keeps the old files.

### Changed
- The simulator has its own configuration file. Use the command in `README.md`:
  `idf.py -B build-wokwi -D SDKCONFIG=build-wokwi/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.wokwi" build`.
- `partitions_wokwi.csv` is removed. The simulator and the device use `partitions.csv`.
  `diagram.json` sets `flashSize` to 16.
- `sdkconfig.defaults` sets the partition table and the TLS (Transport Layer Security)
  certificate bundle explicitly. `sdkconfig.hardware` has no override.
- The save protocol has three steps: `autosave.tmp`, `autosave.new`, then the file goes in
  place of `manuscript.md`. See `CLAUDE.md`.
- `library.json`, `settings.json`, `project.json`, and the session state are written to a
  temporary file first.
- The device saves the open document before these commands: switch project, new project,
  archive, export to the SD card, Send to Computer, USB storage mode, sleep, and power off.
  The command waits for the save.
- The export, the diagnostics report, and the library flush run on the storage task.
- The firmware version comes from `PROJECT_VER` through the app description of the binary.
- With AI off, Cmd+P shows a message with the next step instead of "AI: off".
- The editor keeps manual snapshots: Ctrl+S makes a new snapshot only when the document
  changed.
- `CLAUDE.md`, `README.md`, `DOCS.MD`, and `SPECS.md` describe the firmware again. Section 3
  of `SPECS.md` has all strings of `assets/strings/en.json`.

### Fixed: the reliability plan (docs/plans/remediation.md, steps 2 to 7 and UX1)
- The folder of a project comes from its id. A `path` in `library.json` that points at
  another folder can no longer make the device read that folder or write into it. An id with
  other characters than letters, digits, `_` and `-` opens no folder.
- A stopped write of `settings.json`, `library.json` or a session state comes back before the
  device makes defaults: the complete temporary file is the newest text, else the ".old"
  file is the previous text. A damaged file uses the previous file before the defaults.
- `moveFileOverwrite` reports a failed rollback (ESP_ERR_INVALID_STATE) and the log says
  where the old file is. `repairManuscript` returns ESP_FAIL when the old manuscript cannot
  come back; the UI tells the user.
- The recovery check runs on every open of a project (boot, a switch, USB drive mode, a new
  card) and when a save does not start. A save never takes an undecided "autosave.new" away.
  Restore and discard run on the storage task with names that no file has, and a restore
  puts the recovered text in the place of the manuscript before the editor confirms it.
- Every reader takes a file up to a limit (4 MB for a manuscript); a larger file stays on the
  card and the open document stays in the editor. A line of the ".env" file that is longer
  than the buffer is not used.
- The piece table releases its unused bytes when they are more than the live text, and an
  empty document releases its buffers. An edit over 1 MB is applied and not recorded for
  undo; the user hears it.
- The recovery screen shows the saved text and the recovered text with word counts. The HUD
  keeps "Not saved - will retry" after a failed save until a save of the same document ends
  well, and shows "Waiting for card" when the card cannot take the text.
- The first candidate audit (branch `fix/first-candidate-audit`): a library entry whose
  `path` names another folder is a conflict and nothing reads or writes for it. A temporary
  file that the device cannot read stays as ".unverified", a damaged ".old" does not take
  the name of the file, and `project.json` recovers a stopped write like the other metadata
  files. A failed repair does not open or reload the project. `decideRecovery` says what
  the UI does when the editor has text that is not on the card. The editor refuses an edit
  past the document limit (the manuscript limit of the storage code), and a read asks for
  the memory before it takes it (ESP_ERR_NO_MEM). A format result without text still ends
  the format.
- The snapshot copy comes before the rotation of the snapshots: a copy that fails costs
  no snapshot, and the complete copy of a save that stopped takes its place at the next
  save. `copyFile` never removes a destination that exists. A project that the device
  could not complete cleans up only its own files. Duplicate IDs and case aliases
  are blocked across restarts. A directory collision retries with a new ID.
- The editor limits hard lines to 131,072 alongside the 4 MiB byte limit. Large
  transfers yield to the scheduler. LVGL receives only the visible row segment.
- Save warnings remain available when the HUD is hidden. AI context is explicit
  and bounded. Enter no longer includes a second copy of the full manuscript.

### Changed
- The save logic of `app_main` makes its decisions in `main/save_coordinator.h`: pure logic
  with host tests. The behavior is the behavior of before.
- The storage code calls the C library file functions through `components/scribe_storage/file_io.h`.

### Fixed: the reliability plan (docs/plans/remediation.md, steps 8 and 9)
- The piece table appends to its add buffer in place only when no snapshot holds a share.
  Before, an append during a save could free a block that the save read. The text for Send to
  Computer and for AI requests moves into its task. These two changes are in the commit
  `23297f4`.
- Send to Computer: a byte of a broken UTF-8 sequence typed a replacement. A lone 0xC6 typed
  "AE", and a lone 0xA0 typed a space. Now the byte counts as a character without a key, and
  the device does not type it.
- GitHub backup: after "Sync now" and a failed upload, the task asked GitHub at each poll, with
  no wait. Now each text that waits gets one upload without a wait. Then the normal rules apply.
- GitHub backup: text that came after "Sync now" went to GitHub without its quiet period. Now
  that text waits for the quiet period.
- GitHub backup: an edit of the same length during an upload, then a failure, made the newer
  text count as "on GitHub". Now the queue remembers the hash and the length of the text that
  went up.
- GitHub backup: a new repository or a new token during an upload removed the text from the
  queue. The new target did not get that text. Now the text stays for the new target.
- GitHub backup: a revert to the last uploaded text, during the upload of other text, removed
  the revert from the queue. The revert did not reach GitHub. Now it goes up after that upload.
- `make -C test benchmark` builds again. The program did not build after `23297f4`, because
  `EditorCore` has no copy and no move. The program makes the editor in place now.

### Changed: the reliability plan (docs/plans/remediation.md, steps 8 and 9)
- `components/scribe_services/backup_queue.*`: the rules of the GitHub backup are in
  `BackupQueue`, a class with no I/O: the quiet period, the force after five minutes, the waits
  after a failure, "Sync now", and the conflicts. `GitHubBackup` makes the requests. The
  behavior is the behavior of before, with the five fixes above.
- `components/scribe_export/send_text.*`: the loop of "Send to Computer" is a function with no
  I/O. `SendToComputer` gives it the keys through USB.
- Host tests: `test_editor_agreement` compares the editor with a plain-string reference,
  `test_send_text` runs the loop of "Send to Computer", and `test_backup_queue` runs the rules
  of the backup. `make -C test run` runs 19 test programs with 444 tests.
- `make -C test benchmark` measures the editor and the view. The time of a row excludes the
  setup of the run. The section "First append" measures the first edit after a load or after
  one large edit: that edit makes the text cache of the editor grow and copies the text.
  `DOCS.MD` section 3.1.1 has the workloads, the numbers, and the rules to compare two runs.

### Fixed: the audit
Text and state:
- Each boot made an empty project. The device now opens the last project first.
- Power off did not save pending edits and skipped the unmount of the card.
- New Project discarded unsaved edits.
- USB storage mode: edits that the user made on the computer were overwritten. The device
  reads the open project again at the end of the mode.
- A failed save left a partial `autosave.tmp`. The recovery screen offered it. Now the
  screen offers only a complete file.
- Ctrl, Alt, and Meta typed a character into the document.
- A power loss during a write of a state file corrupted the file.
- A full SD card truncated the manuscript. The save checks each write and reports a failure.
- Archive left the editor on a folder that does not exist.
- Three manual saves with no edits erased the snapshot history.

Touch and display:
- Touch was wrong in the two landscape modes.
- The editor wrapped lines inside words.
- The Landscape and Landscape (inverted) settings were swapped.
- Twenty UI strings showed a placeholder box.
- Enter at the end of the document showed no new line.

Tasks:
- LVGL (Light and Versatile Graphics Library) calls ran on the send task.
- `ProjectLibrary` had no lock.
- Auto-sleep and the Sleep command did not check for unsaved edits or for a save in
  progress.
- The space-hold detector shared plain `bool` values between two tasks.
- `IOExpander::updateOutput` had no lock.
- The Wi-Fi name was written from two tasks.

Network and AI:
- HTTPS (Hypertext Transfer Protocol Secure) requests failed because no certificate
  authority was set.
- The AI settings screen rejected keys longer than 100 characters.
- A Wi-Fi scan disconnected the device and did not reconnect.
- A new AI request right after Cancel was dropped.
- The GitHub backup never ran: no code called `queueBackup()`.
- AI events were dropped when the queue of 16 events was full.

Editing and input:
- Up, Down, Page Up, and Page Down moved by paragraph, not by row.
- Editing worked by byte. It works by UTF-8 (Unicode Transformation Format, 8-bit)
  character.
- One undo did not revert the typing over a selection.
- Keys outside ASCII (American Standard Code for Information Interchange) were dead.
- Some French keys gave the wrong letter. The Croatian layout lacked two key swaps.
- A held key did not repeat.
- The low battery message showed again every 10 seconds. A failed I2C (Inter-Integrated
  Circuit) read gave a battery level of 0 %.

Speed and memory:
- The piece table never compacted. It compacts at 256 pieces.
- The undo stack had no limit. It keeps 5000 commands and 512 KiB of text at most.
- Each edit copied the full document more than one time.
- SD writes ran on the UI task.

Lower priority:
- The Back row of the Diagnostics screen had no click action.
- The Wi-Fi list showed a check mark for secure networks.
- The HUD (heads-up display) showed "Saved" while edits were unsaved.
- A format of the SD card kept the old library, session, and editor state.
- The reader of the edit journal was dead code. No code writes a journal.
- The version string was 0.1.0.
- A save during USB storage mode was reported as done.
- An export overwrote an export of the same second.
- The keyboard callback blocked the host task when the UI queue was full.
- The help text had a fixed width, which was wrong after an orientation change.
- Send to Computer dropped characters and showed “Done”. The last message now gives the count
  of the characters without a key. A send that stops gives the count of the characters that
  went out. An empty document shows a message.
- Send to Computer needed a reboot after USB storage mode.
- The `.env` file stayed on the card after the import, with the keys in plain text. After a
  complete import, the device asks: “Delete .env from the card?” **Delete** removes the file.
  The firmware never removes the file without this command.
- Dead code: `AudioFeedback`, `AudioManager::record`, `JournalWriter`, `app_queue.cpp`,
  `initDSI()`, `UndoStack::beginCompound`, `getKeyDisplayString`.

### Fixed: found during the pass
- `createProject` kept a pointer into a temporary `std::string` for the path of the
  snapshots folder.
- A log line of `archiveProject` printed a `std::string` with `%s`.
- USB storage mode freed the handle of the SD card.
- A failed start of USB storage mode left the keyboard stopped.
- The battery level was read one time at the start, and an I2C read ran for each HUD update.
- Text without a project was replaced when a project opened.
- A `switch` in the storage task fell through from Mount to Format.
- The AI "enabled" state was not saved.
- The cloud backup could not be turned on.
- The backup status callback changed the HUD from another task.
- The AI key and the GitHub token were written from another task without a lock.
- The buffer of the GitHub SHA (Secure Hash Algorithm) lookup was too small.
- The Wi-Fi screen showed "Disconnected" while it was connected.
- A failed Wi-Fi connect left "Connecting to..." with no message.
- The Magic Bar showed over other screens.
- The token dialog showed its error text only as a placeholder.
- The rows of the backup target were never checked.
- Dialogs did not stop clicks on the screen behind them.
- A toast took touches and could hide under a dialog.
- `WiFiManager::setStatusCallback` had no definition. A full build found it.
- The simulator build used the `sdkconfig` file of the device. The simulator then ran the
  device code, or the opposite.
- A new copy of the repository with a plain `idf.py build` got the default partition table
  of ESP-IDF (1 MB for the application). The application did not fit.
- The partition table of the simulator (`partitions_wokwi.csv`) had 2 MB for the
  application. The firmware was about 4.8 MB.
- A character outside ASCII (`š`, `é`, `€`) showed a box in the editor and in the screens. The
  fonts had only the characters of ASCII. Each font now has a fallback chain for the other
  Latin characters.
- Send to Computer and the export to the SD card did not save the open document first.
- An import of `.env` with one invalid key showed the message of a complete import, or
  “Couldn't read .env”.
- The touch drivers used a deprecated function of the touch component. A macro of the
  component caused five more warnings. The managed component `espp__display` set a compiler
  option that only C++ files know. It caused 47 warnings in the C files of the project. The
  root `CMakeLists.txt` keeps the option for C++ files. A full build of the device and of the
  simulator shows no warning.
- `CLAUDE.md` gave `idf.py --test-component all` as the command for the tests. `idf.py` of
  ESP-IDF v5.5 has no such option. The file now gives the CMake commands of the CI workflow.

### Added: Forgejo
- `tools/forgejo.py` opens issues and pull requests, lists them, and comments on Forgejo. The
  skills, the prompts, and the process documents name Forgejo. `DOCS.MD` section 3.10 has the
  rules of the host, the commands of the tool, and the loop of the issues.

### Added: the keyboard layout and the tests of the screens
- The keyboard layout is easy to reach. The menu has "Keyboard layout" after "Settings"; it
  opens Settings with the list of the layouts open. The list has US (English), UK (English),
  German (QWERTZ), French (AZERTY), and Croatian (QWERTZ). US is the default, and a test
  pins it.
- Settings → Keyboard layout: the row shows the name of the layout. Left and Right step
  through the layouts. Enter opens the list, which has up to nine rows: each layout is in
  view at each selection. On the touch screen, the list accepts the option that is in the
  middle when the finger goes up.
- The first-run screen has the row of the keyboard layout. Left and Right change the layout,
  and an arrow on each side of the name is a button for the touch screen. A long press on an
  arrow stays on the screen. The row fits at each scale of the interface.
- The diagnostics report has the line `Keyboard layout: <code> (<number>)`.
- `test_ui_screens` runs the tests of the screens on LVGL without a display
  (`make -C test ui`). A pointer stands in for the touch screen. The tests cover the keyboard
  layout, the Settings screen, the menu, the first-run screen, the strings, and the memory
  that the screens need from the pool of LVGL. `test/CMakeLists.txt` makes the test when
  LVGL is in the tree; the CI uses a checkout of the tag `v9.4.0`.
- The test of the configuration of LVGL in `test_ui_screens` compares `test/ui/lv_conf.h`
  with `sdkconfig.defaults`, and with `sdkconfig` and `build-wokwi/sdkconfig` when a build
  of the firmware made them. The CI has no build. The run of the mirror on `6acfddc` failed
  on that test, because it read the two files of the builds in each checkout.

### Removed: the reliability plan (docs/plans/remediation.md, step 10, part 1)
- Step 10 removes the code that no path of the firmware reaches. The linker map is the source
  of the inventory. `DOCS.MD` section 3.11 has each candidate with its decision: removed, in
  use by a planned step, or kept with a reason.
- The firmware no longer has `usbHidSendReport()`, `hide()` on 15 screens, the code of the
  ST7789 panel and the DSI code without the Board Support Package, the shake detector of the
  IMU, and the functions without a caller in the editor screen, the text view, the Settings
  screen, the power manager, the battery monitor, the Wi-Fi manager and its policy, the
  project library, the session state, the UTF-8 helpers, and the display fallback.
- `EditorCore::findNext()` and `findPrev()` are gone. The find bar uses `find()`, which gives
  each match.

### Changed: the reliability plan (docs/plans/remediation.md, step 10, part 1)
- `Battery::init()` runs one time at boot, in `PowerManager::init()`. Before, `app_main` ran
  it a second time.
- The Back key of the Settings screen calls `hide()`. The function `goBack()`, with its TODO
  for a return to the main settings, is gone.
- The simulator stops with an error when its panel and the display fallback both fail. Before,
  the UI tasks started without a display.
- `SPECS.md` describes the displays again. The device has the panel ST7123 through the Board
  Support Package of the Tab5, and the simulator has the panel ILI9341 over SPI.

### Added: the inventory of the unused code
- `tools/unused_code.py` lists the functions that the linker drops, per component, from
  `build/scribe.map` and from `build-wokwi/scribe.map`. The tests of the tool are in
  `tools/test_unused_code.py`. The CI runs them.
- Two tests of the screens cover the Back item of the Advanced settings, with the keys and
  with the touch screen.

### Removed: the embedded TrueType fonts (docs/plans/remediation.md, step 10, part 2)
- The binary no longer has the three TrueType files of `assets/fonts/` (Montserrat, DejaVu
  Sans, Ubuntu: 1,284,718 bytes). No code read them: TinyTTF was off since a store access
  fault in its font cache on the ESP32-P4. Each binary is 1,284,480 bytes smaller.
- `fonts.cpp` no longer has the TinyTTF path: `kEnableTinyTtf`, the font caches,
  `createTinyTtfFont()`, and `refreshUiFonts()`.
- The host tests of the screens no longer embed the TrueType files.

### Added: the tests of the diagnostics report
- `main/diagnostics_text.*` makes the text of the diagnostics report from facts
  (`DiagnosticsFacts`). `main/diagnostics_report.cpp` reads the facts on the device. The text
  of the report is the same as before.
- `test_diagnostics_report` compares the text with the text that the report had before the
  change. `make -C test run` has 20 test programs with 453 tests.

### Changed: the embedded TrueType fonts (docs/plans/remediation.md, step 10, part 2)
- `sdkconfig.defaults` sets `CONFIG_LV_USE_TINY_TTF` off. Delete the file `sdkconfig` after
  the update, as after each change of `sdkconfig.defaults`.
- The TrueType files stay in `assets/fonts/`: `tools/generate_editor_fonts.js` reads them.

### Changed: one reader for the facts of the diagnostics
- `readDeviceFacts()` (`components/scribe_services/diagnostics_facts.h`) reads the facts of the
  device for the Diagnostics screen and for the diagnostics report. Before, each had its own
  code for the chip, the memory, the card and the battery. The report is the same.
- `WiFiManager::getMacAddress()` gives the address that the worker task read at the start of the
  driver. Before, the call waited for the Wi-Fi chip on the task of the caller.
- The Diagnostics screen is in the tests of the screens: it shows the facts that the reader
  gives, and its row "Back" closes the screen with a touch, at each scale of the interface.

### Changed: the Diagnostics screen (docs/plans/remediation.md, step 10)
- The Diagnostics screen works with the keys. Up and Down (and Tab and Shift+Tab) move the
  selection through the rows. Enter selects the row: a row with a fact exports the diagnostics
  report, and "Back" closes the screen. Before, only a touch could reach the row "Back".
- The list is wider and taller. At the default scale of the interface it is now 560 by 600 px,
  before 380 by 350 px. The rows "Internal RAM" and "PSRAM" did not fit before.
- A touch on a row with a fact moves the selection there. A touch on "Back" closes the screen.
- The string `diagnostics.instruction` is now "Up/Down: Move  |  Enter: Select  |  Esc: Close".
  `SPECS.md` section 3.15 has the keys of the screen.
- The tests of the screens cover the selection with the keys, the touch, and the width of the
  text of each row at the scales 50 to 150 of the interface.

### Added: the new facts of the diagnostics (docs/plans/remediation.md, step 10, part 3)
- The diagnostics report and the Diagnostics screen show facts that the device could give but
  did not show: the state of the clock, the voltage of the battery, the addresses of the device
  in the network (in the report), the memory for direct memory access (DMA), the memory of LVGL,
  and the temperature of the chip. The screen shows the time in UTC.
- The line of the clock says "synchronized by a time server" or "not synchronized since the
  boot". A clock that no network set makes the connection to GitHub fail. The flag is true only
  after a time server set the clock in the session: after a boot, the board clock can have the
  correct time before that.
- The line of the voltage of the battery says "measured" or "estimate". The screen shows the
  voltage only when the monitor of the battery measures it.
- `readDeviceFacts()` reads all the facts in one call, for the screen and for the report.
  `isTimeSynced()` reads an atomic flag: the callback of the time server sets it on the task of
  the network.
- The row "LVGL" of the Diagnostics screen shows the memory that the screens use in the pool of
  LVGL (128 KiB). When the first number is small, a new screen cannot be made.
- `test_diagnostics_report` has 12 tests. One compares the complete text of a report where
  everything is on. `make -C test run` has 20 test programs with 458 tests.

### Removed: the lines without information (docs/plans/remediation.md, step 10, part 3)
- The lines "Speaker:" and "Microphones:" of the report are gone. The audio path opens when a
  sound plays, thus the two lines said nothing. The functions `AudioManager::hasSpeaker()`,
  `AudioManager::hasMicrophones()` and `soc_temperature::isAvailable()` are gone with them.
- The string `diagnostics.export` ("Export logs") is gone: no code used it.

### Fixed: the lists and the temporary buffer (docs/plans/remediation.md, step 10, part 4)
- The lists of the interface need no temporary buffer. The default theme of LVGL gives a list
  a clip at its rounded corners, and LVGL draws the top and the bottom of the list in a
  temporary buffer from the pool of LVGL. The buffer has `width * radius * 4` bytes: 12,000 to
  22,400 bytes for a list of Scribe at the default scale of the interface, and up to 47,200
  bytes for the widest list, at the scale 125. When the largest free block of the pool is
  smaller, LVGL gives no error and stops in an endless loop. The device then draws nothing
  more until a reset.
- `Theme::createList()` makes each list and removes the clip. No row of a list reaches a
  corner of its list, thus the clip removed no pixel of a row. Eight screens use the function:
  Menu, Projects, Export, Settings, Advanced, Diagnostics, Wi-Fi, and Storage. The lists keep
  their radius and their border. In 22 of the 27 images that the tests write, 20 to 425 pixels
  differ by one step of the 565 format: at the four corners of the border and in the text of a
  row that the bottom edge of the list cuts.
- The tests of the screens keep the property. `tearDown` fails a test when one of its draws
  asks LVGL for a temporary buffer. One test reads the sources of `scribe_ui`: no line outside
  the theme makes a list with `lv_list_create()` or sets a style that makes a temporary layer.
  One test reads the property on the six lists that the tests compile.
- The test of the pool makes all the screens that the tests compile, in three groups, and
  fails when a screen passes its limit. On the host the pointers have 64 bits: the screens
  together use 103,768 bytes there. `test/test_ui_screens.cpp` has 45 tests.

### Added: Shift+Page Up and Shift+Page Down
- The two keys extend the selection by a page in the editor. The page is the page of Page Up
  and Page Down: one screen of rows less one. `EditorCore::moveCursorPageSelect()` had no
  caller before. `SPECS.md` section 4.2 has the keys.

### Changed: the rows of the Diagnostics screen (docs/plans/remediation.md, step 10, part 6)
- Each row of the Diagnostics screen is a label with three styles that all the rows share
  (`Theme::createTextRow()`), not a button with an image and a label. The row has the look of a
  row of a list of LVGL: the padding, the line under the row, the color of a selection, and under
  a finger the darker colors and the growth to the sides of the list.
- The rows cost less memory in the pool of LVGL. On the host, 17 rows went from 13,544 bytes to
  5,312 bytes. The Diagnostics screen went from 16,128 bytes to 7,000 bytes in the test of the
  pool, and the screens together went from 103,768 bytes to 94,656 bytes.
- The text after an icon is one pixel more to the right than before at the default scale of the
  interface. The distance grows with the font at a larger scale.
- Three tests compare the image of a list with a text row and with a button row, measure the
  pool, and read the colors after a change of the theme. `test/test_ui_screens.cpp` has 48 tests.
  `make -C test run` has 20 test programs with 459 tests.

### Changed: the requests of the storage task (docs/plans/remediation.md, step 11, part 1)
- `main/storage_request.h` has the types of the requests of the storage task and the names of
  the numbers in the events of the results (`saveDoneSucceeded()`, `succeeded()`,
  `cardCheckResult()`, `autosaveDelayMs()`). Before, `app_main.cpp` had the types, and the UI
  task read each number without a name in its source. `EnvImportOutcome` and
  `envImportOutcomeOf()` are in `components/scribe_services/env_importer.h`. The behavior of
  the firmware does not change.
- `test_storage_request` keeps the definitions. `make -C test run` has 21 test programs with
  473 tests.

### Fixed: the message after USB drive mode without a ".env" file (docs/plans/remediation.md, step 11, part 2)
- When the card had no `.env` file, the device showed "Couldn't read .env" after each USB drive
  mode. `importEnvFile()` reports a missing file and a file that it could not read in the same
  way. `envImportOutcomeOf()` tells them apart by `error`. The toast is "No .env found"
  (`usb_storage.env_none`), a string that no code showed before.
- A `.env` file over 64 KiB gave "No supported keys in .env". The outcome is `Error` now, and
  the toast is "Couldn't read .env".
- `test_storage_request` has 16 tests. `make -C test run` has 21 test programs with 475
  tests. Check on the device: leave USB drive mode with no `.env` file on the card.

### Changed: the storage task has its own file (docs/plans/remediation.md, step 11, part 3)
- `main/storage_task.cpp` has the storage task, its queue, and the handlers of its requests.
  `main/storage_task.h` has `initStorageQueue()`, `queueStorageRequest()`, and
  `queueSimpleRequest()`. The code came from `app_main.cpp` without a change: a script
  compared the body of each function. `app_main.cpp` is 438 lines shorter.
- `main/app_event.cpp` has the functions that put an event in the queue of the UI task:
  `postEvent()`, `postWakeEvent()`, `postResultEvent()`, `postStringEvent()`, and
  `takeStringParam()`. Their declarations are in `main/app_event.h`.
- The log lines of the storage task have the tag `SCRIBE_STORAGE_TASK`, and the lines about
  a dropped event have `SCRIBE_EVENTS`. Before, the tag of both was `SCRIBE_MAIN`.

### Changed: the decision after a send to the computer (docs/plans/remediation.md, step 11, part 4)
- `components/scribe_export/send_outcome.h` has the rules of the Export screen after a send:
  `decideSendEnd()` says what the screen shows and which message comes with it, and
  `sendPercent()` gives the percent of the progress. Before, the rules were in the body of
  `UIApp::handleSendResult()`. The behavior of the firmware does not change.
- `test_send_text` has 9 tests for the rules. They came from the old code. `test_send_text`
  has 31 tests, and `make -C test run` has 21 test programs with 484 tests.

### Changed: the number and the time limit of an AI request (docs/plans/remediation.md, step 11, part 5)
- `components/scribe_services/ai_request.h` has the number of the AI request and the rule of
  its time limit (`ai_request::State`). Before, both were members of `UIApp`. The number is
  atomic: the task of the request reads it, and the UI task changes it.
- The rule of the limit had a defect. The start time 0 meant "no request runs". The time of the
  device starts at 0, thus a request that started in the first moments after a reset had no
  limit. The flag `running_` says now whether a request runs.
- `test_ai_request` has 20 tests: the number, the stale events after a cancel, the limit of two
  minutes, and what the Magic Bar sees. One test reads the number on a second thread while the
  first thread changes it.
- `test_ai_request` failed under load before `b6a7c45`. The test assumed that the new thread
  ran before the loop of the test. The test waits now for the first read of the thread.

### Fixed: the review of steps 1 to 9 (the commits on `main`, 2026-12-22)
Eight commits came from a review of the work on `main`: `84df253`, `f3a32c5`, `d6b49b3`,
`fb10fd8`, `634d8f0`, `08e77de`, `d3e0c1a`, and `efdd434`. The fixes have tests on the host
where the code can run there. Each change of the USB modes, of the screens, and of the
Bluetooth keyboard needs a check on the device.

- **The cloud backup** (`84df253`). The buffer of the base64 text was one byte too small.
  Thus every backup of the files of the repository failed from 766 bytes. `BackupQueue` rejects
  the ids "." and "..". "Sync now" does not mark the item that uploads. A failed upload for an
  old target does not give its wait and its conflict to a new target. `status()` says FAILED
  while a text waits for a new attempt after a failure. A read of the answer of GitHub that is
  interrupted gives `ESP_FAIL`. `test_backup_queue` has 55 tests.
- **Send to Computer** (`f3a32c5`). The device types the characters of each keyboard layout:
  US, UK, German, French, and Croatian. `codePointToHid()` and `findHidKeyForText()`
  (`components/scribe_input/keymap.h`) look for the key of the layout. `SendToComputer::start()`
  keeps the layout of the moment of the start. `utf8::charLengthAt()` rejects sequences that
  are too long, the surrogates of UTF-16, and code points over U+10FFFF. The keyboard host is
  on again after the return to the host mode. A send that ends well waits 200 ms before it
  releases the keys. `export_sd.cpp` reads the size of a file and makes a folder through the
  table of `file_io.h`. `test_send_text` has 33 tests.
- **The metadata files** (`d6b49b3`). A staged copy of a snapshot that cannot move stays for
  the next attempt. `readWholeFile()` checks the size that `fstat()` gives. The compare of two
  files and the check of a preview go through `TransferBudget`, in blocks of 512 bytes. `load()`
  returns `ESP_FAIL` when the file is missing with a `.old` or a `.tmp` file next to it, and
  when a damaged file cannot move aside. The recovery copies stay in both cases. The functions
  that use a project refuse a card that the firmware gave to a computer. The archive puts the
  folder and the entry back when the write of the list fails. `test_storage_metadata` has 48
  tests and `test_storage_recovery` has 54 tests.
- **The editor** (`fb10fd8`). An edit larger than `kMaxUndoableEditBytes` makes no copy for the
  undo: the history of the undo ends, and the editor reports it. `kMaxUnusedBytes` (1 MiB)
  bounds the unused bytes of the buffers on a large document. The move assignment of
  `SnapshotShare` releases the share of the old value. `posToX()` does not count a `\r` that
  the row does not show.
- **The services** (`634d8f0`). `ai_context.h` clamps a range that is past the end of the text.
  `importEnvFile()` reads a line character by character. It rejects a line with a NUL byte,
  and it reports a file that it cannot inspect or read. `WiFiManager::init()` removes the
  handler, the stack, and the interface when a step fails. `setEnabled()` keeps the old state
  when its message cannot go to the queue of the manager.
- **The keyboard** (`08e77de`). A cancel or a stop of a connection of the Bluetooth keyboard
  that fails resets the state of the connection. A USB keyboard host that does not start is not
  enabled. At the unplug of a USB keyboard, the keys that are down are released before the
  reset.
- **The screens** (`d3e0c1a`). `ScreenRecovery` adapts to the width and the height of the
  display. The Bluetooth screen comes only when the device has no keyboard. The warning of the
  HUD wraps, and its color is the color of a warning. The global keys do nothing on the
  recovery screen and during a decision. The decision to restore is not available when the
  editor has text that is not on the card. The exit of USB drive mode lets the device sleep
  again. A `.env` file that is missing gives `NotFound`, and the screen of Advanced comes back.
  The build for the simulator checks the value of `CONFIG_SCRIBE_WOKWI_SIM`.

### Added: the selection word by word (issue #29)
- Ctrl+Shift+Left and Ctrl+Shift+Right select the text word by word. The boundary is the
  boundary of Ctrl+Left and Ctrl+Right: the spaces after a word are a part of the selection.
  A held key repeats, and each repeat selects one more word.
- The Help screen lists the two shortcuts: "Ctrl+Left/Right - By word" and
  "Ctrl+Shift+Left/Right - Select words".
- `SPECS.md` section 4.2 has a paragraph on the repeat of a held key: the keys that repeat,
  the repeat with Shift and Ctrl, and the keys that do not repeat.
- Five tests: three in `test_editor_core`, one in `test_keybinding`, and one in
  `test_key_pipeline`. `make -C test run` has 22 test programs with 521 tests.
- Check on the device: Ctrl+Shift+Left and Ctrl+Shift+Right, and a held key that selects one
  word for each repeat.

### Removed: the strings without a reader
- `assets/strings/en.json` had the block `editor` twice. The loader keeps each child of a
  block, thus the device showed the correct text. The second block is now a part of the
  first block. A test of the screens refuses a key that appears twice.
- 14 strings had no reader in the firmware. They left `en.json` and `SPECS.md`:
  `common.off`, `hud.backup_conflict`, `settings.theme_light`, `settings.theme_dark`,
  `settings.orientation_restart`, `settings.font_small`, `settings.font_medium`,
  `settings.font_large`, `wifi.unavailable`, `ai.magic_bar_placeholder`,
  `ai.preview_title`, `storage.sd_missing_body`, `storage.sd_missing_action`, and
  `power.sleeping`. A test of the screens refuses a string without a reader.
- The file has 329 strings. No text on the device changes.
- `SPECS.md`: the HUD shows `Backup: synced ✓` after a conflict, and the screen Cloud backup
  shows the conflict. The spec said that the HUD shows `Backup: conflict`. The firmware never
  showed that text.
- Open work: `UIApp::init()` ignores the result of `WiFiManager::init()`. The device shows no
  message when the Wi-Fi stack does not start (`TODO.md`).
- `make -C test ui` has 50 tests.

### Changed: the facts of power, sleep, and wake (docs/plans/remediation.md, step 12)
- `DOCS.MD` 3.13 has the facts of the code for step 12: the sources that wake the device
  without input (the system tick, the task `lvgl`, the UI task, and the task of the IMU
  (Inertial Measurement Unit)), the sleep and the wake sources, the power off, the power of
  the Wi-Fi chip, the repeat of a held key, and the changes that the issues #33, #34, #36,
  #37, and #38 need.
- `TODO.md` has the table of the measurements with a USB-C power meter (issue #32) and the
  checks that need the device. `ISSUES.md` is an index of the issues with the next step of each
  open issue.
- Step 12 waits for the measurements on the device. The commit has no change of the code.

### Added: the checks of the configuration (docs/plans/remediation.md, step 13)
- `tools/check_sdkconfig.py` compares `sdkconfig` with the files of `SDKCONFIG_DEFAULTS`. The
  configuration runs it and stops with the values that differ. Before, an old `sdkconfig`
  stayed after `git pull`, and the firmware had values that the repository does not have. A
  file from January gives eight values. Delete `sdkconfig` and build again. The environment
  variable `SCRIBE_SKIP_SDKCONFIG_CHECK` turns the check off for one command.
- `docs/patches/managed-components.patch` has the four local patches of two managed
  components: `handle()` in `espp__i2c`, the class `I2c` of the old driver
  (`i2c_compat.hpp`), the two functions that give the panel of the display to esp_lvgl_port,
  and the clock of 73 MHz of the panel ST7123. The patches had no document before.
- `tools/check_managed_components.py` compares each file of `managed_components/` with the
  manifest of the registry and with the patch. The configuration runs it. Before, a restore
  of a component by the component manager put the component back without the patch, and the
  build stopped on a function that the firmware needs, with no cause. `DOCS.MD` section 3.14
  has the lines of the tool, the repair of each line, and the procedure after an update of a
  component.
- The CI runs `tools/check_managed_components.py` and the tests of the four tools in
  `tools/` (102 tests).
- `tools/forgejo.py` names the host in its message when a repository has no remote on the
  host. The message printed `{host}`. Its tests make an empty repository for the remote: the
  checkout of the test can have any remote.

### Removed: the tracked logs (docs/plans/remediation.md, step 13)
- The seven files `idf_*.log` at the root of the repository are not in the repository anymore.
  `.gitignore` has the rule `/idf_*.log`. A checkout that still has the files moves them out
  of the repository before `git pull` (`FLASH.md`).

### Changed: the facts of the repository (docs/plans/remediation.md, step 13)
- `DOCS.MD` 3.14 has the facts of step 13: the two checks, the four local patches and their
  users, the commands to make the patch again, the licenses of the components, and the flash
  map of the 92 generated font files (3,197,332 bytes of the 5,668,624 bytes of the
  application).
- `TODO.md` has the checks that need the device for this step and the questions for the
  owner: the demo folder of the Tab5, the line ends, the large font sizes, and the licenses.

### Fixed: the list of the font sizes (docs/plans/remediation.md, UX7)
- The list of Settings → Font size has the sizes of the generated fonts and no other size: 15
  sizes from 14 to 72 px today. Before, the list had each even number from 14 to 240 (114
  options), and most of them did nothing: a text showed in the nearest font.
- Left and Right on the row go from one size of the fonts to the next. Before, each step was
  2 px.
- A settings file of an older firmware can have a size that the fonts do not have, 100 for
  example. The device uses the nearest size of the fonts: the row, the list, the editor, and
  the report of the diagnostics say the same size. Before, the row said "100 px" and the editor
  showed 72 px.
- `test_fonts` proves that the three families have the same sizes from the smallest, and the
  tests of the screens prove the list, its start on the nearest size, and the steps.
  `make -C test run` has 22 test programs with 522 tests, and `make -C test ui` has 52 tests.
- **Check on the device:** the list has its rows on the first open, Left and Right go from one
  size to the next, and the editor shows each size (`TODO.md`, "Screens and strings").

### Verified: the tree without a device (2026-12-22)
- A clean clone builds the two targets with 0 warnings. `scribe.bin` is 5,668,624 bytes for the
  device and 5,552,784 bytes for the simulator. `DOCS.MD` section 3.14 has the table of the
  clone.
- `make -C test run` has 22 test programs with 522 tests. `make -C test ui` has 52 tests. The
  tests of the tools in `tools/` are 102 tests. The host tests with CMake pass 23 of 23.
- Each check that needs the device is in `TODO.md`. The sections 3.11 to 3.14 of `DOCS.MD`
  have the checks of their step.
- The steps of the workflow of the GitHub mirror pass in a clean clone of `e28779c`, without a
  build of the firmware: 23 tests with CMake, the tests of the tools, and the check of the
  managed components.
- The benchmark of the editor (`make -C test benchmark`) ran after the change of `EditorCore`
  (`fb10fd8`), with five matched runs of the sources before and after. The rows of typing are
  equal or faster. Two rows with copies of 4,000,000 bytes read slower on the host. The rows
  do the same work, and each row moves with a copy that `fb10fd8` removed. The time follows
  the count of the page faults of the host. `DOCS.MD` section 3.1.1 has the numbers and the
  commands to count the faults and the instructions.

### Fixed: the battery monitor of the M5Tab5 (issue #32)
- The firmware did not detect the monitor of the battery. The log said "INA226 not detected"
  on the device. The cause is the address: the firmware read 0x40, and the monitor is at 0x41
  on the M5Tab5. 0x40 is the ES7210, the converter of the microphones. `tab5_ina226.h` and
  `DEVICE-SPECS.md` have 0x41.
- `Ina226::init()` accepts the two identifiers of the die in the data sheet (0x2260 and
  0x2261). Before, it accepted 0x2260 only.
- `Battery::init()` waits 50 ms after the configuration of the monitor. The monitor averages
  16 pairs of one shunt conversion and one bus conversion, and the first complete value comes
  after 35.2 ms. Before, the wait was 30 ms.
- `Ina226::readCurrent()` reads the register of the shunt voltage and gives the current
  through the shunt. `Battery` keeps the current and the power of the battery
  (`getCurrent()`, `getPowerMw()`, `hasPowerValue()`).
- The Diagnostics screen and the diagnostics report have the line "Battery power: <power>,
  current <current>". Without a value from the monitor, the line is "Battery power: no
  value". The Diagnostics screen has 18 rows.
- `test_ina226` runs the driver of the monitor on a fake I2C bus (13 tests). The headers
  `test/host/driver/i2c_master.h` and `test/host/driver/gpio.h` stand in for the headers of
  ESP-IDF. `make -C test run` has 23 test programs with 536 tests.
- **Check on the device:** the monitor was never detected on the device, thus the code of the
  address has no run on it. The voltage and the percentage must be plausible, and the row
  "Battery power" must show a value (`TODO.md`, "The monitor of the battery").

### Fixed: the tasks of the USB keyboard host (issue #36)
- The task `kbd_host` ended at the first time-out of its wait. The defect came with the repeat
  of a held key (#29): a held key makes the wait 10 ms. On a USB keyboard, the first key that
  was down for more than 10 ms stopped each key until a restart. The Bluetooth keyboard does
  not use this task, and no device showed the defect.
- The task `kbd_host` never ends now. An error of the driver makes it wait one tick, and the
  log gets one warning for a series of errors.
- `stop()` did not end the tasks. The task `usb_lib` never ended, and the task `kbd_host` ended
  only when a report came. Each session of the device mode made two tasks more. `stop()` ends
  the task `usb_lib` now and waits up to one second for it.
- `start()` made two tasks when `init()` failed. `start()` gives `ESP_ERR_INVALID_STATE` now and
  makes no task.
- `stop()` closes the keyboard and sends the release of each key that is down. A mutex protects
  the pipeline of the keys between the task of the keyboard and the task that calls `stop()`.
- `test_keyboard_host` has 13 tests for the lifecycle: the start, the stop, a held key, an error
  of the driver, and a keyboard that connects or leaves. The test runs the two tasks step by
  step on stand-ins of FreeRTOS and of the USB host (`test/host/freertos/`, `test/host/usb/`,
  and `test/host/esp_timer.h`). The tests failed first on the old code (9 of 13). `make -C
  test run` has 24 test programs with 549 tests.
- **A limit that stays:** a keyboard with a boot interface gives no key for 5 s after it
  connects. The request for the boot protocol waits for a callback that runs on the task
  `kbd_host` itself, and the request for the idle rate is refused at once. The two requests
  came on 2026-01-28. The fix needs a device (`DOCS.MD` 3.13).
- **Check on the device:** no USB keyboard was on the device. Type, hold the arrow keys, and
  use the device mode five times (`TODO.md`, "The USB keyboard").

### Added: the option to stop the USB host in the sleep (issue #36)
- The option `CONFIG_SCRIBE_USB_OFF_IN_SLEEP` is off by default. The file `sdkconfig.usb-off`
  turns it on for a build with its own folder. With the option, `prepareForSleep()` stops the
  USB keyboard host and cuts the power of the USB-A port (`IOExpander::setUsb5VEnable(false)`).
  `resumeFromSleep()` gives the power back and starts the host.
- A USB keyboard that stays in the port connects again after the wake. Its keys are lost until
  the connection.
- A USB remote wakeup is not possible in ESP-IDF v5.5.2. `esp_sleep.h` has no USB wake source,
  and each light sleep stops the clock of the USB PHY or powers its domain down. The wake
  sources stay the power button and the touch panel.
- The USB host library and TinyUSB use the same controller and the same interrupt source on
  the ESP32-P4. The firmware stops the keyboard host before each session of the device mode.
  `DOCS.MD` section 3.13 has the fact now.
- Build the firmware of the measurement with
  `idf.py -B build-usb-off -D SDKCONFIG=build-usb-off/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.usb-off" build`.
  The build passes with 0 warnings. `scribe.bin` is 5,671,264 bytes.
- **Check on the device:** the option is compiled and not measured. The host and the USB-A
  port stay on in the sleep in the default firmware, thus the saving can come from the power
  of the port with a device in it. `TODO.md` has the procedure and the two rows of the table.

### Tests: the held keys that select and jump by word (issue #29)
- `test_keybinding` has one test more. A held Shift+Left, Shift+Up, Shift+Down, Ctrl+Right,
  Ctrl+Shift+Left, and Ctrl+Shift+Right follows the repeat. The tests before covered a held
  Shift+Right and a held Ctrl+Left. The behavior was right: the test pins it.
- `DOCS.MD` section 3.13 has a table that maps each line of the issue to its host tests. No
  host test runs a screen with a held key.
- `make -C test run` has 24 test programs with 550 tests.
- **Check on the device:** hold the keys on a USB keyboard and on a Bluetooth keyboard
  (`TODO.md`, "Keys and power" and "The USB keyboard").

### Added: Dim and Doze, the backlight without input (issue #38)
- The option `CONFIG_SCRIBE_DIM_DOZE` is off by default. The file `sdkconfig.dim-doze` turns
  it on for a build with its own folder. After one minute without input, the backlight goes to
  30 percent of the level of the user (5 percent at the least). After three minutes, the
  backlight is off: Doze. The device stays awake.
- A key gives the level of the user back, and the key acts normally. A touch in Doze only
  turns the backlight on: the object under the finger does not get the press, and the touch
  ends without a click.
- Dim and Doze follow the automatic sleep. They are on when that sleep is on and is not
  blocked.
- `BacklightPolicy` (`components/scribe_services/backlight_policy.*`) has the rule. It has no
  I/O. `test_backlight_policy` has 11 tests, and a test of the screens verifies the refusal of
  a touch. `make -C test run` builds 25 test programs with 561 tests.
- The default firmware does not contain the rule. Each write of the backlight in `ui_app.cpp`
  goes through `UIApp::writeBacklight()`.
- During a "Send to Computer", an export, or a format of the card, the backlight is at the level
  of the user, and it comes back at once when a key starts that work in Doze. The rule is the
  parameter `work_on_screen` of `BacklightPolicy::targetPercent()`. The first code of the
  option only kept the level during a send: a send that started in Doze ran with the screen
  off. A read of the diff before the merge found it. The test
  `test_work_on_the_screen_keeps_the_level_of_the_user` failed first ("Expected 50 Was 15").
- Build the firmware of the measurement with
  `idf.py -B build-dim-doze -D SDKCONFIG=build-dim-doze/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.dim-doze" build`.
  The build passes with 0 warnings. `scribe.bin` is 5,671,344 bytes. The default firmware is
  5,670,768 bytes and has no symbol of `BacklightPolicy`.
- **Check on the device:** the option is compiled and not measured. The times and the levels
  come from the design of 2026-12-20. `TODO.md` has the procedure, the checks, the two rows of
  the table, and the questions.

### Changed: the facts of the power management of ESP-IDF (issue #37)
- The issue asks for `CONFIG_PM_ENABLE`, the tickless idle, and the dynamic frequency
  scaling. The source of ESP-IDF v5.5.2 shows that these options change nothing while the
  display is on:
  - `esp_lcd_new_panel_dpi()` holds a lock `ESP_PM_CPU_FREQ_MAX` for the life of the panel.
    The CPU stays at 360 MHz.
  - `esp_lcd_new_dsi_bus()` holds a lock `ESP_PM_NO_LIGHT_SLEEP` for the life of the bus. No
    automatic light sleep is possible.
  - The tickless idle is `vApplicationSleep()`. It steps the tick only after a light sleep.
  - The scaling starts with a call of `esp_pm_configure()`. No code of the firmware calls it.
- The file `sdkconfig.pm` turns the three options on for a measurement with the meter. The
  firmware builds with 0 warnings and is 7,072 bytes larger than the default firmware.
- `power_manager.cpp` loses its two `TODO` lines on the CPU frequency. The default firmware
  does not change: `scribe.bin` is 5,670,768 bytes.
- `DOCS.MD` 3.13 has the subsection "The power management of ESP-IDF". `TODO.md` has the
  build command, the checks, the row of the table, and the questions for the owner. The
  decisions on #33, #34, and #37 are there too.

### Verified: the tree without a device (2026-12-23)
- A read of the full diff of the branch before the merge found a defect in the glue of Dim and
  Doze. A send that started in Doze ran with the screen off. The commit `3b41402` puts the rule
  in the policy, and a host test failed first.
- A second read found an older defect in the open of a USB keyboard with a boot interface:
  the keyboard gives no key for 5 s after it connects. The code does not change: the fix
  needs another task and a device. `DOCS.MD` 3.13 and `TODO.md` have the facts.
- A clean clone of `3b41402` builds the two targets with 0 compiler warnings. `scribe.bin` is
  5,670,768 bytes for the device and 5,554,912 bytes for the simulator. `DOCS.MD` section 3.14 has
  the table of the clone.
- The default firmware has no symbol of `BacklightPolicy`. The three builds for the measurement
  pass with 0 compiler warnings: `build-dim-doze` is 5,671,344 bytes, `build-usb-off` is 5,671,280
  bytes, and `build-pm` is 5,677,840 bytes.
- `make -C test run` has 25 test programs with 561 tests. `make -C test ui` has 53 tests. The
  tests of the tools in `tools/` are 102 tests. The host tests with CMake pass 26 of 26.
- The steps of the workflow of the GitHub mirror pass in a clean clone of `3b41402`, without a
  build of the firmware: 26 tests with CMake, the tests of the tools, and the check of the
  managed components.
- No device ran the firmware of this day. Each check that needs the device is in `TODO.md`.

## v0.2.0 - 2026-01-30
### Changed
- Tightened the automation workflow to require PRs to link issues and close them after merge.
