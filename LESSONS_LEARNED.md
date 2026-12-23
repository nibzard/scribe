# Lessons Learned (Scribe on M5Stack Tab5)

## Hardware + BSP
- Target board is M5Stack Tab5 (ESP32-P4 + ESP32-C6 module). Core resources: 16 MB Flash, 32 MB PSRAM.
- Display is a 5-inch 1280x720 IPS TFT driven over MIPI-DSI (Tab5 uses ST7123 integrated display/touch driver). Touch controller is GT911 over I2C.
- Audio path uses ES8388 + ES7210; camera is SC2356 over MIPI-CSI; BMI270 IMU; power via MP4560 + IP2326; RTC RX8130CE.
- BSP component in use: espp/m5stack-tab5 (v1.0.32). It centralizes display, touch, audio, camera, sensors, power, etc.

## Build Environment / Workflow
- ESP-IDF is installed at `C:\esp\v5.5.2\esp-idf`.
- Use the Python env under `C:\Users\korisnik\.espressif\python_env\idf5.5_py3.11_env\Scripts\python.exe` and `tools\activate.py` to export env vars before running `idf.py`.
- PowerShell pattern that consistently works:

```powershell
$python="C:\Users\korisnik\.espressif\python_env\idf5.5_py3.11_env\Scripts\python.exe"
$idf_path="C:\esp\v5.5.2\esp-idf"
$idf_exports=& $python "$idf_path\tools\activate.py" --export
. $idf_exports
idf.py build
```

- Alternate PowerShell pattern (also works on this machine) using `export.ps1`:

```powershell
$env:IDF_PATH="C:\esp\v5.5.2\esp-idf"
$env:PATH="C:\Users\korisnik\.espressif\python_env\idf5.5_py3.11_env\Scripts;$env:PATH"
& "$env:IDF_PATH\export.ps1"
idf.py -p COM5 build flash
```

## Flashing + Monitor
- Use `idf.py flash monitor` from the repo root.
- COM5 has been the correct port for the device here.
- If the flash fails with a port lock, close any other serial monitors, IDEs, or processes that are holding COM5.
- If the old binary is still running, verify the new build actually flashed by checking the monitor log (boot log will show app SHA) and comparing with the new build output.
- To find and free a stuck COM port on Windows, list processes with `Get-CimInstance Win32_Process | Where-Object { $_.CommandLine -match 'COM5' }` and terminate the stale `esp_idf_monitor`/`idf.py` python processes; then replug the device.

## Logging / Debugging Practices
- If `idf.py monitor` does not show logs, use a direct Python serial read (toggle DTR/RTS once) to capture the boot log and confirm runtime behavior.
- A store access fault inside LVGL drawing (`lv_memset` / `lv_draw_sw_fill`) often indicates a null draw buffer pointer. Added logging around `lv_display_get_buf_active()` helps confirm buffer pointer and size.
- For UI sizing issues, ensure LVGL objects have their layout updated before querying sizes; clamp viewports to valid positive sizes.
- If storage is not mounted, avoid auto-creating projects and handle `mkdir` / `fopen` errors explicitly; fail gracefully instead of crashing.

## Device Bring-up Notes
- Tab5 BSP and Scribe both need I2C. The BSP uses the new I2C driver. Share the same I2C bus by adopting the BSP bus handle rather than re-initializing I2C.
- Audio I2C must be on I2C0 to match the shared bus.
- Main task stack was increased to 8192 to avoid early stack issues.

## Useful Checks When Screen Is Black
- Confirm the new binary is running (boot log + app SHA).
- Verify LVGL draw buffer is non-null and has reasonable size.
- If still black, temporarily bypass DSI init to isolate display vs. app issues.

## Display Driver + LVGL Port Integration
- M5 notes that the Tab5 screen driver changed to ST7123 (from ILI9881C) starting Oct 14, 2025. Check the rear label to confirm the panel/driver and match the init sequence accordingly.
- ST7123 is an integrated display/touch driver over MIPI-DSI on Tab5; keep DSI init aligned with the BSP for this panel.
- When using `esp_lvgl_port` with DSI: software rotation (`sw_rotate=1`) allocates an extra rotation buffer; if internal RAM is tight, `lvgl_port_add_disp_dsi` can fail with "Not enough memory for LVGL buffer (rotation buffer) allocation!" (this matches current crash logs).
- DSI underrun errors like "can't fetch data from external memory fast enough" can happen when LVGL draw buffers live in PSRAM; prefer internal DMA-capable RAM for DSI buffers when possible.
- Long-term direction: use `esp_lvgl_port` + BSP DSI handles, but avoid software rotation unless you can afford the extra buffer; rely on hardware rotation in `esp_lcd` instead.

## Session Notes (2026-01-28)
- Confirmed Tab5 panel/driver is ST7123 (MIPI-DSI).
- DSI stability: reducing DPI clock from 100 to 70 MHz in the BSP (`managed_components/espp__m5stack-tab5/src/video.cpp`) eliminated underrun/blank-screen behavior on this unit.
- LVGL + DSI buffers: stable config uses a small DMA-capable internal buffer (width * 50 lines), `sw_rotate=1`, `double_buffer=false`, and no PSRAM for the draw buffer.
- Rotation handling: IMU orientation mapping was inverted on this device; swap portrait/landscape mapping and re-evaluate periodically (250 ms) to get correct physical rotation.
- Never revert auto-rotation to `abs_x > abs_y => LANDSCAPE`. That mapping is wrong on this unit; keep the swapped mapping.
- UI strings: embed `assets/strings/en.json` via CMake `EMBED_TXTFILES` as a fallback so the UI has strings even if SD is missing.
- SD card: FATFS long file names must be enabled (LFN heap + max 255) or writes like `library.json` fail with `EINVAL`.
- SD card formatting: exFAT cards will not mount (ESP-IDF FATFS expects FAT12/16/32). A 32GB card should be formatted as FAT32 for saves to work.
- Storage: call a shared `ensureDirectories()` before saving; log `errno` + `strerror` for `mkdir`/`fopen` to pinpoint failures quickly.
- Port lock: COM5 is frequently locked by lingering `idf.py monitor`; close it or kill the process before flashing.
- Boot log capture: when `idf.py monitor` is stuck, a minimal pyserial reader that toggles RTS once can capture the boot log reliably.
- ST7123 touch: reset timing matters. Using ~100 ms low/high on the touch reset line (GPIO 23 via IO expander) makes the 0x55 probe succeed; short 5 ms pulses failed. Avoid `esp_lcd_touch_exit_sleep` for ST7123 (not supported).
- USB keyboard (host): requires adding `espressif/usb_host_hid` (>=1.0.3) and using its HID host callbacks; `usb_host_install` + `usb_host_lib_handle_events` must run. Do not include TinyUSB HID headers in the same translation unit as `usb/hid_host.h` to avoid `hid_report_type_t` conflicts.
- USB keyboard debug: log HID VID/PID + subclass/proto on connect, accept HID keyboards even if not Boot subclass, and warn once on short (<8-byte) reports; handle `USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS/ALL_FREE` in the USB host event loop.
- Menu navigation: HID arrow keys require mapping usages 0x4F-0x52 (right/left/down/up) plus home/end/page/insert; without this, ESC works but arrows don't. Menu list items also need LVGL click handlers on list buttons; otherwise touch taps on menu items do nothing.
- UI ghosting lines: avoid semi-transparent screen backgrounds (for menu/new-project/dialog screens). Use `LV_OPA_COVER` unless LVGL screen transparency is explicitly enabled; otherwise faint horizontal banding can appear on Tab5.
- Theme settings now use `theme_id` with a registry of named themes (Scribe, Dracula, Catppuccin, Solarized); settings load migrates legacy `dark_theme` to the closest match.
- Default theme is Dracula, backlight defaults to 50%, and editor font sizing uses pixel sizes (14-240 in 2px steps). Correction of 2026-12-22: the list of the setting has the sizes of the generated fonts, 14 to 72 px, and a step goes from one size to the next.
- Fonts/UI scale: editor fonts now use embedded TTFs via LVGL TinyTTF (Montserrat/DejaVu/Ubuntu) with sizes 14-240px; UI scale is user-configurable (50-150%) and most UI layout uses `Theme::scalePx` for consistent scaling. Correction of 2026-12-22: TinyTTF is off. The firmware has generated fonts in 15 sizes from 14 to 72 px in the three families.
- If TinyTTF is disabled (`CONFIG_LV_USE_TINY_TTF` off), font sizes beyond the built-in Montserrat range collapse and checkmark glyphs render as tofu; enable TinyTTF to restore large sizes and glyph coverage. Correction of 2026-12-22: the generated fonts cover each size of the list.
- TextView is a custom draw widget and does not honor LVGL padding automatically; margins must be applied as explicit content insets.
- Storage UX: after SD format, the UI must show explicit progress + completion and then verify mount + do a quick write/read test; showing "SD card ready" without validation can still leave saves failing.
- SD format flow should be modal (disable inputs) and must allow ESC/Back once finished or failed; otherwise users can get stuck in the storage screen.
- exFAT cards still fail to save after format unless formatted as FAT32; mount success alone is not enough - use a write test to confirm FATFS is actually usable.

