// 从 Flash 的 "earth" 分区映射纹理数据。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "earth_format.h"
#include "earth_planets.h"
#include "esp_err.h"

typedef struct {
    const uint8_t *base;
    size_t size;
    const earth_format_header_t *header;
    const uint16_t *day;
    const uint16_t *night;
    const earth_body_entry_t *body_entries;
    bool ready;
} earth_data_t;

// 查找并映射分区。成功返回 ESP_OK；未烧录数据时返回 ESP_ERR_NOT_FOUND。
esp_err_t earth_data_init(earth_data_t *data);

void earth_data_deinit(earth_data_t *data);

// 天体纹理指针；不可用时返回 NULL（调用者可退回昼纹理）。
const uint16_t *earth_data_body_texture(const earth_data_t *data, earth_body_t body);

// 数据是否可用且格式匹配。
bool earth_data_ready(const earth_data_t *data);
