# PlatformIO pre-build script. No network access or global framework modification.
from pathlib import Path
import runpy

Import("env")
root = Path(env.subst("$PROJECT_DIR"))
libdeps = Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV")
headers = list(libdeps.glob("*/src/original/usb_private.h"))
if len(headers) != 1:
    raise RuntimeError("Expected one pinned ESP32_USB_Stream header in " + str(libdeps))
header = headers[0]
patch = runpy.run_path(str(root / "tools" / "usb_stream_abi.py"))["patch_header"]
before = header.read_text(encoding="utf-8")
after = patch(before)
if before != after:
    header.write_text(after, encoding="utf-8")
print("USB_Stream IDF 4.4 URB ABI compatibility verified:", header)
