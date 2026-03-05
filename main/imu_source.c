#include "imu_source.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "esp_timer.h"

#include <string.h>

static imu_sample_t g_latest = {0};
static bool g_has_sample = false;
static imu_source_stats_t g_stats = {0};
static portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

void imu_source_set_latest(const imu_sample_t *s)
{
    portENTER_CRITICAL(&g_mux);
    g_latest = *s;
    g_has_sample = true;
    portEXIT_CRITICAL(&g_mux);
}

bool imu_source_get_latest(imu_sample_t *out)
{
    bool ok;
    portENTER_CRITICAL(&g_mux);
    ok = g_has_sample;
    if (ok)
        *out = g_latest;
    portEXIT_CRITICAL(&g_mux);
    return ok;
}

void imu_source_note_packet(const char *sender_ip, uint16_t sender_port)
{
    const int64_t now_us = esp_timer_get_time();

    portENTER_CRITICAL(&g_mux);
    g_stats.packets++;
    g_stats.sender_port = sender_port;
    g_stats.last_rx_us = now_us;
    if (sender_ip && sender_ip[0] != '\0')
    {
        strncpy(g_stats.sender_ip, sender_ip, sizeof(g_stats.sender_ip) - 1);
        g_stats.sender_ip[sizeof(g_stats.sender_ip) - 1] = '\0';
    }
    portEXIT_CRITICAL(&g_mux);
}

void imu_source_note_line(bool parsed)
{
    portENTER_CRITICAL(&g_mux);
    g_stats.lines++;
    if (parsed)
    {
        g_stats.parsed++;
    }
    else
    {
        g_stats.errors++;
    }
    portEXIT_CRITICAL(&g_mux);
}

bool imu_source_get_stats(imu_source_stats_t *out)
{
    bool ok;
    portENTER_CRITICAL(&g_mux);
    if (out)
    {
        *out = g_stats;
    }
    ok = (g_stats.packets > 0);
    portEXIT_CRITICAL(&g_mux);
    return ok;
}