- USB MSC mode: suspend storage writes, unmount /sdcard, then start TinyUSB MSC with the SD card handle; on USB detach, stop MSC, remount, and restart the keyboard host. Import .env from /sdcard/Scribe/.env after remount without modifying the file.
- LVGL TinyTTF: on ESP32-P4 we hit a repeatable Store access fault in `lv_tlsf_free` during font cache eviction (backtrace via `TextView::setFont` -> `lv_text_get_next_line` -> `lv_cache`). Temporary workaround: disable TinyTTF usage in `components/scribe_ui/theme/fonts.cpp` (`kEnableTinyTtf=false`) to fall back to built-in fonts and avoid the cache path. Long-term: investigate TinyTTF/LVGL cache corruption on P4 and re-enable once stable.
- Long-term font path: precompile editor fonts with the font generator (defaults: sizes 14,16,18,20,22,24,28,32,36,40,44,48,56,64,72; ASCII range 0x20-0x7F) which outputs to `components/scribe_ui/theme/generated` and is picked up by `components/scribe_ui/CMakeLists.txt`. Editor font selection now snaps to nearest precompiled size; UI continues using built-in LVGL Montserrat. Since December 2026 the generator is `tools/generate_editor_fonts.js` (`tools/generate_editor_fonts.ps1` calls it), and it also makes the Latin fonts. See the notes of 2026-12-19.
- Text rendering: LVGL draw tasks outlive the draw callback. When TextView uses snapshot mode, don't pass temporary `std::string` buffers to `lv_draw_label`; text must stay valid until the draw task runs. Fix was to cache full snapshot text in `TextView::snapshot_text_cache_` and draw using stable pointers into it (avoids invisible text when typing).
- Font compression: `lv_font_conv` outputs compressed bitmaps by default (`bitmap_format=LV_FONT_FMT_TXT_COMPRESSED`), but LVGL only renders those if `CONFIG_LV_USE_FONT_COMPRESSED=y`. If text is invisible with precompiled fonts, either enable that config or regenerate fonts with `--no-compress`. Since December 2026 the ASCII fonts are plain and the Latin fonts are compressed; `sdkconfig.defaults` sets `CONFIG_LV_USE_FONT_COMPRESSED=y`.

## Session Notes (2026-01-29)
- LVGL spinner API in current lvgl uses `lv_spinner_create(parent)` then `lv_spinner_set_anim_params()`; the older 3-arg create call fails to compile.
- Some builds reject designated initializers for heap-allocated structs with non-trivial members; use default construction + assignments for `StorageRequest` to avoid type conversion errors.
- Settings picker lists (font size/font family/etc.) can render as a 1px line on first open if the roller size is computed from a zero-width overlay; size the roller from computed overlay dims and update layout after unhide (see `screen_settings.cpp`).
- If picker overlays still show a vertical line on first open, move the overlay to foreground and invalidate/update layout for both overlay and roller right after unhide to force a redraw.
- Settings list rebuilds (e.g., after auto-sleep change) can reset scroll; call `lv_obj_scroll_to_view_recursive` for the selected row after updating selection to keep items visible in landscape.
- Typewriter/Centered mode needs overscroll padding to keep the active line centered near the document end; allow scroll past content height by ~half the viewport (and optional negative scroll for top padding).


## Session Notes (2026-12-19)
Context: a code audit with a fix pass on Linux (ESP-IDF v5.5.2). The device was not on this
machine, so the checks were the device build, the simulator build, and the host tests.
- An existing `sdkconfig` file wins over every file in `SDKCONFIG_DEFAULTS`. ESP-IDF loads
  the defaults files first and then merges the existing file. A change in a defaults file
  has no effect until `sdkconfig` is deleted. kconfgen shows the order in its output:
  "Loading defaults file ..." comes before the load of the existing file.
- Give the simulator its own configuration file: `-D SDKCONFIG=build-wokwi/sdkconfig`. A
  build directory keeps the `-D` values of its first configuration in `CMakeCache.txt`.
  Without a separate file, one `sdkconfig` serves the device and the simulator, and the
  second build runs the code of the other variant.
- Put the partition table in `sdkconfig.defaults`, not only in `sdkconfig`. `sdkconfig` is
  not in git, thus a new copy of the repository has no table and gets the default table.
- Do not set `CONFIG_PARTITION_TABLE_FILENAME` in a defaults file. It is the name of the
  generated output file. Set `CONFIG_PARTITION_TABLE_CUSTOM_FILENAME` to the source file.
- `idf.py` has no `-j` option. Use `CMAKE_BUILD_PARALLEL_LEVEL=4 idf.py build` on a machine
  with little memory. On Windows PowerShell, use `$env:CMAKE_BUILD_PARALLEL_LEVEL=4`.
- An incremental build can miss a function that has no definition. A full build of a new
  tree found `WiFiManager::setStatusCallback` without a definition. Run a full build before
  a commit when headers changed: delete the build directory, or use a new `-B` directory.
- A LVGL call in a callback of another task breaks the rule of one LVGL task. A callback
  from the send task, the Wi-Fi manager, or the backup must post an event or use
  `UIApp::runOnUi`. Look at each `std::function` that a service stores: who calls it?
- A dialog needs a full-screen layer. Without the layer, a click goes through the dialog to
  the screen behind it. Use `UiDialog::createOverlay` (`scribe_ui/ui_dialog.h`).
- A fix that removes a file of the user needs the command of the user. Ask with
  `ConfirmDialog`: Cancel has the focus when the dialog opens. Give the result of a file
  operation through an event from the storage task, not from the dialog.
- `make -C test run` runs the host tests in seconds. Add a test for each rule of the editor
  and of the keyboard that this pass changed. The CI (continuous integration) workflow
  builds the same tests with CMake: add a new test to `test/Makefile` and to
  `test/CMakeLists.txt`.
- A host test that reads files of the repository needs the path of the root when it compiles.
  The working directory of a test changes: `make` runs it in `test/`, and ctest runs it in the
  build directory. `test_fonts.cpp` gets the path from `SCRIBE_ROOT` (`test/Makefile` sets it
  with `$(abspath ..)`, `test/CMakeLists.txt` with `target_compile_definitions`).
- `idf.py` of ESP-IDF v5.5.2 has no option `--test-component`, and no function
  `idf_component_test` is defined. The first branch of `test/CMakeLists.txt` is never used.
  The host tests run with `make -C test run`, or with CMake and ctest as the CI workflow does.
- A font with the characters of ASCII only shows a box for `š`, `é`, or `€`. Give each font a
  fallback chain (`lv_font_t::fallback`): the Latin font of the same family at the nearest
  size, then the Latin font of DejaVu Sans. LVGL puts a glyph of a fallback on the baseline of
  the font of the label (`lv_draw_label.c`), thus the height of the line does not change. The
  line height of the fallback font has no part in it.
- `assets/fonts/montserrat.ttf` is the same weight as the Montserrat font that LVGL builds in
  (Medium): the glyph descriptors of all ASCII glyphs are equal from 14 px to 48 px. Thus the
  Latin fonts of Montserrat agree with the fonts of the user interface.
