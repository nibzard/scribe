# Scribe - Distraction-Free Writing Device

Firmware for the Tab5-based writing device. The focus is instant boot, safe autosave, and a minimal UI that keeps writers in flow.

## Highlights

- Instant boot to the last open document and cursor.
- Piece table editor for fast edits and safe background saves.
- Autosave with atomic writes and local snapshots.
- "Send to Computer" export via USB HID typing.
- Five keyboard layouts: US (the default), UK, German, French, and Croatian. Press Esc and choose **Keyboard layout**, or open **Settings → Keyboard layout**.
- Optional cloud backup and AI assistance (opt-in only).

## Requirements

- ESP-IDF 5.5+ with target `esp32p4`
- RISC-V toolchain (`idf_tools.py install riscv32-esp-elf`)
- Python 3 and ESP-IDF environment initialized

## Build (hardware)

```bash
# Set target once per workspace
idf.py set-target esp32p4

# Build / flash / monitor
idf.py build
idf.py flash
idf.py monitor
```

## Bluetooth keyboard on Tab5

1. Long-press the editor or welcome screen without a connected Bluetooth keyboard.
   You can also press Esc and choose **Bluetooth keyboard**.
2. Select **Turn on Bluetooth**. Hold an unused Easy-Switch key on the MX Mechanical Mini
   for three seconds until its light flashes rapidly.
3. Select **MX MCHNCL** during the automatic scan. **Pair new keyboard** starts a fresh scan.
   Use the same channel after a restart. Tap a key to wake a sleeping keyboard.

The Tab5 remembers one Bluetooth LE boot keyboard. USB remains usable. Open **Manage**
to turn off Bluetooth or forget a keyboard. Both actions require confirmation.
Turning Bluetooth off keeps the bond.
Pair in a trusted location. Just Works encrypts the connection without a passcode
or identity check. The original Logitech K380 Y-R0056 requires Bluetooth Classic
and cannot connect to the ESP32-C6.

For an existing checkout with Bluetooth disabled in an old configuration, build
with a fresh configuration using
`idf.py -B build-ble -D SDKCONFIG=build-ble/sdkconfig build`.

## Wokwi simulation (ESP32-P4)

This repo includes `wokwi.toml`, `diagram.json`, and `sdkconfig.wokwi` to run in Wokwi with an ILI9341 SPI TFT.

```bash
# Install Wokwi CLI (one-time)
curl -L https://wokwi.com/ci/install.sh | sh

# Set your token (do not commit this)
export WOKWI_CLI_TOKEN=...

# Build Wokwi firmware. The simulator has its own configuration file.
idf.py -B build-wokwi -D SDKCONFIG=build-wokwi/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.wokwi" build

# Run simulator
wokwi-cli .
```

Notes:
- `sdkconfig.wokwi` sets `CONFIG_SCRIBE_WOKWI_SIM=y`. The firmware then uses the ILI9341 display and the SD card over SPI. Wi-Fi is off.
- The simulator and the device use the same partition table (`partitions.csv`, 16 MB flash). `diagram.json` sets `flashSize` to 16.
- The build stops when `CONFIG_SCRIBE_WOKWI_SIM` and `SDKCONFIG_DEFAULTS` do not agree. This stops a build that runs the device code on the simulator, or the opposite.
- If the display is blank, check that `build-wokwi/sdkconfig` has `CONFIG_SCRIBE_WOKWI_SIM=y`. Then verify the ESP32-P4 pin labels in Wokwi and update `diagram.json` accordingly.
- Serial output is forwarded on RFC2217 port 4000 (see `wokwi.toml`).

## Configuration

- `sdkconfig.defaults` holds the complete configuration of the device. `sdkconfig.hardware` has no override today.
- `sdkconfig.usb-off` is the build of an experiment for the power. Before a light sleep, the firmware stops the USB keyboard host and cuts the power of the USB-A port (`CONFIG_SCRIBE_USB_OFF_IN_SLEEP=y`). The option is off by default. `TODO.md` has the procedure.
- `sdkconfig.dim-doze` is the build of an experiment for the power. Without input, the backlight goes down after one minute and off after three minutes (`CONFIG_SCRIBE_DIM_DOZE=y`). The option is off by default. `TODO.md` has the procedure.
- `sdkconfig.pm` is the build of an experiment for the power. It turns on the power management of ESP-IDF: `CONFIG_PM_ENABLE=y`, the tickless idle, and the dynamic frequency scaling. The display keeps the CPU at 360 MHz and blocks the automatic light sleep, thus the firmware is for a confirmation with the meter. `TODO.md` has the procedure.
- An existing `sdkconfig` file wins over every file in `SDKCONFIG_DEFAULTS`. Delete `sdkconfig` when you change a value in `sdkconfig.defaults`.
- After `git pull`, the build stops when `sdkconfig` has a value that differs from the defaults. It lists the values. Delete `sdkconfig` and build again. `tools/check_sdkconfig.py` makes the comparison.
- `managed_components/` is in the repository. Four files have a local patch (`docs/patches/managed-components.patch`). The build compares each file with its manifest. `DOCS.MD` section 3.14 has the details.
- The fonts have the accented Latin letters. Their bitmaps are compressed: `sdkconfig.defaults` sets `CONFIG_LV_USE_FONT_COMPRESSED=y`. `tools/generate_editor_fonts.js` generates the fonts (see section 3.5 of `DOCS.MD`).
- UI strings live in `assets/strings/en.json` and can be overridden at `/sdcard/Scribe/strings/en.json`.
- Product spec lives in `SPECS.md`.

## Project Structure

- `main/` - Entry point and task initialization
- `components/scribe_ui/` - LVGL UI screens and widgets
- `components/scribe_input/` - USB HID and Bluetooth LE keyboard input
- `components/scribe_editor/` - Piece table editor core
- `components/scribe_storage/` - SD card storage and autosave
- `components/scribe_export/` - "Send to Computer" USB device mode
- `components/scribe_services/` - Power, battery, time, Wi-Fi, AI, cloud backup
- `components/scribe_secrets/` - NVS-based token/key storage
- `components/scribe_hw/` - M5Tab5 I2C devices (power monitor, RTC, IO expander)
- `components/scribe_utils/` - UI strings and string helpers
- `test/` - Host tests (`make -C test run`)
- `assets/` - String resources and fonts
- `tools/` - Generator of the fonts (Node.js), and `forgejo.py` for the issues, pull requests and releases on Forgejo

## License

Apache License 2.0. See `LICENSE`.

## Contributing

Issues and pull requests are on Forgejo: `https://git.aor.fyi/nibzard/scribe`. GitHub is a read-only mirror. See `CONTRIBUTING.md`.

## Security

See `SECURITY.md`.
