// Flash "earth" 分区中的纹理数据格式。tools/make_earth_data.py 必须与之一致。
//
//   [Header 32 bytes]
//   [昼 RGB565 LE  day_w * day_h * 2]
//   [夜 RGB565 LE  night_w * night_h * 2]
//   [天体纹理表  body_count * earth_body_entry_t]
//   [天体纹理    body_count * body_w * body_h * 2 (RGB565 LE)]
//
// 所有 RGB565 均为小端。天体纹理与地球一样使用等距圆柱投影。
#pragma once

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EARTH_FORMAT_VERSION 5u
#define EARTH_FORMAT_MAGIC "EART"
#define EARTH_BODY_COUNT_MAX 9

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

typedef struct {
    uint32_t offset;  // 相对分区起点
} earth_body_entry_t;

static_assert(sizeof(earth_format_header_t) == 32, "earth header must be 32 bytes");
static_assert(sizeof(earth_body_entry_t) == 4, "earth body entry must be 4 bytes");

static inline int earth_format_valid(const earth_format_header_t *h)
{
    return h != NULL && memcmp(h->magic, EARTH_FORMAT_MAGIC, 4) == 0 &&
           h->version == EARTH_FORMAT_VERSION && h->day_w > 0 && h->day_h > 0 &&
           h->night_w > 0 && h->night_h > 0 && h->body_w > 0 && h->body_h > 0 &&
           h->body_count > 0 && h->body_count <= EARTH_BODY_COUNT_MAX &&
           h->body_table_offset >= sizeof(earth_format_header_t) &&
           h->body_data_offset >= h->body_table_offset;
}

static inline size_t earth_day_offset(const earth_format_header_t *h)
{
    (void)h;
    return sizeof(earth_format_header_t);
}

static inline size_t earth_night_offset(const earth_format_header_t *h)
{
    return earth_day_offset(h) + (size_t)h->day_w * h->day_h * 2u;
}

static inline size_t earth_body_entry_offset(const earth_format_header_t *h, uint16_t index)
{
    (void)h;
    return (size_t)h->body_table_offset + (size_t)index * sizeof(earth_body_entry_t);
}

#ifdef __cplusplus
}
#endif
