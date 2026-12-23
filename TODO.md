# TODO

The tracker on Forgejo is the source of the tasks: `https://git.aor.fyi/nibzard/scribe/issues`.
`ISSUES.md` is an index of the issues. This file has the work that has no issue: the checks
that need the device, the measurements, and the questions for the owner. Write the date and
the result next to a line when you do the check.

The firmware is from `main` after 2026-12-23. Each check names the result that the device must
show.

## Checks that need the device

### Keys and power (step 12, issue #29)

- [ ] Ctrl+Shift+Left and Ctrl+Shift+Right select word by word. A held key selects one word
  for each repeat.
- [ ] A held Shift+Right extends the selection. A held Ctrl+Left jumps from word to word.
  The repeat comes 0.5 s after the press, then each 35 ms. Try a USB keyboard and a Bluetooth
  keyboard.
- [ ] Menu → Sleep. The power button and a touch wake the device. A keyboard key does not wake
  it. The document is on the card after the wake.
- [ ] The power measurements in the table below.

### Screens and strings

- [ ] The five checks at the end of `DOCS.MD` section 3.12 (the card, the saves, USB drive
  mode, the power button, a manuscript of 1 MiB).
- [ ] The changes under "Unreleased" in `CHANGELOG.md` that need a check: the seven in the first
  paragraph of the section, and the entries with "check on the device".
- [ ] Settings → Diagnostics: the rows move with the keys and with touch. The row "LVGL" shows
  a number.
