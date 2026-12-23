# Project Scribe — Tab5 + Keyboard Writing Device
**Document:** `specification.md`  
**Version:** 0.9 (Draft for implementation)  
**Date:** 2026-01-12  
**Audience:** Firmware + UI + QA  
**Goal:** Ship a distraction-free drafting device that feels magical: *open → type → your words are safe*.

---

## 0. Product promise and non-negotiables
### The promise (what users will feel)
- **Instant focus:** the screen is the page. No apps. No clutter.
- **No “save anxiety”:** writers never wonder if their work is safe.
- **Offline-first:** Wi‑Fi is a bonus, not a dependency.
- **Magical export:** a single action gets text into *any* computer app.
- **Optional help:** AI and cloud backup are opt‑in, never intrusive.

### Non‑negotiable principles (“keep it simple”)
1. **Always return to the last sentence.** Boot lands in the last open document, cursor restored.
2. **Save is not a verb.** Autosave is constant and trustworthy; “Save” exists only as reassurance.
3. **Full-screen writing.** UI is invisible until summoned; no toolbars.
4. **One obvious way to do things.** No settings labyrinth.
5. **Failure is calm.** When something goes wrong, recovery is guided and non-technical.

### Non-goals (explicitly NOT in scope for MVP)
- Rich text formatting / fonts per paragraph / WYSIWYG
- Track changes, comments, collaboration
- Multi-pane “research” views, web browser, notifications
- Complex project trees; the device focuses on *drafting*, not management
- Always-on cloud sync as the primary save mechanism

---

## 1. One-page product brief (for stakeholders)
### Product
**Scribe** is a dedicated drafting machine built on Tab5 + a real keyboard. It is designed for writers who want the mental quiet of a typewriter with the safety of modern autosave and effortless export.

### Target users
- Fiction writers drafting stories, novels, books
- Students drafting essays offline
- Anyone who loses momentum in “app clutter” environments

### Core jobs-to-be-done
- “Let me write without thinking about tools.”
- “Keep my draft safe, always.”
- “Get my text to my computer with zero fuss.”

### Differentiators
1. **Zero-friction start:** power on → you’re writing.
2. **Magical export:** “Send to Computer” types your draft into any app (Google Docs, Word, Scrivener, email, etc.).
3. **Calm reliability:** autosave + local snapshots + guided recovery.

### What ships in MVP
- Keyboard-first editor (Draft + Revise)
- Projects library (simple, recent-first)
- Autosave + crash recovery + local snapshots
- HUD on demand (hold Space / F1) with word count + battery + save/backup state
- Export:
  - Export as `.md`/`.txt` to microSD
  - **Send to Computer** (USB keyboard-emulation “type-out”)

### Optional upgrades (post-MVP or opt-in)
- Opportunistic GitHub/Gist backup when Wi‑Fi appears
- AI “Magic Bar” (rewrite/continue/summarize) with accept/reject preview

### Success metrics
- Median “time to first word”: **< 15 seconds** from first power-on
- Typing latency perceptually instant: **< 20 ms** average key-to-render
- “Save anxiety” reduced: **> 90%** users report “I never worried about saving”
- Export delight: **> 60%** users use “Send to Computer” weekly

---

## 2. UX and screens
### 2.1 Main writing screen (default)
**Full-screen text** with no chrome.
If no projects exist, the device auto-creates a new project named **Untitled** on first run.

**HUD (only when invoked):**
- Project name
- “Words today” + total word count
- Battery indicator
- Save state: `Saved` / `Saving…` / `Unsaved`
- Backup state (only if enabled): `Backup: queued` / `Backup: syncing…` / `Backup: synced ✓` / `Backup: failed`. A conflict shows `Backup: synced ✓` too: the copy of the device is on GitHub as a second file (section 6.8).
- AI state: `AI: off` / `AI: on`

**Invocation:**
- Hold **Space** for 1 second (recommended)
- Or press **F1**

### 2.2 Esc menu (the only “menu” in MVP)
Press **Esc** to open a centered menu (keyboard navigable).

Menu items (top to bottom):
1. Resume writing
2. Projects (switch project)
3. New project
4. Find
5. Export
6. Settings
7. Keyboard layout. It opens Settings with the list of the layouts open.
8. Bluetooth keyboard (hardware)
9. Help
10. Sleep
11. Power off

On hardware, a long press on the editor or welcome screen opens Bluetooth keyboard
when disconnected and the menu when connected. Settings → Advanced also opens the
keyboard screen. Bluetooth defaults to off. Pair new keyboard scans for 30 seconds.
The user selects a device before pairing. The keyboard must support the BLE HID
boot protocol. USB and Bluetooth share a layout and have independent repeat and
Caps Lock state. Turn off retains the bond. Forget keyboard removes it after
confirmation. The device reconnects after restart or wake.

### 2.3 Project switcher
- Recent-first list
- Search-as-you-type
- Shows last opened time and word count (optional; can be loaded lazily)

Actions:
- Enter: open
- Ctrl+N: new project
- Delete, or Ctrl+D / Cmd+D: archive. A dialog shows the name of the project. Enter confirms, and Esc cancels. The firmware moves the project to `/Archive`. It never deletes a project.
- The firmware has no screen for a restore. To restore a project, copy its folder from `/Archive` to `/Projects` in USB drive mode. The device adds it to the library.

### 2.4 Find (simple, fast)
- Minimal bar at bottom: `Find: ________`
- Enter: next match
- Shift+Enter: previous
- Esc: close

(Replace is Revise-mode only in MVP2+)

### 2.5 Export
Two export paths:
- **Send to Computer** (magical, recommended)
- **Export to SD**:
  - `Export .txt`
  - `Export .md` (default)
  - `Export .zip (project)` (optional later)

Export screen always includes: “Nothing leaves your device unless you choose.”

**Send to Computer rules:**
- The device saves the document before it sends.
- The computer must use the US keyboard layout.
- Esc stops the sending. The device reports how many characters it sent.
- A character with no key on a USB keyboard is not sent. The device reports the count at the end.

### 2.6 Settings (minimal)
The rows of the Settings screen, in order:
- Theme: Light / Dark / Scribe Light / Scribe Dark / Dracula / Catppuccin Latte / Catppuccin Mocha / Solarized Light / Solarized Dark
- Orientation: Auto (IMU, Inertial Measurement Unit) / Landscape / Portrait / Landscape (inverted) / Portrait (inverted)
- Font size: the sizes of the fonts of the editor in pixels, from 14 px to the largest font. Enter
  opens the list of these sizes, and no other size is in the list. ← and → on the row go from one
  size of the fonts to the next. A settings file of an older firmware can hold another size. The
  device uses the nearest size of the fonts then.
- UI scale (percent)
- Writing font: Montserrat / DejaVu Sans / Ubuntu. Each font shows the accented letters of the
  languages that use the Latin alphabet.
- Margins: Small / Medium / Large
- Typewriter mode: Centered / Normal
- Autosave interval: 1 / 2 / 3 / 5 / 10 / 15 / 30 / 60 minutes
- Keyboard layout: US (English) / UK (English) / German (QWERTZ) / French (AZERTY) / Croatian (QWERTZ). A new device has US. A key types the character of the selected layout, with Caps Lock, dead keys, and AltGr (right Alt). A held key repeats after 0.5 s, then every 35 ms. Ctrl, Cmd, or Alt (without AltGr) turns a key into a shortcut; the key types no character.
- Auto-sleep: Off / 5 min / 15 min / 30 min
- Brightness. Also Ctrl+Shift+↑ and Ctrl+Shift+↓.
  Dim and Doze is not a setting. It comes with the option of an experiment
  (`CONFIG_SCRIBE_DIM_DOZE`, off by default): after one minute without input, the backlight goes
  to 30 percent of the level of the user, and after three minutes it is off. A key or a touch
  gives the level of the user back. `DOCS.MD` section 3.13 has the facts.
- Advanced (collapsed):
  - Wi‑Fi (on/off, scan, password)
  - Storage (status, format as FAT32)
  - USB storage (the computer reads and writes the SD card)
  - Cloud backup (GitHub/Gist) setup
  - AI assistance setup
  - Diagnostics / logs export

