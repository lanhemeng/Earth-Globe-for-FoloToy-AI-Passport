#!/usr/bin/env python3
"""地球の画像と国境データをダウンロードし、StopWatch 用データ (data/earth.bin) を作る。

昼: Blue Marble Next Generation (topography & bathymetry, 2004年12月)
夜: Black Marble 2016 (Earth at Night)
  画像クレジット: NASA Earth Observatory
国境・国名: Natural Earth 1:50m Admin 0 Countries (パブリックドメイン)
月・惑星の画像: Solar System Scope (CC BY 4.0)。Wikimedia Commons の転載から取得する。
タイムゾーン境界: timezone-boundary-builder (ODbL)。各ゾーンの現在のルールは
  この PC の tzdata (zoneinfo) の TZif ファイル末尾の POSIX TZ 文字列から取る。

形式は lib/EarthCore/src/texture_format.h を参照。

使い方:
    python3 tools/make_earth_data.py            # data/earth.bin を生成
    python3 tools/make_earth_data.py --flash    # 生成してデバイスへ書き込み
"""
import argparse
import io
import json
import re
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.request
import zipfile
import zoneinfo
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
CACHE = ROOT / ".cache" / "earth_data"
OUT = ROOT / "data" / "earth.bin"

DAY_URL = ("https://assets.science.nasa.gov/content/dam/science/esd/eo/images/bmng/"
           "bmng-topography-bathymetry/december/world.topo.bathy.200412.3x5400x2700.jpg")
NIGHT_URL = ("https://assets.science.nasa.gov/content/dam/science/esd/eo/images/"
             "imagerecords/144000/144898/BlackMarble_2016_01deg.jpg")
COMMONS = "https://upload.wikimedia.org/wikipedia/commons/"
# lib/EarthCore/src/planets.h の Body の順 (月, 水星, ..., 海王星)。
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
BODY_SIZE = (2048, 1024)
BODY_JPEG_QUALITY = 80
USER_AGENT = "M5StopwatchEarth-data-builder/1.0"

TZ_URL = ("https://github.com/evansiroky/timezone-boundary-builder/releases/latest/download/"
          "timezones-now.geojson.zip")
COUNTRIES_URL = ("https://raw.githubusercontent.com/nvkelso/natural-earth-vector/"
                 "master/geojson/ne_50m_admin_0_countries.geojson")

DAY_SIZE = (2048, 1024)
NIGHT_SIZE = (1024, 512)
CMAP_SIZE = (2048, 1024)
TZMAP_SIZE = (2048, 1024)
TZ_RULE_BYTES = 48
NAME_JA_BYTES = 96
NAME_EN_BYTES = 64
# 夜側でも大陸の形がうっすら見えるよう、昼画像をこの割合で足す。
NIGHT_DAY_MIX = 0.07

# partitions.csv の earth パーティション
PARTITION_OFFSET = 0x310000
PARTITION_SIZE = 0xC00000

MAGIC = b"EART"
# データ形式のバージョンはファームウェア側 (texture_format.h の kVersion) と常に一致させる。
VERSION = int(re.search(r"kVersion\s*=\s*(\d+)",
                        (ROOT / "lib/EarthCore/src/texture_format.h").read_text()).group(1))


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


def encode_name(name: str, size: int) -> bytes:
    """UTF-8 で size-1 バイト以内に収め (文字の途中で切らない)、NUL で埋める。"""
    b = name.encode("utf-8")
    while len(b) > size - 1:
        name = name[:-1]
        b = name.encode("utf-8")
    return b.ljust(size, b"\0")


def ring_area(ring) -> float:
    a = 0.0
    for (x0, y0), (x1, y1) in zip(ring, ring[1:] + ring[:1]):
        a += x0 * y1 - x1 * y0
    return abs(a) / 2


def build_countries() -> tuple[bytes, bytes, int]:
    """国番号マップ (1 byte/pixel) と国名表を作る。国番号は英語名順に 1 から振る。"""
    features = json.loads(download(COUNTRIES_URL).read_text())["features"]
    features.sort(key=lambda f: f["properties"]["NAME"])
    assert len(features) <= 255, "country id must fit in 1 byte"

    shapes = []  # (面積, 国番号, ポリゴン群)
    for cid, f in enumerate(features, start=1):
        polys = polygons_of(f["geometry"])
        shapes.append((sum(ring_area(p[0]) for p in polys), cid, polys))

    names = b"".join(
        encode_name(f["properties"]["NAME_JA"] or f["properties"]["NAME"], NAME_JA_BYTES)
        + encode_name(f["properties"]["NAME"], NAME_EN_BYTES)
        for f in features)
    return rasterize(shapes, CMAP_SIZE), names, len(features)


def rasterize(shapes, size) -> bytes:
    """(面積, 番号, ポリゴン群) を正距円筒図法で塗る。大きいものから塗り、内側の小さいものを後から上書きする。"""
    w, h = size

    def to_px(ring):
        return [((lon + 180.0) / 360.0 * w, (90.0 - lat) / 180.0 * h) for lon, lat in ring]

    img = Image.new("L", size, 0)
    draw = ImageDraw.Draw(img)
    for _, idx, polys in sorted(shapes, key=lambda s: -s[0]):
        for poly in polys:
            draw.polygon(to_px(poly[0]), fill=idx)
            for hole in poly[1:]:
                draw.polygon(to_px(hole), fill=0)
    return img.tobytes()


