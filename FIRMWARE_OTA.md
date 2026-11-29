# Firmware OTA and maintenance modes

Branch: `feature/firmware-ota`. ESP32 Arduino Core **3.3.12**, ESP32 Dev Module.
Status: functional bench tests reported successful through firmware commit `6590a60` (2026-11-29). Installed-machine validation remains outstanding.

## Safety and first installation

- Test on an isolated USB-powered ESP32 with mains, heater, pump and dimmer wiring disconnected. Software interlocks do not replace independent hardware thermal protection or electrical isolation.
- Back up settings, LittleFS and important shot records. Keep a known-good application binary and USB recovery access.
- Copy `FirmwareOtaLocal.example.h` to `FirmwareOtaLocal.h`; choose a unique password of at least eight characters. Never commit the local file.
- In `BenchTestConfig.h`, enable `GAGGUINO_OTA_MAINTENANCE` (disabled by default in the repository). Disable `GAGGUINO_OTA_BENCH`, `GAGGUINO_USB_WEB_UPDATE`, `GAGGUINO_SHOT_ARCHIVE_TEST` and `GAGGUINO_LMT_BENCH_TEST`. Bench-only OTA disables normal machine control altogether.
- Use a partition scheme with two OTA application slots and LittleFS. Preserve the existing partition layout. Check the actual next-slot size via the API; the tested layout had 1,310,720 bytes per application slot.
- Initially install matching firmware and web assets via USB or an already compatible OTA build. Export the application binary from Arduino IDE (for example `build/esp32.esp32.esp32/NEXTION_NEW.ino.bin`). Do not upload merged, bootloader, partition-table or filesystem binaries as application firmware.

## Operating modes

| API state | Meaning |
|---|---|
| normal | Normal control; startup interlock may still be active |
| requested | Transition queued for the main loop |
| rejected | Entry refused; normal mode retained |
| manual_monitoring | Manual maintenance, sensors and telemetry active, heater and pump inhibited |
| maintenance | Arduino OTA service active |
| web_maintenance | Browser firmware upload |
| asset_maintenance | Individual LittleFS asset upload |
| rollback_maintenance | Manual selection of alternate application slot |
| disabled / bench | Build without maintenance OTA / isolated bench OTA |

Entry is requested by authenticated HTTP handlers and processed in the main loop. OTA entry requires available partitions, inactive brew/steam and released switches, and no published overtemperature latch. Manual monitoring requires inactive brew/steam and released switches. Modes are mutually exclusive: leave manual monitoring before starting OTA.

### Manual maintenance (monitoring)

Open System → Maintenance mode, enter the OTA password, and confirm entry. Heater GPIO14 and pump gate GPIO18 are inhibited, powers set to zero, and PID states reset. Sensor acquisition, WebSocket, charts, Nextion updates, Home Assistant telemetry and settings processing continue; normal brew/steam control, PID calculations and new shot recording are suspended.

To exit, enter the password and select Exit maintenance. No restart is required. Exit is refused if brew or steam switches are active or the published boiler overtemperature latch is set. Missing sensor data alone does not prevent exit; normal sensor guards apply when control resumes. PID states reset and heating may resume under normal control. The header indicates manual maintenance; the mode is RAM-only and does not persist across a power cycle.

### Arduino OTA

In System → Firmware update, enter the password and choose Enable Arduino OTA. Confirm state `maintenance`, then select the ESP32 network port in Arduino IDE and upload the application only. Successful upload restarts the ESP32. If no upload is needed, use Exit and restart with the OTA password. The exit request is processed in the main loop, with checks for active update, switches and the overtemperature latch. Do not request exit concurrently with an Arduino OTA upload.

### Browser firmware OTA

Select an application .bin and enter the password in System → Firmware update. The browser requests web maintenance, computes MD5 locally, starts a bounded upload, sends the binary body in a single HTTP request and then finalizes it separately. The firmware writes incrementally to the alternate application slot, checks the declared length and MD5, and schedules restart after successful finalization. Browser transfer progress is not proof of a successful boot; confirm the running partition has changed and the state returns to normal.

### Web asset OTA

In System → Web interface update select one or more of `data/index.html`, `data/css/style.css`, `data/js/app.js`. Enter the password and confirm. The browser uploads JS, CSS, then HTML when selected. Each asset is limited to 128 KiB with a 16 KiB free-space reserve. Paths are whitelisted; the binary body is staged at `/asset-upload.tmp`, checked for length and MD5 readback, then installed using a per-file .bak backup. Boot recovery restores a missing live file from its backup and removes leftover staging data. No filesystem formatting or intentional shot archive modification occurs. The set of three files is not atomic: an interruption between files may leave mixed versions. Upload a matching set and hard-refresh the browser after restart.

### Manual firmware rollback

