#include "wifi_status.h"

#include <stddef.h>

#define BACKOFF_BASE_MS 2000U
#define BACKOFF_MAX_MS 30000U
#define BACKOFF_PORTAL_MAX_MS 5000U

// 顺序与 wifi_link_t 一致。
static const wifi_link_style_t STYLES[] = {
    { "Wi-Fi --", 0x556A8C },
    { "Wi-Fi ..", 0xE0B252 },
    { "Wi-Fi OK", 0x4CD58A },
    { "Wi-Fi AP", 0x5B9BFF },
    { "No Wi-Fi", 0xE06A6A },
};

wifi_link_t wifi_link_classify(bool has_credentials, bool got_ip, bool portal_active,
                              uint8_t failures)
{
    if (got_ip) return WIFI_LINK_ONLINE;
    if (!has_credentials) return portal_active ? WIFI_LINK_HOTSPOT : WIFI_LINK_OFF;
    if (failures >= WIFI_LINK_FAILED_ATTEMPTS) return WIFI_LINK_FAILED;
    return WIFI_LINK_CONNECTING;
}

wifi_link_style_t wifi_link_style(wifi_link_t link)
{
    const size_t count = sizeof(STYLES) / sizeof(STYLES[0]);
    if ((size_t)link >= count) return STYLES[0];
    return STYLES[link];
}

uint32_t wifi_link_backoff_ms(uint8_t attempt, bool portal_active)
{
    const uint32_t cap = portal_active ? BACKOFF_PORTAL_MAX_MS : BACKOFF_MAX_MS;
    uint32_t delay = BACKOFF_BASE_MS;
    for (uint8_t i = 0; i < attempt && delay < cap; ++i) {
        delay *= 2U;
    }
    return delay > cap ? cap : delay;
}
