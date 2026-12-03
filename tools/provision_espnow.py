"""Generate per-pair random keys locally. Never print or commit them."""
import argparse
from pathlib import Path
import re
import secrets
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "firmware/shared/EspNowKeys.local.h"

def mac(value):
    value = value.replace(":", "").replace("-", "")
    if not re.fullmatch(r"[0-9a-fA-F]{12}", value):
        raise argparse.ArgumentTypeError("Expected 12 hexadecimal digits")
    number = int(value, 16)
    if not number or (number >> 40) & 1:
        raise argparse.ArgumentTypeError("Expected nonzero unicast MAC")
    return number

def array(name, n):
    return "constexpr uint8_t " + name + "[" + str(n) + "]={" + ",".join(
        f"0x{b:02x}" for b in secrets.token_bytes(n)) + "};\n"

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--master", required=True, type=mac)
    p.add_argument("--slave", required=True, type=mac)
    a = p.parse_args()
    if a.master == a.slave:
        p.error("Use distinct MAC addresses")
    ignored = subprocess.run(["git", "check-ignore", "-q", str(OUT)], cwd=ROOT)
    if ignored.returncode != 0:
        p.error("Local key file must be ignored and untracked")
    text = ("#pragma once\n#include <stdint.h>\nnamespace wqkeys {\n"
            f"constexpr uint64_t MASTER_MAC=0x{a.master:012X}ULL;\n"
            f"constexpr uint64_t SLAVE_MAC=0x{a.slave:012X}ULL;\n"
            + array("PMK", 16) + array("LMK", 16) + array("AUTH", 32) + "}\n")
    try:
        with OUT.open("x", encoding="ascii") as f:
            f.write(text)
    except FileExistsError:
        p.error("Keys already exist; will not overwrite. Use the same file for both builds.")
    print("Local key file generated (ignored by Git). Build BOTH boards from this worktree.")

if __name__ == "__main__":
    main()
