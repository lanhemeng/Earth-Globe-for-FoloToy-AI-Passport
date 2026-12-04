idf_component_register(
    SRCS "main.c"
         "app_ui.c"
         "app_settings.c"
         "app_time.c"
         "earth_data.c"
         "earth_view.c"
         "wifi_portal.c"
    INCLUDE_DIRS "."
    REQUIRES bsp earth_core
    PRIV_REQUIRES esp_event esp_http_server esp_netif esp_timer esp_wifi nvs_flash
)
