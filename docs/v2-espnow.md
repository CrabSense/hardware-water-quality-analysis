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


## Isolated negative-test preparation (P3.5)

Keep EITEK running the correct P3 image. Record a baseline of at least 100 uninterrupted polls, and reboot each board independently. Disconnect load power throughout. The tool prepares a new detached worktree at its own HEAD; use the approved test-tool commit, and supply the existing correctly provisioned P3 worktree via --keys-from. The original key is read locally, never changed or printed. Do not copy test headers or binaries to Git or shared storage.

Run tools/prepare_espnow_negative.py --case CASE --keys-from CORRECT_WORKTREE --dest NEW_WORKTREE, choosing a new directory per case. Cases:
- missing: no key header. Slave must report local key provisioning required; master link=0.
- wrong-lmk: flips one LMK bit, all other fields identical. Master link=0; after at least 20 more completed polls, pass must not increase.
- wrong-auth: flips one HMAC key bit, LMK and PMK unchanged. Same link=0 and unchanged pass criterion. This checks application authentication independently of the LMK. Master rejected counter need not increase when the slave discards the request.

For each case: close slave monitor, build and upload ONLY slave-espnow-readonly from the isolated worktree to verified slave port; open slave monitor; observe master. Restore the correct slave build from the original P3 worktree and confirm link=1 and pass increasing before proceeding. Do not regenerate the original key. No automated upload or key overwrite. Record before/after counters and startup messages without exposing secrets. The helper tests key mutation only; it does not prove physical radio rejection. Replay-on-air testing, full actuator command authorization and fail-safe remain separate gates.
