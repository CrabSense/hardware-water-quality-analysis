# CrabSense Hardware Water Quality Analysis V2 — supervised WaterBench firmware

Targets: EITEK WERS3-8IO-4AI (master, 4 MB flash) and ESP32-S3 N16R8 (slave, 16 MB flash / 8 MB PSRAM).
Legacy root sketch and drivers remain for reference only, excluded from the new build. The root sketch deliberately fails compilation, including Arduino IDE. Do NOT remove this guard or flash legacy firmware onto V2 wiring. Draft legacy PR #1 is superseded by the V2 declared inventory; do not merge it. CI checks target isolation, default output locks and explicit production build gates.

## EITEK relay wiring (inventory revision 3)

Leave Y1 (GPIO20) disconnected. The relay can switch during reset before firmware takes control. Y2 (GPIO19) sends sample directly to all three vials once per assay or batch. Y6 (GPIO40) delivers two timed rinses targeting 10 mL per vial per pass. Recalibrate each outlet before use. Even a single test requires all three vials and a full `clean start 7` before the next run. See the [production runbook](docs/WF04_PRODUCTION_RUNBOOK.md) for compatible profiles and confirmations.

## Production WF04 demo

Use the [WF04 production runbook](docs/WF04_PRODUCTION_RUNBOOK.md) with the station's already accepted wiring, calibration and local credentials. The paired targets are `eitek-production` and `slave-production`; they combine physical ESP-NOW, authenticated Kiosk Wi-Fi transport and supervised assays. Plain `pio run`, the onboarding targets and the simulated flow targets do not provide this production configuration.

The runbook covers per-board build settings, PT100 wiring/reference, independent capture lighting, Web confirmations and deadlines, cleaning-fault recovery, local UART STOP, and the required board/Kiosk restart after a TLS-session disconnect. It does not supply replacement calibration values. Firmware controls the supervised sequence and emits evidence; the WF04 application performs AI analysis and publication.

## Default build / isolated bench

```sh
pio run -e eitek-master
pio run -e esp32-slave
```
Use separate serial ports when uploading; monitor UART at 115200. These default builds inhibit GPIO outputs and RS485 transmission. Disconnect all actual loads during first boot/flashing, especially EITEK GPIO19/20 shared with native USB functionality; firmware cannot guarantee hardware reset states. Keep the accepted relay/MOSFET polarity, boot pull states, bus configuration, sensor calibration and electrical protections with the station's build record.

See [bench wiring and commissioning](docs/v2-bench.md) and [register contract](docs/v2-modbus.md). CI builds all 18 declared environments, including both production targets, and runs host tests. Its production polarity flag is a compile-test value, not a station configuration. Compilation does not replace physical acceptance.

## Wi-Fi controller registration

The opt-in targets `eitek-wifi-onboarding` and `slave-wifi-onboarding` register
with the existing HTTPS Kiosk controller endpoint. Install these builds with
actuator power isolated. Registration then runs over Wi-Fi without a COM port.

Create the ignored file `firmware/shared/WaterBenchWifi.local.h` on the build
machine. Define `WQ_WIFI_SSID` and `WQ_WIFI_PASSWORD` as C++ string literals,
`WQ_KIOSK_HTTPS_URL` as the provisioned Kiosk HTTPS origin without a trailing
slash, and `WQ_KIOSK_CA_PEM` as a string containing the trusted certificate
authority PEM. The Kiosk hostname must match its certificate. Keep the header
and firmware binaries containing local Wi-Fi settings private. If the network
uses a local NTP server, set `WQ_WIFI_NTP_SERVER` to its hostname so the board
can validate certificate dates.

In **Controller tự đăng ký**, approve both boards. Their codes are
`waterbench-master-<hardwareId>` and `waterbench-slave-<hardwareId>`. In
**Phân tích nước**, select the same Kiosk, load the approved Wi-Fi boards and
select their hardware IDs before registering the station.

These targets lock outputs and RS485. For Wi-Fi transport set
`WQ_WIFI_TRANSPORT_HOST`, `WQ_WIFI_TRANSPORT_PORT` and a distinct
`WQ_WIFI_TRANSPORT_KEY` (64 hexadecimal characters) for each role
(`WQ_WIFI_MASTER` is 1 for the master and 0 for the slave). The CA above must
also trust the transport server, whose certificate identity must match the host.
These settings are independent of the optional HTTPS registration URL.

The transport preserves the existing inventory, status, command and JPEG lines
over TLS. The commissioning builds allow link and camera acceptance without
powering actuators. Full wet-run acceptance still requires the controller-to-
controller link, validated calibration and supervised load commissioning.

