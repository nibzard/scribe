# Measurement of the power without input: the power management of ESP-IDF (issue #37). Use with
# sdkconfig.defaults in an isolated build. TODO.md has the procedure.
# The tickless idle and the dynamic frequency scaling turn on. The display keeps the CPU at its
# maximum frequency and blocks the automatic light sleep (DOCS.MD 3.13). The measurement is
# there to confirm that the current does not change.
CONFIG_PM_ENABLE=y
CONFIG_PM_DFS_INIT_AUTO=y
CONFIG_FREERTOS_USE_TICKLESS_IDLE=y
