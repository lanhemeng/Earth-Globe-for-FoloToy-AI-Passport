#!/usr/bin/env python3
"""test/test_planets の正解データを JPL Horizons から取得して表示する。

各天体上の太陽直下点 (Horizons quantity 15) を取り、テストで使う形に直す:
  - 経度は東経を正 (-180..180) に、緯度は惑星中心緯度に換算する
  - Horizons の値は地球から見た姿なので、光の到達時間 (quantity 21) を引いた時刻を天体側の時刻とする
"""
import math, re, urllib.parse, urllib.request
from datetime import datetime, timezone
BODIES = {"MOON": "301", "MERCURY": "199", "VENUS": "299", "MARS": "499",
          "JUPITER": "599", "SATURN": "699", "URANUS": "799", "NEPTUNE": "899"}
TIMES = ["2024-01-25 17:54", "2026-06-01 00:00"]
def query(cmd, t):
    p = {"format": "text", "COMMAND": f"'{cmd}'", "EPHEM_TYPE": "'OBSERVER'", "CENTER": "'500@399'",
         "START_TIME": f"'{t}'", "STOP_TIME": f"'{t[:-2]}{int(t[-2:])+1:02d}'", "STEP_SIZE": "'1m'",
         "QUANTITIES": "'15,21'", "EXTRA_PREC": "'YES'"}
    return urllib.request.urlopen("https://ssd.jpl.nasa.gov/api/horizons.api?" + urllib.parse.urlencode(p), timeout=60).read().decode()
for name, cmd in BODIES.items():
    for t in TIMES:
        txt = query(cmd, t)
        west = "West-longitude positive" in re.search(r"Target pole/equ.*", txt).group(0)
        a, b, c = map(float, re.search(r"Target radii\s*:\s*([\d.]+),\s*([\d.]+),\s*([\d.]+)", txt).groups())
        row = txt.split("$$SOE")[1].split("$$EOE")[0].strip().splitlines()[0].split()
        lon, lat, lt_min = float(row[2]), float(row[3]), float(row[4])
        lon_e = (-lon if west else lon)
        lon_e = (lon_e + 180) % 360 - 180
        lat_c = math.degrees(math.atan((c / a) ** 2 * math.tan(math.radians(lat))))
        unix = int(datetime.strptime(t, "%Y-%m-%d %H:%M").replace(tzinfo=timezone.utc).timestamp())
        print(f"  {{Body::{name.capitalize()}, {unix} - {round(lt_min*60)}, {lon_e:.2f}, {lat_c:.2f}}},  // {t} UTC")
