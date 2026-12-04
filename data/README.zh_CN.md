[English](/data/README.md) · **简体中文**

# earth.bin 地球纹理数据格式

本文件描述 `data/earth.bin` 的二进制布局，便于把同一份纹理数据导入其他项目。
数据与「FoloToy AI Passport / ESP32-C3」固件解耦，任何能访问 Flash 分区的平台都可以读取。

## 文件信息

| 项目 | 值 |
| --- | --- |
| 路径 | `data/earth.bin` |
| 大小 | 3,407,936 字节（0x340040） |
| SHA-256 | `6e7670762cb4aa7596d5479560f5e5045444de00e950b6c86eb04901f2dd148c` |
| 字节序 | 小端（little-endian） |
| 像素格式 | RGB565，小端，每像素 2 字节 |
| 版本 | 5 |

## Flash 存放位置（参考）

| 项目 | 值 |
| --- | --- |
| 分区名 | `earth` |
| 类型 / 子类型 | `data` / `0x40` |
| 偏移 | `0x400000` |
| 分区大小 | `0x400000`（4 MB，数据只占前 3.25 MB） |

运行时通过 `esp_partition_mmap()` 映射整个分区，按下面的偏移直接读取。

## 整体布局

| 偏移 | 大小 | 内容 |
| ---: | ---: | --- |
| 0x000000 | 32 B | 文件头 |
| 0x000020 | 1,048,576 B | 昼面 RGB565，1024×512 |
| 0x100020 | 262,144 B | 夜面 RGB565，512×256 |
| 0x140020 | 32 B | 天体纹理索引表（8 × 4 B） |
| 0x140040 | 2,097,152 B | 8 个天体纹理，各 512×256 RGB565 |

所有偏移都可由文件头计算，不要硬编码。

## 文件头（32 字节）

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

| 字段 | 当前值 | 说明 |
| --- | ---: | --- |
| `magic` | `EART` | 固定 |
| `version` | 5 | 格式版本，不匹配应拒绝解析 |
| `day_w` / `day_h` | 1024 / 512 | 昼面尺寸 |
| `night_w` / `night_h` | 512 / 256 | 夜面尺寸 |
| `body_w` / `body_h` | 512 / 256 | 天体纹理统一尺寸 |
| `body_count` | 8 | 月球 + 七颗行星 |
| `body_table_offset` | 0x140020 | 索引表偏移 |
| `body_data_offset` | 0x140040 | 第一张天体纹理偏移 |

计算方式：

```text
day_offset        = 32
night_offset      = day_offset + day_w * day_h * 2
body_table_offset = night_offset + night_w * night_h * 2
body_data_offset  = body_table_offset + body_count * 4
```

## 纹理约定

- **投影**：等距圆柱（equirectangular）。`u = 0` 对应经度 −180°，`u = 1` 对应 +180°；
  `v = 0` 对应北极，`v = 1` 对应南极。
- **存储**：行优先，无 stride、无 padding。像素 `(x, y)` 的字节偏移为 `(y * width + x) * 2`。
- **RGB565**：低字节在前。解码：`r = (c >> 11) & 0x1F`，`g = (c >> 5) & 0x3F`，`b = c & 0x1F`；
  扩张到 8 位可用 `(r << 3) | (r >> 2)` 等。
- **夜面**：已叠加 7% 昼面亮度，直接使用即可；不需要额外处理。
- **天体纹理**：与昼面相同的投影和像素格式，尺寸统一为 `body_w × body_h`。

## 天体索引

索引表是 `body_count` 个 `uint32_t`，值为相对文件/分区起点的**绝对偏移**。

| 索引 | 天体 | 偏移 |
| ---: | --- | ---: |
| 0 | 月球 Moon | 0x140040 |
| 1 | 水星 Mercury | 0x180040 |
| 2 | 金星 Venus | 0x1C0040 |
| 3 | 火星 Mars | 0x200040 |
| 4 | 木星 Jupiter | 0x240040 |
| 5 | 土星 Saturn | 0x280040 |
| 6 | 天王星 Uranus | 0x2C0040 |
| 7 | 海王星 Neptune | 0x300040 |

地球（Earth）不占用天体纹理，直接使用昼面/夜面。渲染端枚举 `EARTH_BODY_EARTH = 0`，
天体的表索引为 `body - 1`。

## 解析示例（C）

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

const uint8_t *base = /* 分区映射地址或文件读入缓冲区 */;
const earth_format_header_t *h = (const earth_format_header_t *)base;
if (memcmp(h->magic, "EART", 4) != 0 || h->version != 5) {
    /* 拒绝解析 */
}

const uint16_t *day =
    (const uint16_t *)(base + sizeof(*h));
const uint16_t *night =
    (const uint16_t *)(base + sizeof(*h) + (size_t)h->day_w * h->day_h * 2);
const uint32_t *body_table =
    (const uint32_t *)(base + h->body_table_offset);

/* 月球纹理 */
const uint16_t *moon = (const uint16_t *)(base + body_table[0]);
```

如果目标平台不允许未对齐访问，先确认偏移是 2/4 的倍数（本格式满足），或改用 `memcpy` 读取。

## 校验示例（Python）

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

仓库内的 `tools/verify_earth_bin.py` 实现了完整校验，可直接复用。

## 导入到其他项目

1. 复制 `earth.bin`，不要修改内容。
2. 目标 Flash 分区表预留至少 3,407,936 字节（建议 4 MB），例如：
   ```csv
   earth, data, 0x40, 0x400000, 0x400000,
   ```
3. 烧录（偏移按目标分区调整）：
   ```sh
   esptool.py --chip esp32c3 -p COM4 write_flash 0x400000 earth.bin
   ```
4. 运行时读取：
   - 支持 mmap：映射整个分区，按上面的偏移取指针。
   - 不支持 mmap：整体读入 RAM（需要 ≥ 3.25 MB 空闲内存），或按偏移分段读取。
5. 校验 SHA-256 与文件大小後再使用。

## 重新生成

```sh
python tools/make_earth_data.py          # 生成 data/earth.bin
python tools/make_earth_data.py --flash  # 生成并写入设备
```

生成工具会使用 `.cache/earth_data/` 中的原图缓存；缺少缓存时需要联网下载。

## 数据来源与许可

- 昼面：NASA Earth Observatory，Blue Marble Next Generation
- 夜面：NASA Earth Observatory，Black Marble 2016
- 月球与行星：Solar System Scope，CC BY 4.0（Wikimedia Commons 转载）

NASA 图像通常为公共领域；Solar System Scope 纹理遵循 CC BY 4.0，再分发时请保留署名。
