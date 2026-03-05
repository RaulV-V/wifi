idf_component_register(
    SRCS
        "wifitest.c"
        "imu_source.c"
        "cpu_usage.c"
        "udp_rx.c"
        "wifi_ap.c"
        "wifi_server.c"
    INCLUDE_DIRS "."
    REQUIRES esp_wifi esp_http_server esp_netif nvs_flash esp_timer esp_hw_support
)
