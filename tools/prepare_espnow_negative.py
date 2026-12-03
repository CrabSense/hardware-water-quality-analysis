"""Prepare isolated P3 negative-test worktrees. Never upload or print keys."""
import argparse
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
KEY_PATH = Path("firmware/shared/EspNowKeys.local.h")
CASES = ("missing", "wrong-lmk", "wrong-auth")

def variant(source, case):
    if case not in CASES:
        raise ValueError("Unknown case")
    if case == "missing":
        return None
    name, size = ("LMK", 16) if case == "wrong-lmk" else ("AUTH", 32)
    pattern = rf"(constexpr uint8_t {name}\[{size}\]\s*=\s*\{{\s*0x)([0-9a-fA-F]{{2}})(?=\s*,)"
    # Change exactly one bit in the selected key. No random collision;
    # leave the other keys and both MAC addresses untouched.
    matches = list(re.finditer(pattern, source))
    if len(matches) != 1:
        raise ValueError("Expected exactly one provisioned key declaration")
    m = matches[0]
    return source[:m.start(2)] + f"{int(m.group(2),16)^1:02x}" + source[m.end(2):]

def run_git(*args, cwd=ROOT, quiet=False):
    return subprocess.run(["git", *map(str,args)], cwd=cwd, check=True,
                          stdout=subprocess.DEVNULL if quiet else None)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--case", choices=CASES, required=True)
    p.add_argument("--keys-from", type=Path, required=True,
                   help="Existing correctly provisioned P3 worktree directory")
    p.add_argument("--dest", type=Path, required=True)
    a = p.parse_args()
    dest = a.dest.resolve()
    original = a.keys_from.resolve() / KEY_PATH
    if dest.exists() or dest.is_symlink():
        p.error("Destination already exists; choose a new directory")
    if not original.is_file():
        p.error("Correctly provisioned key file not found")
    # Do not accept tracked keys or change the original worktree.
    run_git("check-ignore", "-q", KEY_PATH, cwd=original.parents[2], quiet=True)
    source = original.read_bytes()
    try:
        generated = variant(source.decode("ascii"), a.case)
    except (UnicodeError, ValueError):
        p.error("Invalid local key header; original unchanged")
    run_git("worktree", "add", "--detach", dest, "HEAD")
    test_key = dest / KEY_PATH
    run_git("check-ignore", "-q", KEY_PATH, cwd=dest, quiet=True)
    if test_key.exists() or test_key.is_symlink():
        p.error("Unexpected key in new worktree; do not use it")
    if generated is not None:
        with test_key.open("x", encoding="ascii", newline="\n") as f:
            f.write(generated)
    if original.read_bytes() != source:
        p.error("Original key changed externally; stop")
    print(f"Prepared {a.case}: {dest}")
    print("Original key file unchanged. Build SLAVE read-only only.")
    print("No upload performed. Physically disconnect all actuator load power.")

if __name__ == "__main__":
    main()
