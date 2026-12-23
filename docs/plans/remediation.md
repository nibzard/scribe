# Scribe reliability, performance and writing experience plan

Baseline commit `91c921b`. This is a design and verification plan. The issues on Forgejo (`https://git.aor.fyi/nibzard/scribe`) are the execution tracker. GitHub is a read-only mirror of the repository. Each numbered change is sized for independent review. Start with 1, then run the storage and editor work independently. Keep refactoring separate from behavior changes.

### First candidate audit, 2026-12-20

Release remains blocked on device checks. A temporary Tab5 benchmark verified a 4 MiB round trip with 65,537 lines. Synthetic key events exercised recovery, edits during save, project switching and reboot. Physical input, actual power cuts, USB transitions, display latency and power measurements remain open. The table records the original candidate checks.

| Step | Host evidence | Remaining work on the device |
| --- | --- | --- |
| 1 | Host CI, injected FAT failures, power cuts at every step of the save, inside the snapshot rotation and inside the repair, restart tests with repair run twice, and both firmware builds | Measure the Tab5 baseline: heap, largest free block, input-to-paint latency. The numbers confirm the limits in `file_utils.h`. |
| 2 | The folder of a project comes from its validated id. An entry whose `path` names another folder is a conflict: nothing reads or writes for it, even when the folder of its id is there. Legacy absolute and relative paths that name the folder of the id are not conflicts. Duplicate ids and FAT case aliases are retained and blocked. | Open a card that an older firmware wrote, with entries in the old path forms. |
| 3 | Settings, library, session and project.json recover a stopped write. A temporary file that the device cannot read stays as ".unverified"; a damaged ".old" does not take the name. Power cuts inside a settings and a library write end in the previous or the newer file, never the defaults. | Repeat the cuts on a spare FAT card. |
| 4 | The check runs on every open and after a refused save. A failed repair does not open or reload the project. `decideRecovery` is one tested function: the user is asked, or the newer editor text wins and the card text goes to the snapshots folder. Restore verifies the preview before a move and rolls back. The snapshot copy comes before the rotation, so a failed copy costs no snapshot; a rotation that cannot move keeps every name; a failed create leaves no folder. | Exercise the real UI queues, card removal and reboot on FAT: the recovery screen with touch and keys, and the decision with unsaved text in memory. |
| 5 | Every reader has a cap; the editor refuses an edit past the same 4 MB, so the device never makes a file it cannot open. A read asks the largest free memory block before it allocates and returns ESP_ERR_NO_MEM. The budget is in the comment at `kMaxDocumentBytes`. The ".env" importer rejects an overlong line whole. | Verify a reopen at the limit and an allocation failure with live snapshots on the device. |
| 6 | 100,000 edit cycles release the buffers. Randomized ASCII and UTF-8 edits (cut at character boundaries) match a reference; the peak of the buffers is bounded by the compaction rule. Oversized undo is defined and reported. | Measure the peak memory during a compaction of a document at the limit. |
| 7 | The coordinator compares the editor revision with the saved revision after a save. Host tests cover a full queue, a stale generation, edits during a save, a newer command, sleep, USB drive mode and power off after a failed save. A format result without text still ends the format. | Exercise the app and UI dispatch together: USB exclusion, shutdown and wake. |
| UX1 | The HUD keeps "Not saved - will retry" until a same-generation save ends well and shows "Waiting for card". The recovery screen shows both versions with word counts. | Check keyboard and touch, the portrait layout, Retry and Details, and the warning across a card removal. |
| 8 | The piece table counts the shares of a snapshot before it appends to its add buffer. Before, ThreadSanitizer reported a data race in 10 of 10 runs of the agreement test; now it reports none in 100 runs and in five runs of 16 seeds. `test_editor_agreement` makes 80,000 random ASCII and UTF-8 edits against a plain-string reference. Five matched runs on one core, with 500 inserts: the long word takes 49–53 µs at `23297f4` and 427,252–428,585 µs at `91c921b`. `48875c3` gave that speed and `23297f4` keeps it. No workload is slower. The text for Send to Computer and for AI requests moves into its task. The benchmark program did not build at `23297f4`; it builds again, and `DOCS.MD` section 3.1.1 has its numbers. | Measure the tail latency of typing on the Tab5 (UX12). The host does not measure the display. The first append after one large edit copies the text of the editor: 98–103 µs after an edit of 1 MB and 1,762–1,902 µs after an edit of 4,000,000 bytes on the host. Measure it on the device. |
| 9 | The AI request holds only the chosen text (`test_ai_context`). The prompt shows the scope and the word count, or "too large". The manuscript is a scope that the user selects. The UI discards the events of an old request by its number (a read of the code: `UIApp` needs LVGL). `test_send_text` runs the loop of Send to Computer on a fake device: stop, a failed key, the line breaks, the replacements, and the characters without a key. `test_backup_queue` plays the task of the backup and GitHub with a clock: 55 tests. Five defects of the backup have a fix: "Sync now" after a failure, the quiet period after "Sync now", the text that went up, a new target during an upload, and a revert during an upload. `test_file_utils` covers the names of the SD exports and multilingual Markdown. | Disconnect Wi-Fi during a backup and change the project during an upload, then compare the files on GitHub. Select "Sync now" with a bad token and confirm that the device waits 15 minutes between two attempts. Send to Computer from a computer with the US layout. |
| 10 | Each candidate has a removal, a use, or a reason in `DOCS.MD` section 3.11. `tools/unused_code.py` reads the dropped sections of the map of the link. 62 functions are in no ELF and stay for a written reason. The Diagnostics screen has keys, a wider list, the clock, the voltage of the battery, and the row "LVGL". The report has seven new lines (`test_diagnostics_report`). Each list comes from `Theme::createList()`. The clip at the corners in the default theme of LVGL asked 12,000 to 47,200 bytes of the pool at each redraw of the ends of a list, and LVGL stops in an endless loop when the pool has no block for it. `tearDown` of each test of the screens fails when a draw asks for a temporary buffer. The rows of the Diagnostics screen are text rows (`Theme::createTextRow()`): 17 rows went from 13,544 bytes to 5,312 bytes on the host. The three TrueType files left the binary (1,284,480 bytes in each). Shift+Page Up and Shift+Page Down extend the selection by a page. The binary of the device went from 6,943,632 to 5,663,376 bytes, and the simulator from 6,828,640 to 5,548,080 bytes. | Open each screen with a list at the scales 50, 100 and 150, and after a session that visited many screens. Read the row "LVGL" each time. Open Diagnostics: read the rows, put a finger on a row with a fact, and export the report with Wi-Fi on. Hold Shift and press Page Up and Page Down in a document of three pages or more. |
| 11 | `main/save_coordinator.h` has the decisions of the save logic (steps 7 and 8). `main/storage_request.h` and `main/app_event.cpp` hold the types of the requests and the functions that put an event in a queue. `main/storage_task.cpp` is the task for the card. `components/scribe_export/send_outcome.h` has the decision at the end of a send, and `components/scribe_services/ai_request.h` the number of an AI request and its time limit (`test_ai_request`, 20 tests). The tests were written from the old code before each move, and they did not change. `DOCS.MD` section 3.12 lists the tasks, each queue and its wait, each operation on the card with its result and its retry, the commands that wait for a save, the work on the card that runs on the UI task, and the rules of cancellation. The functions of the document lifecycle stay in `UIApp`: each one changes the screen. Host tests: 22 programs, 516 tests. | Do the five checks at the end of `DOCS.MD` section 3.12: a card that leaves during a write, a card that comes back, USB drive mode without a card, the power off with text that has no project, and the open of a large manuscript. Review the Wi-Fi, display and backup modules against measured problems before a change. |
| 12 | A read of the code gives the facts that a measurement of the power needs (`DOCS.MD` section 3.13): the wake-ups without input (the system tick at 100 Hz, the `lvgl` task, `ui_task` and `imu_task` at 4 Hz), sleep and wake, power off, the C6 that has power from the boot, and five `TODO` lines in `power_manager.cpp`. `ISSUES.md` has the state of each open issue with its next step, and `TODO.md` has the table of the measurements with their conditions. `KeyRepeater` makes the first repeat of a held key 500 ms after the press, then one each 35 ms, and the repeat keeps Shift and Ctrl (`test_key_pipeline`, `test_keybinding`). Ctrl+Shift+Left and Ctrl+Shift+Right select word by word (`EditorCore::moveCursorWordSelect()`; `test_editor_core` has three tests). Host tests: 22 programs, 521 tests. | Measure the current in each state of the table in `TODO.md` with a USB-C power meter (#32). Check Ctrl+Shift+arrows and the repeat on a USB keyboard and on a Bluetooth keyboard (#29). Then change one issue at a time, with the same conditions before and after: #33, #34, #36, #37, #38. |
| 13 | Seven tracked logs left the repository, and `.gitignore` has `/idf_*.log`. `ISSUES.md` and `TODO.md` agree with the tracker. `M5Tab5-UserDemo/` (459 files) is reference code that the build does not read. `test_fonts` proves that the generated fonts have each character of the five keyboard layouts. The 92 font files cost 3,197,332 bytes of the 5,668,624 bytes of the application. A clean clone builds the two targets with 0 warnings (`scribe.bin` is 5,668,624 bytes for the device and 5,552,784 bytes for the simulator), and the tests of the tools pass before and after the builds. The repository keeps `managed_components/` (34 components). Four files of two components have a local patch: `docs/patches/managed-components.patch` has the patch, and `tools/check_managed_components.py` has the SHA-256 of each file. The configuration runs two checks (`tools/check_sdkconfig.py` and `tools/check_managed_components.py`) and stops on an old `sdkconfig` or on a component without its patch. Nine negative tests ran in a configuration with ESP-IDF v5.5.2 (`DOCS.MD` section 3.14). | The fonts on the display with each keyboard layout. The Tab5 completes the release scenario below. The two checks have no run on Windows. |
| UX7, part 1 | The list of Settings → Font size has the sizes of the generated fonts and no other size. Left and Right on the row go from one size to the next. A stored size that the fonts do not have shows as the nearest size. `test_fonts` proves that the three families have the same sizes from the smallest. The tests of the screens prove the list, its start, and the steps. | The list has its rows on the first open, and the editor shows each size (`TODO.md`). The rest of UX7 is open. |

Step 12 has its facts from the code and waits for the measurements on the device. Step 13 has its host part (`DOCS.MD` section 3.14), and the Tab5 must run the release scenario below. UX7 has its first step in the table. UX2–12 remain separate work. For rollback, revert the corresponding change and test older firmware on a disposable card copy before rollout. Keep recovery snapshots intact.

## Release criteria

- A failed operation never silently replaces a manuscript, consumes the only recovery copy, or reports an unsaved revision as saved.
- Opening, editing, saving, exporting and reopening preserve the intended project and exact Markdown bytes, including empty content and multilingual text.
- A supported workload has bounded memory use. Establish file limits from Tab5 measurements with concurrent saves and network services. Larger inputs fail visibly while the current document remains usable.
- Preserve startup, keyboard responsiveness, USB operation and battery life. Record the baseline and compare identical workloads before merging performance or power changes.

## P0 · Protect manuscripts and memory

### 1. Build the regression harness first

Keep the nine existing host suites green. Add temporary-directory storage tests with injectable failures for stat, open, short reads and writes, flush, close, rename and unlink. Simulate FAT refusal to replace existing destinations. Restart after each mutation and run recovery twice to prove it is repeatable. Compare file bytes, project identity, dirty state and visible errors. Use disposable fixtures only. Add host CI and compile both hardware and Wokwi configurations.

Capture baseline editor timings, peak heap, largest free block, PSRAM, firmware size and input-to-paint latency. Record build flags, board, document and sample counts. The earlier synthetic host results are reproduction hints, not device targets.

### 2. Resolve project identity before touching files

In project_library, ui_app, autosave, recovery, session state, archive, export and GitHub backup, use one validated project location. Inventory legacy absolute and relative paths. Normalize unambiguous aliases. Reject missing, conflicting or duplicate mappings before repair or writes. Preserve ambiguous folders for manual recovery.

**Pass when** a library entry pointing A at B cannot change B, create a shadow copy of A or report a successful save. Valid legacy cards still reopen the same project after restart.

### 3. Recover interrupted writes consistently

After 1, define replacement and repair rules in file_utils for settings, library, session and project metadata. Distinguish missing files from I/O errors. Keep the prior valid version until replacement succeeds. Recover a valid old file before applying defaults. Validate JSON and distinguish a complete candidate from a partial temporary file. Preserve conflicting copies when validity is uncertain.

**Pass when** every simulated interruption leaves the previous or new complete version accessible. A failed rollback is surfaced. Restarting twice never discards the last valid file. Repeat representative cuts on a spare FAT card.

### 4. Make recovery mandatory on every project open

After 2–3, route startup, project switching, remount and USB return through a shared recovery check. Inspect manuscript, old copy and completed autosave before cleanup. Block saving to unresolved projects. Treat a successful zero-byte read as valid. Preserve the existing manuscript before restore and use collision-safe snapshot names. Keep the prompt and candidates on failure. Confirm restore only after persistence succeeds.

**Pass when** booting B then opening interrupted A offers recovery before any overwrite. Test empty, identical, differing, unreadable and missing files, both user choices, failed snapshot moves, full queues, removal during restore and reboot before completion. Verify previous snapshots survive.

### 5. Bound reads and imports

After 1, check file sizes and available allocation budget before loading. Account for editor buffers, layout and outstanding snapshots. Apply separate limits to metadata and manuscripts. Handle short reads and allocation failures without replacing the open document. Reject an entire overlong .env line before processing any fragment. Report import errors without logging values.

**Pass when** zero, boundary and oversized inputs behave predictably, malformed imports leave valid credentials intact and the user can still save the previous document.

### 6. Reclaim editor memory safely

After 1, compact piece_table on excessive unused bytes as well as piece count. Reset storage when empty. Preserve immutable outstanding snapshots and replace the deprecated shared ownership check under a documented threading model. Define oversized undo behavior before mutation and communicate any loss of undo capability. Verify history limits after undo and redo.

**Pass when** 100,000 insert/backspace cycles end with zero live text and no growing insertion buffer. Repeat with held snapshots, large replacements and randomized UTF-8 edits against a reference string. Compare snapshot bytes and bound peak memory during compaction.

## P1 · Make interactions reliable and responsive

### 7. Make asynchronous completion reliable

After 4, test app_main and ui_app with full queues, allocation failures, slow storage and out-of-order results. Require save-dependent commands to retry or fail visibly if dispatch fails. Reserve a reliable completion path for format, export, save, sleep and shutdown. Tag results with project generation and revision. Preserve edits typed during a save. Ensure USB sharing and firmware writes are mutually exclusive.

**Pass when** each accepted command has one terminal outcome, no screen remains busy indefinitely, stale callbacks cannot clear newer edits, and disconnecting USB restores a usable card or an actionable error. Exercise sleep, power-off and repeated commands during failures.

### 8. Reduce typing latency and document copies

After 6, profile word-boundary scans and column calculation separately. Maintain local counts for ordinary edits with a verified fallback for complex changes. Align getTextAroundCursor with UTF-8 character boundaries or remove it if unused. Use textRef for immediate comparisons and pass owned buffers by move across task boundaries. Measure copy-on-write costs before changing snapshot design.

**Pass when** reference counts, cursor positions, selection, undo and layout agree after randomized edits. Benchmark 500 appends to 1,000 and 100,000 character words, ordinary paragraphs, edits near the start and concurrent autosave. Proposed target is at least 2× faster on the long-word benchmark with no more than 5% median regression on normal typing over repeated matched runs. Verify device tail latency separately.

### 9. Bound online work and verify export fidelity

After 5 and 7, budget AI context, preserve selected text, label any truncation and make full-document transmission explicit. Cancel stale streams on project switches. Check backup retry behavior after Wi-Fi loss and project changes. Test SD export name collisions, plain text and Markdown, USB HID cancellation and supported keyboard layouts.

**Pass when** delayed responses cannot affect another project, offline failures preserve local saves, backups match the intended revision, SD copies match expected bytes and unsupported HID characters are reported clearly. Use fake services and synthetic documents for automated tests.

## P2 · Simplify maintenance and improve power use

### 10. Resolve unused and incomplete UI paths

Inspect both build configurations, linker maps, callbacks and tests before removal. Start with HUDOverlay. Review editor find, selection and page navigation, Wi-Fi scheduling, IMU shake, battery helpers, session and library setters, settings updates, editor loading and text-view helpers. Keep documented hardware, credential management and test interfaces where needed. Verify advanced settings Back with keys and touch. Keep the simulator display fallback and implement or explicitly flag unsupported flush, rotation, backlight and power controls.

**Pass when** each candidate has a removal, supported use or documented retention reason. Both configurations compile, UI navigation works and measured binary changes are recorded.

### 11. Separate responsibilities in small changes

After 4 and 7–9, extract document lifecycle and save coordination first, then storage request ownership, AI cancellation and export sequencing from app_main and ui_app. Keep LVGL mutations on the UI task and serialize card mutations. Review Wi-Fi, display and backup modules against measured problems before splitting further.

**Pass when** characterization tests pass unchanged across each extraction and task ownership, retry rules and cancellation are documented in DOCS.MD.

### 12. Measure power changes through existing issues

Use [#32](https://git.aor.fyi/nibzard/scribe/issues/32) for the baseline. Verify existing event-driven behavior against [#33](https://git.aor.fyi/nibzard/scribe/issues/33) and keyboard repeat against [#29](https://git.aor.fyi/nibzard/scribe/issues/29) before changing either. Measure [Wi-Fi #34](https://git.aor.fyi/nibzard/scribe/issues/34), [USB sleep #36](https://git.aor.fyi/nibzard/scribe/issues/36), [frequency scaling #37](https://git.aor.fyi/nibzard/scribe/issues/37) and [dim/doze #38](https://git.aor.fyi/nibzard/scribe/issues/38) individually. Verify peripheral shutdown and restart order.

A read of the source of ESP-IDF v5.5.2 (2026-12-23) shows that the power management of
ESP-IDF changes nothing on the M5Tab5 while the display is on. [#37](https://git.aor.fyi/nibzard/scribe/issues/37)
needs a design that stops the display (`DOCS.MD` 3.13, `TODO.md`).

**Pass when** repeated sleep/wake cycles preserve text, keyboard, touch, display, storage and connectivity. Compare current draw and wake latency with identical brightness and radio conditions. Revert changes that impair save safety or reliable wake.

### 13. Clean the repository and verify a release candidate

Review tracked logs, ignore future generated logs, reconcile stale task documents with the tracker and separate reference firmware from runtime builds. Check generated font variants against glyph tests and flash maps. Demonstrate reproducible dependency restoration from a clean checkout before removing any vendored sources. Preserve licenses and local patches.

**Pass when** a clean checkout builds both targets, fonts cover supported languages, host suites pass and a Tab5 completes the release scenario below.

## Writing experience roadmap

The default experience is to open the last manuscript, resume at the same line and start typing. Keep the manuscript and caret visible while writing. Reveal controls on demand and keep unresolved risks visible. All essential writing and recovery flows must work offline.

**Sequence.** Include basic save warnings and recovery controls from UX1 in the safety candidate. The first writing release completes UX1–UX7, including the recovery preview, project search and restore, and live appearance controls. Deliver UX8–UX11 in smaller follow-ups. Run UX12 at baseline and for every candidate. Step 10 must check planned uses here before removing code.

### UX1. Save feedback and recovery decisions

Build on steps 2–5 and 7. Keep routine saves quiet. Show editing, saving, saved and delayed states in the glance view. Briefly confirm explicit saves. Keep a visible warning with Retry and Details while writing is held in memory or a save has failed. Keep backup status independent. Evaluate shorter idle saves and a maximum interval during continuous typing against SD wear, latency and power.

Show saved and recovered previews with project name, word counts, changes and trustworthy timestamps when available. Stack the two versions in portrait. Offer Keep saved and Restore recovered. Only confirm that both copies are safe after verifying preservation.

**Pass when** removing a card mid-sentence leaves the caret usable and the risk visible. Reinsert, retry and verify the exact text. Repeat step 4 with keyboard and touch, including a zero-word draft and failed preservation. A stale completion cannot clear a newer warning.

### UX2. Typography and shared visual design

Start with the editor, then migrate screens as they change. Use an 8 px spacing grid at reference scale, responsive margins, separate UI and writing type, consistent borders, corners, icons, focus rings and generous touch targets. Provide high contrast. Keep existing preferences on upgrade. Use Paper for fresh installations after panel validation.

| Theme | Background | Text | Accent |
|---|---|---|---|
| Paper | `#F6F2E9` | `#292721` | `#8B6246` |
| Ink | `#171918` | `#E5E5DE` | `#A7BEAC` |
| Fog | `#E9EDEE` | `#252D32` | `#426778` |
| Midnight | `#101417` | `#D4DDE3` | `#85AFC6` |

Evaluate Source Serif 4, Literata, Atkinson Hyperlegible and IBM Plex Mono alongside Ubuntu, Montserrat and DejaVu Sans. Check licensing, accented Latin coverage, flash footprint and draw cost before bundling. Reuse LVGL components for lists, rows, pickers, dialogs, banners, progress and empty states. Centralize navigation, focus restoration and commands as part of step 11.

**Pass when** device screenshots in both orientations show legible text, selected text, focus and errors at minimum and maximum scales. Check long translated labels, color-independent status cues and the smaller simulation viewport.

### UX3. Typing, scrolling and touch

Pair with step 8. Tune line height, paragraph spacing, punctuation wrapping, selection and caret visibility. Preserve the active line through rotation, overlays and reflow. Support tap to place, double-tap to select a word, long-press and handles for selection, and swipe to scroll. Dismiss safe overlays by tapping outside. Profile partial redraws, glyph measurement caching, widget reuse and allocation before optimizing.

**Pass when** keys and touch agree on UTF-8 boundaries and wrapped lines. Closing an overlay restores selection, caret, viewport and immediate typing. Verify long paragraphs, rapid repeats and simultaneous saves against UX12.

### UX4. Writing modes and glance view

Offer Draft with centered typewriter scrolling, Focus with gentle paragraph dimming, and Review with ordinary scrolling and navigation tools. Preserve the existing normal scrolling preference. Switch in place. Replace the active fixed HUD in screen_editor with temporary top and bottom overlays. Keep the separate unused HUDOverlay candidate in step 10 distinct.

Hold Space to see project, today and total words, local save, battery and time. Release to hide. Offer optional session words, duration, reading time, daily goal, charging and last backup details. Allow hiding all counts. Define today separately from session and test date rollover.

**Pass when** a normal Space inserts exactly one space, a glance leaves text unchanged, and release or keyboard disconnect clears the overlay. Showing it never reflows text or hides a save warning. Dimmed paragraphs remain readable.

### UX5. Command palette and consistent controls

Add a local searchable command registry with fuzzy matching, recents, project titles, contextual commands, direct settings and shortcut hints. Open with Ctrl+K after checking conflicts. Provide a touch entry point. Keep Ctrl+O/F/S and Ctrl+comma. Use arrows to navigate, Tab between groups, Enter to confirm and Escape to unwind one layer. Keep F1 for the existing HUD shortcut and expose contextual help in the palette. Check shortcuts against SPECS.md, keyboard layouts and issue #29.

**Pass when** typing “font”, “dark”, “backup”, “wifi” or a project title reaches the intended action offline. Destructive commands require confirmation. Keyboard and touch can complete and exit every flow without losing editor focus.

### UX6. Project library

After steps 2–4 and 7, show recent and pinned manuscripts, searchable titles, short previews, word counts and last edit times. Sort by edit time, title or length. Provide New, Open, Rename (F2), Duplicate, Archive, Undo archive and an archive browser with Restore. Keep stable IDs during rename and assign a fresh ID on duplicate. Load previews incrementally.

**Pass when** a writer can find, rename, duplicate, archive and restore without a computer. Test name collisions, interrupted moves and full cards. Reopening restores the cursor and viewport without modifying another project.

### UX7. Live settings

Group controls under Writing, Appearance, Device, Connections, Files and Advanced. Preview theme, font, size, line and paragraph spacing and margins on the actual manuscript. Use a side panel or compact sheet according to orientation. Enter applies, Escape reverts, and each category supports reset. Remember focused rows.

**Pass when** cancel restores the previous appearance and reading position, confirmed preferences survive restart, and preview never changes document bytes or undo history.

### UX8. Review tools and chapters

Add find and replace with match counts, replace-all preview and bounded undo. Add heading jumps, bookmarks and a Markdown outline. Evaluate optional heading styling, configurable shortcuts and chapter splitting after navigation works. Keep styling visual and preserve plain Markdown. For splitting, preview outputs, retain the original and handle collisions.

**Pass when** multilingual search, replacement and heading jumps work on long documents. Cancel is lossless, oversized edits follow step 6 and styling alone produces byte-identical exports.

### UX9. Export, backup and version history

Build on step 9. Present Save a copy, Send to computer, Open USB drive and Back up now with destination, instructions, progress, supported cancellation, result and a route back to writing. Browse snapshots, preview differences and restore as a separate project.

**Pass when** a writer can identify the destination before confirming, distinguish local save from remote backup and recover a prior version without overwriting the current one. Test interrupted transfers and unsupported HID characters.

### UX10. Optional writing assistant

Use step 9's scoped requests. Show selected text, paragraph or full manuscript scope and word count before transmission. Require explicit full-document selection. Offer rewrite, shorten, expand, grammar, clarity, alternatives and custom instructions. Preview changes with Replace, Insert below, Regenerate and Discard. Hide assistant controls when disabled.

**Pass when** a mock service receives only the chosen context. Accepted text undoes in one action. Cancel, offline failure and late replies after project changes leave the manuscript untouched.

### UX11. First run and accessibility

Offer a short welcome, keyboard layout selection and first manuscript creation. Defer connections, accounts and optional guidance. Resume directly on subsequent boots when safe. Provide actionable card troubleshooting, contextual shortcut help and high-contrast controls from first run.

**Pass when** a first-time writer can reach a saved sentence offline without a tutorial, and a returning writer resumes at the prior position. Test onboarding and recovery with touch and keyboard independently, including large text.

### UX12. Device measurements and usability checks

Use the step 1 baseline on Tab5. These are proposed targets pending measurement. Measure physical key-to-visible-change latency separately from software event timing. Record sample counts, median and 95th percentile under normal typing, long manuscripts, autosave, backup and AI streaming.

| Interaction | Target |
|---|---|
| Key to visible text | Median under 30 ms, 95th percentile under 50 ms |
| Palette ready for input | Under 100 ms |
| Glance view and settings preview | Under 50 ms each |
| Ordinary screen change | Under 150 ms |
| Lost keys, unexplained cursor jumps, silent save failures | Zero in the test run |

Observe first-time and returning writers starting a draft, finding a project, changing typography, recovering text and exporting. Record time, wrong turns, requests for help and whether they can tell which copy is saved. Compare against the original firmware. Recheck memory, flash, battery and wake behavior with steps 6, 12 and 13.

## Delivery and rollback

Use the repository feature workflow for implementation, one focused PR per change. Include failing regression evidence, test results and rollback notes. Update DOCS.MD for behavior changes and LESSONS_LEARNED.md after debugging. Track open work in the issues on Forgejo (`python3 tools/forgejo.py`) and reuse existing issues. Avoid irreversible on-card migrations. Before any storage rollout, test old firmware against a disposable copy of the resulting card layout.

First candidate includes 1–7 and the essential UX1 warnings and recovery decisions once all safety checks pass. Use the writing release sequence above. Ship cleanup and power changes separately. Stop rollout on any unexplained byte mismatch, false save confirmation, unavailable recovery copy or failed wake.

**Device release scenario** — Start with two projects on a spare card. Edit multilingual Markdown, interrupt a save, boot into the other project, reopen and restore, edit during autosave, export, enter and exit USB mode, disconnect Wi-Fi during backup, sleep and wake, then reboot. Compare both manuscripts, recovered versions, exports and cursor state against fixtures. Attach timings, memory peaks, power readings and remaining limitations to the release review.
