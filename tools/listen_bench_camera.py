"""Passive bench UART receiver. Never sends capture, control or confirmation."""
import argparse
from datetime import datetime, timezone
import hashlib
from io import BytesIO
import json
from pathlib import Path
import re
import time
try:
    from .capture_camera import Capture
except ImportError:
    from capture_camera import Capture

class Listener:
    def __init__(self):
        self.current = None

    def feed(self, line):
        p = line.strip().split()
        if len(p) < 3 or p[0] != "CAM":
            return None
        if p[1] == "ERROR":
            if self.current and self.current.id == p[2]:
                self.current = None
            raise ValueError("camera reported error: " + " ".join(p[2:]))
        if p[1] == "BEGIN":
            if self.current:
                self.current = None
                raise ValueError("incomplete previous capture; do not confirm")
            if not re.fullmatch(r"[1-9][0-9]{0,9}", p[2]) or int(p[2]) > 0xffffffff:
                raise ValueError("invalid capture ID")
            self.current = Capture(p[2])
        if not self.current:
            if p[1] in ("DATA", "END"):
                raise ValueError("missing frame header")
            return None
        if p[2] != self.current.id:
            self.current = None
            raise ValueError("mixed capture IDs")
        try:
            data = self.current.feed(line)
            if data is not None:
                result = self.current.id, self.current.meta, data
                self.current = None
                return result
        except ValueError:
            self.current = None
            raise
        return None

def persist(directory, result):
    from PIL import Image
    capture_id, meta, data = result
    with Image.open(BytesIO(data)) as img:
        img.load()
        if img.format != "JPEG" or img.size != meta[1:3]:
            raise ValueError("JPEG decode or dimension mismatch")
    stamp = datetime.now(timezone.utc)
    digest = hashlib.sha256(data).hexdigest()
    name = f"{stamp:%Y%m%dT%H%M%S%fZ}-capture-{capture_id}-{digest[:12]}"
    image = directory / (name + ".jpg")
    metadata = directory / (name + ".json")
    with image.open("xb") as f:
        f.write(data)
    with metadata.open("x", encoding="utf-8") as f:
        json.dump({"scope":"local-bench-only","capture_id":int(capture_id),"sequence":meta[0],
                   "width":meta[1],"height":meta[2],"size":len(data),"crc32":f"{meta[4]:08x}",
                   "sha256":digest,"received_utc":stamp.isoformat(),"actual_exposure_utc":None,
                   "image":image.name},f,indent=2)
    print(f"FRAME SAVED capture_id={capture_id} file={image} sha256={digest}",flush=True)

def main():
    import serial
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--port",required=True)
    p.add_argument("--out-dir",required=True,type=Path)
    a=p.parse_args()
    a.out_dir.mkdir(parents=True,exist_ok=True)
    receiver=Listener()
    # Opening the adapter may reset the MCU. Start before any recipe.
    with serial.Serial(a.port,115200,timeout=.2) as port:
        print("LISTENING ONLY. Start Master recipe after link=1 and explicit STOP. Ctrl+C exits.",flush=True)
        last=time.monotonic()
        while True:
            raw=port.readline(512)
            if not raw:
                if receiver.current and time.monotonic()-last>30:
                    receiver.current=None
                    print("FRAME REJECT incomplete/timeout; do not confirm",flush=True)
                continue
            line=raw.decode("ascii",errors="replace").strip()
            if not line.startswith("CAM "):
                if line.startswith(("FLOW ","ESPNOW ERROR","DRY WATCHDOG")):
                    print(line,flush=True)
                continue
            try:
                result=receiver.feed(line)
                last=time.monotonic()
                if result:
                    persist(a.out_dir,result)
            except (ValueError,OSError) as e:
                print(f"FRAME REJECT {e}; do not confirm",flush=True)

if __name__=="__main__":
    main()
