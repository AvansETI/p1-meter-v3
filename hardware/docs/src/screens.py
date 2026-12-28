#!/usr/bin/env python3
"""Screenshots of the kit's web page for the build manual, rendered from WebUi.h with example data.

    python3 hardware/docs/src/screens.py        # writes hardware/docs/src/screens/*.png

Run it again after a change of the web page. Needs a headless Chromium (as build_manual.py) and Pillow.
"""
import json
import math
import os
import re
import subprocess
import tempfile

from PIL import Image

from build_manual import chrome

HERE = os.path.dirname(os.path.abspath(__file__))
UI = os.path.join(HERE, "../../../firmware/sm-esp32c3/WebUi.h")
NOW = 1798754400  # Fixed, so the pictures only change when the page does


def version():
    log = open(os.path.join(HERE, "../../../CHANGELOG.md"), encoding="utf-8").read()
    return re.search(r"^## \[(\d[^\]]*)\]", log, re.M).group(1)


def examples():
    fw = version()
    net = [round(0.45 + 0.3 * math.sin(i / 23) - max(0, 2.2 * math.sin((i - 330) / 90)), 3) for i in range(720)]
    status = {
        "signature": "2026-MNEXT-EMON-V02-A1B2C3-D4E5F6",
        "firmware": fw,
        "uptime_s": 93784,
        "heap_free": 101376,
        "heap_block": 81920,
        "name": "p1-meter",
        "password_set": True,
        "wifi": {"connected": True, "ssid": "MijnThuis", "rssi": -61, "ip": "192.168.1.50",
                 "gateway": "192.168.1.1", "dns": ["192.168.1.1"], "tx_power_dbm": 8.5},
        "mqtt": {"connected": True, "tls": "tls_verified", "port": 8883, "qos": 1, "queued": 0,
                 "next_publish_s": 7, "servers": [{"role": "primary", "host": "mqtt.sendlab.nl", "port": 8883,
                 "state": "connected", "tls": "tls_verified", "last_status": "published", "last_status_s": 13}]},
        "p1": {"connected": True, "last_telegram_s": 1, "baud": 115200, "baud_set": True, "telegrams": 91342,
               "crc_errors": 2, "meter_brand": "Iskra", "meter_model": "AM550", "dsmr": "50",
               "scan": {"active": False}},
        "tcp": {"port": 3141, "list": [], "names": []},
        "time": {"synced": True, "zone": "Europe/Amsterdam", "last_sync": "2026-12-31T21:12:04", "last_offset_ms": 4},
        "ota": {"enabled": True, "channel": "stable", "state": "up to date", "latest": fw, "available": False,
                "busy": False},
    }
    data = {
        "time_synced": True, "unix": NOW, "timestamp": "2026-12-31T22:00:00+01:00", "firmware_version": fw,
        "ota": {"channel": "stable"}, "DSMRVersion": "50", "DSMRTimestamp": "261231220000W",
        "power_consumption": [0.412], "power_production": [0.0],
        "energy_consumption1": [4211.532], "energy_consumption2": [3876.104],
        "energy_production1": [812.440], "energy_production2": [1904.221],
        "power": {"start": NOW - 720 * 120, "step": 120, "net": net},
        "hours": {"start": NOW - 24 * 3600,
                  "delivery": [round(0.25 + 0.2 * abs(math.sin(i / 3)), 2) if not 9 < i < 15 else 0.02 for i in range(24)],
                  "return_delivery": [round(1.6 * math.sin((i - 9) / 6 * math.pi), 2) if 9 < i < 15 else 0 for i in range(24)]},
    }
    settings = {
        "password_set": True,
        "wifi": {"ssid": "MijnThuis", "tx_adapt": True, "tx_manual_dbm": 11},
        "net": {"name": "p1-meter", "mode": "dhcp", "ip": "", "mask": "", "gateway": "", "dns1": "", "dns2": ""},
        "mqtt": {"host": "mqtt.sendlab.nl", "port": 8883, "user": "kit", "password": {"set": True}, "tls": True,
                 "tls_fallback": True, "plain_port": 1883, "qos": 1},
        "p1": {"baud": 115200}, "log": {"level": "warning"}, "tcp": {"port": 3141},
        "updates": {"enabled": True, "channel": "stable"}, "dns": {"primary": "", "secondary": ""},
    }
    logging = {"total": 5, "dropped": 0, "entries": [
        {"uptime_ms": 2000, "timestamp": "2026-12-30T19:56:58+01:00", "level": "info", "message": "Start-up, firmware %s, reset reason 1 (power-on)" % fw},
        {"uptime_ms": 6000, "timestamp": "2026-12-30T19:57:02+01:00", "level": "info", "message": "WiFi connected, RSSI -61 dBm"},
        {"uptime_ms": 9000, "timestamp": "2026-12-30T19:57:05+01:00", "level": "info", "message": "MQTT connected"},
        {"uptime_ms": 50000000, "timestamp": "2026-12-31T09:50:12+01:00", "level": "warning", "message": "No P1 telegram for 60 s (cable, baudrate 115200?)"},
        {"uptime_ms": 50030000, "timestamp": "2026-12-31T09:50:42+01:00", "level": "info", "message": "P1 telegrams received again"},
    ]}
    return {"/api/session": {"password_set": True, "logged_in": True, "csrf": "x"}, "/api/status": status,
            "/data": data, "/api/settings": settings, "/logging": logging}