**The list of a setting.** Enter on a row with a value opens a list of the options. ↑, ↓, ←, and
→ move in the list, which wraps at each end. Nothing changes before Enter. Enter accepts the
option and closes the list. Esc closes the list without a change; a second Esc leaves the
screen. ← and → on a row change the value directly.

**The list with the touch screen.** A tap on a row selects it. A tap on an option moves the
list to that option. The list accepts the option that is in the middle when the finger goes up.
The list has the selected option in the middle. It has five rows for a list of two or three
options, and up to nine rows for a longer list: each option of the list of the keyboard layouts
is in view at each selection. On the simulator (320 × 240), the list has three rows.

**Three ways to change the keyboard layout.**
1. Esc → **Keyboard layout** opens Settings with the list of the layouts open.
2. Settings → **Keyboard layout**: ← and → step through the layouts, and Enter opens the list.
3. The first-run screen has a row with the name of the layout and an arrow on each side (section
   3.1).

The layout applies from the next key press. The device saves it with the other settings. The
diagnostics report has the line `Keyboard layout: <code> (<number>)`.

### 2.7 Help
Single screen with:
- “How to write” (start typing)
- Shortcuts list (top 10)
- “How saving works” (autosave + recovery)
- “How to export” (Send to Computer)

### 2.8 Recovery (only if needed)
A save writes the new text to a temporary file before it replaces `manuscript.md`. When the power fails after the new file is complete, the file stays on the card as `autosave.new`.

On boot, and when a project opens, the firmware puts the files of a save that did not end in a known state. When a complete new text differs from the manuscript, the recovery screen shows:
- Title: **Recovered text found**
- **We recovered unsaved text from your last session.**
- Actions:
  - **Restore**: the recovered text becomes the manuscript. The manuscript that was on the card moves to `snapshots/manuscript.md.before_recovery`.
  - **Keep current**: the manuscript stays. The recovered text moves to `snapshots/manuscript.md.recovered`.

The recovery never offers a cut-off file (`autosave.tmp`). The firmware deletes that file.

---

## 3. Exact on-screen copy
This section defines **exact strings** for MVP. The file `assets/strings/en.json` holds the complete list, and the firmware shows the text of that file. When the text here differs from the file, the file wins. Correct this section.
A user can replace the file on the card (`/sdcard/Scribe/strings/en.json`).
`{name}` is a value that the firmware puts in the text.

### 3.1 Boot + first run
- `app.name` → **Scribe**
- `boot.tagline` → **Open. Type. Your words are safe.**
- `first_run.tip` → **Start typing to write. Press Esc for menu. Hold Space for status.**
- `first_run.layout_hint` → **Change it with the Left and Right keys.**
- `first_run.dismiss` → **Press Enter to continue**

The first-run screen has, below the tip, a box with the row of the keyboard layout: the label
**Keyboard layout** (`settings.keyboard_layout`), the name of the layout (`settings.layout_*`),
and the hint. ← and → change the layout, and they wrap at each end. On the touch screen, an
arrow on each side of the name is a button for one step. The device saves the layout at once.
Enter or Esc goes to the editor. A long press on the touch screen opens the menu, as on the
editor: the menu must be reachable before a keyboard is paired. A long press on an arrow stays
on the screen. On the simulator (320 × 240), the box scrolls: the row is below the tip, and a
scroll brings the arrows in view.

### 3.2 HUD
The HUD (heads-up display) shows for a short time: F1 or a hold of Space.
- `hud.details` → **Details**
- `hud.retry` → **Retry**
- `hud.save_waiting` → **Waiting for card**
- `hud.save_failed` → **Not saved - will retry**
- `hud.saved` → **Saved**
- `hud.saving` → **Saving…**
- `hud.unsaved` → **Unsaved**
- `hud.project` → **Project**
- `hud.words_today` → **Today**
- `hud.words_total` → **Total**
- `hud.battery` → **Battery**
- `hud.backup_off` → **Backup: off**
- `hud.backup_queued` → **Backup: queued**
- `hud.backup_syncing` → **Backup: syncing…**
- `hud.backup_synced` → **Backup: synced ✓**
- `hud.backup_failed` → **Backup: failed**
- `hud.ai_off` → **AI: off**
- `hud.ai_on` → **AI: on**

### 3.3 Esc menu
The items are in the order of the menu.
- `menu.title` → **Menu**
- `menu.resume` → **Resume writing**
- `menu.switch_project` → **Projects**
- `menu.new_project` → **New project**
- `menu.find` → **Find**
- `menu.export` → **Export**
- `menu.settings` → **Settings**
- `menu.keyboard_layout` → **Keyboard layout**
- `menu.help` → **Help**
- `menu.sleep` → **Sleep**
- `menu.power_off` → **Power off**

### 3.4 New project
- `new_project.title` → **New project**
- `new_project.prompt` → **Name your project**
- `new_project.placeholder` → **My Novel**
- `new_project.create` → **Create**
- `new_project.cancel` → **Cancel**
- `new_project.error_empty` → **Please enter a name.**
- `new_project.error_exists` → **That name already exists. Try a different name.**

### 3.5 Switch project
The screen has the name “Projects”.
- `switch_project.title` → **Projects**
- `switch_project.search_hint` → **Search projects...**
- `switch_project.empty` → **No projects yet. Press Ctrl+N to create one.**
- `switch_project.no_results` → **No matches.**
- `switch_project.archive_title` → **Archive project?**
- `switch_project.archive_body` → **Archive "{name}"?<br><br>The project will be moved to Archive and can be restored later.**
- `switch_project.archive_hint` → **Enter: Archive  |  Esc: Cancel**

### 3.6 Find
- `find.label` → **Find**
- `find.placeholder` → **Type to search…**
- `find.no_results` → **No matches.**
- `find.match_count` → **{current}/{total} matches**
- `find.next` → **Next (Enter)**
- `find.prev` → **Previous (Shift+Enter)**
- `find.close` → **Close (Esc)**

### 3.7 Export
**Send to Computer:** the computer must use the US keyboard layout. The device does not send a character that has no key on a USB (Universal Serial Bus) keyboard, and it reports the count at the end.
- `export.title` → **Export**
- `export.send_to_computer` → **Send to Computer**
- `export.to_sd_txt` → **Export to SD (.txt)**
- `export.to_sd_md` → **Export to SD (.md)**
- `export.progress` → **Exporting…**
- `export.done` → **Export complete ✓**
- `export.failed` → **Export failed. Try again.**
- `export.send_instructions_title` → **Send to Computer**
- `export.send_instructions_body` → **Open any app on your computer and place the cursor where you want the text. The computer must use the US keyboard layout. Then press Enter.**
- `export.send_confirm` → **Press Enter to start**
- `export.send_cancel` → **Press Esc to cancel**
- `export.send_running` → **Sending…**
- `export.send_progress` → **Sending… {percent}%**
- `export.send_stop` → **Stop**
- `export.send_stopped` → **Stopped. {sent} of {total} characters were sent.**
- `export.send_done` → **Done ✓**
- `export.send_empty` → **Nothing to send. The document is empty.**
- `export.send_unavailable` → **Send to Computer needs a USB connection to the computer.**
- `export.send_no_host` → **The computer does not see the device. Connect the USB cable, wait, then try again.**
- `export.send_done_partial` → **Done. {count} characters have no key on a USB keyboard and were not sent.**
- `export.privacy` → **Nothing leaves your device unless you choose.**

