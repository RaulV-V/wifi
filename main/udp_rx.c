#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "lwip/sockets.h"
#include "lwip/inet.h"

#include "esp_log.h"

#include "imu_source.h"

static const char *TAG = "udp_rx";
#define UDP_PORT 3333

static bool parse_line(const char *line, imu_sample_t *out)
{
    // Try format: sensor_id,bus_id,timestamp,ax,ay,az
    int sensor_id = 0, bus_id = 0;
    long long ts = 0;
    int ax = 0, ay = 0, az = 0;

    int got = sscanf(line, "%d,%d,%lld,%d,%d,%d", &sensor_id, &bus_id, &ts, &ax, &ay, &az);
    if (got == 6)
    {
        out->timestamp = (int64_t)ts;
        out->ax = (int16_t)ax;
        out->ay = (int16_t)ay;
        out->az = (int16_t)az;
        out->sensor_id = (int16_t)sensor_id;
        out->bus_id = (int16_t)bus_id;
        out->has_ids = true;
        return true;
    }

    // Try format: timestamp,ax,ay,az
    got = sscanf(line, "%lld,%d,%d,%d", &ts, &ax, &ay, &az);
    if (got == 4)
    {
        out->timestamp = (int64_t)ts;
        out->ax = (int16_t)ax;
        out->ay = (int16_t)ay;
        out->az = (int16_t)az;
        out->sensor_id = 0;
        out->bus_id = 0;
        out->has_ids = false;
        return true;
    }

    return false;
}

static void udp_rx_task(void *arg)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (sock < 0)
    {
        ESP_LOGE(TAG, "socket() failed: errno=%d", errno);
        vTaskDelete(NULL);
        return;
    }

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(UDP_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0)
    {
        ESP_LOGE(TAG, "bind() failed: errno=%d", errno);
        close(sock);
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "Listening UDP on port %d", UDP_PORT);

    char rx[256];

    while (1)
    {
        struct sockaddr_in from = {0};
        socklen_t fromlen = sizeof(from);

        int n = recvfrom(sock, rx, sizeof(rx) - 1, 0, (struct sockaddr *)&from, &fromlen);
        if (n < 0)
        {
            ESP_LOGW(TAG, "recvfrom error: errno=%d", errno);
            continue;
        }

        rx[n] = '\0';
        char sender_ip[16] = {0};
        inet_ntoa_r(from.sin_addr, sender_ip, sizeof(sender_ip));
        imu_source_note_packet(sender_ip, ntohs(from.sin_port));

        // Allow multiple lines per packet
        char *save = NULL;
        char *line = strtok_r(rx, "\r\n", &save);
        while (line)
        {
            imu_sample_t s;
            if (parse_line(line, &s))
            {
                imu_source_set_latest(&s);
                imu_source_note_line(true);
            }
            else
            {
                imu_source_note_line(false);
            }
            line = strtok_r(NULL, "\r\n", &save);
        }
    }
}

void imu_source_init(void)
{
    xTaskCreate(udp_rx_task, "udp_rx", 4096, NULL, 5, NULL);
}