# Keep only the headings (h3) named in `keep`, each with what follows it up to the next heading
CROP = """<script>setTimeout(function(){var keep=%s,on=false;
[].slice.call(document.querySelector('#%s h3').parentNode.children).forEach(function(e){
 if(e.tagName==='H3')on=keep.indexOf(e.textContent)>=0;
 if(!on)e.style.display='none'});
},1000)</script>"""

SHOTS = [  # name, tab, container and headings to keep (None = the whole tab)
    ("dashboard", "dashboard", None),
    ("status-device", "status", ("tab-status", ["Device", "Network", "MQTT"])),
    ("status-meter", "status", ("tab-status", ["Meter data", "TCP Listen Server", "Time", "Updates"])),
    ("data", "data", None),
    ("logging", "logging", None),
    ("set-wifi", "settings", ("settings", ["WiFi"])),
    ("set-network", "settings", ("settings", ["Network"])),
    ("set-mqtt", "settings", ("settings", ["MQTT"])),
    ("set-p1", "settings", ("settings", ["P1 port", "Remote log", "TCP data port"])),
    ("set-update", "settings", ("settings", ["Automatic updates", "Password"])),
]


def main():
    header = open(UI, encoding="utf-8").read()
    html = header.split('R"WEBUI(', 1)[1].split(')WEBUI"', 1)[0]
    stub = ("<script>var EX=%s;window.fetch=function(u){var d=EX[u.split('?')[0]]||{};"
            "var r={ok:true,status:200,json:function(){return Promise.resolve(JSON.parse(JSON.stringify(d)))},"
            "text:function(){return Promise.resolve(JSON.stringify(d))},headers:{get:function(){return null}}};return Promise.resolve(r)};</script>") % json.dumps(examples())
    out = os.path.join(HERE, "screens")
    os.makedirs(out, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        for name, tab, crop in SHOTS:
            page = html.replace("<script>", stub + "<script>", 1)
            if crop:
                page = page.replace("</body>", CROP % (json.dumps(crop[1]), crop[0]) + "</body>")
            src = os.path.join(tmp, name + ".html")
            with open(src, "w", encoding="utf-8") as f:
                f.write(page)
            png = os.path.join(out, name + ".png")
            subprocess.run([chrome(), "--no-sandbox", "--hide-scrollbars", "--force-device-scale-factor=2",
                            "--window-size=420,2400", "--virtual-time-budget=4000", f"--screenshot={png}",
                            f"file://{src}#{tab}"], check=True, capture_output=True)
            # Cut off the empty space below the page
            img = Image.open(png).convert("RGB")
            bg = img.getpixel((2, img.height - 2))
            bottom = img.height - 1
            while bottom > 0 and all(img.getpixel((x, bottom)) == bg for x in range(0, img.width, 4)):
                bottom -= 1
            img.crop((0, 0, img.width, min(img.height, bottom + 24))).quantize(colors=64).save(png, optimize=True)
            print(name, img.width, bottom)


if __name__ == "__main__":
    main()