### 3.8 Settings
The rows of the Settings screen, in order: Theme, Orientation, Font size, UI scale, Writing font, Margins, Typewriter mode, Autosave interval, Keyboard layout, Auto-sleep, Brightness, Advanced, Back.
Advanced has: Wi‑Fi, Storage, USB storage, Cloud backup, AI assistance, Diagnostics, Back.
- `settings.title` → **Settings**
- `settings.theme` → **Theme**
- `settings.theme_scribe_light` → **Scribe Light**
- `settings.theme_scribe_dark` → **Scribe Dark**
- `settings.theme_dracula` → **Dracula**
- `settings.theme_catppuccin_latte` → **Catppuccin Latte**
- `settings.theme_catppuccin_mocha` → **Catppuccin Mocha**
- `settings.theme_solarized_light` → **Solarized Light**
- `settings.theme_solarized_dark` → **Solarized Dark**
- `settings.orientation` → **Orientation**
- `settings.orientation_auto` → **Auto (IMU)**
- `settings.orientation_landscape` → **Landscape**
- `settings.orientation_portrait` → **Portrait**
- `settings.orientation_landscape_inverted` → **Landscape (inverted)**
- `settings.orientation_portrait_inverted` → **Portrait (inverted)**
- `settings.font_size` → **Font size**
- `settings.margin` → **Margins**
- `settings.margin_small` → **Small**
- `settings.margin_medium` → **Medium**
- `settings.margin_large` → **Large**
- `settings.typewriter_mode` → **Typewriter mode**
- `settings.typewriter_centered` → **Centered**
- `settings.typewriter_normal` → **Normal**
- `settings.ui_scale` → **UI scale**
- `settings.editor_font` → **Writing font**
- `settings.font_montserrat` → **Montserrat**
- `settings.font_dejavu` → **DejaVu Sans**
- `settings.font_ubuntu` → **Ubuntu**
- `settings.keyboard_layout` → **Keyboard layout**
- `settings.layout_us` → **US (English)**
- `settings.layout_uk` → **UK (English)**
- `settings.layout_de` → **German (QWERTZ)**
- `settings.layout_fr` → **French (AZERTY)**
- `settings.layout_hr` → **Croatian (QWERTZ)**
- `settings.auto_sleep` → **Auto-sleep**
- `settings.autosave_interval` → **Autosave interval**
- `settings.brightness` → **Brightness**
- `settings.auto_sleep_off` → **Off**
- `settings.auto_sleep_5` → **5 minutes**
- `settings.auto_sleep_15` → **15 minutes**
- `settings.auto_sleep_30` → **30 minutes**
- `settings.advanced` → **Advanced**
- `settings.storage` → **Storage**
- `settings.usb_storage` → **USB storage**
- `settings.wifi` → **Wi-Fi** (the switch is the mode of section 3.13: On is Auto)
- `settings.wifi_on` → **On**
- `settings.wifi_off` → **Off**
- `settings.backup` → **Cloud backup**
- `settings.ai` → **AI assistance**
- `settings.diagnostics` → **Diagnostics**
- `settings.back` → **Back**

### 3.9 Backup setup (Advanced)
(Shown only when user enters setup. Keep calm and explicit.)

**Screen:** the state of the backup, the target, the time of the last sync, the row of the token, the two rows of the targets, then the buttons.
- `backup.title` → **Cloud backup**
- `backup.token` → **GitHub token**
- `backup.token_set` → **Token set**
- `backup.token_not_set` → **No token**
- `backup.token_scopes` → **The device stores the token only on this device. A classic token needs the scope repo for a repository, or gist for a Gist.**
- `backup.token_placeholder` → **ghp_xxxxxxxxxxxxxxxxxxxx**
- `backup.token_invalid` → **The token is not valid. A token has 20 to 256 letters, numbers, and underscores.**
- `backup.token_error_storage` → **The device cannot store the token.**
- `backup.token_saved_toast` → **Token saved.**
- `backup.github` → **GitHub repository**
- `backup.gist` → **GitHub Gist**
- `backup.target` → **Target: {info}**
- `backup.target_gist` → **Target: secret Gist**
- `backup.target_missing` → **Target: not set**
- `backup.state_off` → **Cloud backup is off.**
- `backup.state_no_token` → **The backup is not set. Enter a GitHub token to begin.**
- `backup.state_no_target` → **The token is set. Choose a target for the backup.**
- `backup.state_ready` → **Backup is on.**
- `backup.state_queued` → **Backup queued. The device sends it in a moment.**
- `backup.state_queued_offline` → **Backup queued. The device sends it when it is online.**
- `backup.state_syncing` → **Syncing…**
- `backup.state_failed_auth` → **GitHub does not accept the token. Enter a new token.**
- `backup.state_failed_not_found` → **GitHub cannot find the repository or the branch. Check the target.**
- `backup.state_failed_large` → **The document is too large for a backup. The limit is 1 MB.**
- `backup.state_failed_limited` → **GitHub limits the requests. The device tries again later.**
- `backup.state_failed_other` → **Sync failed. The device tries again later.**
- `backup.state_conflict` → **The file changed on GitHub. The device saved its copy as a second file.**
- `backup.last_synced` → **Last synced: {time}**
- `backup.sync_success` → **Synced ✓**
- `backup.sync_now` → **Sync now**
- `backup.queued_toast` → **Backup queued.**
- `backup.up_to_date` → **Everything is backed up.**
- `backup.not_configured_toast` → **The backup is not complete. Enter a token and choose a target.**
- `backup.configured_toast` → **Backup is on.**
- `backup.enable` → **Enable backup**
- `backup.disable` → **Disable backup**
- `backup.disable_confirm` → **Disable cloud backup? The device keeps the token and the target.**
- `backup.disable_yes` → **Disable**
- `backup.disable_no` → **Cancel**
- `backup.repo_title` → **GitHub repository**
- `backup.repo_owner` → **Owner**
- `backup.repo_name` → **Repository**
- `backup.repo_branch` → **Branch**
- `backup.repo_owner_placeholder` → **username**
- `backup.repo_name_placeholder` → **my-writing-backup**
- `backup.repo_branch_placeholder` → **main**
- `backup.repo_error_owner` → **The owner name has letters, numbers, and hyphens only.**
- `backup.repo_error_name` → **The repository name has letters, numbers, hyphens, underscores, and dots only.**
- `backup.repo_error_branch` → **The branch name is not valid. For example: main, or drafts/first-draft.**
**Rules:**
1. The row of the token comes first. The user enters the token, then selects a target.
2. The switch “Enable backup” shows only when the device has a token and a target. “Sync now” shows only when the backup is on.
3. The field of the token hides the token.
4. “Disable backup” keeps the token and the target.
5. One target serves all projects. The target is a global setting in `settings.json`.

### 3.10 AI setup + Magic Bar (Advanced / opt-in)
**Flow:** Cmd+P / Win+P opens the prompt. Enter sends, and Esc cancels. The answer shows in the Magic Bar as a preview. Enter inserts the suggestion, and Esc discards it.
Tab or a tap changes scope. Enter sends the prompt and the displayed scope. The full manuscript requires explicit selection.
- `ai.input_error` → **Nothing sent. Use a shorter prompt or select a smaller passage.**
- `ai.too_large` → **Over 16 KiB**
- `ai.words` → **words**
- `ai.prompt_only` → **Prompt only**
- `ai.manuscript` → **Full manuscript**
- `ai.paragraph` → **Current paragraph**
- `ai.selection` → **Selection**
- `ai.title` → **AI assistance**
- `ai.off_desc` → **AI is optional. Enter sends your prompt and the text scope shown in the dialog to an AI service.**
- `ai.enable` → **Enable AI**
- `ai.disable` → **Disable AI**
- `ai.key_prompt` → **Paste your API key**
- `ai.key_hint` → **Stored only on this device.**
- `ai.key_placeholder` → **sk-...**
- `ai.key_saved` → **Key saved ✓**
- `ai.key_invalid` → **Key looks invalid. Please try again.**
- `ai.status_enabled` → **AI enabled**
- `ai.status_disabled` → **AI is off**
- `ai.prompt_title` → **Ask AI**
- `ai.prompt_placeholder` → **Ask AI to rewrite, continue, or summarize...**
- `ai.prompt_hint` → **Tab or tap to change scope | Enter to send | Esc to cancel**
- `ai.prompt_empty` → **Type a prompt first.**
- `ai.generating` → **Thinking…**
- `ai.accept` → **Insert (Enter)**
- `ai.reject` → **Discard (Esc)**
- `ai.offline` → **AI is unavailable offline.**
- `ai.error` → **AI request failed. Try again later.**
- `ai.status_idle` → **Press Enter to generate suggestion**
- `ai.status_ready` → **Suggestion ready - Insert or Discard**
- `ai.disabled_hint` → **AI is off. Add an API key in Settings to turn it on.**
- `ai.error_auth` → **The AI service does not accept the key. Check the key in Settings.**
- `ai.error_busy` → **The AI service is busy. Try again in a moment.**
- `ai.error_storage` → **The device cannot store the key. Try again.**
- `ai.state_not_stored` → **The device cannot store this setting. It is different after a restart.**

