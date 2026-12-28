#!/usr/bin/env python3
"""Generate WebUiGz.h, the gzipped web interface that is compiled into the firmware, from WebUi.h.

    python3 tools/gzip_web_ui.py           write WebUiGz.h
    python3 tools/gzip_web_ui.py --check   fail when WebUiGz.h does not match WebUi.h
"""
import gzip
import pathlib
import re
import sys

SKETCH = pathlib.Path(__file__).resolve().parent.parent / "firmware" / "sm-esp32c3"


def page():
    source = (SKETCH / "WebUi.h").read_text(encoding="utf-8")
    return re.search(r'R"WEBUI\((.*)\)WEBUI"', source, re.S).group(1).encode("utf-8")


def packed(header):
    return bytes(int(b, 16) for b in re.findall(r"0x([0-9a-f]{2}),", header))


def main():
    target = SKETCH / "WebUiGz.h"
    if "--check" in sys.argv[1:]:
        # Compare the content, not the compressed bytes: those differ between zlib versions
        if not target.exists() or gzip.decompress(packed(target.read_text())) != page():
            sys.exit("WebUiGz.h is out of date: run python3 tools/gzip_web_ui.py")
        print("OK")
        return
    data = gzip.compress(page(), 9, mtime=0)
    rows = ["  " + " ".join(f"0x{b:02x}," for b in data[i:i + 16]) for i in range(0, len(data), 16)]
    target.write_text(
        "// Generated from WebUi.h by tools/gzip_web_ui.py, do not edit.\n"
        "#pragma once\n\n"
        "static const uint8_t WEB_UI_GZ[] PROGMEM = {\n" + "\n".join(rows) + "\n};\n"
    )
    print(f"WebUiGz.h: {len(page())} -> {len(data)} bytes")


main()
