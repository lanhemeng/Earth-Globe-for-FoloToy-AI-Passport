#!/usr/bin/env python3
"""生成 FoloToy AI Passport 用的地球纹理数据 (data/earth.bin)。

数据放在 8 MB Flash 的 "earth" 分区 (0x400000, 4 MB)，不占用应用分区。
昼/夜纹理来自 NASA Earth Observatory，行星纹理来自 Solar System Scope (CC BY 4.0)。

用法:
    python tools/make_earth_data.py             # 生成 data/earth.bin
    python tools/make_earth_data.py --flash     # 生成并写入设备
"""
import argparse
import io
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

from PIL import Image, ImageChops

ROOT = Path(__file__).resolve().parent.parent
CACHE = ROOT / ".cache" / "earth_data"
OUT = ROOT / "data" / "earth.bin"

DAY_URL = ("https://assets.science.nasa.gov/content/dam/science/esd/eo/images/bmng/"
           "bmng-topography-bathymetry/december/world.topo.bathy.200412.3x5400x2700.jpg")
NIGHT_URL = ("https://assets.science.nasa.gov/content/dam/science/esd/eo/images/"
             "imagerecords/144000/144898/BlackMarble_2016_01deg.jpg")
COMMONS = "https://upload.wikimedia.org/wikipedia/commons/"
BODY_URLS = [
    COMMONS + "2/26/Solarsystemscope_texture_2k_moon.jpg",
    COMMONS + "9/92/Solarsystemscope_texture_2k_mercury.jpg",
    COMMONS + "6/63/Solarsystemscope_texture_2k_venus_atmosphere.jpg",
    COMMONS + "4/46/Solarsystemscope_texture_2k_mars.jpg",
    COMMONS + "b/be/Solarsystemscope_texture_2k_jupiter.jpg",
    COMMONS + "e/ea/Solarsystemscope_texture_2k_saturn.jpg",
    COMMONS + "9/95/Solarsystemscope_texture_2k_uranus.jpg",
    COMMONS + "1/1e/Solarsystemscope_texture_2k_neptune.jpg",
]

# 显示端约 232 px：保留 1024x512 昼面细节（对比版本）。
DAY_SIZE = (1024, 512)
NIGHT_SIZE = (512, 256)
BODY_SIZE = (512, 256)
NIGHT_DAY_MIX = 0.07
USER_AGENT = "FoloToy-AI-Passport-earth-builder/1.0"

MAGIC = b"EART"
VERSION = 5
PARTITION_OFFSET = 0x400000
PARTITION_SIZE = 0x400000


def download(url: str) -> Path:
    CACHE.mkdir(parents=True, exist_ok=True)
    path = CACHE / url.rsplit("/", 1)[-1]
    if not path.exists():
        print(f"downloading {url}")
        tmp = path.with_suffix(".part")
        req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
        for attempt in range(6):
            try:
                with urllib.request.urlopen(req, timeout=120) as r:
                    tmp.write_bytes(r.read())
                break
            except urllib.error.HTTPError as e:
                if e.code != 429 or attempt == 5:
                    raise
                wait = int(e.headers.get("Retry-After") or 0) or 10 * (attempt + 1)
                print(f"  rate limited, retrying in {wait}s")
                time.sleep(wait)
        tmp.rename(path)
    return path


def to_rgb565_le(img: Image.Image) -> bytes:
    img = img.convert("RGB")
    out = bytearray(img.width * img.height * 2)
    i = 0
    for r, g, b in img.getdata():
        v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
        out[i] = v & 0xFF
        out[i + 1] = v >> 8
        i += 2
    return bytes(out)


def body_texture(url: str) -> bytes:
    img = Image.open(download(url)).convert("RGB")
    if img.size != BODY_SIZE:
        img = img.resize(BODY_SIZE, Image.LANCZOS)
    return to_rgb565_le(img)


def build() -> bytes:
    Image.MAX_IMAGE_PIXELS = None
    day_src = Image.open(download(DAY_URL)).convert("RGB")
    night_src = Image.open(download(NIGHT_URL)).convert("RGB")

    day = day_src.resize(DAY_SIZE, Image.LANCZOS)
    night = night_src.resize(NIGHT_SIZE, Image.LANCZOS)
    faint_day = day_src.resize(NIGHT_SIZE, Image.LANCZOS).point(lambda v: int(v * NIGHT_DAY_MIX))
    night = ImageChops.add(night, faint_day)

    bodies = [body_texture(url) for url in BODY_URLS]
    body_bytes = len(bodies[0])

    day_bytes = to_rgb565_le(day)
    night_bytes = to_rgb565_le(night)
    body_table_offset = 32 + len(day_bytes) + len(night_bytes)
    body_data_offset = body_table_offset + 4 * len(bodies)

    header = MAGIC + struct.pack(
        "<IHHHHHHHHII", VERSION, *DAY_SIZE, *NIGHT_SIZE, *BODY_SIZE,
        len(bodies), 0, body_table_offset, body_data_offset)
    assert len(header) == 32, len(header)

    table = b"".join(struct.pack("<I", body_data_offset + i * body_bytes)
                     for i in range(len(bodies)))
    data = header + day_bytes + night_bytes + table + b"".join(bodies)
    print(f"textures: day {len(day_bytes) // 1024} KB, night {len(night_bytes) // 1024} KB, "
          f"bodies {len(bodies) * body_bytes // 1024} KB")
    assert len(data) <= PARTITION_SIZE, "data exceeds 4 MB partition"
    return data


def flash(path: Path, port: str | None) -> None:
    cmd = [sys.executable, "-m", "esptool", "--chip", "esp32c3", "--baud", "460800"]
    if port:
        cmd += ["--port", port]
    cmd += ["write_flash", hex(PARTITION_OFFSET), str(path)]
    print(" ".join(cmd))
    subprocess.run(cmd, check=True, cwd=ROOT)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--flash", action="store_true", help="生成后写入设备")
    ap.add_argument("--port", help="串口端口（省略时由 esptool 自动检测）")
    args = ap.parse_args()

    data = build()
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(data)
    print(f"wrote {OUT} ({len(data)} bytes)")
    if args.flash:
        flash(OUT, args.port)
    return 0


if __name__ == "__main__":
    sys.exit(main())