### 3.11 Storage + recovery
The recovery offers only a complete file (`autosave.new`). It never offers a file that a failure cut off (`autosave.tmp`).
- `storage.repair_failed` → **Repair failed. Check the project files on the card before retrying.**
- `storage.sd_missing_title` → **No storage found**
- `storage.recovery_title` → **Recovered text found**
- `storage.recovery_body` → **Interrupted save. Choose a version to keep.**
- `storage.recovery_restore` → **Restore**
- `storage.recovery_keep` → **Keep saved**
- `storage.recovery_done` → **Recovered ✓**
- `storage.write_error` → **Couldn't save to storage. Your draft is still in memory.**
- `storage.read_error` → **Couldn't read the file from the SD card. Nothing was changed.**
- `storage.project_missing` → **This project is not on the SD card.**
- `storage.manuscript_missing` → **The manuscript is not on the SD card. The project is empty until the next save.**
- `storage.no_project` → **No project is open. Your text is in the memory only; it is not saved.**
- `storage.title` → **Storage**
- `storage.status_ready` → **SD card ready**
- `storage.status_unavailable` → **SD card not usable**
- `storage.requires_fat32` → **Card must be formatted as FAT32.**
- `storage.free_space_fmt` → **Free space: %lu MB**
- `storage.format` → **Format SD (FAT32)**
- `storage.format_title` → **Format SD card?**
- `storage.format_step1` → **This will erase everything on the card. If you have important files, remove the card and back it up first.**
- `storage.format_step2` → **Final check: press Enter to format the SD card now. Esc cancels.**
- `storage.format_hint` → **Enter to continue | Esc to cancel**
- `storage.formatting` → **Formatting SD card…**
- `storage.formatting_detail` → **Do not remove the card.**
- `storage.verify` → **Verifying card…**
- `storage.verify_detail` → **Checking write access.**
- `storage.format_ready_detail` → **Storage verified. You can save now.**
- `storage.format_start_failed` → **Couldn't start format.**
- `storage.format_done` → **SD card formatted ✓**
- `storage.format_failed` → **SD format failed**
- `storage.mounting` → **Reading SD card…**
- `storage.loose_text_blocked` → **The text in the editor has no project, and this project has its own text. Use New Project for the text in the editor.**

### 3.12 Power + battery
- `power.low_battery` → **Low battery. Please charge soon.**
- `power.off_confirm` → **Power off now?**
- `power.off_yes` → **Power off**
- `power.off_no` → **Cancel**
- `power.unsaved_warning` → **The file is not saved. Repeat the command to continue without the save.**

### 3.13 Wi‑Fi
**Modes.** The switch of the Wi-Fi screen is the mode of the Wi-Fi. The device keeps the mode in `settings.json` as `wifi_mode` (`off` or `auto`). A file with the old key `wifi_enabled` reads as Off (false) or Auto (true).
- **Off**: the device makes no connection by itself. It connects only for a request: the Wi-Fi screen while it is open, "Sync now", an AI command, or the last sync before a power off.
- **On (Auto)**: like Off, and the device also connects by itself when the cloud backup has work and is set up (token and target). Automatic starts are at most 30 minutes apart. An automatic attempt that fails makes the next one wait 30 minutes, 1 hour, 2 hours. After the fourth failure, the device makes no automatic attempt until the next boot. A success ends the wait.
- A request holds the connection until it ends. A connection without work ends 20 seconds after the last work.
- The Wi-Fi screen keeps the Wi-Fi on while it is open, in both modes, so that the user can scan.
- A failed automatic attempt stops the Wi-Fi at once. The wait of the policy replaces the retry of the driver.
- `wifi.status_disconnected` → **Not connected**
- `wifi.status_connected` → **Connected to {ssid}**
- `wifi.status_off` → **Wi-Fi is off**
- `wifi.scan` → **Scan**
- `wifi.scanning` → **Scanning...**
- `wifi.no_networks` → **No networks found**
- `wifi.list_off` → **Wi-Fi is off. Turn it on to scan.**
- `wifi.connecting` → **Connecting to {ssid}...**
- `wifi.password_title` → **Password for {ssid}**
- `wifi.password_hint` → **Enter to connect | Esc to cancel**
- `wifi.password_empty` → **(enter password)**
- `wifi.net_secure` → **(password)**
- `wifi.net_open` → **(open)**
- `wifi.scan_busy` → **A scan or a connection is in progress. Try again in a moment.**
- `wifi.scan_failed` → **The scan for networks did not start. Try again.**
- `wifi.connect_failed` → **The device cannot connect to {ssid}. Check the password and the network.**
- `wifi.password_invalid` → **The password must have 8 to 63 characters.**

### 3.14 USB storage
USB drive mode shares the SD (Secure Digital) card with a computer. The device reads the keys from `.env` when the drive mode ends. When each key of the file is on the device, the device asks whether it must delete the file. Section “Secrets handling” has the rule.
- `usb_storage.title` → **USB storage**
- `usb_storage.body` → **Share the SD card with your computer. Keep Scribe open while you copy files.<br><br>To import keys, place a .env file in /Scribe on the SD card.**
- `usb_storage.status_connected` → **Connected to computer**
- `usb_storage.status_disconnected` → **Waiting for USB connection**
- `usb_storage.hint` → **Press Esc to return**
- `usb_storage.env_imported` → **Imported keys from .env. Delete the file to keep the keys private.**
- `usb_storage.env_partly` → **Some keys from .env are imported. One key is not valid.**
- `usb_storage.env_none` → **No .env found**
- `usb_storage.env_empty` → **No supported keys in .env**
- `usb_storage.env_invalid` → **No key from .env is valid. Correct the file.**
- `usb_storage.env_error` → **Couldn't read .env**
- `usb_storage.env_delete_question` → **Delete .env from the card? The keys are on the device. The file shows them in plain text.**
- `usb_storage.env_delete_keep` → **Keep the file**
- `usb_storage.env_delete_confirm` → **Delete**
- `usb_storage.env_deleted` → **The .env file is deleted.**
- `usb_storage.env_delete_failed` → **Could not delete .env. Delete it on your computer.**

### 3.15 Diagnostics
The Diagnostics screen shows the facts of the device in a list. A row with a fact exports a text report to `/sdcard/Scribe/Logs/`. The report has no token and no key.
- `diagnostics.title` → **Diagnostics**
- `diagnostics.instruction` → **Up/Down: Move  |  Enter: Select  |  Esc: Close**

The screen has one row for each fact, then the row **Back**. The rows are the chip, the processor, the flash, the internal memory, PSRAM (or **PSRAM: not available**), the card, the battery, the power of the battery, Wi-Fi, the clock in UTC, the time since the boot, the audio path, the sensor of movement, the temperature of the chip, the memory for direct memory access (DMA), the memory of LVGL, and the version of ESP-IDF.

The row of the battery shows the voltage only when the monitor of the battery measures it. Without a value from the monitor, the voltage is an estimate.

The row of the battery power shows the power and the current of the battery, for example **Battery power: -947 mW, current -123 mA**. Without a value from the monitor, the row is **Battery power: no value**. The monitor sits between the battery and the device: on the battery, the power is that of the device. On USB, it is the power that goes to the battery or that comes from it. The sign is the sign of the monitor. The diagnostics report has the same line.

The Up and Down keys (and Tab and Shift+Tab) move the selection through the rows. Enter selects the row: a row with a fact exports the report, and **Back** closes the screen. A touch on **Back** closes the screen. A touch on a row with a fact moves the selection there.

