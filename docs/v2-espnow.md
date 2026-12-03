# P3 secure read-only ESP-NOW commissioning

P2 radio status polling was verified on both boards; P3 replaces the unencrypted wire protocol in the same two read-only environments. RS485 defaults unchanged. No automatic fallback to P2 or RS485. Both radio boards must use P3.

* ESP-NOW encrypted unicast: per-pair 16-byte PMK/LMK. Fixed peer and local MAC role check.
* Separate random 32-byte HMAC-SHA256 key, authenticates complete frame before handling.
* HELLO -> fresh slave challenge -> authenticated read request -> authenticated response. Challenge is single-use and expires at 180 ms; master matches session, sequence and challenge. Old requests cannot consume a new challenge, including after reboot. Recorded HELLO may induce a new challenge but cannot execute a read without a fresh matching authenticated request. Radio denial of service is not solved.
* The original 180 ms master transaction deadline is unchanged; check real latency and missed polls. Function 03 only; function 16 rejected. No output GPIO control.
* No keys in Git, CI or logs. Missing/invalid provisioning fails closed. Local header and resulting binaries contain secrets in plaintext; protect them and the machine, do not upload artifacts or share header. Flash encryption/secure boot, key storage and rotation policy are not commissioned. This is not production authorization.

## Local Windows provisioning
Use a fresh git worktree at the P3 commit; preserve P2 and original RS485 edits. Physically disconnect all actuator load power. Run:
    py tools/provision_espnow.py --master <EITEK-MAC> --slave <ESP32-MAC>
Only once per pair. Both builds use the same generated ignored firmware/shared/EspNowKeys.local.h. Never regenerate between uploads. Script refuses overwrite. Verify git check-ignore firmware/shared/EspNowKeys.local.h. Never print the file. Build/upload existing eitek-espnow-readonly and slave-espnow-readonly environments one at a time, using verified serial ports. P2 MAC compiler flags are no longer used; fresh worktree avoids stale flags.

## Acceptance
CI host tests and five firmware builds must pass. On both devices see ESPNOW READY SECURE READ_ONLY, master link=1, armed=0, local=0, slave_ch=0. Capture ESPNOW STATS after at least 100 uninterrupted polls (sent=100 pass=100 fail=0 preferred; any failures investigated). Reset each board independently, confirm link loss and recovery. Counts restart on master reboot. A missing key file must fail closed, and a slave built with independent keys in a separate worktree must not link to the correctly provisioned master. Restore correct build afterward. No real load power. Host tests cover shape, freshness and single-use challenge, not radio encryption or full HMAC integration on real hardware. Wrong-key and replay radio tests remain hardware gates. PT100, ADS, calibration, sensor and assay commissioning are separate.

Reference: https://docs.espressif.com/projects/esp-idf/en/v4.4.4/esp32/api-reference/network/esp_now.html
