// 自动旋转档位与速度换算（纯逻辑，可主机测试）。
#pragma once

#include <stdint.h>

// 档位 0 表示停止，1..4 依次对应 1x / 2x / 4x / 8x。
#define ROTATE_LEVEL_MAX 4
// 1x 的角速度，与上游 M5StopwatchEarth 保持一致。
#define ROTATE_BASE_DEG_PER_SEC 6.0f

// 档位对应的角速度（度/秒）；超范围按边界处理。
float rotate_deg_per_sec(uint8_t level);

// 档位文案："OFF" / "1x" / "2x" / "4x" / "8x"。
const char *rotate_level_label(uint8_t level);