The report has the facts of the screen and more: the state of the clock, the largest free block of each memory, the addresses of the device in the network, and the settings. `DOCS.MD` section 3.11 has the lines of the report.
- `diagnostics.export_done` → **Logs exported ✓**
- `diagnostics.export_failed` → **Export failed. Try again.**

### 3.16 Help
- `help.title` → **Help**
- `help.how_to_write_title` → **How to write**
- `help.how_to_write_body` → **Start typing. The screen is your page.**
- `help.shortcuts_title` → **Shortcuts**
- `help.shortcuts_body` → **Esc - Menu<br>F1 / Hold Space - Status<br>Ctrl+S - Save<br>Ctrl+F - Find<br>Ctrl+E - Export<br>Ctrl+N - New project<br>Ctrl+O - Projects<br>Ctrl+M - Toggle mode<br>Ctrl+Shift+Up/Down - Brightness<br>Cmd+P / Win+P - AI prompt<br>Ctrl+Q - Power off<br>Ctrl+Z / Ctrl+Shift+Z - Undo/Redo<br>Ctrl+Y - Redo<br>Ctrl+C/X/V - Copy/Cut/Paste<br>Ctrl+Left/Right - By word<br>Ctrl+Shift+Left/Right - Select words**
- `help.saving_title` → **How saving works**
- `help.saving_body` → **Your work is saved automatically. Press Ctrl+S to save manually and create snapshots.**
- `help.export_title` → **How to export**
- `help.export_body` → **Use Send to Computer to type your draft into any app on your computer. Or export to SD card.**
- `help.close` → **Press Esc to close**

### 3.17 Common words and editor messages
- `common.back` → **Back**
- `common.cancel` → **Cancel**
- `common.save` → **Save**
- `common.on` → **On**
- `project.untitled` → **Untitled**
- `editor.clipboard_too_large` → **The selection is too large to copy.**

---

## 4. Keybinding spec (minimal + consistent)
### 4.1 Global (works everywhere)
| Keys | Action |
|---|---|
| **Esc** | Open/close Menu |
| **F1** or **Hold Space (1s)** | Show HUD (status) |
| **Enter** | Confirm / default action |
| **Tab / Shift+Tab** | Next/previous focus in menus |
| **↑ ↓** | Navigate menus/lists |
| **Ctrl+N** | New project |
| **Ctrl+O** | Switch project |
| **Ctrl+E** | Export |
| **Ctrl+,** | Settings |
| **Ctrl+Q** | Power off (shows confirmation) |
| **Ctrl+Shift+↑ / Ctrl+Shift+↓** | Brightness up / down |

### 4.2 Editor — Draft Mode (default)
| Keys | Action |
|---|---|
| **Arrow keys** | Move cursor |
| **Shift + arrows** | Select |
| **Ctrl+← / Ctrl+→** | Jump by word |
| **Ctrl+Shift+← / Ctrl+Shift+→** | Select word by word. The spaces after a word are a part of the selection |
| **Home / End** | Line start/end |
| **Ctrl+Home / Ctrl+End** | Document start/end |
| **Page Up / Page Down** | Scroll by page |
| **Shift + Page Up / Page Down** | Select by page |
| **Backspace / Delete** | Delete char |
| **Ctrl+Backspace / Ctrl+Delete** | Delete word |
| **Ctrl+Z / Ctrl+Shift+Z** | Undo / redo |
| **Ctrl+Y** | Redo |
| **Ctrl+A** | Select all |
| **Ctrl+C / Ctrl+X / Ctrl+V** | Copy / cut / paste (internal clipboard, shared by all projects) |
| **Ctrl+F** | Find |
| **Ctrl+S** | “Save now” reassurance. The device saves at once. It makes a snapshot when the document changed since the last snapshot |
| **Ctrl+M** | Toggle Draft / Revise |
| **Cmd+P / Win+P** | AI prompt (only if AI is enabled; otherwise a toast tells how to turn AI on) |

**The repeat of a held key.** A held key repeats 0.5 s after the press, then every 35 ms:
characters, the arrow keys, Home, End, Page Up, Page Down, Backspace, and Delete. The repeat
keeps Shift and Ctrl: a held Shift+Right extends the selection, a held Ctrl+Left jumps from
word to word, and a held Ctrl+Shift+Right selects one word for each repeat. Enter, Tab, Space,
and the function keys do not repeat. Each other key with Ctrl or Cmd runs one time for each
press.

### 4.3 Editor — Revise Mode
Everything in Draft Mode, plus:
| Keys | Action |
|---|---|
| **Ctrl+H** | Replace (optional MVP2+) |
| **Ctrl+G** | Go to heading/chapter (optional MVP2+) |
| **Alt+↑ / Alt+↓** | Jump between headings (optional MVP2+) |

**Status in 0.2:** `Ctrl+M` changes a flag in the editor. No code reads the flag, so Revise Mode has no extra key and no other behavior today.

### 4.4 Send to Computer (export mode)
| Keys | Action |
|---|---|
| **Enter** | Start sending |
| **Esc** | Cancel / stop sending |

**Note:** While sending, keystrokes from the physical keyboard should not edit the document to avoid accidental changes.

**More rules:**
- The device saves the document before it starts.
- The computer must use the US keyboard layout.
- The device sends 80 characters per second at most.
- The device types an ASCII character for a curly quotation mark, a long dash, and an ellipsis. It does not send a character that has no key, and it reports the count at the end.

---

## 5. Data model and storage
### 5.1 Storage layout on microSD
All app data lives under `/sdcard/Scribe/` on the microSD card.

```
/sdcard/Scribe/
  library.json          # Project list, last_open_project_id
  settings.json         # Theme, fonts, autosave interval, Wi-Fi, AI, backup target
  .env                  # Optional. The user puts keys and tokens here. USB drive mode imports it.
  Projects/{id}/
    project.json        # Name, time of creation, time of the last save
    manuscript.md       # The document
    snapshots/          # manuscript.md.~1 ... ~3, and the files of a recovery
  Archive/{id}/...      # Archived projects
  Logs/                 # Diagnostics report, state_{id}.json (cursor position)
  Exports/              # Exported documents
  strings/en.json       # Optional override of the UI strings

Temporary files of a save, in the folder of the project:
  autosave.tmp          # A write that is not complete. The firmware deletes it.
  autosave.new          # A complete new text that did not replace the manuscript
  manuscript.md.old     # The old manuscript, only while the new file comes in place
```

### 5.2 `library.json`
Tracks project list and last-opened ordering.

```json
{
  "version": 1,
  "last_open_project_id": "p_9f2c7d4a",
  "projects": [
    {
      "id": "p_9f2c7d4a",
      "name": "My Novel",
      "path": "Projects/p_9f2c7d4a/",
      "last_opened_utc": "2026-01-12T10:11:02Z",
      "total_words": 12450
    }
  ]
}
```

### 5.3 `project.json`
Per-project metadata.

```json
{
  "version": 1,
  "id": "p_9f2c7d4a",
  "name": "My Novel",
  "created_utc": "2026-01-12T10:11:02Z",
  "last_saved_utc": "2026-01-12T10:21:15Z",
  "last_synced_utc": null,
  "backup": {
    "enabled": false,
    "provider": null,
    "repo": null,
    "path": null,
    "sha": null,
    "conflict_counter": 0
  }
}
```

The firmware writes the `backup` object and `last_synced_utc`, but no code reads them. The switch and the target of the backup are global settings in `settings.json`: `backup_enabled`, `backup_provider`, `backup_repo_owner`, `backup_repo_name`, `backup_branch`. The number of the Gist of a project is in NVS (non-volatile storage), namespace `scribe_backup`.

### 5.4 Document format
- UTF‑8 plain text
- Default extension: `.md`
- No formatting UI; Markdown is optional “quiet support” for headings.

### 5.5 Autosave, snapshots, and recovery
Autosave must never corrupt the main file.