def polygons_of(geometry):
    return geometry["coordinates"] if geometry["type"] == "MultiPolygon" else [geometry["coordinates"]]


def posix_tz(tzid: str) -> str | None:
    """tzdata の TZif ファイル末尾 (v2 以降) にある POSIX TZ 文字列。見つからなければ None。"""
    for base in zoneinfo.TZPATH:
        path = Path(base) / tzid
        if path.is_file():
            footer = path.read_bytes().rstrip(b"\n").rsplit(b"\n", 1)[-1].decode("ascii", "replace")
            return footer or None
    return None


def build_timezones() -> tuple[bytes, bytes, int]:
    """TZ 番号マップと POSIX TZ 文字列の表を作る。番号は同じルールのゾーンをまとめて振る。"""
    with zipfile.ZipFile(download(TZ_URL)) as z:
        name = next(n for n in z.namelist() if n.endswith(".json") or n.endswith(".geojson"))
        features = json.load(io.TextIOWrapper(z.open(name), encoding="utf-8"))["features"]

    rules: list[str] = []
    shapes = []
    missing = []
    for f in features:
        tzid = f["properties"]["tzid"]
        rule = posix_tz(tzid)
        if not rule:
            missing.append(tzid)
            continue
        if rule not in rules:
            rules.append(rule)
        polys = polygons_of(f["geometry"])
        shapes.append((sum(ring_area(p[0]) for p in polys), rules.index(rule) + 1, polys))
    if missing:
        print(f"warning: no tzdata for {len(missing)} zones: {', '.join(missing[:10])}")
    assert len(rules) <= 255, "tz id must fit in 1 byte"
    for r in rules:
        assert len(r.encode()) < TZ_RULE_BYTES, f"POSIX TZ too long: {r}"
    table = b"".join(r.encode().ljust(TZ_RULE_BYTES, b"\0") for r in rules)
    return rasterize(shapes, TZMAP_SIZE), table, len(rules)


def build_bodies() -> list[tuple[bytes, int, int]]:
    """月・惑星の画像を、デバイスの JPEG デコーダ (TJpgDec) が読める baseline JPEG に変換する。"""
    out = []
    for url in BODY_URLS:
        img = Image.open(download(url)).convert("RGB")
        if img.size != BODY_SIZE:
            img = img.resize(BODY_SIZE, Image.LANCZOS)
        buf = io.BytesIO()
        img.save(buf, "JPEG", quality=BODY_JPEG_QUALITY, optimize=True, progressive=False,
                 subsampling=2)
        out.append((buf.getvalue(), *img.size))
    return out


def build() -> bytes:
    Image.MAX_IMAGE_PIXELS = None
    day_src = Image.open(download(DAY_URL)).convert("RGB")
    night_src = Image.open(download(NIGHT_URL)).convert("RGB")

    day = day_src.resize(DAY_SIZE, Image.LANCZOS)
    night = night_src.resize(NIGHT_SIZE, Image.LANCZOS)
    faint_day = day_src.resize(NIGHT_SIZE, Image.LANCZOS).point(lambda v: int(v * NIGHT_DAY_MIX))
    night = ImageChops.add(night, faint_day)

    cmap, names, count = build_countries()
    tzmap, tz_table, tz_count = build_timezones()

    bodies = build_bodies()

    header = MAGIC + struct.pack("<IHHHHHHHHHHHH", VERSION, *DAY_SIZE, *NIGHT_SIZE, *CMAP_SIZE,
                                 count, 0, *TZMAP_SIZE, tz_count, len(bodies))
    assert len(header) == 32
    data = (header + to_rgb565_le(day) + to_rgb565_le(night) + cmap + names + tzmap + tz_table)
    # 天体の目次 (offset, size, w, h) と JPEG 本体
    offset = len(data) + 12 * len(bodies)
    table = b""
    for jpeg, w, h in bodies:
        table += struct.pack("<IIHH", offset, len(jpeg), w, h)
        offset += len(jpeg)
    data += table + b"".join(jpeg for jpeg, _, _ in bodies)
    print("bodies:", ", ".join(f"{len(j) // 1024}KB" for j, _, _ in bodies))
    assert len(data) <= PARTITION_SIZE, "data exceeds partition size"
    return data


def flash(path: Path, port: str | None) -> None:
    cmd = ["pio", "pkg", "exec", "-p", "tool-esptoolpy", "--", "esptool.py", "--chip", "esp32s3"]
    if port:
        cmd += ["--port", port]
    cmd += ["--baud", "1500000", "write_flash", hex(PARTITION_OFFSET), str(path)]
    print(" ".join(cmd))
    subprocess.run(cmd, check=True, cwd=ROOT)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--flash", action="store_true", help="生成後にデバイスへ書き込む")
    ap.add_argument("--port", help="シリアルポート (省略時は自動検出)")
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
