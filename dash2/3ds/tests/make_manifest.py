"""Print the Pages feed for one matched pair of RockManDash2 release files."""
import argparse
import hashlib
from pathlib import Path
import re

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path)
    parser.add_argument("notes")
    args = parser.parse_args()
    if not re.fullmatch(r"[ -~]{1,160}", args.notes) or not args.notes.strip():
        parser.error("Use 1 to 160 printable ASCII characters for release notes.")
    header = (Path(__file__).resolve().parents[1] / "src/online/preview.h").read_text()
    revision = re.search(r"^#define DASH_REVISION ([1-9][0-9]{0,5})$", header, re.M)
    if not revision:
        parser.error("Invalid preview number")
    fields = ["RockManDash2", "Preview", revision[1]]
    for ext in ("cia", "3dsx"):
        buf = (args.directory / ("RockManDash2." + ext)).read_bytes()
        if ext == "cia":
            matches = b"NCCH" in buf and bytes.fromhex("000400000524d200") in buf
        else:
            matches = buf.startswith(b"3DSX") and b"sdmc:/3ds/RockManDash2/" in buf
        if not matches or not 1024 <= len(buf) <= 8 * 1024 * 1024:
            parser.error("Unexpected MML2 package " + ext)
        fields.extend([str(len(buf)), hashlib.sha256(buf).hexdigest()])
    print(*fields, args.notes.strip())

if __name__ == "__main__":
    main()