- 47 Latin fonts without compression add about 4.9 MB to the binary; with compression
  (`CONFIG_LV_USE_FONT_COMPRESSED=y`) they add about 2.0 MB. The application has 12 MB.
- `components/scribe_ui/CMakeLists.txt` collects `theme/generated/*.c` with a glob that has no
  `CONFIGURE_DEPENDS`. After you add a font file, run `idf.py reconfigure`. Without it, the
  linker reports that the new font has no definition.
- A check on the host needs no device: compile the LVGL sources of `managed_components` with
  `-DLV_CONF_SKIP -include build/config/sdkconfig.h`, then link the real `fonts.cpp` and the
  generated fonts. A check of the fallback chain ran 26,969 assertions: each font has each
  character, an accented letter sits on the baseline of its letter, and the bitmaps that LVGL
  decompresses are equal to the bitmaps of a plain font.
- `lv_font_get_glyph_bitmap()` returns the `lv_draw_buf_t`. The pixels are in `draw_buf->data`.
- g++ gives a global name of C++ that starts with `_` an internal linkage. Compile a stub of
  `_binary_*_start` and `_binary_*_end` as C, or the linker does not find the stub.
- A script must not delete its old output before it computed the new one. The font generator
  stopped with "b is not iterable" after it deleted 94 files. It now writes to a temporary
  directory and replaces the old files at the end.
- The managed component `espp__display` adds `-Wno-deprecated-enum-enum-conversion` to each
  target that uses it. The option caused 47 warnings in the C files of the project. The root
  `CMakeLists.txt` keeps it for C++ files only (a generator expression).
- Open questions: the Wokwi simulator was not run here (`wokwi-cli` is not installed), and
  the flash size of the ESP32-P4 board in Wokwi without `flashSize` was not verified. The
  fallback chain of the fonts was not seen on the display of a device. The three TTF files
  (about 886 KB) stay in the binary while `kEnableTinyTtf` is false in `fonts.cpp`; they become
  dead weight when TinyTTF is enabled again.
  Research notes: `/notes/2026-12-19-scribe-sdkconfig-precedence.md`,
  `/notes/2026-12-19-scribe-font-fallback.md`.

## Session Notes (2026-12-20) - Device and battery heat (analysis only, no code changed)
- `CONFIG_PM_ENABLE` is not set. The ESP32-P4 stays at 360 MHz and PSRAM at 200 MHz all the
  time. There is no DFS and no automatic light sleep. Light sleep only happens when the
  auto-sleep timer runs out.
- `ui_task` (`main/app_main.cpp`) wakes every 5 ms (`xQueueReceive(..., pdMS_TO_TICKS(5))`).
  `lvgl_tick_task` (`ui_app.cpp`) also wakes every 5 ms. That is about 400 wakeups/s, and it
  would also block DFS and light sleep if PM were turned on.
- `AudioManager::init` turns on the speaker amp (`setSpeakerEnable(true)`), enables both I2S
  channels at 48 kHz and opens the ES8388 and ES7210 for the whole runtime, even when nothing
  plays.
- The ESP32-C6 (Wi-Fi over esp_hosted) stays powered even when Wi-Fi is off in Settings.
- `PowerManager::resumeFromSleep` sets the backlight to 50%, then the wake callback
  (`UIApp::init` in `ui_app.cpp`) sets `settings_.brightness`, so the user sees the saved
  value. There is no brightness bug. Several items are still TODO: stop USB host, lower CPU
  frequency.
- The MIPI-DSI panel always refreshes from the PSRAM framebuffer. This load cannot be avoided.
- The INA226 is not detected (log), so current draw cannot be measured and the battery
  percentage is estimated. If the battery gets hot while USB-C is connected, the main cause
  is the IP2326 charging the 2S pack while the device also runs.
- Correction: `lvgl_tick_task` runs only in the simulator. On the device, esp_lvgl_port runs its
  own LVGL task and a 5 ms tick timer (`ESP_LVGL_PORT_INIT_CONFIG`, `timer_period_ms = 5`).
- `WiFiManager::init` powers the C6 (`setWlanPower(true)`) and calls `esp_wifi_init` at boot,
  even when `wifi_enabled` is false (the default). `esp_hosted_deinit` exists, so a full power
  cut of the C6 is possible.
- Nothing plays a sound. Only `app_main` and diagnostics use `AudioManager`. The IMU polls at
  20 Hz, but the UI reads the orientation only every 250 ms.
- LVGL 9 pauses its redraw timer when no area is invalid (`lv_refr.c`). The idle wakeups at
  about 550/s come from the port tick (200/s), the 5 ms timeout of `ui_task` (200/s), the
  three 10 ms timeouts of the `kbd_host` loop (`keyboard_host.cpp`, about 100/s), the indev
  read timer (33 ms, with an I2C read each time), and the IMU poll (20 Hz). The editor caret
  does not blink and the HUD has no clock; neither is a wakeup source.
- The failure branch of `UIApp::init` (DSI init failed) is not safe on the device:
  `lvgl_port_init` has already started the port task and timer, the branch calls `lv_init()`
  again, and `ui_task` and the port task then both call `lv_timer_handler()` with no lock.
- Design note: `/notes/2026-12-20-scribe-power-management-design.md`.
- Issues (2026-12-20): #39 boot loop, #32 measurement baseline, #33 event-driven UI loop,
  #34 C6 power and Wi-Fi modes, #35 audio and IMU, #36 USB host and sleep, #37 PM and DFS,
  #38 Dim and Doze, #45 internal DMA heap.

