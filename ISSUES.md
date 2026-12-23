# Issues

The tracker on Forgejo is the source of truth: `https://git.aor.fyi/nibzard/scribe/issues`.
This file is an index. The states are of 2026-12-23. The format of a line is
`#<number> - <title> - <address on Forgejo> - <state>`.

## Open

- #29 - FEAT - Arrow key repeat + word skipping - https://git.aor.fyi/nibzard/scribe/issues/29 - The code is complete. `DOCS.MD` 3.13 has a table that maps each line of the issue to its host tests (the repeat of the held arrows with Shift and Ctrl, the movement by word, the selection by word, and the task of the USB keyboard). No host test runs a screen with a held key. Check the keys on the device (`TODO.md`, "Keys and power" and "The USB keyboard"), then close the issue.
- #32 - CHORE - Power measurement baseline with a USB-C power meter - https://git.aor.fyi/nibzard/scribe/issues/32 - The table of the measurements is in `TODO.md`. The Diagnostics screen shows the power and the current of the battery since 2026-12-23: the firmware read the monitor at 0x40, and it is at 0x41. The monitor needs a check on the device (`TODO.md`). The baseline needs the meter.
- #33 - FEAT - Event-driven UI loop: remove the 5 ms polling in ui_task, the LVGL tick, and kbd_host - https://git.aor.fyi/nibzard/scribe/issues/33 - The three changes of the title are in the code. The UI task blocks on its queue and gets a tick each 250 ms. The tick timer of the LVGL port has a period of one minute. The task `kbd_host` blocks in `hid_host_handle_events()`. The system tick and the `lvgl` task still cause about 150 wake-ups in a second without input (`DOCS.MD` 3.13). The `lvgl` task needs a change in esp_lvgl_port or in LVGL. The system tick stays while the display is on (#37). Measure first (#32). The decision is in `TODO.md`.
- #34 - FEAT - Power the Wi-Fi chip (C6) only when needed: Off/Auto modes and Sync now - https://git.aor.fyi/nibzard/scribe/issues/34 - Off, Auto, and "Sync now" are in the firmware (`DOCS.MD` 3.12). "Wi-Fi off" stops the Wi-Fi of the P4. The C6 chip keeps its power from the boot, because the Bluetooth keyboard needs it. A comment in `WiFiManager::powerOnModule()` says that the device aborts on the init of the transport of esp_hosted after a power cut (`DOCS.MD` 3.13). The decision is in `TODO.md`: close the issue, a build without the Bluetooth keyboard, or an update of esp_hosted.
- #36 - FEAT - Stop the USB host before sleep and restart it on wake; test USB remote wakeup - https://git.aor.fyi/nibzard/scribe/issues/36 - The code is complete behind the option `CONFIG_SCRIBE_USB_OFF_IN_SLEEP` (`sdkconfig.usb-off`, off by default): before a light sleep, the firmware stops the USB keyboard host and cuts the power of the USB-A port; at the wake, it gives the power back and starts the host. A USB remote wakeup is not possible in ESP-IDF v5.5.2: `esp_sleep.h` has no USB wake source. The firmware of the default build also fixes three defects of the tasks of the USB keyboard (`test_keyboard_host`, 13 tests). An older defect stays: a keyboard with a boot interface gives no key for 5 s after it connects (`DOCS.MD` 3.13). The option is compiled and not measured. The checks with a USB keyboard and the measurement are in `TODO.md`. The issue stays open until they pass on the device (`DOCS.MD` 3.13).
- #37 - FEAT - Enable CONFIG_PM_ENABLE with tickless idle and dynamic frequency scaling - https://git.aor.fyi/nibzard/scribe/issues/37 - `CONFIG_PM_ENABLE` is off. With it on, nothing changes on the M5Tab5 while the display is on (`DOCS.MD` 3.13). The driver of the display keeps the CPU at 360 MHz. It also blocks the automatic light sleep, and the tickless idle steps the tick only after a light sleep. The file `sdkconfig.pm` turns the three options on for a measurement with the meter. `power_manager.cpp` has no `TODO` line on the CPU frequency. The decision is in `TODO.md`.
- #38 - FEAT - Dim and Doze power levels - https://git.aor.fyi/nibzard/scribe/issues/38 - The code is complete behind the option `CONFIG_SCRIBE_DIM_DOZE` (`sdkconfig.dim-doze`, off by default): after one minute without input, the backlight goes to 30 percent of the level of the user, and after three minutes it is off. A key or a touch gives the level of the user back. The times and the levels come from the design of 2026-12-20. The rule and the refusal of a touch have host tests. `DOCS.MD` 3.13 has the facts. The measurement (#32), the checks on the device, and the questions are in `TODO.md`.

## Closed

#2, #3, #4, #5, #6, #7, #8, #9, #10, #11, #12, #13, #14, #15, #16, #22, #24, #28, #35, #39,
and #45. Each page is on Forgejo with the same number:
`https://git.aor.fyi/nibzard/scribe/issues/<number>`.

## Notes

- The bodies of #32, #33, #34, #36, #37, and #38 are wrong on the two hosts. Each body has the
  text of #39. The titles are right. Repair the bodies on Forgejo.
- An issue to file: a keyboard with a boot interface gives no key for 5 s after it connects.
  `DOCS.MD` 3.13 and `TODO.md` have the facts. The fix needs a device.
- The pull requests before 2026-12-20 are on GitHub only: `https://github.com/nibzard/scribe/pulls`.
  The new pull requests are on Forgejo.
- The pull requests of the open issues are merged. #42 makes the UI loop event-driven (#33).
  #44 shows the temperature of the SoC in Diagnostics (#32). #46 and #48 bring Off and Auto
  (#34).
