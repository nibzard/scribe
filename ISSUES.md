#2 - FIX � Typewriter mode: active line stays centered - https://github.com/nibzard/scribe/issues/2 - DONE
#11 - FEAT � Autosave interval setting - https://github.com/nibzard/scribe/issues/11 - DONE
#22 - FIX � Landscape writing area width not responsive - https://github.com/nibzard/scribe/issues/22 - DONE
#24 - FEAT � Typewriter mode toggle (Normal vs Centered) - https://github.com/nibzard/scribe/issues/24 - DONE
#28 - FIX ? Typewriter toggle does nothing (caret drifts to bottom) - https://github.com/nibzard/scribe/issues/28 - DONE
#39 - FIX — Device boot loop: capture the reset reason and harden the display-init failure path - https://github.com/nibzard/scribe/issues/39 - PR #41 (cause: the USB cable)
#32 - CHORE — Power measurement baseline with a USB-C power meter - https://github.com/nibzard/scribe/issues/32 - PR #44 (die temperature); meter pending
#33 - FEAT — Event-driven UI loop: remove the 5 ms polling in ui_task, the LVGL tick, and kbd_host - https://github.com/nibzard/scribe/issues/33 - PR #42 (idle verified; keyboard pending)
#34 - FEAT — Power the Wi-Fi chip (C6) only when needed: Off/Auto modes and Sync now - https://github.com/nibzard/scribe/issues/34 - draft PR #46 (blocked by #45)
#35 - FIX — Audio off at boot; IMU at 4 Hz or on its motion interrupt - https://github.com/nibzard/scribe/issues/35 - PR #43 (verified)
#36 - FEAT — Stop the USB host before sleep and restart it on wake; test USB remote wakeup - https://github.com/nibzard/scribe/issues/36 - TODO
#37 - FEAT — Enable CONFIG_PM_ENABLE with tickless idle and dynamic frequency scaling - https://github.com/nibzard/scribe/issues/37 - TODO
#38 - FEAT — Dim and Doze power levels - https://github.com/nibzard/scribe/issues/38 - TODO
#45 - FIX — Internal DMA heap is nearly exhausted: about 1 KB free with Wi-Fi up; the LVGL buffers take 256 KiB - https://github.com/nibzard/scribe/issues/45 - TODO (top priority)
