**English** · [简体中文](/data/README.zh_CN.md)

# earth.bin texture format

This document describes the binary layout of `data/earth.bin` so the same texture
data can be imported into another project. The data is independent of the
FoloToy AI Passport / ESP32-C3 firmware and can be consumed by any platform that
can read a flash partition.

## File facts

| Item | Value |
| --- | --- |
| Path | `data/earth.bin` |
| Size | 3,407,936 bytes (0x340040) |
| SHA-256 | `6e7670762cb4aa7596d5479560f5e5045444de00e950b6c86eb04901f2dd148c` |
| Byte order | little-endian |
| Pixel format | RGB565, little-endian, 2 bytes per pixel |
| Version | 5 |

## Flash placement (reference)

| Item | Value |
| --- | --- |
| Partition name | `earth` |
| Type / subtype | `data` / `0x40` |
| Offset | `0x400000` |
| Partition size | `0x400000` (4 MB; data uses the first 3.25 MB) |

At runtime the partition is mapped with `esp_partition_mmap()` and read directly
at the offsets below.

## Overall layout

| Offset | Size | Content |
| ---: | ---: | --- |
| 0x000000 | 32 B | Header |
| 0x000020 | 1,048,576 B | Day RGB565, 1024x512 |
| 0x100020 | 262,144 B | Night RGB565, 512x256 |
| 0x140020 | 32 B | Body table (8 x 4 B) |
| 0x140040 | 2,097,152 B | 8 body textures, 512x256 RGB565 each |

Every offset can be derived from the header; do not hard-code them.

## Header (32 bytes)

```c
typedef struct {
    char     magic[4];            // "EART"
    uint32_t version;             // 5
    uint16_t day_w, day_h;        // 1024, 512
    uint16_t night_w, night_h;    // 512, 256
    uint16_t body_w, body_h;      // 512, 256
    uint16_t body_count;          // 8
    uint16_t reserved;            // 0
    uint32_t body_table_offset;   // 0x140020
    uint32_t body_data_offset;    // 0x140040
} earth_format_header_t;
```

| Field | Value | Meaning |
| --- | ---: | --- |
| `magic` | `EART` | Fixed |
| `version` | 5 | Format version; reject mismatches |
| `day_w` / `day_h` | 1024 / 512 | Day texture size |
| `night_w` / `night_h` | 512 / 256 | Night texture size |
| `body_w` / `body_h` | 512 / 256 | Common body texture size |
| `body_count` | 8 | Moon plus seven planets |
| `body_table_offset` | 0x140020 | Body table offset |
| `body_data_offset` | 0x140040 | First body texture offset |

Derivation:

```text
day_offset        = 32
night_offset      = day_offset + day_w * day_h * 2
body_table_offset = night_offset + night_w * night_h * 2
body_data_offset  = body_table_offset + body_count * 4
```

## Texture conventions

- **Projection**: equirectangular. `u = 0` is longitude -180 degrees, `u = 1`
  is +180 degrees; `v = 0` is the north pole, `v = 1` is the south pole.
- **Storage**: row-major, no stride or padding. Pixel `(x, y)` starts at byte
  offset `(y * width + x) * 2`.
- **RGB565**: low byte first. Decode with `r = (c >> 11) & 0x1F`,
  `g = (c >> 5) & 0x3F`, `b = c & 0x1F`; expand to 8 bit with
  `(r << 3) | (r >> 2)` and so on.
- **Night texture**: already contains 7% of the day texture; use it as-is.
- **Body textures**: same projection and pixel format, size `body_w x body_h`.

## Body table

The table contains `body_count` little-endian `uint32_t` values, each an absolute
offset from the start of the file or partition.

| Index | Body | Offset |
| ---: | --- | ---: |
| 0 | Moon | 0x140040 |
| 1 | Mercury | 0x180040 |
| 2 | Venus | 0x1C0040 |
| 3 | Mars | 0x200040 |
| 4 | Jupiter | 0x240040 |
| 5 | Saturn | 0x280040 |
| 6 | Uranus | 0x2C0040 |
| 7 | Neptune | 0x300040 |

Earth does not have a body texture; it uses the day/night textures. The renderer
uses `EARTH_BODY_EARTH = 0`, and body table index is `body - 1`.

## Parsing example (C)

```c
#include <stdint.h>
#include <string.h>

typedef struct {
    char magic[4];
    uint32_t version;
    uint16_t day_w, day_h;
    uint16_t night_w, night_h;
    uint16_t body_w, body_h;
    uint16_t body_count;
    uint16_t reserved;
    uint32_t body_table_offset;
    uint32_t body_data_offset;
} earth_format_header_t;

const uint8_t *base = /* mapped partition or file buffer */;
const earth_format_header_t *h = (const earth_format_header_t *)base;
if (memcmp(h->magic, "EART", 4) != 0 || h->version != 5) {
    /* reject */
}

const uint16_t *day =
    (const uint16_t *)(base + sizeof(*h));
const uint16_t *night =
    (const uint16_t *)(base + sizeof(*h) + (size_t)h->day_w * h->day_h * 2);
const uint32_t *body_table =
    (const uint32_t *)(base + h->body_table_offset);

/* Moon texture */
const uint16_t *moon = (const uint16_t *)(base + body_table[0]);
```

If the target platform cannot perform unaligned loads, note that all offsets are
2/4-byte aligned in this format, or read with `memcpy`.

## Verification example (Python)

```python
import hashlib
import struct

data = open("earth.bin", "rb").read()
magic, version, dw, dh, nw, nh, bw, bh, count, _, table, body = struct.unpack(
    "<4sIHHHHHHHHII", data[:32])
assert magic == b"EART" and version == 5
assert len(data) == body + count * bw * bh * 2
assert hashlib.sha256(data).hexdigest() == \
    "6e7670762cb4aa7596d5479560f5e5045444de00e950b6c86eb04901f2dd148c"
print("ok", dw, dh, nw, nh, count)
```

`tools/verify_earth_bin.py` implements the full check.

## Importing into another project

1. Copy `earth.bin` unchanged.
2. Reserve at least 3,407,936 bytes in the target flash partition table
   (4 MB recommended):
   ```csv
   earth, data, 0x40, 0x400000, 0x400000,
   ```
3. Flash it at the partition offset:
   ```sh
   esptool.py --chip esp32c3 -p COM4 write_flash 0x400000 earth.bin
   ```
4. Read it at runtime:
   - With mmap: map the partition and use the offsets above.
   - Without mmap: load the whole file into RAM (needs at least 3.25 MB free),
     or read it in chunks by offset.
5. Verify the SHA-256 and size before use.

## Regenerating

```sh
python tools/make_earth_data.py          # write data/earth.bin
python tools/make_earth_data.py --flash  # write and flash the device
```

The builder reuses images cached in `.cache/earth_data/`; it downloads them when
the cache is empty.

## Sources and licenses

- Day: NASA Earth Observatory, Blue Marble Next Generation
- Night: NASA Earth Observatory, Black Marble 2016
- Moon and planets: Solar System Scope, CC BY 4.0 (via Wikimedia Commons)

NASA imagery is generally public domain. Solar System Scope textures are
CC BY 4.0; keep the attribution when redistributing.