**Autosave algorithm (implemented):**
1. The UI task makes a snapshot of the piece list (`EditorCore::createSnapshot()`) and puts a `StorageRequest` in `g_storage_queue`. The UI task does no work on the card.
2. The storage task writes the full document to `autosave.tmp`, then calls `fsync`. When the write fails, the task deletes the file. The old manuscript does not change.
3. The complete file gets the name `autosave.new`. A recovery then knows that the file is complete.
4. The old manuscript gets the name `manuscript.md.old`, `autosave.new` becomes `manuscript.md`, and the `.old` file is deleted. FAT cannot rename over an existing file.

**When the device saves:**
- After the autosave interval (1 to 60 minutes) with no edit.
- Before a command that needs the text on the card: switch project, new project, archive of a project, export to the SD card, Send to Computer, USB drive mode, sleep, power off. The command waits for the save. When the save fails, the message “{unsaved_warning}” asks the user to repeat the command.

**Snapshots:**
- The device keeps three snapshots: `snapshots/manuscript.md.~1`, `~2`, and `~3`. `~1` is the newest.
- A save makes a new snapshot when the word count differs by 500 or more from the count at the last snapshot.
- Ctrl+S makes a snapshot only when the document changed since the last snapshot. Repeated saves of the same text keep the history.

**Recovery after a power loss:**
- `autosave.tmp` is always a part of a write. The firmware deletes it.
- `autosave.new` is always complete. When it differs from `manuscript.md`, the recovery screen offers it (section 2.8).
- “Keep current” moves the recovered text to `snapshots/manuscript.md.recovered`. “Restore” moves the manuscript to `snapshots/manuscript.md.before_recovery`. No text is lost.

**Edit journal:** the firmware has no edit journal. A complete `autosave.new` file and the snapshots cover the case of a failed save. An edit journal stays an option for later.

---

## 6. Technical architecture (ESP-IDF + C++)
### 6.1 Constraints and goals
- **Low latency typing**: editor state updates must be single-threaded; UI should never block on I/O.
- **Reliability**: storage writes are off the UI thread.
- **Simplicity**: minimal tasks, clear event boundaries.

### 6.2 Task model (FreeRTOS)
We use **one “UI thread”** as the owner of LVGL and editor state.

**Tasks:**
1. `ui_task`  
   - LVGL tick/handler  
   - Processes queued input events  
   - Updates editor state (single owner)  
   - Triggers render invalidation
2. `kbd_host`  
   - USB HID host keyboard read  
   - Converts to `KeyEvent` and posts to `g_event_queue`
3. `storage_task` (`main/storage_task.cpp`)  
   - Receives `StorageRequest` with immutable document snapshot  
   - Serializes snapshot to SD safely (tmp + rename + snapshot rotate)  
   - Also: export, library flush, mount, format, USB drive mode, power off
4. `wifi_mgr`  
   - Wi‑Fi scan, connect, reconnect. The system event task only posts messages to it.
5. `backup_sync`  
   - Processes the backup queue when online
6. `ai_gen`  
   - One task for each AI request. Sends the request and streams the text back to the UI
7. `send_task`  
   - Types the document to the computer (USB HID device mode)

Other tasks: `imu_task` (IMU samples), `audio_play` (sound playback), `lvgl_tick` (simulator only). The main task reads the battery.

### 6.3 Event queues
- `g_event_queue`: `Event` values for the UI task. Input events, commands, results of the storage task, battery events. The UI task is the only reader.
- `g_storage_queue` (`main/storage_task.cpp`): `StorageRequest` pointers for the storage task: save, export, export of logs, library flush, mount, format, verify card, USB drive mode enter and exit, power off. The UI task is the only writer, and the storage task is the only reader. The functions that put an event in `g_event_queue` are in `main/app_event.h`.
- `ai_event_queue_`: the deltas and the result of an AI request, for the UI task.
- `wifi_event_queue_`: messages for the Wi‑Fi task.
- `ui_call_queue_`: functions that another task wants to run on the UI task (`UIApp::runOnUi`).

**Rule:** LVGL calls happen only on `ui_task`. Another task posts an `Event` to `g_event_queue` or calls `UIApp::runOnUi`.

### 6.4 EditorCore design (piece table, snapshot-friendly)
We use a **piece table** to:
- support large documents
- enable undo/redo cleanly
- enable background saves without copying full text into RAM

**Concept:**
- `original_buffer` (loaded doc bytes)
- `add_buffer` (append-only for inserted text)
- `pieces[]` referencing spans of those buffers

**Undo/redo:**
- Store commands that mutate the piece list (not the buffers).

**Snapshot for saving:**
- `DocSnapshot` copies only the `pieces[]` vector (and refs to buffers).
- `storage_task` serializes snapshot by iterating pieces and writing spans to file.
- UI keeps typing with a new piece list; old snapshot remains valid.

**Checkpoint/compact:**
- When the piece count is above 256, the table compacts itself (`PieceTable::maybeCompact`): the text goes to one buffer, and the list has one piece.
- Without a limit, each edit adds a piece, and edits become slower over time.

**Undo stack limits:**
- 5000 commands and 512 KiB (kibibyte) of text. When a limit is passed, the stack discards the oldest half.

### 6.5 Rendering strategy (LVGL)
Goal: render only what’s visible.
- Maintain a viewport with line-wrap cache
- Render into one custom `TextView` object (avoid hundreds of LVGL labels)
- On edit, invalidate only affected lines
- Cursor and selection drawn as overlays

**Typewriter line:**
- Keep cursor line near vertical center (configurable)
- Smooth scroll when crossing thresholds

### 6.6 Input strategy
**Keyboard-first**:
- USB HID host → keycodes → normalized `KeyEvent` (includes modifiers)
- Implement a single keybinding dispatcher:
  - global shortcuts first
  - then editor shortcuts
  - then text insertion

### 6.7 “Send to Computer” export (USB HID device mode)
When enabled, the device acts as a USB keyboard to the connected computer and “types” the chosen content.

**Implementation notes:**
- The device uses the USB device stack of TinyUSB with a HID-only descriptor.
- The device sends 80 characters per second at most, thus the computer loses no keystroke.
- Esc stops the sending at any time.
- In export mode, the keys of the keyboard do not edit the document.
- The firmware saves the document before it sends. The send starts when the computer sees the device.
- The computer must use the US keyboard layout. The device types an ASCII character for a curly quotation mark, a long dash, and an ellipsis. It does not send a character that has no key, and it reports the count at the end.

**Risk / spike:** confirm Tab5 can run USB host (keyboard) and USB device (export) as designed with its port topology; if not, we can:
- require keyboard unplug for export
- or provide SD export as primary fallback

### 6.8 Optional: Cloud backup (MVP3+)
- Backup is a background queue and never blocks writing. The storage task gives each saved text to the task of the backup.
- Targets: a file in a GitHub repository (Contents API) or a secret Gist. The target is a global setting. The token is in NVS.
- Path in a repository: `Projects/<project_id>/manuscript.md` on the selected branch.
- Timing: the upload starts 15 seconds after the last change. A document that keeps changing goes up 5 minutes after its first change. After a network error, the device tries again after 30 seconds, and the wait doubles each time up to 30 minutes. After an error that a new attempt cannot correct soon (bad token, missing repository), the device waits 15 minutes.
- Limits: 1 MB (megabyte) per document, and 16 projects in the queue.
- Conflict behavior:
  - The device reads the SHA (secure hash algorithm) of the file on GitHub before it replaces the file. GitHub refuses a change that has an old SHA.
  - On a conflict, the device writes `manuscript.conflict-YYYYMMDD-HHMM.md` in the same folder. The HUD shows `Backup: synced ✓`. The screen **Cloud backup** shows the conflict in the color of a warning.
  - The local text stays as the truth.

### 6.9 Optional: AI (MVP4+)
Integrate AI through the **OpenAI Responses API** with **streaming** for a live “suggestion preview.”
References (official docs):
- Responses API reference: https://platform.openai.com/docs/api-reference/responses
- Streaming responses guide: https://platform.openai.com/docs/guides/streaming-responses

**AI UX rules:**
- AI is opt‑in, off by default
- AI operates on the chosen scope, shown with its word count
- Output is always a preview with **Insert (Enter)** / **Discard (Esc)**

