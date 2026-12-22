# Build + Flash (Windows / PowerShell)

These steps are derived from `AGENTS.md` and `LESSONS_LEARNED.md` for this repo.

## Prereqs
- ESP-IDF installed at `C:\esp\v5.5.2\esp-idf`.
- Python env at `C:\Users\korisnik\.espressif\python_env\idf5.5_py3.11_env\Scripts\python.exe`.
- Device connected (COM5 has been the correct port on this machine).

## Export the ESP-IDF environment

### Option A (activate.py)
```powershell
$python="C:\Users\korisnik\.espressif\python_env\idf5.5_py3.11_env\Scripts\python.exe"
$idf_path="C:\esp\v5.5.2\esp-idf"
$idf_exports=& $python "$idf_path\tools\activate.py" --export
. $idf_exports
```

### Option B (export.ps1)
```powershell
$env:IDF_PATH="C:\esp\v5.5.2\esp-idf"
$env:PATH="C:\Users\korisnik\.espressif\python_env\idf5.5_py3.11_env\Scripts;$env:PATH"
& "$env:IDF_PATH\export.ps1"
```

## Build

Before `git pull`: the repository does not track the logs `idf_*.log` at the root after
2026-12-22. When the files are still there, move them out. Git stops the pull when a log has
local changes:
```powershell
Move-Item idf_*.log ..\ -ErrorAction SilentlyContinue
```

After `git pull`: delete `sdkconfig` when `sdkconfig.defaults` changed since the last build. An
old file wins over the new defaults. When you forget this step, the build stops with the list of
the values that differ:
```powershell
Remove-Item sdkconfig
```

Build:
```powershell
idf.py build
```

If this is a fresh build tree and ESP-IDF asks for a target, run:
```powershell
idf.py set-target esp32p4
```
then re-run the build.

## Flash + Monitor
```powershell
idf.py -p COM5 flash monitor
```
Or do it all in one step:
```powershell
idf.py -p COM5 build flash monitor
```

## Troubleshooting
- If flash fails due to a locked COM port, close any IDE/serial monitors using COM5.
- To find a stale process holding COM5:
  ```powershell
  Get-CimInstance Win32_Process | Where-Object { $_.CommandLine -match 'COM5' }
  ```
  Terminate the stale `idf.py`/`esp_idf_monitor` Python process, then replug the device.
- If the old binary still runs, verify the new build flashed by checking the boot log and app SHA.
