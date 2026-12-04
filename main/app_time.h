// 系统时间与显示格式。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// 设置设备时区（默认 UTC+8）并启用本地时间。
void app_time_init(void);

// 当前 UTC 秒；未同步时仍返回系统时间（可能早于 2020 年）。
int64_t app_time_utc(void);

// 时间是否已通过 SNTP 同步（或手动设置）。
bool app_time_synced(void);

// 当前 UTC 秒，仅在已同步时有效。
bool app_time_now(int64_t *utc);

// 格式化为 "HH:MM" 与 "YYYY-MM-DD"（本地时间）。未同步时输出 "--:--"。
void app_time_format_clock(char *buf, size_t size);
void app_time_format_date(char *buf, size_t size);
