#include "app_settings.h"

#include <string.h>

#include "nvs.h"
#include "nvs_flash.h"

#define NS "earth"

void app_settings_defaults(app_settings_t *settings)
{
    memset(settings, 0, sizeof(*settings));
    settings->show_night = true;
    settings->body = 0;
    settings->brightness = 100;
    settings->rotate = 0;
}

esp_err_t app_settings_load(app_settings_t *settings)
{
    app_settings_defaults(settings);

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;

    uint8_t u8 = 0;
    if (nvs_get_u8(handle, "night", &u8) == ESP_OK) settings->show_night = u8 != 0;
    if (nvs_get_u8(handle, "body", &u8) == ESP_OK && u8 < 9) settings->body = u8;
    if (nvs_get_u8(handle, "bright", &u8) == ESP_OK) settings->brightness = u8;
    if (nvs_get_u8(handle, "rot", &u8) == ESP_OK && u8 <= 4) settings->rotate = u8;

    size_t len = sizeof(settings->wifi_ssid);
    (void)nvs_get_str(handle, "ssid", settings->wifi_ssid, &len);
    len = sizeof(settings->wifi_password);
    (void)nvs_get_str(handle, "pass", settings->wifi_password, &len);

    nvs_close(handle);
    return ESP_OK;
}

esp_err_t app_settings_save(const app_settings_t *settings)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;

    err = nvs_set_u8(handle, "night", settings->show_night ? 1 : 0);
    if (err == ESP_OK) err = nvs_set_u8(handle, "body", settings->body);
    if (err == ESP_OK) err = nvs_set_u8(handle, "bright", settings->brightness);
    if (err == ESP_OK) err = nvs_set_u8(handle, "rot", settings->rotate);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

esp_err_t app_settings_save_wifi(const char *ssid, const char *password)
{
    if (ssid == NULL || password == NULL) return ESP_ERR_INVALID_ARG;

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;

    err = nvs_set_str(handle, "ssid", ssid);
    if (err == ESP_OK) err = nvs_set_str(handle, "pass", password);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

esp_err_t app_settings_clear_wifi(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;

    esp_err_t ssid_err = nvs_erase_key(handle, "ssid");
    if (ssid_err != ESP_OK && ssid_err != ESP_ERR_NVS_NOT_FOUND) err = ssid_err;
    esp_err_t pass_err = nvs_erase_key(handle, "pass");
    if (err == ESP_OK && pass_err != ESP_OK && pass_err != ESP_ERR_NVS_NOT_FOUND) err = pass_err;
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}