Use Rollback firmware with the OTA password. This enters dedicated maintenance, inhibits outputs and calls ESP-IDF `esp_ota_set_boot_partition()` to validate and select the alternate application image. On success the board restarts. On validation failure it remains inhibited, reports `rollbackError` and does not select the invalid image. The other slot may have been overwritten by a failed update; rollback is not a guaranteed backup, does not restore settings or LittleFS, and is not automatic recovery from a nonbooting firmware. A structurally valid image may still be incompatible with current hardware or assets.

## Startup and network independence

Pump power and phase gate start disabled. Heater GPIO is initialized LOW at setup entry; pump gate is initialized LOW before attaching the zero-cross interrupt. Normal control waits until both physical switches have been released continuously for 150 ms. While waiting, sensors and telemetry continue. Wi-Fi connection attempts in setup are bounded to about five seconds; normal local operation does not require Wi-Fi. The web UI, OTA, MQTT and NTP require their respective network connections. The startup interlock applies to this firmware, not necessarily an older rollback image. GPIO electrical behavior before setup and external pump wiring are outside software guarantees.

## HTTP API and troubleshooting

GET `/api/system/ota` is read-only and returns `apiVersion:3`, `assetApiVersion:2`, state, ready, running, next, nextBytes, sketchBytes, and (maintenance builds) rollbackApiVersion, rollbackError, maintenanceExitApiVersion, maintenanceExitState, manualApiVersion, manualExitRejected and manualRejectReason. The last field is a bit mask: 1 brew, 2 steam, 4 latched overtemperature. maintenanceExitState: 0 idle, 1 queued, 2 refused, 3 Arduino OTA transfer active. Version fields indicate capability, not successful completion.

All following operations are POST and require OTA credentials (username `ota`).

| Path (relative to /api/system/) | Purpose |
|---|---|
| ota/manual-enter, ota/manual-exit | Manual monitoring transitions |
| ota/maintenance, ota/exit-maintenance | Arduino OTA activation and restart |
| ota/web-maintenance | Web firmware activation |
| ota/begin?size=N&md5=HEX | Initialize firmware transfer |
| ota/stream | Raw application/octet-stream body |
| ota/finish, ota/abort | Validate/commit or discard transfer |
| ota/rollback | Request alternate slot |
| assets/maintenance | Asset maintenance activation |
| assets/begin?key=js&size=N&md5=HEX | Initialize asset (key html, css or js) |
| assets/stream | Raw binary body |
| assets/finish, assets/abort | Validate/install or discard staging file |
| assets/reboot | Restart when no asset transfer is active |

Example (Windows PowerShell; substitute actual IP):
```powershell
curl.exe http://10.0.0.180/api/system/ota
curl.exe --digest -u ota -X POST http://10.0.0.180/api/system/ota/maintenance
curl.exe http://10.0.0.180/api/system/ota
```
curl prompts for password. HTTP 202 means queued, not accepted by the main loop. 409 indicates rejected state/conflict, 503 busy lock/filesystem, 400 invalid input or incomplete transfer. Browser uses Basic authentication on plain HTTP; use a trusted isolated LAN, never expose OTA to the internet. MD5 is an integrity check, not a firmware signature.

Use Serial Monitor at 9600 baud (COM5 on the tested board). Expected diagnostic messages include:
```
OTA: maintenance active; outputs inhibited
ota stream start: ... bytes, free heap ...
ota stream complete: ... bytes, free heap ...
Web OTA: verified ... bytes; reboot scheduled; heap=...
Web asset OTA: installed /css/style.css (...)...
Startup interlock: switches released; normal control enabled
```

Web firmware and asset transfers time out after 30 seconds without progress (cleanup may wait for the lock). Incomplete transfer does not automatically resume normal control. Retry in the same maintenance mode after timeout/abort. If abandoning failed web firmware OTA, stop the upload and use a controlled local restart on the isolated board; a general web exit endpoint for this mode is not implemented. Asset maintenance has its own reboot endpoint when idle. Do not power off during a successful commit. Technical OTA modes pause normal sampling, so displayed sensor values may be stale.

## Validation and remaining limitations

Reported successful isolated-board tests: Arduino OTA, browser firmware upload and slot switching, individual and three-file asset uploads, interrupted firmware/asset transfer and retry, manual rollback, nonempty shot archive retention, UI/localization, Arduino OTA entry and web restart, manual monitoring entry/exit including missing sensors, and startup interlock. These are user-reported functional tests, not independent electrical certification.

Before installed-machine testing, verify GPIO14/GPIO18 with instrumentation, including switches held during startup, maintenance and restart; verify no-Wi-Fi operation, normal brew/steam, PID response, and telemetry. Repeat after any firmware changes. Keep mains disconnected for bench tests.

Known limitations: no automatic rollback, no atomic multi-asset update, no unified pre-restart switch check across all OTA paths (startup interlock is the fallback for the current build), potential concurrent Arduino OTA start/exit state race deliberately deferred, possible dropped stream chunk when a try-lock fails (length/MD5 validation prevents successful incomplete commit), and no dedicated web exit for failed firmware OTA. No extended heap fragmentation test or installed-machine OTA validation has been recorded.