- [ ] Each screen with a list at the scale of the device, and at the scales 100 and 150.
- [ ] Settings → Font size: the list opens on the first open (the old note said "only a vertical
  line"). It has the sizes of the fonts only, 14 px to 72 px today. Left and Right on the row go
  from one size of the fonts to the next, and the editor shows each size. A settings file of an
  older firmware with another size (for example 100) shows the nearest size in the row.
- [ ] The box of the Esc menu: its height must be the height of its rows.
- [ ] The cursor of the editor stays on its character after a paragraph with many spaces and
  accented letters.
- [ ] The recovery screen: **Restore** and **Keep saved** with the keys and with touch, in the
  two orientations. Up, Down, and Tab change the choice, Enter runs it, and Esc keeps the
  text of the card.
- [ ] Wi-Fi: a scan shows the networks. A connection ends well. The status changes.
- [ ] The editor shows each letter of the five keyboard layouts (US, UK, German, French, and
  Croatian), at the smallest and the largest font size. `test_fonts` proves the files. The
  display proves the glyphs.
- [ ] The release scenario at the end of `docs/plans/remediation.md`: two projects on a spare
  card, an interrupted save, a reopen and a restore, an edit during an autosave, an export,
  USB drive mode, a disconnect of the Wi-Fi during a backup, sleep and wake, and a reboot.

### The table of the power measurements (issue #32)

Conditions for each row: the device on the battery, the brightness at 50, the same document
open, the same radio state, and a USB-C power meter between the charger and the device. A USB
cable to a computer changes the sleep: the device may not sleep.

| State | How to measure | Current (mA) | Time |
|-------|----------------|--------------|------|
| Boot | From the reset to the editor, the mean of 30 s | | |
| Editor without input | 1 min after the last key | | |
| Editor without input | 5 min after the last key, Auto-sleep Off | | |
| Editor in Dim | 2 min after the last key, the firmware of `sdkconfig.dim-doze` | | |
| Editor in Doze | 4 min after the last key, Auto-sleep at 5 min, the firmware of `sdkconfig.dim-doze` | | |
| Editor without input | The same as 1 min after the last key, the firmware of `sdkconfig.pm` (issue #37) | | |
| Typing | A sentence each 2 s, the mean of 1 min | | |
| Light sleep | 1 min after Menu → Sleep | | |
| Light sleep | The same, with a USB keyboard in the USB-A port | | |
| Light sleep | The same keyboard, the firmware of `sdkconfig.usb-off` | | |
| Wake | From the power button to the editor | | |
| Wi-Fi connected | 1 min with the Wi-Fi on and no transfer | | |
| Backup upload | One upload of 100 KiB | | |
| AI request | One request with an answer of 500 words | | |
| USB drive mode | 1 min with the cable in the computer | | |
| Send to Computer | One send of 10,000 characters | | |
| Power off | 1 min after Menu → Power off | | |

The firmware of `sdkconfig.usb-off` stops the USB keyboard host and cuts the power of the USB-A
port before the sleep (issue #36). Build it with
`idf.py -B build-usb-off -D SDKCONFIG=build-usb-off/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.usb-off" build`,
then flash it with `idf.py -B build-usb-off flash`. The default firmware comes back with
`idf.py flash`. With the firmware of `sdkconfig.usb-off`, do these checks:

- [ ] Put a USB keyboard in the port and use Menu → Sleep. The log says "Keyboard host
  stopped". Write here whether the keyboard loses its power, for example its light:
- [ ] Wake the device with the power button. The log says "Keyboard device opened" after the
  wake. Write here the time between the wake and that line:
- [ ] Type at once after the wake. Write here whether the first keys reach the editor or are
  lost until the keyboard connects again:
- [ ] The log has no line "The USB-A port keeps its power" and no line "The USB-A port has
  no power".
- [ ] Ten cycles of sleep and wake. The document, the keyboard, the touch, the display, the
  card, and the Wi-Fi work after each wake (step 12 of the plan).

### The monitor of the battery (issue #32)

Since 2026-12-23, the firmware reads the monitor at the address 0x41. Before, it read 0x40 and
the log said "INA226 not detected". No device was attached for a check. The voltage input of
the monitor gave no value on the device before, thus its reading is not known. Do these checks
before the measurements:

- [ ] The log has no line "INA226 not detected". The line "Battery monitor initialized" ends
  with "measured".
- [ ] On the battery, Settings → Diagnostics: the row "Battery" shows a voltage near 3.7 V for
  one cell and a percentage that changes slowly. A voltage near 0 V or a percentage that jumps
  means that the input of the monitor does not read the pack. Write the values here and stop:
  the code goes back to the estimate.
- [ ] The row "Battery power" shows a power and a current, and the report has the same line.
  The power changes with the brightness: close the screen, change the brightness, and open the
  screen again.
- [ ] With the cable in a charger, the current changes. Write here the sign of the current while
  the battery charges, and the sign while it discharges:

The monitor sits between the battery and the device. On USB, the power is the power that goes
to the battery or that comes from it, not the power of the device. Each row of the table needs
the device on the battery for this reason, and the USB-C power meter gives the power of the
device on USB.

### The USB keyboard (issues #29 and #36)

The owner uses a Bluetooth keyboard. The USB keyboard on the USB-A port had no run on the
device. Since 2026-12-23, the task of the USB keyboard does not end at a time-out, and `stop()`
ends the task of the library. The host tests run the tasks on stand-ins. Do these checks with
a USB keyboard on the USB-A port. Open the log with `idf.py monitor`:

- [ ] Type a sentence: each key gives its character. Before the fix, the first key that was
  down for more than 10 ms stopped each key until a restart.
- [ ] Put the keyboard in the port and type at once. A keyboard with a boot interface (most
  keyboards) gives no key for 5 s. The log has the line "Control Transfer Timeout", then
  the two warnings "Failed to set boot protocol" and "Failed to set idle", then "Keyboard
  device opened". After that, the keyboard must type (`DOCS.MD` 3.13, "The USB keyboard
  host"). Write here the model of the keyboard, the line "Keyboard device opened", and
  the time from the plug to the first character:
- [ ] Hold Left, Shift+Right, Ctrl+Left, and Shift+Down. The caret or the selection moves
  continuously: the first repeat comes 0.5 s after the press, then one repeat each 35 ms.
- [ ] Read the row "Internal RAM" on Settings → Diagnostics. Use **Send to Computer**
  five times and read the row again. The keyboard answers after each send. The free memory
  does not go down by about 7 KiB for each send.
- [ ] Use USB drive mode five times. The keyboard answers after each session. The log has one
  line "Keyboard host stopped" and one line "Keyboard host started" for each session, in
  that order.
- [ ] Start USB drive mode with the USB keyboard in the port, then end the mode. Write here
  whether the keyboard answers without a new plug:
- [ ] After a session of USB drive mode, put a device in the USB-A port. Write here whether
  the port works with a device:
- [ ] Take the keyboard out of the port while you type, then put it back. The log says "HID
  keyboard disconnected" and then "Keyboard device opened". The keyboard types without a
  restart.
- [ ] The log has no line "Keyboard host is not initialized" and no line "The HID driver
  gave an error" at the boot.

The option that stops the USB host in the light sleep has its own checks under the table of the
power measurements (`sdkconfig.usb-off`).

### Dim and Doze (issue #38)

The firmware of `sdkconfig.dim-doze` lowers the backlight without input: after one minute,
the backlight goes to 30 percent of the level of the user (5 percent at the least), and after
three minutes it is off (Doze). The device stays awake. Dim and Doze are on when the automatic
sleep is on. The times and the levels come from the design of 2026-12-20. Build the firmware
with `idf.py -B build-dim-doze -D SDKCONFIG=build-dim-doze/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.dim-doze" build`,
then flash it with `idf.py -B build-dim-doze flash`. The default firmware comes back with
`idf.py flash`. With the firmware of `sdkconfig.dim-doze`, do these checks:

- [ ] Wait one minute without input: the backlight goes down. Wait until the third
  minute: the backlight goes off. Write here the time of each change:
- [ ] Press a key in Doze. The backlight comes back at once, and the key goes into the
  document. Write here the time from the key to the light:
- [ ] Touch the screen in Doze. The backlight comes back, and the touch does nothing: a
  button under the finger does not run, and a row of a list is not accepted.
- [ ] Touch the screen in Dim. The touch is a normal touch.
- [ ] Set Auto-sleep to Off and wait five minutes. The backlight does not change.
- [ ] Start USB drive mode and wait five minutes. The backlight does not change.
- [ ] Use Menu → Sleep, then wake the device. The backlight is at the level of the settings.
- [ ] Set the brightness to 3. After one minute, the backlight stays at that level.
- [ ] Start **Send to Computer** and leave the device. The backlight stays on during the send.
- [ ] Open **Send to Computer** and stop at its instructions. Wait for Doze, then press
  Enter. The backlight comes back at once, and the progress is on the screen.
- [ ] Open **Format SD** with a spare card. Wait for Doze at the final check, then press
  Enter. The backlight comes back at once, and the message of the format stays on the
  screen.
- [ ] Ten cycles of Dim, Doze, and a key. The document, the keyboard, the touch, the display,
  the card, and the Wi-Fi work after each cycle (step 12 of the plan).
- [ ] The two rows of the table above.

### The power management of ESP-IDF (issue #37)

The file `sdkconfig.pm` turns on `CONFIG_PM_ENABLE`, `CONFIG_PM_DFS_INIT_AUTO`, and
`CONFIG_FREERTOS_USE_TICKLESS_IDLE`. The source of ESP-IDF v5.5.2 shows that these options
change nothing on the M5Tab5 while the display is on (`DOCS.MD` 3.13). The measurement is
there to confirm it with the meter. Build the firmware with
`idf.py -B build-pm -D SDKCONFIG=build-pm/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.pm" build`,
then flash it with `idf.py -B build-pm flash`. The default firmware comes back with `idf.py
flash`. With the firmware of `sdkconfig.pm`, do these checks:

- [ ] The log of the boot has a line "Frequency switching config". The line ends with "Light
  sleep: DISABLED". Write here the line:
- [ ] The row "Editor without input" of the table above: the current is the current of the
  default firmware. A difference means that the display does not hold the lock. Write here the
  two currents and stop:
- [ ] Type a sentence and hold Left. Each key and each repeat answer as with the default
  firmware. The first key after a minute without input is not slow.
- [ ] Touch the screen after a minute without input. The touch answers at once.
- [ ] Use Menu → Sleep, then wake the device with the power button and with a touch. The
  document, the keyboard, the touch, the display, the card, and the Wi-Fi work after each wake
  (step 12 of the plan).
- [ ] Let the automatic sleep start. The document is on the card after the wake.

## Open work without an issue

Each line has the file or the document with the details.

- **The card.** The device does not see that a card leaves. The next save or the check after a
  sleep mounts the card again. An autosave that fails retries each second while the card
  refuses the write (`DOCS.MD` 3.12).
- **A large manuscript.** The UI task reads the manuscript at the open. The device does not
  answer the keys during the read (`DOCS.MD` 3.12, check 5).
- **The settings at a power off.** A failed write of the settings at a power off loses the
  change (`flushSettings()` in `ui_app.cpp`).
- **The storage screen.** `StorageManager::writeReadTest()` calls the C library directly, and
  a short write leaves a partial `.rw_test` file. `StorageManager` has no host test.
- **The `.env` import.** `importEnvFile()` reports a missing file and an unreadable file in the
  same way. `env_importer.cpp` does not compile on the host.
- **The start of the Wi-Fi manager.** `UIApp::init()` ignores the result of `WiFiManager::init()`
  (`ui_app.cpp`). The device shows no message when the Wi-Fi stack does not start.
- **The CMake tests on the device.** The branch of `test/CMakeLists.txt` for ESP-IDF lists only
  the tests through `test_keybinding`.
- **The configuration of LVGL in the CI.** The CI has no build of the firmware, thus its test of
  `test/ui/lv_conf.h` compares the memory limit of `sdkconfig.defaults` only. A tree with a build
  compares 26 lines of each file of a build (`DOCS.MD`, "Tests of the screens").
- **The save logic.** The decisions are in `main/save_coordinator.h` with tests. The glue on the
  UI task stays in `app_main.cpp`. `export_in_progress_` is shared by the export to the card and
  Send to Computer.
- **The sleep during a send.** Only USB drive mode blocks the automatic sleep (`setSleepBlocked`).
  A "Send to Computer" that lasts longer than the time of the automatic sleep does not block it.
  The device can sleep during the send.
- **The open of a USB keyboard.** A keyboard with a boot interface gives no key for 5 s
  after it connects. The request for the boot protocol waits for a callback that runs on
  the same task, and the request for the idle rate is refused at once. The task `kbd_host`
  gives no key and no repeat in that time. The fix needs another task for the open and one
  owner for the handle of the device, as in the example of ESP-IDF. The change needs a
  device (`DOCS.MD` 3.13, "The USB keyboard host").
- **The audio.** `AudioManager` has no caller.
- **The reset reason.** No code of the firmware records `esp_reset_reason()`.
- **The task watchdog.** `CONFIG_ESP_TASK_WDT_PANIC` is off.
- **The clock.** `rtc_ready` in `rtc_time.cpp` is a plain `bool` that the network task writes.
  `isTimeSynced()` is true only after a time server sets the clock in the session.
- **The LVGL memory.** The pool of the device is 128 KiB. LVGL stops in an endless loop when
  its largest free block is smaller than a temporary layer of a draw (`DOCS.MD` 3.11). Each row
  of `lv_list_add_button()` costs about 800 bytes on the host, and a text row about 310.
- **The theme dracula.** The color of the selection is the color of the background of a list.
- **The row of the theme.** The swatches take clicks that do nothing.
- **`app_main.cpp`.** The file includes `<memory>` twice, and `rtc_time.h` seems unused.

## Questions for the owner

- **A serif font.** Issue #5 is closed, but the three families are sans-serif: Montserrat,
  DejaVu Sans, and Ubuntu. A serif family needs a new set of generated fonts.
- **The way out with touch.** Help and the close of some screens need a key today: Help ("Press
  Esc to close"), the Menu, Projects, New Project, USB storage, and the first-run screen. A
  user with touch only cannot leave them. A read of the six screens on 2026-12-22 confirms it:
  Help, Projects, New Project, and USB storage have no click handler; the Menu has one on each
  item; the first-run screen has two, on the arrows of the layout. Each screen needs a row or a
  button that runs the function of Esc, with a string in `en.json` and a test of the touch.
- **"Projects" and the model of the projects.** The menu entry is "Projects". The archive of a
  project is Ctrl+D, Delete, or Cmd/Win+D with a confirmation. The device never deletes a
  manuscript. The plan has rename, duplicate, and restore in UX6. The model of projects and
  notes is an open question.
- **The toast after USB drive mode.** The toast "No .env found" comes after each USB drive
  mode without a `.env` file on the card. The message is right. A user who never uses `.env`
  sees it each time. Keep it, or show it only when the card had a file?
- **The loop of the Windows machine.** `loop.ps1`, `.PROMPT.md`, `.FLASH.md`, and `.MERGE.md`
  are the documented automation of the Windows machine (`DOCS.MD` section 3.10). The flash
  step builds the checkout as it is: it does not pull. Pull, then start the loop.
- **`M5Tab5-UserDemo/`.** The folder has the sample and demo code of the M5Stack Tab5 (459
  files, 22 MB). The build does not read it. Keep it in the repository as a reference, or
  move it out?
- **The line ends.** The repository has no `.gitattributes`. 55 tracked files have CRLF line
  ends, and the other files have LF. A file `.gitattributes` with `* text=auto` gives the
  same line ends to each checkout. The change touches many files. Add it?
- **The large font sizes.** The sizes 56, 64, and 72 cost 1,361,347 bytes of flash together:
  43 percent of the fonts and 24 percent of the application (`DOCS.MD` 3.14). Keep them, or
  stop the font size at 48?
- **The licenses of the components.** The 20 components of espp state `license: MIT` in
  `idf_component.yml` and have no license text in their folder. A release of the firmware
  needs the license texts and the names of the authors. Add a file with the notices?
- **`REMEDIATION_PLAN.md`.** It is a link to `docs/plans/remediation.md`. Keep the link, or use
  the path in the documents?
- **The CI.** The workflow fetches ESP-IDF v5.5.1. The development machine has v5.5.2. The
  workflow uses `actions/checkout@v4`, which runs on Node.js 20. GitHub starts it with Node.js
  24. Each run of the mirror prints a warning (three runs read on 2026-12-22). Move to the
  version of the action for Node.js 24?
- **The release.** The changes under "Unreleased" in `CHANGELOG.md` wait for the checks on the
  device. `PROJECT_VER` is 0.2.0.
- **Dim and Doze (issue #38).** The times (1 minute and 3 minutes) and the levels (30
  percent with 5 percent at the least, then off) come from the design of 2026-12-20. No
  measurement confirms them. Keep them, or change them after the table has the numbers?
  Three questions follow.
  - Must the first key in Doze only turn the screen on? The code puts the key into the
    document, and a user who types without looking loses no text.
  - Must Doze also put the panel of the display to sleep? On the Tab5, the driver changes
    one GPIO only. The framebuffer may be lost, and the wake may be slow.
  - Is Dim useful with the automatic sleep at 5 minutes? Doze then lasts 2 minutes.
- **A screen that changes without input.** Dim and Doze count the input of the user only.
  An answer of the AI that arrives after one minute makes the screen dim while the user
  reads. Keep it, or must a change of the screen count as activity? At the end of a send
  or of a format that lasts more than three minutes, the backlight goes off at once. Must
  the end of that work count as an input?
- **The power management of ESP-IDF (issue #37).** The display keeps the CPU at 360 MHz
  and blocks the automatic light sleep while the device is on. `CONFIG_PM_ENABLE` and
  the tickless idle save nothing. Close the issue, or open an issue for a design that
  stops the display in Doze? In that design, Doze deletes the panel and the bus of the
  display, and an input creates them again. The screen comes back after each Doze. The
  design needs the device.
- **The wake-ups without input (issue #33).** The three changes of the title of the
  issue are in the code. The system tick (100 wake-ups in a second) and the `lvgl` task
  (about 50) stay. The system tick stays as long as the display is on. The `lvgl` task
  needs a change in esp_lvgl_port or in LVGL: a refresh of the display after a change,
  not on a period. Close the issue after the measurement (#32), or open an issue for
  the `lvgl` task?
- **The power of the Wi-Fi chip (issue #34).** The chip has power from the boot because
  the Bluetooth keyboard needs it. "Wi-Fi off" stops the Wi-Fi of the P4 only. A comment in
  `powerOnModule()` says that the device aborts on the init of the transport after a power
  cut. Three answers are possible: close the issue; a build without the Bluetooth keyboard
  for a user with a USB keyboard; or an update of esp_hosted with a clean stop and restart.
  The update needs the device.

## The old entries of this file

The file had these entries before 2026-12-22. Each one has its state.

- Cursor drifts left from typed text. **Needs a check on the device** (above). The editor
  measures the text with the real fonts now.
- The recovery dialog: the buttons do nothing. **Needs a check on the device.** The screen is
  `screen_recovery.cpp`: two buttons with click handlers, and the keys Up, Down, Tab, Enter,
  and Esc.
- Wi-Fi: no scan, no connection. **Needs a check on the device.** The Wi-Fi screen has a scan,
  a list of networks, a password form, and the status.
- The keyboard layout cycles through 4 options. **Done.** The menu has "Keyboard layout" with
  five layouts: US, UK, German, French, and Croatian. US is the default.
- The box of the Esc menu is taller than its rows. **Needs a check on the device** (above).
- The font size picker shows a vertical line at the first open. **Needs a check on the device**
  (above).
- The font size picker has 114 options. **Done.** The list has the sizes of the generated fonts
  only, 15 sizes from 14 to 72 px today. Left and Right on the row go from one of these sizes to
  the next. A stored size that the fonts do not have shows as the nearest size.
- The font size stops at 24 to 28 px. **Done, with a limit.** The editor has fonts in 15 sizes
  from 14 to 72 px in three families. The largest size is the end of the list.
- The "Saved" toast shows a box. **Done.** The text is `hud.saved`: "Saved".
- Margins with 3 sizes. **Done.** Settings → Margins: Small, Medium, Large.
- "Switch project" is "Projects". **Done.** The key is `menu.switch_project`. A hard delete is
  not a feature: see the questions.
- The model of projects and notes. **Open.** See the questions.
- The Croatian keyboard. **Done.** The layout is in the menu and in the settings. The fonts have
  the Croatian letters.
- The brightness in the settings and with a shortcut. **Done.** Settings → Brightness, and
  Ctrl+Shift+Up and Ctrl+Shift+Down.
