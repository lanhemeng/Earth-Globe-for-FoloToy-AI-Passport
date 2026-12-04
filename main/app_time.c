#include "app_time.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define APP_TIMEZONE "CST-8"
#define APP_TIME_MIN_VALID 1700000000  // 2023-11-14

void app_time_init(void)
{
    setenv("TZ", APP_TIMEZONE, 1);
    tzset();
}

int64_t app_time_utc(void)
{
    return (int64_t)time(NULL);
}

bool app_time_synced(void)
{
    return app_time_utc() >= APP_TIME_MIN_VALID;
}

bool app_time_now(int64_t *utc)
{
    const int64_t now = app_time_utc();
    if (!app_time_synced()) return false;
    if (utc != NULL) *utc = now;
    return true;
}

void app_time_format_clock(char *buf, size_t size)
{
    if (buf == NULL || size == 0) return;
    if (!app_time_synced()) {
        snprintf(buf, size, "--:--");
        return;
    }
    const time_t now = (time_t)app_time_utc();
    struct tm local;
    localtime_r(&now, &local);
    strftime(buf, size, "%H:%M", &local);
}

void app_time_format_date(char *buf, size_t size)
{
    if (buf == NULL || size == 0) return;
    if (!app_time_synced()) {
        snprintf(buf, size, "NO SYNC");
        return;
    }
    const time_t now = (time_t)app_time_utc();
    struct tm local;
    localtime_r(&now, &local);
    strftime(buf, size, "%Y-%m-%d", &local);
}