## Commissioning references

The milestone notes below describe individual firmware capabilities and their bench procedures. Use the production runbook above for the combined WF04 deployment and current recovery procedure.

### P0.6 USB camera commissioning
A **camera-only** target for the same ESP32-S3 secondary board receives native USB UVC MJPEG and exports one fresh JPEG via UART. Do not run with load power connected. See [camera bench](docs/v2-camera.md). P0.8 also integrates on-demand UVC in the dosing slave, with an exclusive disarmed capture phase. Production uses the integrated slave and the Kiosk evidence transport.

### P0.8 / P0.9

Both boards publish declared wiring manifests on UART at boot and via `inventory`. Slave can capture a JPEG with the same firmware that controls dosing, but USB host and load operation are mutually exclusive. See [integration and inventory](docs/v2-integration.md). A declared manifest does not detect physical loads or validate hardware timing; production provisioning uses the Kiosk flow above.

### P1.1 dosing calibration

Seven independent pump calibrations on the slave, staged two-point model with three repeats per point and an independent interior verification. Verified data are stored per channel in NVS. `volume CH UL` requires validated calibration, no extrapolation. Raw `calpulse CH MS` is a separate opt-in commissioning operation; old `dose CH MS` removed. See [calibration](docs/v2-dosing-calibration.md). Both boards must be updated together (Modbus V3).

### P1.2 supervised Sera NO2

Opt-in, supervised state machine: measured 5 mL sample, separately measured equivalents of five drops of each reagent, operator mixing confirmations, 300 s reaction, correlated image request/confirmation, drain. No autonomous chemistry, automatic mixing or light relay during capture. Disabled by default. See [NO2 commissioning](docs/v2-no2.md). Both boards require Modbus V4.

### P1.3 supervised VASTOCEAN NO3

Opt-in sequential assay, 5 mL, three liquid doses each equivalent to seven drops and one manual 1/3 scoop powder step with 10 s mixing gate, 120 s reaction, correlated image confirmation, OUT4/OUT7 drain. Confirm exact kit leaflet before use. NO2 and NO3 mutually exclusive. See [NO3 commissioning](docs/v2-no3.md). Modbus remains V4; update both boards to receive the slave loop timeout/receipt fix.

### P1.4 supervised Thuy Phuoc NH3/NH4

Opt-in, measured 5 mL sample, two liquid doses CH6/7 each equivalent to five drops, operator mixing, 600 s target reaction, image confirmation, OUT5/OUT7 drain. Candidate recipe based on retailer instructions, original kit leaflet and water-matrix compatibility must be verified before operation. NO2/NO3/NH3 share exclusive ownership through completion or fault until explicit reset. See [NH3 commissioning](docs/v2-nh3.md). Modbus V4 unchanged. No concentration inference.

### P1.4.1 NH3 sample evidence

At sample pulse completion before any reagent, master snapshots calibrated pH and fresh Modbus temperature observation. Missing/invalid readings are null. Emits NH3 SAMPLE JSON and NH3 IMAGE_LINK JSON with shared boot-session identifier; nh3 evidence reprints snapshot while no output active. Boot uptime only; gateway must establish real UTC/time alignment and physical sensor-vial association. No salinity inferred from TDS and no NH3 conversion on firmware. See [NH3 commissioning](docs/v2-nh3.md).

### P1.5 supervised batch coordinator

Manual mask 1..7 or scheduled request (all three). Independent reaction timers with exclusive actuator/camera ownership; longest reactions first; reject deadline conflicts, require manual routing/mixing/powder and optical positioning, verify image identity before drain; one shared total drain. Disabled by default; no RTC schedule or unattended chemistry. See [batch commissioning](docs/v2-batch.md). Modbus V4 unchanged.

### P1.6 supervised cleaning

Persistent dirty mask on EITEK, written before any assay or manual ARM. Unknown boot state = all 3 dirty; new assays require clean journal. After the initial drain, Y6 fills all three vials. After a 60 s soak, Y6 runs again with Y3–Y5 open. Each valve drains for its own calibrated time after Y6 stops. Y7 runs separately once the valves close. Verify each vial after the final drain. Disabled by default; see [cleaning](docs/v2-clean.md). No automatic proof of residue removal or power-loss resume. V4 unchanged.

P2.1.2: [UART gateway request/ack protocol](docs/v2-gateway.md); Modbus V4 unchanged. Legacy console remains for physically supervised bench use, not concurrent with Kiosk.