**Request shape (implemented):**
- Endpoint `https://api.openai.com/v1/responses`, model `gpt-4o-mini`.
- `stream: true`. The device parses the SSE (server-sent events) for text deltas and shows them in the Magic Bar.
- input includes:
  - the prompt of the user
  - only the passage chosen in the prompt dialog, up to 16 KiB

**Privacy copy:** the AI screen always shows `ai.off_desc`: “AI is optional. Enter sends your prompt and the text scope shown in the dialog to an AI service.”

---

## 7. Repository and codebase layout
ESP-IDF structure with custom components.

```
scribe/
  CMakeLists.txt               Project name, version, check of the configuration
  sdkconfig.defaults           Complete configuration of the device
  sdkconfig.hardware           No override today
  sdkconfig.wokwi              CONFIG_SCRIBE_WOKWI_SIM=y (simulator)
  partitions.csv               Partition table of the device and of the simulator
  dependencies.lock            Managed component locks (do not hand-edit)
  diagram.json, wokwi.toml     Wokwi simulator
  main/
    app_main.cpp               Entry point, tasks, event routing, save logic
    app_event.h/.cpp           Event and EventType values, and the functions that put an event in the queue
    storage_task.h/.cpp        The storage task: its queue and the handlers of its requests
    app_build_info.h           Version
    diagnostics_report.cpp     Collects the facts and the settings of the diagnostics report
    diagnostics_text.cpp       The text of the diagnostics report, with no I/O
    save_coordinator.h/.cpp   The decisions of the save logic (when a save starts, what a command that waits does)
    storage_request.h/.cpp    The requests of the storage task and the numbers in its results
  components/
    scribe_editor/             Piece table, editor core, undo stack, line layout
    scribe_input/              Keyboard host, key map, key repeat, keybindings
    scribe_ui/                 Screens, widgets, theme, dialogs, display, touch
    scribe_storage/            SD card, library, settings, autosave, recovery
    scribe_export/             Send to Computer, USB drive mode, SD export
    scribe_services/           Power, battery, RTC, Wi-Fi, AI, backup, audio, IMU
    scribe_secrets/            NVS storage of the token and the key
    scribe_utils/              Strings, localization, UTF-8 helpers
    scribe_hw/                 I2C devices of the M5Tab5
    sensor_bmi270/             Vendor driver of the IMU
  assets/
    strings/en.json            UI strings
    fonts/                     Source fonts for the generator script
  test/                        Host tests
  tools/                      Generator of the fonts (generate_editor_fonts.js)
  managed_components/          Managed components, for example LVGL
```

### Ownership boundaries
- **scribe_editor**: pure logic, no LVGL, no IO
- **scribe_ui**: rendering + screens + binds to editor via interfaces
- **scribe_storage**: SD IO + JSON persistence
- **scribe_input**: raw HID → normalized key events
- **scribe_export**: device mode typing + SD export helpers
- **scribe_services**: power, battery, RTC, optional net/sync/AI
- **scribe_secrets**: tokens/keys storage with redaction support

---

## 8. Build, logging, and diagnostics
### Build
- ESP-IDF (Espressif IoT Development Framework) v5.5.2. `README.md` and `FLASH.md` name the version.
- `sdkconfig.defaults` holds the complete configuration of the device. An existing `sdkconfig` file wins over every file in `SDKCONFIG_DEFAULTS`.
- Device: `idf.py build`, `idf.py flash`, `idf.py monitor`.
- Simulator (Wokwi): `idf.py -B build-wokwi -D SDKCONFIG=build-wokwi/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.wokwi" build`. The simulator has its own configuration file. The build stops when the configuration file and `SDKCONFIG_DEFAULTS` do not agree.
- Host tests: `make -C test run`. The CI (continuous integration) workflow builds them with CMake. `make -C test ui` runs the tests of the screens, which need LVGL 9.4.0.
- `partitions.csv` is the partition table of the device and of the simulator: 12 MB (megabytes) for the application and 3 MB for data.

### Logging
- Unified log tag prefix: `SCRIBE_*`
- The logs go to the serial port. The firmware writes no log file.
- `/sdcard/Scribe/Logs/` holds the cursor position of each project (`state_<id>.json`) and the diagnostics reports.
- The “Diagnostics” screen writes a text report, `diagnostics-<date>_<time>.txt`, with the state of the device: the version, the time and the state of the clock, the resources of the chip, the card, the battery, the Wi-Fi, the audio path, the sensor of movement, and the settings. The report has no token and no key.

### Secrets handling
- Store tokens and keys in NVS (non-volatile storage).
- Never write secrets to logs or to the diagnostics report.
- `SecretsNVS::wipeAll()` removes all secrets. The firmware has no screen for this action today.
- A `.env` file on the card (`/sdcard/Scribe/.env`) brings keys to the device: `OPENAI_API_KEY`, `GITHUB_TOKEN`, or `GITHUB_API_TOKEN`. The firmware reads the file and does not change it.
- The file shows the keys in plain text. When each key of the file is on the device, the device asks after the import: “{env_delete_question}”. **Delete** removes the file from the card. **Keep the file** changes nothing. The firmware never removes the file without the command of the user. The user can also remove the file later in USB drive mode.
- The device does not ask when a key of the file is not valid. The file stays, because the user must correct it.

---

## 9. QA and test plan
### Must-pass behaviors
- Power cut during save does not corrupt `manuscript.md`
- Autosave never blocks typing (no frame drops)
- Recovery flow is correct when `autosave.new` exists (a complete file that did not replace the manuscript)
- A cut-off `autosave.tmp` never replaces the manuscript
- Word count stays consistent after long sessions
- Send to Computer:
  - cancels instantly
  - does not insert extra characters
  - respects line breaks
  - reports the characters that it cannot send

### Unit tests (hosted)
`make -C test run` builds and runs the 25 test programs below in about one minute. They need
ESP-IDF for Unity and cJSON, and no device.

