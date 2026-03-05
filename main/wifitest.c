#include "esp_log.h"
#include "esp_http_server.h"
#include "imu_source.h"
#include "cpu_usage.h"

void wifi_start_ap(void);
httpd_handle_t start_webserver(void);

static const char *TAG = "main";

void app_main(void)
{
    ESP_LOGI(TAG, "Starting local IMU feed test");

    wifi_start_ap();
    cpu_usage_init();

    imu_source_init(); // starts UDP receiver task
    start_webserver(); // starts / + /events
}
