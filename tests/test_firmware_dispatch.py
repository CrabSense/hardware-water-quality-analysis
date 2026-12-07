"""Behavioral host tests for the exact firmware loop/handler functions.

ESP32, GPIO, USB, ADC and transport dependencies are inert test doubles. The
dispatch, stop/fault handlers, and shared state machines are compiled from the
actual source; the tests do not reimplement their decisions or rely on regex
assertions. No port or device is opened.

WQ_REGRESSION_SOURCE_ROOT may select an untouched baseline checkout for red/green
verification. The test cases and doubles always come from this checkout.
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = Path(os.environ.get("WQ_REGRESSION_SOURCE_ROOT", ROOT)).resolve()


def function(source, name, optional=False):
    match = re.search(r"(?m)^(?:static\s+)?(?:bool|void|const char\*|uint32_t)\s+" + re.escape(name) + r"\s*\(", source)
    if not match:
        if optional:
            return ""
        raise AssertionError("Firmware function not found: " + name)
    opening = source.index("{", match.end())
    depth, state, escaped, pos = 1, "code", False, opening + 1
    while pos < len(source):
        c = source[pos]
        pair = source[pos:pos + 2]
        if state in ("string", "char"):
            if escaped:
                escaped = False
            elif c == "\\":
                escaped = True
            elif c == ('"' if state == "string" else "'"):
                state = "code"
        elif state == "line":
            if c == "\n":
                state = "code"
        elif state == "block":
            if pair == "*/":
                state = "code"
                pos += 1
        elif pair == "//":
            state = "line"
            pos += 1
        elif pair == "/*":
            state = "block"
            pos += 1
        elif c == '"':
            state = "string"
        elif c == "'":
            state = "char"
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return source[match.start():pos + 1] + "\n"
        pos += 1
    raise AssertionError("Unterminated firmware function: " + name)


class FirmwareDispatch(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="water-bench-dispatch-")
        cls.addClassCleanup(cls.temporary.cleanup)
        cls.binaries = {}
        specs = {
            "master": ("eitek-master", ["stopAll", "no2Fault", "no3Fault", "nh3Fault", "no2MoveLog", "no3MoveLog", "nh3MoveLog",
                "batchStep", "batchRecipeFault", "batchTotalStep", "batchImageIssued", "batchRunTick", "batchIdleRemote",
                "batchStatus", "batchFault", "batchTick", "cleanIdleRemote", "assayRunning", "cleanStatus", "cleanMoveLog", "cleanFault",
                "cleanCli", "gatewayCli"], ["operatorStop", "pumpEstimateCli", "masterServiceCli"]),
            "slave": ("esp32-slave", ["tickLoads"], ["consoleStop", "productionServiceCommand"]),
        }
        for board, (folder, required, optional) in specs.items():
            source = (SOURCE / "firmware" / folder / "main.cpp").read_text()
            functions = "\n".join(function(source, name) for name in required)
            functions += "\n" + "\n".join(function(source, name, optional=True) for name in optional)
            if board == "slave":
                functions += function(source, "exception") + function(source, "handle")
            functions += function(source, "loop")
            template = (ROOT / "tests" / (board + "_dispatch_harness.cpp")).read_text()
            if template.count("// ACTUAL_FIRMWARE_FUNCTIONS") != 1:
                raise AssertionError("Missing single source insertion marker")
            generated = Path(cls.temporary.name) / (board + ".cpp")
            generated.write_text(template.replace("// ACTUAL_FIRMWARE_FUNCTIONS", functions))
            binary = Path(cls.temporary.name) / board
            built = subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(SOURCE),
                                    "-I", str(ROOT), str(generated), "-o", str(binary)], text=True, capture_output=True)
            if built.returncode:
                raise AssertionError(board + " harness compile failed:\n" + built.stdout + built.stderr)
            cls.binaries[board] = binary

    def case(self, board, name):
        result = subprocess.run([str(self.binaries[board]), name], text=True, capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 0, board + "/" + name + "\n" + result.stdout + result.stderr)

    def test_cleaning_fault_allows_fresh_batch_observation(self):
        self.case("master", "clean-fault-status")

    def test_pump_estimates_are_read_only_and_do_not_need_calibration_or_link(self):
        for name in ("estimate-uart", "estimate-defaults", "estimate-offline", "estimate-dose", "estimate-prime"):
            with self.subTest(name=name):
                self.case("master", name)

    def test_malformed_estimates_never_fall_through_to_motion(self):
        self.case("master", "estimate-invalid")

    def test_pump_estimates_do_not_print_during_output_or_workflow_ownership(self):
        for name in ("estimate-busy-local", "estimate-busy-remote", "estimate-busy-batch",
                     "estimate-busy-no2", "estimate-busy-no3", "estimate-busy-nh3",
                     "estimate-busy-clean", "estimate-clean-fault"):
            with self.subTest(name=name):
                self.case("master", name)

    def test_active_cleaning_status_probe_does_not_mutate_outputs(self):
        self.case("master", "clean-active-status")

    def test_batch_status_reports_the_pending_route_channel(self):
        for name in ("route-status-no2", "route-status-no3", "route-status-nh3"):
            with self.subTest(name=name):
                self.case("master", name)

    def test_batch_route_withdrawal_emits_one_idle_status_without_motion(self):
        self.case("master", "route-withdrawal")

    def test_master_uart_stop_faults_batch_and_preempts_work(self):
        self.case("master", "stop-batch")

    def test_master_uart_stop_faults_cleaning_and_preempts_work(self):
        self.case("master", "stop-clean")

    def test_master_uart_stop_faults_each_single_assay(self):
        for name in ("stop-no2", "stop-no3", "stop-nh3"):
            with self.subTest(name=name):
                self.case("master", name)

    def test_master_uart_flow_estop_alias(self):
        self.case("master", "stop-alias")

    def test_master_service_movement_stays_blocked_while_batch_held(self):
        for name in ("blocked-service", "blocked-clean-active", "blocked-clean-fault"):
            with self.subTest(name=name):
                self.case("master", name)

    def test_master_transport_generation_invalidates_before_service_motion(self):
        for name in ("generation-outpulse", "generation-prime", "generation-calpulse"):
            with self.subTest(name=name):
                self.case("master", name)

    def test_slave_uart_stop_interrupts_pulse_and_invalidates_replay(self):
        self.case("slave", "stop-pulse")

    def test_slave_uart_stop_cancels_camera(self):
        self.case("slave", "stop-camera")

    def test_slave_uart_stop_preempts_and_blocks_queued_radio_motion(self):
        self.case("slave", "stop-before-radio")

    def test_slave_uart_flow_estop_alias(self):
        self.case("slave", "stop-alias")

    def test_slave_service_has_no_implicit_clear(self):
        self.case("slave", "no-local-clear")


if __name__ == "__main__":
    unittest.main()
