# P1.6 — supervised drain and rinse

Default WQ_ENABLE_CLEAN_SUPERVISED=0, output and RS485 flags remain disabled. Not an unattended CIP system. Existing hydraulics have no verified selector, level, flow, leak or residue sensing. Validate plumbing, waste isolation and safe drain path before enabling. Check that power, relay commons and waste plumbing support OUT3–OUT6 together. This combination is exclusive to the second rinse. Service pulses still drive only one output. Use separate clean rinse water and ensure no residual chemicals flow into culture tank or reagent tubing. Follow actual kit cleaning/SDS instructions; rinse timing alone does not prove cleanliness. No detergent or reagent added by firmware.

Dirty journal on EITEK NVS (wq-clean-v1/dirty) encodes 3-bit mask, schema/magic and complement. First boot, missing/corrupt data => all dirty; writes and reads back before operation. Starting a single assay or batch requires all three bits clear. Every assay, manual ARM and cleaning run marks all three dirty before motion. STOP, recipe reset, batch reset and power loss never clear dirty. Clearing requires completion of all cycles and operator verification of all three vials. Storage error locks starts until investigation/reboot; do not erase NVS as a shortcut. Hardware/firmware integrity and actual residue removal not guaranteed by a journal. No auto restart, no actual UTC.

Commands (master UART; values must be measured, no defaults):
- clean status: step, dirty mask, selected/verified mask, vial, cycle, storage health, ready_for_assay.
- `clean profile ID 0 FILL_MS 60000 DRAIN_MS TOTAL_MS 2` for ID 1 NO2, 2 NO3, 3 NH3. Stage all three profiles in RAM. Both passes use the same measured OUT6 time for **10 mL per vial** (30 mL per pass). Measure every branch, including with the drain valves open, before entering FILL_MS. There is no feedback from a flow sensor. Match FILL_MS and TOTAL_MS across all three. Each valve has its own DRAIN_MS. Use positive integer milliseconds. FILL_MS + DRAIN_MS for each valve and TOTAL_MS must each be at most 10000 ms. The soak must be 60000 ms and the pass count must be 2. The legacy SOURCE_MS slot accepts 0–10000 and is ignored.
- `clean start 7` requires all three vials, no active assay and a fresh disarmed link. Inspect and recover safely after a prior fault. Partial masks are rejected.
- `clean route 1` confirms the entire setup once when prompted. Check distilled water, all three vials, headroom and waste collection.
- After the final cycle, verify the actual rinse and emptying of each vial and shared path. Respond to the three prompts in order with `clean verify 1`, `clean verify 2`, then `clean verify 3`. Visual inspection cannot quantify chemical residue. If unacceptable, STOP, reset and repeat after correction.
- stop / clean stop: abort; no auto retry/drain.
- clean reset: clears cleaning RAM/profile only, never clears dirty journal. After cleaning completion, reset owning assay/batch separately to release existing ownership. Configure next profiles.

During cleaning, including `CLEAN FAULT`, `batch status` remains a read-only query so Kiosk can refresh both workflow snapshots. With an intact TLS session, known gateway sequence, fresh idle telemetry and an operator inspection, the Web recovery flow can request `clean reset`, wait for its matching ACK and idle status, then record recovery. Reset keeps the dirty mask and clears the cleaning profiles; reload measured profiles and complete the required cleaning before the next assay. A disconnected TLS session has a separate board/Kiosk restart boundary; see the [production runbook](WF04_PRODUCTION_RUNBOOK.md#5-stop-và-phục-hồi).

### Rinse sequence

1. Drain OUT3 → OUT4 → OUT5 → OUT7 before rinsing.
2. With the drains closed, pulse OUT6 once. Keep all outputs off for 60 seconds starting when OUT6 stops.
3. Open OUT3, OUT4 and OUT5 together and pulse OUT6 for the same duration. OUT7 remains off. After OUT6 stops, keep each valve open for its own DRAIN_MS. The valves stay open across the pump cutoff.
4. Once all three valves have closed, run OUT7 alone for TOTAL_MS. Verify the three vials individually. OUT1, OUT2, OUT8 and dosing remain off.

Master USB `status` includes `clean_step` and `relay_mask` (bit 0 = OUT1). During pass two, `relay_mask=60` represents OUT3–OUT6, then `28` represents OUT3–OUT5 before individual valves close. `local` and `TWIN` report a single representative channel. These fields indicate commanded outputs only.

120 s operator wait and 30 min overall software bounds, not chemical tolerances. On link loss, timeout, storage error or interrupted pulse, all loads disarm best effort and dirty retained. Manual bench arming is intentionally permitted when journal healthy even if dirty, to allow calibration with dummy loads; actual chemical analysis is gated. Independent slave maintenance/motion commands must not run during cleaning; production local UART `stop` / `flow estop` remains available as described in the [production runbook](WF04_PRODUCTION_RUNBOOK.md#5-stop-và-phục-hồi). Modbus V4 unchanged.

P3 consolidated acceptance: test NVS power cuts before/during/after pulse and commit, missing/corrupt state, OFF deadlines, valves fail positions, leaks, overfill, drain routing, backflow, chemical carryover/blank controls and appropriate cleaning protocol for actual reagents. Host tests exercise state/encoding, not physical cleaning or NVS power-cut behavior.
