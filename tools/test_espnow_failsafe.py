"""P5.1 dry-run bench only. Disconnect actuator power and close both monitors."""
import argparse
import re
import time
import serial

def wait(port, predicate, timeout=8):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        line = port.readline().decode("ascii", errors="replace").strip()
        if line.startswith(("DRY ", "ESPNOW ERROR")):
            print(f"{port.port}: {line}", flush=True)
        if predicate(line):
            return line
    raise RuntimeError(f"{port.port}: expected log not observed")

def send(port, command, expected):
    port.reset_input_buffer()
    port.write((command + "\n").encode("ascii"))
    port.flush()
    print(f">>> {port.port}: {command}", flush=True)
    return wait(port, lambda line: line.startswith(expected), 4)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--master", default="COM9")
    p.add_argument("--slave", default="COM8")
    p.add_argument("--loads-disconnected", action="store_true", required=True)
    a = p.parse_args()
    if a.master.upper() == a.slave.upper():
        p.error("Ports must differ")
    with serial.Serial(a.slave, 115200, timeout=.1) as slave, serial.Serial(a.master, 115200, timeout=.1) as master:
        # Explicitly identify test firmware from its startup banners. If already
        # booted, reset each board manually after this message (not the loads).
        print("Reset SLAVE then MASTER; waiting for dry-run startup banners.", flush=True)
        wait(slave, lambda l: l.startswith("ESPNOW DRY_RUN:") , 30)
        wait(master, lambda l: l.startswith("ESPNOW DRY_RUN:"), 30)
        wait(master, lambda l: l.startswith("link=1 "), 15)
        send(master,"dry stop","DRY ACK")
        send(master,"dry arm","DRY ACK")
        slave.reset_input_buffer()
        send(master,"dry pulse 1 10000","DRY ACK")
        send(master,"dry pause","DRY PAUSE")
        expired = wait(slave,lambda l: l.startswith("DRY LINK_EXPIRED"),8)
        if not all(re.search(r"\b"+k+r"="+v+r"\b",expired) for k,v in
                   (("armed","0"),("ch","0"),("sync","0"),("prev_ch","1"),("prev_armed","1"))):
            raise RuntimeError("Active-pulse fail-safe not demonstrated")
        count = re.search(r"\bpulses=(\d+)\b",expired)
        if not count:
            raise RuntimeError("Missing pulse counter")
        wait(master,lambda l:l.startswith("link=1 "),10)
        state=send(slave,"dry status","DRY STATUS")
        if not all(re.search(r"\b"+k+r"="+v+r"\b",state) for k,v in
                   (("armed","0"),("ch","0"),("sync","0"),("pulses",count.group(1)))):
            raise RuntimeError("Unexpected restart or resync")
        send(master,"dry arm","DRY REJECT")
        send(master,"dry stop","DRY ACK")
        print("PASS: active simulated pulse interrupted; no restart; explicit STOP required.",flush=True)
        # Local E-stop remains latched across a remote STOP.
        send(slave,"dry estop","DRY ESTOP")
        send(master,"dry stop","DRY ACK")
        send(master,"dry arm","DRY REJECT remote")
        state=send(slave,"dry status","DRY STATUS")
        if "estop=1" not in state or "armed=0" not in state:
            raise RuntimeError("E-stop latch not verified")
        send(slave,"dry clear","DRY ESTOP_CLEARED")
        send(master,"dry stop","DRY ACK")
        print("PASS: local simulated E-stop blocks remote ARM; explicit local clear.",flush=True)

if __name__ == "__main__":
    main()
