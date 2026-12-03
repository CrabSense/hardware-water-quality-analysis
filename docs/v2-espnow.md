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


## P4.1 secure command dry run (separate opt-in builds)

P3 physical evidence: correct-key restoration 20/20; wrong HMAC and missing keys each 20/20 rejected; wrong LMK preliminary link loss and restoration. User deferred dedicated on-air replay acceptance; not marked PASS. P3 remains read-only and available. P4 adds authenticated, single-use challenge protected function-16 simulation in new eitek-espnow-dryrun and slave-espnow-dryrun environments. No physical GPIO output, capture or dose/volume operations via radio. This is not approval to connect loads. Existing assay preflights remain disabled for radio.

Use new worktree at P4 commit. Copy the existing ignored EspNowKeys.local.h locally without displaying it, check ignored status first, and never commit or regenerate keys. Build and upload both new environments individually. Keep load power physically disconnected. Open both UART monitors with send_on_enter. On master, wait for link=1, then:
    dry stop
    dry pulse 1 1000
    dry arm
    dry pulse 1 1000
    dry repeat
    dry stop

Expected: STOP ACK; unarmed pulse remote REJECT; ARM ACK; pulse ACK; repeat ACK without incrementing slave pulses or changing timer; STOP ACK. Slave prints DRY ACCEPTED/DUPLICATE/REJECT and simulated state/counters. Repeat sends a fresh authenticated transaction for the same logical command, not a literal recorded radio packet. In slave monitor, dry status prints simulation state. Master ordinary assay/control commands cannot write via radio. Master normal stop maps to simulated stop in this bench build. Slave local stop resets simulation.

Link lease expires after 1500 ms without valid status polls and clears simulation/sync; ARM lease and pulse timers use existing Gate. A changed master session disarms simulation; explicit STOP resynchronizes after link loss/reset. No automatic resend after timeout. Reset master or hold it off; observe slave DRY LINK_EXPIRED or SESSION_RESET with armed=0 ch=0. Recover connection, use dry stop before rearming. The real firmware status fields armed/local/slave_ch remain zero; DRY logs are separate simulation. ESPNOW STATS counts authenticated transport transactions (including command exceptions), not physical execution. CI host tests cover interlock, logical duplicate, timeout and session change; on-air replay and real output fail-safe still require independent verification before enabling actual actuators.


## P5.1 production-readiness safety commissioning (outputs still locked)
P4 observed ARM, pulse, duplicate and timer; link expiry was observed only after the pulse timer had finished. Do not certify active-load fail-safe from that evidence. P5 extends the same dry-run environments with 3-second task watchdog (ESP-IDF 4.4 API), local volatile simulated emergency-stop latch, and a deterministic 3-second master heartbeat pause. No GPIO output is enabled. Slave expiry log includes pre-fault channel and armed state. No automatic rearm; local clear plus remote STOP required after E-stop. A reboot clears the volatile simulated latch, but starts disarmed and unsynchronized; this is not a physical E-stop.

Use a fresh worktree and copy the existing ignored key locally. Upload both dry-run environments with loads physically disconnected, then close both monitors. Run:
    py tools/test_espnow_failsafe.py --master COM9 --slave COM8 --loads-disconnected
Reset slave then master when prompted. Expected PASS for active simulated pulse interruption, no restart, and E-stop latch. If the script fails, stop and inspect logs rather than reconnect power. The helper does not test a CPU hang or hardware output levels. Watchdog readiness must be observed on both boards; watchdog-reset testing is still needed. Software E-stop cannot substitute for a hardwired emergency-stop circuit.

### Production release gate
Code merge and CI do not authorize connecting loads. Actual ESP-NOW actuator backend remains disabled, as do supervised assay flags. Before an energized deployment: verify output polarity and boot/reset/off levels for each board and each channel with loads disconnected; confirm independent hardwired cutoff/fuse and normally-safe valves; validate watchdog reset and active-pulse loss on hardware with measured outputs, independent stop and no automatic restart; review deferred on-air replay and longer correct-key endurance; commission ADC/PT100/camera, calibration, reagent/cleaning interlocks and sample evidence; then dry-water and supervised assay acceptance. No production credentials or remote deployment changed.