## Session Notes (2026-12-20, device session on the M5Tab5)
- The boot loop (#39) was a **brownout at the first full-screen render**, not software:
  `E BOD: Brownout detector was triggered`, `rst:0x3 (SW_SYS_RESET)` about 40 ms after
  `Starting SNTP`. The USB cable could not supply the peak. A different cable fixed it.
  `CONFIG_BROWNOUT_DET_LVL=7` is the IDF default and correct. PR #41 hardens the real
  display-init failure path.
- **Internal DMA heap is nearly exhausted (#45).** Measured with
  `heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)`: 4.5 KB before Wi-Fi
  connects, **1.1 KB free (largest block 672 B) with Wi-Fi connected**, 1.9 KB stopped. The
  P4 has 356 KiB of internal RAM; the LVGL draw buffer and the `sw_rotate` buffer take 256
  KiB. This is the cause of the old rotation-buffer OOM and of
  `assert failed: sdio_rx_get_buffer` after `esp_dma_capable_malloc: Not enough heap`.
- **A power cut of the C6 is not possible with esp_hosted as pinned (PR #46, draft).** After
  `setWlanPower(false)` and back on, the transport never logs `Received INIT event`; its
  first SDIO write times out and the driver resets the host on purpose
  (`H_SDIO_DRV: Unrecoverable host sdio state, reset host mcu`). `esp_hosted_deinit()` +
  `esp_hosted_init()` is not a clean cycle either: the re-init skips the config and the
  SDMMC host and aborts on a null callback. esp_hosted starts itself in a C constructor.
- `esp_netif_init()` must run at boot, not with the Wi-Fi chip: SNTP starts in `ui_task`
  before the first Wi-Fi start, and lwIP then asserts `tcpip_callback (Invalid mbox)`.
- A Wi-Fi start costs about 2.3 s (`esp_wifi_init` over the RPC, not the chip boot: the
  C6 reports `Received INIT event` about 1.3 s after power). The start and the stop belong
  on the Wi-Fi worker task, never on `ui_task`.
- The device had a factory leftover network in NVS (`M5Stack-Production`) and scanned for
  it every 6-10 s (`Disconnected, reason 201`). A one-shot build that calls
  `WiFiManager::connect()` writes the real network to NVS; `esp_wifi_set_config` keeps it
  through a reflash.
- Nothing in the app ever calls `AudioManager::play()`. The boot click was the power-on pop
  of the speaker amp. PR #43 opens the audio path only for a sound. The shake detector has
  no registered callback.
- P4 die temperature at idle: 37.5 to 38.5 C, the same with the C6 on or off. The C6 does
  not heat the P4. The heat the user feels is elsewhere: backlight, linear regulators, or
  the charger with no cell. The die sensor is `esp_driver_tsens` (`TEMPERATURE_SENSOR_
  CONFIG_DEFAULT(-10, 80)`, `temperature_sensor_enable`), range table in
  `components/soc/esp32p4/temperature_sensor_periph.c`. PR #44 shows it in diagnostics.
- Another driver installs the GPIO ISR service at boot. A second `gpio_install_isr_service`
  logs an error on every boot; add the touch handler with `gpio_isr_handler_add` directly
  (PR #42).
- Device procedure: the console is `/dev/cu.usbmodem1101` (USB serial/JTAG). Capture with
  pyserial from `~/.espressif/python_env/idf5.5_py3.15_env` (read for N seconds to a
  file); `esptool.py --chip esp32p4 --after hard_reset read_mac` resets the device, then
  the capture starts at the bootloader. The device has one USB-C port: no keyboard while
  the console is attached.

### 2026-12-20 — MX Mechanical Mini probe
- The keyboard advertises as `MX MCHNCL` with appearance 961 and service 0x1812.
  With `CONFIG_BT_NIMBLE_HOST_ALLOW_CONNECT_WITH_SCAN` disabled, cancel discovery
  before connecting. Otherwise NimBLE returns `BLE_HS_EBUSY` and the probe can
  exhaust all four attempts in one scan. Restart discovery after a failed start.
- Use a write command for a Protocol Mode characteristic advertising Write Without
  Response. Waiting for a write response there skips the switch to boot mode.
- On hardware the first connection completed in 110 ms. Overlapping service and
  characteristic discovery produced status 10. The eight-second pairing callback
  triggered a stack protection fault. Initiate security on the NimBLE task and wait
  for encryption before running service, battery and HID discovery in sequence.
- With a 10 KiB NimBLE stack, a 512-byte internal allocation threshold and Wi-Fi
  allocation in PSRAM, free internal memory after sync rose from 16,831 to 21,883
  bytes. This leaves limited headroom for SDIO.
- One reboot after a stack fault logged an invalid cache sync address, SDMMC 0x102
  and a failed library.json.tmp write before BLE init. The next boot after flashing
  had no such error. The source of the invalid buffer remains unconfirmed.
- Retest passed on the MX Mechanical Mini. Pairing status 0, encryption on, no bond.
  Protocol Mode handle 62 has properties 0x06. Boot input handle 35 delivered six
  8-byte reports during the three-key test. The client received no SUBSCRIBE event,
  so use the first input notification to confirm the subscription. The final address
  byte changed between attempts. Match the advertised name for this test only.

### 2026-12-20 — Bluetooth keyboard service
- ESP-Hosted 1.4 supplies ble_transport_ll_init but no ble_transport_ll_deinit.
  The service provides a weak no-op for the missing hook. NimBLE still frees
  the host buffers. The shared SDIO link remains available to Wi-Fi.
- On Tab5, ten start, active scan and stop cycles each ended with 31,741,100
  bytes free. The temporary boot test was removed. The MX Mechanical Mini
  completed encrypted bonding and subscribed to input handle 35.
- Repeated taps on changing rows could restart scanning or remove a bond.
  Keep Back and Manage fixed below the results, debounce taps and confirm
  both Turn off and Forget. Return after successful manual pairing. The keyboard can now be set up from
  touch alone. A user with Bluetooth enabled and no saved keyboard gets the
  setup screen on a normal boot.

## Session Notes (2026-12-20) - Storage regression harness and the safety chain

Branch `feat/storage-fault-injection`, steps 1 to 7 and the UX1 slice of `docs/plans/remediation.md`.

- **Compile production code on the host before writing a test.** The first host build of
  `scribe_storage` found two bugs by warning alone: `archiveProject` printed a `std::string`
  with `%s` (it "worked" on the device by the accident of the libstdc++ SSO layout) and
  `createProject` kept a pointer into a temporary `std::string`. The `format(printf)` attribute
  on the log shim checks every production log line on the host.
- **The storage code calls libc through one table** (`file_io.h`). Every new file function in
  the storage code must go through it, or the host card cannot make it fail and a test gives a
  false pass.
- **A power cut is not a failed call.** A hook that returns an error lets the production code
  run its cleanup; a hook that throws stops the code where a crash stops it. The card needs
  both: `failCall` for the protocol, `powerCut` for the restart tests.
- **Path matching by substring counts calls across names.** `settings.json` is inside
  `settings.json.old`, and `moveFileOverwrite` unlinks a stale `.old` before it moves the old
  file. A fault with occurrence N must be written against the call it means; the journal
  (`calls()`) is the way to check, not the trace in your head.
- **cJSON prints a tab between a key and its value.** Compare JSON with the whitespace removed.
- **The firmware has no C++ exceptions** (`-fno-exceptions -fno-rtti`, `-std=gnu++2b`). A size
  limit that is inside the memory budget is the only guard before `std::string::resize`; a
  `try/catch` does not compile for the target.
- **LVGL 9 names**: `LV_LABEL_LONG_MODE_DOTS`, `lv_obj_remove_local_style_prop` to give a label
  back to the theme.
- **The save logic of app_main is pure logic now** (`main/save_coordinator.h`). A change to
  what happens after a save, or to a command that waits for a save, starts in
  `test_save_coordinator.cpp`.

### 2026-12-20 — Recovery and save completion

- A pre-completion dirty flag includes the snapshot being acknowledged. Pass the live editor revision and compare after recording success.
- A repeated Restore could move the newly restored manuscript away. Serialize decisions and verify the candidate against the immutable preview before moving anything. A failed read must never become an empty draft.
- Identical autosaves skipped the prompt but blocked writes. Require a complete size and byte comparison before removing a duplicate. Inject short reads and failed promotion, then retry and compare both files.

### Tab5 manuscript and recovery checks, 2026-12-20

A 4 MiB save could trip the watchdog. Yielding every 128 KiB allowed a save with a live snapshot in 12.29 s and a read in 4.05 s with 10,419,060 bytes minimum free PSRAM. LVGL EXPAND measured through the terminating NUL. Use text_local for individual lines and refresh the view at startup. A first-character replacement including layout fell from 212,688 to 1,189 µs in a single debug probe, excluding paint. Synthetic recovery and reboot checks passed on a disposable card. Repeat with physical input and power cuts before release. Restore production firmware after using the temporary benchmark.

## Session Notes (2026-12-21) - Steps 8 and 9: snapshots, Send to Computer, cloud backup

Step 8 is the commit `23297f4` on `fix/remediation-steps-8-9`. Step 9 is in the commits after
it on the same branch. The numbers are in `DOCS.MD` section 3.1.1 and in
`/notes/2026-12-21-scribe-remediation-steps-8-9.md`.

- **`use_count()` is not a synchronization point.** The storage task put a snapshot away on
  its own thread. The UI task read the count and appended to the add buffer. The count of
  `shared_ptr` is atomic, but its read does not bring the reads of the buffer of one task
  before the append of the other task. ThreadSanitizer reported the race in 10 of 10 runs. The
  fix is a count for each buffer: release on each decrement, acquire on the read.
- **Put the order on the atomic operations, not on a fence.** An `atomic_thread_fence` gave a
  warning from GCC under `-fsanitize=thread`, and ThreadSanitizer still reported the race.
  ThreadSanitizer does not model the fence. The sanitizer needs `setarch x86_64 -R` on this
  machine.
- **A wrong memory order is invisible without a race detector.** `test_piece_table` kills 8 of
  the 14 mutants of the share count. The three mutants of the memory order stay alive under
  it, and only the agreement test under ThreadSanitizer kills them. Run the mutants of a
  synchronization change under the sanitizer too.
- **A mutation check needs a test for each special member.** The mutants of the move
  constructor and of an assignment stayed alive at first, because no test moved a snapshot or
  put one away with an assignment. Add a test for each constructor, each assignment and the
  destructor before you count the mutants.
- **A loop with no I/O gets a host test.** `sendText()` gets its keys through `SendSink`.
  `BackupQueue` gets the time, the state of the network, and the result of each upload from
  outside. The two classes have 22 tests and 50 tests. A mutation check kills 25 of 27 mutants
  of the loop and 102 of 103 mutants of the queue. The mutants that live change no behavior
  that a test can show.
- **A fake must be able to fail exactly one call.** The loop of Send to Computer stops at the
  first key that fails. With a fake that failed each key, the mutant that goes on after the
  failure stayed alive. `fail_at_call` on the fake made the test find it.
- **A hex escape takes the hex digits that follow it.** `"c\x01d\x7F"` holds the byte 0x1D,
  because `d` is a hex digit. Split the literal: `"c\x01" "d\x7F"`. The symptom was a wrong
  text and a wrong count of keys.
- **A flag that means "until nothing is due" outlives its purpose.** One flag of the backup
  queue for "Sync now" stayed set after the queue was empty. The next text then went up
  without its quiet period. Put the mark on the item (`Item::sync_now`) and remove it when
  the upload starts.
- **The hash and the length must come from the text that went up.** The queue compared the
  hash of the item with the hash of the last upload, and the item can hold newer text. An
  edit of the same length during an upload, then a failure, made the newer text count as "on
  GitHub". Remember the hash and the length of the text that went up. Compare the length
  with the hash: `"sqmcqq"` (6 bytes) and `"jkbgq"` (5 bytes) give the same hash.
- **An agreement test needs the steps of the product.** A sweep with more seeds and more steps
  than the committed test found two errors in the test and none in the editor. Undo-all and
  then redo-all replays the undone commands too, thus the final text is the text after the
  last redoable command. A move by rows on a stale view (the test skipped the update of the
  view) stopped inside a UTF-8 character. A reference also needs a direct comparison of its
  state, such as `goal_x_`.
- **A test must not pin a defect.** A test that expects the defective result makes the defect
  a feature. Only a test with `test_known_gap_` in its name may hold a defect until its step
  of the plan lands.
- **Code that no build of the CI holds stops building.** `23297f4` deleted the copy operations
  of `PieceTable`. `make -C test benchmark` did not build after that commit, and nobody saw
  it: `run` and the CI do not build the benchmark. Build each program of `test/` in the CI,
  or run the benchmark after each change to `EditorCore`.
- **A move assignment of a `std::string` from a short string keeps the buffer of the target.**
  The old benchmark wrote `editor = EditorCore()` and then `load()`. libstdc++ kept the text
  cache and its capacity. The "fresh" editor had room, and the first edit did not grow the
  cache. A real fresh editor has no room, because `load()` gives the cache the exact size of
  the text. The difference was 51 µs against 28 µs for the long word. Make the setup of a
  benchmark do the work of the product path, and measure a one-time cost in a section of its
  own.
- **The first run of a new program is slower.** One row gave 57 µs, 114 µs and 334 µs on a
  cold core. After one warm-up run it gave 27 µs, 29 µs and 126 µs. Warm up, pin the program
  to one core, put the variants one after another, and repeat each variant.
- **The placement of the code moves the time of a tight loop by more than 10 %.** The editor
  sources of `main` gave 2,722–2,734 µs for "view, append, 1,000-character paragraph" in one
  build of the program and 2,389–2,395 µs in a second build. The second build had one counter
  more in a function that the timed region does not call. `valgrind --tool=callgrind`
  counted the same instructions for `main` and for `23297f4` on six workloads (4,682,446,381
  and 4,682,444,051). Count the instructions before you read a difference under 15 % as a
  change of speed.
- **A number needs its method and its commit.** The first table in `DOCS.MD` mixed five runs
  on one core with one run on a free core, said "range of 5 runs", and had a cell with the
  minimum of a run and not its median. The column "After step 8" held numbers of the tree of
  `main`. Then `48875c3` gave the speed of the long words, not step 8. Write the program, the
  commits, the core, the count of runs, and median or minimum with each table. Compare the
  blob hashes of the sources before you give a speed to a commit.
- **A size of a workload can hit the limit of another structure.** "The first append after
  4,000,000 bytes in edits of 100 bytes" cost 42 µs. The same with edits of 1,000 bytes cost
  0 µs. Push 40,001 was the edit at which the undo stack discards its oldest half. Replay the
  count with the real class before you choose a size, and write in the program why a size is
  what it is.
- **One script, one output path.** A loop of 100 runs used the binary of the last mutant that
  a script built, because both wrote `agree-tsan`. The result was "100 of 100 runs report a
  race" for the fixed code. Give each build of a script its own file.
- **Another session can commit the tree under you.** Another session committed step 8 as
  `23297f4` while this session held the next units in the same tree. Read `git log` and `git
  status` again before a patch plan, and leave no red phase in the tree.
- **Extraction before the fix makes the fix small.** The rules of the backup moved into
  `BackupQueue` without a change of behavior first. Then each of the five fixes changed a few
  lines, and each one came with a red test.
- **Read the lines with a minus sign of a diff of the documentation.** An edit of
  `CHANGELOG.md` put a new block in the place of two entries of step 7. The added lines read
  well, and the loss was visible only in the lines that the diff against `HEAD` removes. Run
  `git diff -U0 HEAD -- <file> | grep '^-'` before the end of a session, and add blocks to a
  changelog without a removal.

## Session Notes (2026-12-22) - Forgejo, the keyboard layout, and the work without a device

The work of this session is on the branch that holds the commits of this file. The checks that
need the device are in `docs/plans/remediation.md` and in `/notes/`.

- **A document that two files share has one source.** `REMEDIATION_PLAN.md` at the root is a
  symlink to `docs/plans/remediation.md` in git. Tools that do not read symlinks (a checkout
  on Windows, some editors) see a text file of one line. Read `git ls-files -s` before you
  replace a file at the root that looks like a stale copy.
- **A generated header must be a prerequisite of each object that reads it.** `lvgl.h` reads
  `lv_version.h`. Only the objects of LVGL had that header as a prerequisite in
  `test/Makefile`. With a checkout of the sources, `ui_test_support.o` failed. Put the
  prerequisite on each object, or on the pattern rule that makes them.
- **`find` does not follow a symlink; CMake `file(GLOB_RECURSE)` does.** The Makefile found
  no source of LVGL in a directory that is a symlink, and the link failed with undefined
  symbols. Test a build file with a real directory too.
- **A rule can disappear from a Makefile and stay in `.PHONY`.** An edit removed the `run`
  rule. `make run` then printed "Nothing to be done for 'run'" and returned 0, which looks
  like a pass. Run `make -n <target>` after an edit of a Makefile, and let a script count the
  lines "== <test>" of the output.
- **A screen that opens the menu on a long press must know its buttons.** The first-run screen
  opened the menu on a long press anywhere, so a long press on a new arrow of that screen
  opened the menu. The screen answers `isArrow(obj)` for the object under the finger. Give the
  rule to the object that knows its parts, and test it with the callback that the app adds.
- **One name for one value on each screen.** The Settings row showed "US" and the list showed
  "US (English)". The user reads the two as two settings. A row that opens a list shows the
  label of the list.
- **LVGL 9.4 sends no repeat for a button that stays pressed.** The long press of the pointer
  goes through `LV_EVENT_LONG_PRESSED` to the indev callbacks and to the object. After the
  long press, the release still sends `LV_EVENT_CLICKED`. A test that holds a pointer needs
  `lv_indev_get_active_obj()` (it takes no argument).
- **The linker map is the source for dead code.** A search by name misses the function that
  a callback reaches and stops at the first false friend. `build/scribe.map` lists the
  sections that the linker drops under "Discarded input sections". The list has a trap: the
  compiler puts each inline function of a header in every file that includes it, and the
  linker drops all the copies but one. `utf8::decodeAt` is in the list four times and is not
  dead. A function is dead when no ELF has a copy: compare the list with
  `riscv32-esp-elf-nm --defined-only` on the two ELF files. `tools/unused_code.py` reads the
  map.
- **A function in the list is not always dead code.** A host test can use it, a planned step
  can need it, or the simulator alone can drop it. A test of the function alone does not make
  it used: `SessionState::clearEditorState()` and `EditorCore::findNext()` had tests and no
  caller. Give each candidate a decision in a table, with the step that uses it.
- **A removed function changes little in the binary.** About 700 lines of source left, and the
  device binary lost 944 bytes. The linker dropped the functions before. The gain is the
  source: each function that stays has a caller, a test that needs it, or a written reason.
- **Read a fallback to its end.** The display fallback of the simulator had a semaphore, a
  handle, and six controls without a caller. When the panel and the fallback both failed, the
  firmware went on and started the UI tasks without an LVGL display. Make the failure stop the
  start, as on the device, and give the fallback only the functions that a caller needs.
- **A switch that turns a feature off does not remove its cost.** `kEnableTinyTtf` was `false`
  from 2026-01 to 2026-12, and the three TrueType files stayed in the binary: 1.28 MB that no
  code read. When you turn a path off, also stop the build of what only that path reads. The
  size of the binary did not change with the functions that part 1 removed. It changed by
  1.28 MB here.
- **The default scale of the interface is 50, not 100.** `Theme::UI_SCALE_DEFAULT` is 50, and
  `scalePx(base)` gives `base` at that scale. `ui_test::begin()` sets it for each test. A
  screenshot at the start of a test shows the device as the user sees it after a reset: check
  the scale before you change a layout that "looks small".
- **LVGL 9.4 has no public function for the width of a text.** `lv_text_get_width` is private,
  and `lv_txt_get_width` is a compatibility macro of version 8. To know whether a row fits, make
  a label for a moment with the font and the letter space of the row, read its width, and
  delete it.
- **A list can show a text that does not fit.** The label of a row of a list scrolls in a circle
  (`LV_LABEL_LONG_MODE_SCROLL_CIRCULAR`), and the host tests write no pixel. Compare the width
  of the text with the place of the row at each scale, as `test_ui_screens` does for the
  Diagnostics screen.
- **Each row of a list costs memory in the pool of LVGL.** The pool of the device is 128 KiB.
  A row of `lv_list_add_button` with a selection style costs about 870 bytes, and the rows
  stay in the pool after the first visit. Three new rows on the Diagnostics screen made the
  test of the pool fail: the screen used 16,440 bytes with 17 rows. Count the bytes when you
  add rows, and keep a test that measures each screen. A label in a column costs about 380
  bytes. A row of one text costs less: see the notes of part 6 below.
- **LVGL gives no error when the pool has no block for a temporary layer.** The default theme
  of LVGL 9.4 gives each `lv_list` a clip at its rounded corners. For that clip LVGL draws the
  ends of the list in a temporary buffer of `width * radius * 4` bytes from the pool. When the
  largest free block is smaller, the draw task waits forever: the task of the UI loops at full
  speed and draws nothing more. The test of the pool stopped here at the Diagnostics screen
  (the list asked 22,400 bytes, and the largest free block was 21,200 bytes). No row of a list
  of Scribe reaches a corner, thus `Theme::createList()` removes the clip. Make each list with
  that function. Give no object a transform, a blend mode, a layer opacity, or a bitmap mask.
  The tests of the screens fail when a draw asks LVGL for a temporary buffer.
- **Read the type of a task in its header before you conclude.** In the dump of the debugger, a
  draw task of the type LAYER (7 in `lv_draw.h`) looked like a border. The pool test hung for
  that layer, not for the memory of one screen. A test that hangs shows its cause in the state
  of the task that waits: read that state before you change the limits of a test.
- **A check in `tearDown` must clean up first.** The check of the temporary buffers came
  before `ui_test::end()`. The first test that failed left its count in place, and each test
  after it failed with the count of the tests before. Put the cleanup before the assertion:
  the assertion stops `tearDown` with a jump.
- **A line of a report must say something in each state.** The report had `Speaker: no` and
  `Microphones: no` on a device with a speaker and two microphones, because the audio path
  opens only when a sound plays. Read each line in the states that the device can have before
  you keep it.
- **A flag that is true only after an event of the session says so.** `isTimeSynced()` is true
  only after a time server sets the clock in the session. After a boot, the board clock can
  have the correct time while the flag is false. The report says "not synchronized since the
  boot" and shows the time: "not synchronized" alone was wrong.

Notes of step 10, part 6 (the text rows):

- **A row of one text is a label, not a button.** A row from `lv_list_add_button()` is a button
  with an image and a label: about 800 bytes of the pool on the host. A label with three styles
  that all the rows share has the same look and costs about 310 bytes. `Theme::createTextRow()`
  makes it.
- **Read the numbers of a look in the source of the theme.** The padding of a row of a list and
  the growth of a row under a finger come from `lv_theme_default.c`. Each one depends on the DPI
  (dots per inch) and on the size of the display. Copy the rule, not the number of one display.
- **Put what all the rows share in a style that lives for the life of LVGL.** The first style of
  an object makes its list of styles. A local style on each row costs bytes on each row, and a
  change of the theme must set it again on each row. Call `lv_obj_report_style_change()` after a
  change of a shared style.
- **The color of a selection is not the color of a background.** In the theme `dracula`,
  `colors.selection` is also the color of the background of a list. A selected row without a
  background of its own was invisible. A text row has the color of a card, and its selected
  style puts the color of the selection over it.
- **Compare images, not properties.** A test that compared the size and the colors of two rows
  passed while the style of a row under a finger had a property wrong (`transform_height`, which
  the default theme does not set). The comparison of the pixels of the two lists found it: 596
  pixels. `ui_test::pixel()` and `ui_test::pixels()` read the frame after a draw. The frame is
  RGB565: decode 5, 6, and 5 bits. `lv_color_t` has 3 bytes in LVGL 9.4, not 2.
- **The first row pays for the shared styles.** Measure many rows and divide. One text row alone
  costs its bytes and the properties of the three styles.
- **A label with the long mode `SCROLL_CIRCULAR` starts an animation.** The animation costs 152
  bytes for less than 50 ms, until the layout gives the label its width and the text fits. Wait
  200 ms before you read the pool, or compare two measures that wait the same time.
- **A width of a transform makes no layer.** LVGL makes a temporary layer for a scale, a
  rotation, a skew, a layer opacity, or a blend mode (`calculate_layer_type` in
  `lv_obj_style.c`). A width, a height, and a translation of a transform change the area of the
  object only. The growth of a row under a finger is `transform_width`, thus the scan of the
  sources allows it in `theme.cpp` and in no other file.
- **A pixel of the text after an icon can differ.** A row of a list puts a gap of the theme
  between its image and its label. A text row has the same gap with three spaces, and a space
  grows with the font. Compare the pixels after an icon from the first column of the text.
- **The widest list is not at the largest scale.** `Theme::fitWidth()` gives the smaller of the
  width at the scale and the width of the display less its margins, and the margins grow with
  the scale. The list of the Diagnostics screen is 1,180 px wide at scale 125 and 1,160 px at
  scale 150. A table gave 46,400 bytes as the largest temporary buffer, and the test printed
  47,200. Evaluate a rule with two terms at each scale, and compare a computed table with what
  a test prints.

Notes of step 11 (the responsibilities of the tasks):

- **Give a name to each number of a protocol between two tasks.** The UI task read the
  `int_param` of the events of the storage task as `== 1`, `& 1`, and `== 2`, and the comments
  of `app_event.h` were the only place that said what the numbers mean. `main/storage_request.h`
  has the types of the requests and functions with a name for each number.
  `test_storage_request` keeps them. The compiler stops a change of a type on one side only.
- **A result with three states is an enum.** The check of the card after a sleep sends 0, 1, or
  2. The UI task compared the numbers, and the meaning of each number was in a comment of
  `app_event.h`. `CardCheck` names the three states, and the UI task handles each one by name.
- **Move a function before you change it, and test the copy.** `envImportOutcomeOf()` has the
  code of the old `envImportOutcome()` of `app_main.cpp`, word for word. Its test covers each
  branch, and one case shows a defect of the old code (the next part of step 11 fixes it).
- **A value of an enum that no code makes is a sign.** `EnvImportOutcome::NotFound` and the
  string "No .env found" were in the sources since 2026-01-29. No path made that value, thus
  the device showed "Couldn't read .env" after each USB drive mode without a `.env` file.
  Search for each value of an enum before you trust that the device can reach it.
- **A function that reports two states in one flag needs a test on the real data.**
  `importEnvFile()` sets `found` when it could open the file. A missing file and an unreadable
  file both leave `found` false; only `error` tells them apart. The pure function that reads
  the result must say which combinations it had. A test on the real storage code is better:
  `env_importer.cpp` does not compile on the host today, because it calls the services.
- **Cut by line, and compare the bodies.** The storage task left `app_main.cpp` as a block
  of 350 lines that a script cut between two markers. A second script compared the body of
  each moved function with the old file, and the body of each function that stayed. A copy
  of 436 lines that a person or a model types again has an error sooner or later.
- **A function that becomes public changes its signature only.** `static` goes away, and
  the default arguments go to the header. The first build failed because the script put the
  bodies of the functions in the header. Read each new file before you start a build.
- **Remove an include when its names are gone.** After the cut, seven includes of
  `app_main.cpp` had no name left that uses them: search for the names that the header
  declares, such as `writeDiagnosticsReport`, `restoreVerified`, `unlink`, and `errno`.
  The next build is the proof.
- **A test that lists the sources must follow the code.** `test_ui_screens` checks that
  each key of the strings is in `en.json`. It reads a list of files, and the keys of the
  format status moved from `app_main.cpp` to `storage_task.cpp`. Without a change of the
  list, the test covers less and does not fail. Add the new file to each list when you move
  code.
- **Write the tests of a rule from the old code, before the code moves.** The rules of the
  Export screen after a send were 40 lines of `if` in `UIApp::handleSendResult()`. Each
  branch became one test with its values: a complete send, a send with characters that have
  no key, a stop by the user, a result after the stop, a send without a host, a USB error.
  Then the old function called the new `decideSendEnd()`. The screen has no test on the host,
  thus the tests of the rule are the only proof that the change keeps the behavior.
- **A decision returns kinds, not the text of a message.** `decideSendEnd()` returns
  `SendEnding` and `SendMessage`. The names of the strings stay in the UI, where
  `test_ui_screens` checks that each name is in `en.json`.
- **A test with a thread needs a handshake.** A test of `ai_request.h` asserted that the
  reader thread read the number one time or more before its loop ended. Under load (eight
  copies at a time during a build) the scheduler started the thread after the loop: the test
  failed in 168 of 320 runs. The test waits now for the first read of the thread. Run a test
  with a thread 300 times with eight copies at a time, and under ThreadSanitizer.
- **A merge of two long branches needs a build and the tests before the merge commit.**
  Step 10 removed `utf8::append()` because no code called it. At the same time `f3a32c5` on
  `main` began to call it. Git found no conflict: the removal was in `utf8.h`, and the new
  call was in `send_text.cpp`. `test_send_text` did not build after the merge. Build the
  merged tree and run all the tests before `git commit` of the merge.
- **The same defect can have a fix on two branches.** The toast after USB drive mode without
  a `.env` file had a fix on each branch. The merge kept the function with the host tests
  (`envImportOutcomeOf()`). Read the commits of the other branch before you resolve a merge.
- **Look for the places where a rule of the project is not true.** `CLAUDE.md` says that all
  work on the card runs on `storage_task`. A search for `readWholeFile`, `createProject`, and
  `.save(` in `scribe_ui` found eight functions that use the card on the UI task. The rule
  and its exceptions are now both in the documentation (`DOCS.MD` section 3.12).

### 2026-12-22 — Step 13, the checks of the configuration, and the list of the font sizes

- **A copy in the repository can hold a patch that no document names.** Four files of two
  components in `managed_components/` had local changes since 2026-01-28. `CHECKSUMS.json` of
  each component has the hash of the registry. A comparison of the hashes finds a patch and an
  edit in a minute (`tools/check_managed_components.py`). Compare a file with its manifest
  before you update its component.
- **The component manager puts a component back without the local patch.** When
  `.component_hash` differs from `dependencies.lock`, the manager reads the component again,
  and the folder is as the registry has it. The build then stops on a function that the firmware
  needs, with no cause. The configuration runs the check of the components now.
- **ESP-IDF stops by itself when `.component_hash` is missing.** It stops at `project()`, before
  a tool of the repository runs, and the manager does not write the file again. The repair is
  `git restore managed_components/<component>`.
- **kconfgen loads the defaults at each configuration and puts `sdkconfig` on top.** Thus only
  a value that is present in `sdkconfig` can be stale. A symbol that is absent gets the value of
  the defaults. `tools/check_sdkconfig.py` compares the values of the defaults only: 70 for the
  device, 71 for the simulator.
- **An incremental build does not run the configure step.** `idf.py build` with no change in
  the inputs of CMake ended in 3 seconds and did not run the tools of the configuration. Run
  `idf.py reconfigure` to test a tool of the configuration.
- **Test the command of an error message with the real tool.** The message of the tool of the
  components said to run `idf.py reconfigure` for a missing `.component_hash`. That command
  did not repair the file. The negative tests with the real component manager found it.
- **Test a documented recipe as written.** The commands that make the patch again were first
  proven with commands that differed from the text. The recipe of `DOCS.MD` section 3.14 ran
  as written in a copy, and the result is the same file.
- **`cp -a source destination` copies into `destination` when it exists.** The copy of a
  component went to `destination/<component>` in a folder that had the component already. Use
  a destination that does not exist, or copy `source/.`.
- **`git apply --include` matches the path after `--directory`.** A pattern relative to
  `managed_components/` matched nothing with `--directory=managed_components`. A patch in the
  form relative to the root of the repository is what `git apply` reads there.
- **A commit with paths takes each named file from the working tree.** `git rm --cached` put a
  deletion in the index and kept the file on the disk. `git commit -- <path>` did not commit
  the deletion. Commit a staged deletion from the index, without paths.
- **A clean clone is a test of the tests.** A test ran the tool in the checkout of the test and
  expected the remote of a development machine. It failed in a clone of a folder, and the CI on
  the GitHub mirror has a remote on `github.com`. A test that needs a remote makes its own
  repository.
- **The CI is a checkout without a build.** A test compared `test/ui/lv_conf.h` with
  `sdkconfig` and with `build-wokwi/sdkconfig`, two files that `idf.py` makes. The CMake tests
  passed in the worktree, which has the two builds. The first run of the mirror with that test
  failed, and I read the result after the push. A test that reads the file of a build accepts
  that the file is not there. Run the steps of the workflow in a clean clone before a push,
  and read the run of the mirror before the wrap-up.
- **A string with a placeholder and no `f` prints the placeholder.** The message of a
  repository without a remote printed `{host}`. A test of a message compares the values in it,
  not one word of the context.
- **`mock.patch.dict(os.environ, env, clear=True)` replaces the whole environment.** A test of
  the default of a variable must leave that variable out of the dictionary. The test of the
  remote passed `FORGEJO_REPO`, so the tool did not read the remote.
- **A list of options comes from the thing that does the work.** The list of the font size had
  114 even numbers, and 15 fonts existed. The list reads the table of the generated fonts now,
  and `test_fonts` proves that the three families have the same sizes.
- **A file with an uppercase extension is outside `--include='*.md'`.** A search for
  `--include='*.md'` did not read `DOCS.MD`. Use `git grep`, or name the file.

### 2026-12-22 — The benchmark of the editor after the change of the undo copies

- **A row with large copies measures the page faults of the host.** The time of two rows of
  the benchmark is 1.5 to 1.9 times the time before `fb10fd8`, and the work of the rows is
  the same (callgrind: 893,849 and 893,822 instructions). The rows made 1,980 page faults
  against 1,004, and 4,825 against 1,923. In the row "after one edit of 4,000,000 bytes",
  the old code made a copy of 4 MB for the undo command and threw it away. The next edit put
  one of its buffers in the memory of that copy. Count the faults (`getrusage`) and the
  instructions of the measured part before you read a time.
- **`valgrind --tool=callgrind` counts the whole process, the setup included.** The count of
  the process said "7.7 % fewer instructions", but the measured part had the same count. The
  difference was in the setup. Start with `--collect-atstart=no` and put
  `CALLGRIND_TOGGLE_COLLECT` at the start and at the end of the measured part.
- **A variant with one change finds the line.** Four variants of the same sources found a line
  of `fb10fd8` for each of the two rows. The row "after one edit of 4,000,000 bytes" moves with
  the copy of the text of an edit that is too large for undo. The row "a save holds a snapshot"
  for 4,000,000 bytes moves with the second copy of the text of each undo command. The first
  two hypotheses (the rule of 1 MB, the move assignment) were wrong: each variant read like
  `main`.
- **A row that runs alone can differ from the same row in the whole program.** The row "a save
  holds a snapshot" for 4,000,000 bytes reads the same alone in each source tree and in the
  variant: 977 to 1,923 faults, and 4.4 to 9 ms on a machine with a load of 4 to 7.
  In the whole program its time is 1.65 to 1.85 times the time of the old sources, and its
  page faults are 4,825 against 1,923. The path from the line to the faults is not known.
  Run the row alone when a row of the whole program changes.
- **Do not give a cause that you did not test.** The first text gave the cause of the second row
  to the two rows. The first row makes no edit that is too large for undo: the order of the
  sections of `test/bench_editor.cpp` says so. Read that order, and check each sentence of a
  document against the evidence, before the push.

## 2026-12-22 — Deep review of Dec 20–21 remediation work (steps 1–9, UX1, BLE, Wi-Fi)

- **`mbedtls_base64_encode` always needs `+ 1` byte for its NUL terminator.** `writeBase64()` in `github_backup.cpp` sized `out` to `768 / 3 * 4 = 1024`, causing every repository backup ≥ 766 bytes to fail with `MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL`. Always allocate `4/3 * chunk + 1`.
- **Check rename success before calling `recoverAtomicWrite` on damaged metadata.** If moving a corrupted `settings.json` or `library.json` to `.bak` fails, `recoverAtomicWrite` sees the original path still present and unlinks `.tmp` and `.old` — destroying the only valid recovery copies.
- **Keep `target_is_current` and clear-generation checks symmetric across success and failure in `BackupQueue`.** Ignoring `target_is_current` on failure let an old target's 401/409 poison a newly configured target with backoff and conflict state; tracking `clear_generation_` preserves `syncing() == true` while preventing an orphaned upload from recording after off/on.
- **USB drive mode exit must restore sleep blocking and validate `.env` outcomes accurately.** `USB_STORAGE_EXITED` never cleared `setSleepBlocked(true)`, and `envImportOutcome()` mapped missing `.env` (`!found && error.empty()`) to `Error` and oversized `.env` to `Empty`.

## 2026-12-23 — The open issues without a device

- **The battery monitor was at another address.** The notes of 2026-12-20 say that the monitor
  of the battery is not detected, and no one looked for the cause. The firmware read 0x40, the
  default address of the INA226. On the M5Tab5 the monitor is at 0x41, and 0x40 is the ES7210:
  `managed_components/espp__m5stack-tab5/src/power.cpp` and the demo of M5Stack say so. When a
  device is not detected, compare the address in the code with the address in the code of the
  vendor before a conclusion about the hardware.
- **Read the data sheet for each value that the code assumes.** The data sheet of the INA226
  gives two identifiers of the die (0x2260 and 0x2261), and the code accepted one. It gives the
  time of the first result with averaging: 16 pairs of conversions take 35.2 ms, and the code
  waited 30 ms. A comment in the driver of a vendor can be wrong too: read the data sheet.
- **Read each return value of a function of a vendor before a loop that ends on an error.**
  The task of the USB keyboard ended when `hid_host_handle_events()` gave a result other
  than `ESP_OK`. The function also gives `ESP_ERR_TIMEOUT` when no report comes in the time
  of the wait. The defect came with the repeat of a held key (#29), which made the wait short.
  No device showed it: the owner uses a Bluetooth keyboard. A loop on a function of a vendor
  needs a test with a stand-in that gives each result of the source.
- **A fake of a test keeps its state from the start of the test.** The first fake of
  FreeRTOS set the counter of the deleted tasks to zero at each `xTaskCreate`, and two
  tests read the counter from the start of the test. The tests failed with a correct
  firmware. Count what the tests compare, and use a flag for the state of one task.
- **The two USB stacks of the firmware use one controller.** On the ESP32-P4, TinyUSB takes
  the high-speed port and the USB host library takes controller 0: the same registers and
  the same interrupt source. The firmware stops the keyboard host before each session of
  the device mode. Read the configuration of each stack before you say that two stacks can
  run together.
- **In a callback of the input device, `lv_event_get_indev()` is not the device.** The
  callback of a touch for Dim and Doze called `lv_indev_wait_release(lv_event_get_indev(e))`.
  For an event of the input device, that function gives the object under the finger,
  because the object is the param of the event. The call set one bit in the roller of the
  Settings screen, and the test of the screens stopped with a segmentation fault. The code
  for the device had the same line, and no device ran it. Use `lv_indev_active()` in that
  callback. A test that mirrors a callback of the app with its own callback proves a rule
  of the library only when it uses the same functions as the app.
- **A guard that keeps a state must also set it.** The glue of Dim and Doze returned before
  the write of the backlight during a "Send to Computer", to keep the screen on. A key can
  start the send in Doze, and the screen stayed off during the whole send. The build and
  the tests were green: no host test compiles that glue. A read of the full diff before
  the merge found it. When a rule says "the level is X during Y", write X when Y starts.
  Put the rule in the pure logic, where a test fails first.
- **A hardware watchpoint of GDB does not stop on this host.** GDB accepts `watch`, and
  the program changes the byte without a stop. A program of ten lines showed it. When a
  byte of the memory changes without a reason, step the source lines in a loop (`while`
  with `next`) and read the byte after each step.
- **Read the locks of the drivers before a design for the frequency of the CPU.** The
  first design for issue #37 had an option, a policy, and a lock in the firmware. The
  driver of the display holds a lock `ESP_PM_CPU_FREQ_MAX` for the life of the panel,
  and a lock `ESP_PM_NO_LIGHT_SLEEP` for the life of the bus. Thus the power management
  of ESP-IDF cannot act on the M5Tab5 while the display is on. Three reads gave the
  proof: the function that picks the mode (`get_lowest_allowed_mode()` in
  `pm_impl.c`), the names of the locks (`rg` on `"dsi_dpi"`), and the disassembly of
  the firmware (`objdump -d -C` shows the calls of `esp_pm_lock_acquire()`).
- **The tickless idle of ESP-IDF does nothing without a sleep.**
  `portSUPPRESS_TICKS_AND_SLEEP` is `vApplicationSleep()`. The function steps the tick
  only after `esp_light_sleep_start()`. Without the automatic light sleep, the system
  tick stays at 100 Hz.
- **A pattern with the return type of a function finds nothing.** In the source of
  ESP-IDF, a definition can have an attribute before its name (`IRAM_ATTR`). The return
  type can be different from the guess (`esp_err_t`, not `bool`). An entry of a Kconfig
  file can be indented. Search for the name of the function, then read the lines around
  the hit.
- **A request that waits for a control transfer cannot run on the client task.** The open
  of a USB keyboard sends two class requests from the callback of the HID driver. That
  callback runs in `usb_host_client_handle_events()`, and the same function calls the
  callback that ends each control transfer. The first request ends at its time-out of
  5 s. The sequence of the calls is the sequence of the example of ESP-IDF, but the
  example runs it on the task of `app_main`. When code takes a sequence from an example,
  read where the example runs it. Then read the contract of each function that waits:
  `usb_host.h` says where the callback runs. The author read the same lines in the work
  on #36 without a remark. An independent review found the defect.
- **Read the error path before you state its time.** The first description of that defect
  said "two time-outs of 5 s". The second request is refused at once, because the first
  control transfer is still in flight for the library. And the reset of EP0 after the
  time-out is refused too: the users of the library cannot address EP0. A read of each
  return value of the path gave the true time: 5 s. No device confirmed it: the check is
  in `TODO.md`.
