# Firmware OTA — experimental maintenance mode

Test only on an isolated USB-powered ESP32 with all mains, heater, pump and dimmer wiring disconnected. Hardware testing and compilation of the maintenance build are not yet complete.

Copy FirmwareOtaLocal.example.h to FirmwareOtaLocal.h and set a unique password (at least eight characters). Do not commit this file. In BenchTestConfig.h disable GAGGUINO_OTA_BENCH and enable GAGGUINO_OTA_MAINTENANCE. Leave other bench flags disabled.

Compile for the same partition layout and ESP32 Arduino Core 3.3.12. Install the build using USB or the existing isolated bench OTA service.

GET /api/system/ota returns state, ready, running, next, nextBytes and sketchBytes. Before activation the state should be normal and the OTA service must not accept uploads.

From Windows PowerShell, substitute the current IP:
```
curl.exe http://10.0.0.180/api/system/ota
curl.exe -u ota -X POST http://10.0.0.180/api/system/ota/maintenance
curl.exe http://10.0.0.180/api/system/ota
```
curl prompts for the password. HTTP 202 means queued, not accepted by the control loop. Poll status for maintenance or rejected. HTTP Basic is unencrypted on HTTP; use only an isolated trusted network, never forward the port to the internet.

Acceptance tests:
- Wrong password must fail; OTA port unavailable before activation.
- With either physical switch asserted, activation must be rejected. Simulate only on the isolated board.
- With both switches released and no active brew/steam/overtemperature latch, activation must enter maintenance. Verify GPIO14 and GPIO18 stay LOW, including when switches are asserted after entry and during an interrupted upload.
- In maintenance, upload the application via Arduino IDE network port. Never upload a filesystem image.
- Verify the next boot uses the other application partition and returns to normal, with settings and archive intact.
- On interrupted update verify outputs remain inhibited and retry succeeds. To abandon maintenance, stop any upload first, release switches and manually restart the isolated board.

Normal control and telemetry sampling are paused during maintenance; displayed values may be stale. No browser firmware upload, asset upload, automatic rollback or authenticated remote cancellation is implemented in this stage. An independent hardware thermal cutoff remains necessary. Do not install on the operating machine before safety validation.
