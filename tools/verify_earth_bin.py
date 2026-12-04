#!/usr/bin/env python3
"""校验 earth.bin 的文件头、偏移与尺寸。

可在其他项目中直接复用：复制本脚本与 earth.bin 即可。
用法:
    python tools/verify_earth_bin.py data/earth.bin
"""
import argparse
import hashlib
import struct
import sys
from pathlib import Path

MAGIC = b"EART"
VERSION = 5
HEADER = struct.Struct("<4sIHHHHHHHHII")
EXPECTED_SHA256 = "6e7670762cb4aa7596d5479560f5e5045444de00e950b6c86eb04901f2dd148c"
BODY_NAMES = ["Moon", "Mercury", "Venus", "Mars", "Jupiter", "Saturn", "Uranus", "Neptune"]


def verify(path: Path, check_hash: bool = True) -> bool:
    data = path.read_bytes()
    if len(data) < HEADER.size:
        print(f"error: file too small ({len(data)} bytes)")
        return False

    (magic, version, day_w, day_h, night_w, night_h, body_w, body_h,
     body_count, _reserved, table_off, body_off) = HEADER.unpack_from(data, 0)

    errors = []
    if magic != MAGIC:
        errors.append(f"magic {magic!r} != {MAGIC!r}")
    if version != VERSION:
        errors.append(f"version {version} != {VERSION}")

    day_off = HEADER.size
    night_off = day_off + day_w * day_h * 2
    expected_table = night_off + night_w * night_h * 2
    expected_body = expected_table + body_count * 4
    if table_off != expected_table:
        errors.append(f"body_table_offset 0x{table_off:X} != 0x{expected_table:X}")
    if body_off != expected_body:
        errors.append(f"body_data_offset 0x{body_off:X} != 0x{expected_body:X}")

    body_size = body_w * body_h * 2
    expected_size = body_off + body_count * body_size
    if len(data) != expected_size:
        errors.append(f"file size {len(data)} != {expected_size}")

    if body_count > len(BODY_NAMES):
        errors.append(f"body_count {body_count} > {len(BODY_NAMES)}")

    if not errors and body_off + body_count * 4 <= len(data):
        for i in range(body_count):
            offset = struct.unpack_from("<I", data, table_off + i * 4)[0]
            expected = body_off + i * body_size
            if offset != expected:
                errors.append(f"body[{i}] offset 0x{offset:X} != 0x{expected:X}")

    digest = hashlib.sha256(data).hexdigest()
    if check_hash and digest != EXPECTED_SHA256:
        errors.append(f"sha256 {digest} != {EXPECTED_SHA256}")

    if errors:
        for err in errors:
            print(f"FAIL: {err}")
        return False

    print("OK")
    print(f"  file        : {path}")
    print(f"  size        : {len(data)} bytes")
    print(f"  sha256      : {digest}")
    print(f"  day         : {day_w}x{day_h} @ 0x{day_off:X}")
    print(f"  night       : {night_w}x{night_h} @ 0x{night_off:X}")
    print(f"  body table  : {body_count} entries @ 0x{table_off:X}")
    print(f"  body data   : {body_w}x{body_h} @ 0x{body_off:X}")
    for i in range(min(body_count, len(BODY_NAMES))):
        offset = struct.unpack_from("<I", data, table_off + i * 4)[0]
        print(f"    [{i}] {BODY_NAMES[i]:<8} 0x{offset:X}")
    return True


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("path", nargs="?", default=str(root / "data" / "earth.bin"))
    ap.add_argument("--no-hash", action="store_true", help="skip SHA-256 check")
    args = ap.parse_args()
    return 0 if verify(Path(args.path), check_hash=not args.no_hash) else 1


if __name__ == "__main__":
    sys.exit(main())