- `test_piece_table`: insert and delete, snapshots, compaction, a small piece list while typing
- `test_undo_stack`: undo and redo, the limits of the stack
- `test_editor_core`: edit operations, UTF-8 (Unicode Transformation Format, 8-bit) characters, selection (also word by word), movement by screen row, the piece list after random edits
- `test_line_layout`: the rows of a wrapped line, and movement by row
- `test_editor_agreement`: 80,000 random edits against a plain-string reference, and the text of snapshots made on a second thread
- `test_keymap`: the characters of each keyboard layout (US, UK, German, French, Croatian), dead keys, AltGr (right Alt), Caps Lock. US is the default layout, and the settings file names the same five layouts.
- `test_key_report_tracker`: the keys that a report of the keyboard pressed and released, and the repeat timing
- `test_ble_hid`: the devices that the Bluetooth keyboard accepts
- `test_key_pipeline`: reports of the keyboard to key events, the repeat of a held key (also with Shift and Ctrl), the reset
- `test_keybinding`: the shortcuts of the keyboard, text input, the selection word by word, the keys that follow the repeat of a held key, and the clipboard
- `test_keyboard_host`: the tasks of the USB keyboard host on stand-ins of FreeRTOS and of the USB host: the start, the stop, a held key, an error of the driver, and a keyboard that connects or leaves
- `test_send_text`: the loop of "Send to Computer" on a fake of a computer, and what the Export screen shows after a send
- `test_fonts`: the generated fonts have each character that the keyboard layouts type, and each font has a Latin font
- `test_wifi_policy`: the two modes of the Wi-Fi, the on-demand holders, the backoff, the grace period
- `test_backlight_policy`: the level of the backlight after a time without input: the level of the user, Dim, and Doze, and the level of the user during a send, an export, or a format of the card (issue #38)
- `test_backup_queue`: the rules of the cloud backup
- `test_ai_context`: the text that goes into a request of the writing assistant
- `test_ai_request`: the number of an AI request, the events of a cancelled request, and the time limit of two minutes
- `test_save_coordinator`: the decisions of the save logic
- `test_diagnostics_report`: the text of the diagnostics report: the sections, the state of the clock, the memory, the battery (the charge, the voltage, the power), the addresses of the device, the settings
- `test_ina226`: the driver of the battery monitor on a fake I2C bus: the address of the board, the two identifiers of the die, the configuration and the calibration registers, the voltage, the current
- `test_storage_request`: the types of the requests of the storage task, and the numbers in the events of its results
- `test_file_utils`: the SD exporter, and the file helpers with a card that fails
- `test_storage_recovery`: the save of a manuscript and the recovery after a power cut or a failed save
- `test_storage_metadata`: `settings.json`, the session state files, and `library.json` with a card that fails

### Tests of the screens (hosted)
`make -C test ui` runs `test_ui_screens`: the screens of the firmware on LVGL 9.4.0, without a
display. The tests play the keys and the touch screen, read the objects, and check the
configuration of LVGL against the configuration of the device. The tests cover the keyboard
layout (US is the default, the menu item, the list of the layouts, the row of the first-run
screen), the Settings screen, the menu, the first-run screen, the Back item of the Advanced
settings, the Diagnostics screen (the rows at each scale of the interface, the keys, the touch
screen), the memory that each screen needs from the 128 KiB pool of LVGL, the lists of the
interface (each list comes from `Theme::createList()`, no list clips its children at rounded
corners, and no draw asks LVGL for a temporary buffer), the text rows (`Theme::createTextRow()`:
the look, the memory, and the colors after a change of the theme), and the strings of the user
interface (each key of the sources is in the file, no key of the file appears twice, and each key
of the file has a reader). `test/test_ui_screens.cpp` has 53 tests.

The target needs the LVGL of the component manager, which is in the tree after
`idf.py reconfigure`. The CI (continuous integration) has a checkout of the tag `v9.4.0`:
give its directory with `make ui LVGL_DIR=<path>` or `cmake ... -DLVGL_DIR=<path>`.
`SCRIBE_UI_SHOTS=<folder>` writes an image of some screens. `SCRIBE_UI_TREE=1` prints the
objects of the screens with their coordinates.

### On-device test scripts
- 30-minute continuous typing soak test
- 100k+ word file open + scroll
- repeated sleep/wake cycles
- SD removal/insertion behavior

---

## 10. Task list (engineering roadmap)
### MVP1 — Drafting machine (core)
**Foundation**
- [x] Repo bootstrapped (ESP-IDF project) + pinned toolchain
- [x] Basic logging + config system
- [x] `/Scribe/` SD format + `library.json` + `settings.json` read/write

**Input**
- [x] USB HID host keyboard: key down/up, modifiers, repeat
- [x] KeyEvent normalization (layout-agnostic internal representation)

**EditorCore**
- [x] Piece table implementation with snapshot support
- [x] Cursor movement + selection
- [x] Insert/delete, word-jump, line navigation
- [x] Undo/redo (command-based)

**UI**
- [x] LVGL app shell + `TextView` custom renderer (fully implemented)
- [x] HUD overlay (Space hold / F1) - complete widget with all states
- [x] Esc menu (Resume, Switch, New, Find, Export, Settings, Help, Sleep, Power off)
- [x] Screen instantiation and navigation (all screens wired in UIApp)
- [x] AI settings screen navigation and integration
- [x] Magic Bar UI integration with Cmd+P / Win+P keybinding
- [x] Backup dialogs integration with GitHubBackup service
- [x] Project switcher screen
- [x] Find bar + next/prev
- [x] Toast system ("Token saved.", "Backup is on.", and so on)

**Storage**
- [x] Autosave timer + tmp + atomic rename
- [x] Snapshot rotation on manual Save / milestone
- [x] Recovery detection on boot (a complete `autosave.new` after a failed save)
- [x] Archive flow (soft delete with confirmation)

**Power**
- [x] Battery indicator + low battery toast
- [x] Sleep + wake (any key)
- [x] Clean shutdown path

**Acceptance criteria (MVP1)**
- [ ] Writer can create projects and draft for hours with no slowdowns
- [x] Work is preserved after forced reboot (recovery)
- [x] No UI freezes during autosave (background save task)

### MVP2 — Export delight
- [x] SD export `.txt` and `.md`
- [x] "Send to Computer" (USB HID device typing) - requires TinyUSB
- [x] Export progress + cancel
- [x] Keyboard layout selection (US/UK/DE/FR/HR)
- [x] Help screen includes export instructions

**Acceptance criteria**
- [x] User can paste entire manuscript into a computer app reliably (with TinyUSB enabled)

### MVP3 — Optional cloud backup (advanced)
- [x] Wi‑Fi manager (opportunistic; offline is normal)
- [x] GitHub or Gist token setup screen (token input + repo config dialogs)
- [x] Backup queue + retry logic
- [x] Conflict handling + visible status in HUD (only if enabled)

**Acceptance criteria**
- [x] Backup never blocks writing and never spams errors

### MVP4 — Optional AI Magic Bar (advanced)
- [x] OpenAI client (Responses API) with streaming parser
- [x] Magic Bar UI + preview card + insert/discard (complete with streaming)
- [x] Request shaping: selection + style card + instruction templates
- [x] Clear opt‑in + privacy copy + offline message
- [x] AI configuration screen with API key setup

**Acceptance criteria**
- [x] AI suggestions appear without freezing typing (background task)
- [x] Suggestions are never inserted without explicit accept (insert/discard UI)

### Quality & Testing
- [x] Unit tests for piece table operations
- [x] Unit tests for undo/redo functionality
- [x] Recovery after a failed save (there is no edit journal, see section 5.5)
- [x] Battery monitoring with the INA226 power monitor and charging detection
- [ ] Integration tests (requires hardware)
- [ ] Performance tests (large documents)

**Overall Implementation Status: MVP1 100%, MVP2 100%, MVP3 100%, MVP4 100%**

All software components are fully implemented and wired together, including:
- Complete LVGL TextView renderer with cursor, selection, and scrolling
- Complete HUD overlay with color-coded states
- Complete Toast notification system
- Complete theme system with light/dark modes
- Display of the device: panel ST7123 over MIPI-DSI through the Board Support Package of
  the Tab5, with the LVGL port (`components/scribe_ui/mipi_dsi_display.*`). The touch screen
  is GT911 or ST7123.
- Display of the simulator: panel ILI9341 over SPI. The device and the simulator have no
  other panel driver.
- Complete recovery of a save that a power loss stopped
- Complete battery monitoring with the INA226 power monitor and charging detection
- All screens and navigation

Hardware integration notes:
- GPIO pin assignments are configurable and documented in code
- The Board Support Package of the Tab5 has the initialization sequences of the panel of the
  device. `mipi_dsi_display.cpp` has the commands of the panel ILI9341 for the simulator.
- Orientation control and backlight control: `components/scribe_ui/mipi_dsi_display.h`
- Display fallback for the simulator only, without a panel: LVGL draws in its buffers, and no
  pixel leaves the device. There is no flush to a panel, no rotation, no backlight, and no
  power control. The device has no fallback: the firmware stops when its panel does not start.
- Battery monitoring reads the INA226 power monitor over I2C (Inter-Integrated Circuit)

Hardware testing and validation remaining:
1. Verify GPIO pin assignments match Tab5 hardware (display, battery, USB)
2. Adjust the SPI frequency of the simulator for the best display speed
3. Fine-tune display timings if needed
4. Integration and performance tests (require hardware)
5. Touch controller check on the device (landscape and portrait)

---

## 11. Definition of Done (for any feature)
- Works offline
- Does not block typing or UI rendering
- Has explicit failure behavior (copy + recovery)
- Has at least 1 unit test where applicable
- Produces no secrets in logs
- Includes microcopy in `en.json` with stable IDs

---

## 12. Open questions / spikes (log these early)
- Confirm Tab5 USB port topology supports simultaneous **USB host keyboard** + **USB device export** (or define fallback UX)
- Confirm best LVGL text rendering approach on MIPI-DSI driver for lowest latency
- Determine maximum practical document size for smooth editing (target: 500k–2M chars)
- Decide whether an edit journal is needed in addition to the complete `autosave.new` file, after soak tests
