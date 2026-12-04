#include "earth_data.h"

#include <string.h>

#include "esp_log.h"
#include "esp_partition.h"

static const char *TAG = "earth_data";

esp_err_t earth_data_init(earth_data_t *data)
{
    memset(data, 0, sizeof(*data));

    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "earth");
    if (part == NULL) {
        ESP_LOGW(TAG, "earth partition not found; flash texture data first");
        return ESP_ERR_NOT_FOUND;
    }

    const void *ptr = NULL;
    esp_partition_mmap_handle_t handle = 0;
    esp_err_t err = esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &ptr, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "earth partition mmap failed: %s", esp_err_to_name(err));
        return err;
    }

    data->base = (const uint8_t *)ptr;
    data->size = part->size;
    data->header = (const earth_format_header_t *)ptr;
    if (!earth_format_valid(data->header)) {
        ESP_LOGE(TAG, "Texture format mismatch (need v%u)", (unsigned)EARTH_FORMAT_VERSION);
        data->base = NULL;
        data->header = NULL;
        return ESP_ERR_INVALID_VERSION;
    }

    const earth_format_header_t *h = data->header;
    data->day = (const uint16_t *)(data->base + earth_day_offset(h));
    data->night = (const uint16_t *)(data->base + earth_night_offset(h));
    data->body_entries = (const earth_body_entry_t *)(data->base + h->body_table_offset);
    data->ready = true;
    ESP_LOGI(TAG, "Texture data %ux%u day, %ux%u night, %u bodies, %u bytes",
             h->day_w, h->day_h, h->night_w, h->night_h, h->body_count, (unsigned)part->size);
    return ESP_OK;
}

void earth_data_deinit(earth_data_t *data)
{
    memset(data, 0, sizeof(*data));
}

const uint16_t *earth_data_body_texture(const earth_data_t *data, earth_body_t body)
{
    if (!earth_data_ready(data) || body <= EARTH_BODY_EARTH || body >= data->header->body_count) {
        return NULL;
    }
    const earth_body_entry_t *entry = &data->body_entries[body - 1];
    if (entry->offset == 0 || entry->offset >= data->size) return NULL;
    return (const uint16_t *)(data->base + entry->offset);
}

bool earth_data_ready(const earth_data_t *data)
{
    return data != NULL && data->ready && data->base != NULL;
}
