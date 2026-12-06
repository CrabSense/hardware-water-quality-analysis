# P6.4 — Secure raw sensor commissioning (schema 1)

Dedicated read-only targets eitek-espnow-sensor and slave-espnow-sensor use the existing encrypted peer + HMAC + fresh challenge, but distinct magic WQS1. They do not expose actuator or production inventory commands. Legacy status and recipe protocol remain unchanged. Provision actual MACs locally with the existing tool; never commit keys. Disconnect load power before upload. Confirm board memory, GPIO1/2 voltage divider, PT100 wiring and USB host VBUS first.

Poll function 3, start 0, count 12; response 24 bytes, big-endian registers: schema, boot high/low, sequence high/low, age ms, pH pin mV, TDS pin mV, RTD raw 15-bit, fault, reserved zero, reserved zero. Invalid = 65535; age >=3000 invalidates all readings. Master adds conservative transaction age and emits SENSOR DIAG JSON. Link loss emits link:false without values. Source peer MAC is provisioned, not user identity. Sequence is per boot. Raw readings do not prove physical sensor presence or calibration. pH, TDS ppm and temperature always null. No NH3 evidence or water-quality ingest from this diagnostic protocol.

Run on isolated bench:
- pio run -e eitek-espnow-sensor -t upload --upload-port COM6
- pio run -e slave-espnow-sensor -t upload --upload-port COM10
- pio device monitor -p COM6 -b 115200
- separate slave monitor COM10, local capture 1 (or camera receiver tool); check complete JPEG CRC, stale readings during camera operation and recovery.
- unplug slave, verify link:false; restart, verify boot changes and sequence restarts; verify wrong keys/legacy mode fail closed.

P6.5 contract: keep diagnostics separate from calibrated WaterQualityReading and NH3 evidence. Kiosk must bind peer/port to station, reject malformed/duplicate/stale records, clear on disconnect; backend must enforce farm scope and authenticated station, retain source/boot/sequence/age and quality; UI show raw mV/RTD only with diagnostic label. No production gateway attachment until reviewed. PT100 ~758 C remains invalid, TDS response and calibration not accepted. P6.6/7 require real device and cross-repo tests.
