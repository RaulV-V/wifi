#include "cpu_usage.h"

#include "freertos/FreeRTOS.h"
#include "esp_timer.h"
#include "esp_clk_tree.h"
#include "esp_freertos_hooks.h"

static portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

static uint32_t g_last_idle_cycles[2] = {0, 0};
static uint64_t g_idle_cycles_accum[2] = {0, 0};
static uint32_t g_cpu_hz = 0;

static int64_t g_last_calc_us = 0;
static cpu_usage_t g_last = {0};

static inline uint32_t cpu_cycle_count(void)
{
    uint32_t ccount;
    __asm__ __volatile__("rsr.ccount %0" : "=a"(ccount));
    return ccount;
}

static bool idle_hook_cpu0(void)
{
    uint32_t now = cpu_cycle_count();
    uint32_t delta = now - g_last_idle_cycles[0];
    g_last_idle_cycles[0] = now;

    portENTER_CRITICAL(&g_mux);
    g_idle_cycles_accum[0] += delta;
    portEXIT_CRITICAL(&g_mux);

    return true;
}

static bool idle_hook_cpu1(void)
{
    uint32_t now = cpu_cycle_count();
    uint32_t delta = now - g_last_idle_cycles[1];
    g_last_idle_cycles[1] = now;

    portENTER_CRITICAL(&g_mux);
    g_idle_cycles_accum[1] += delta;
    portEXIT_CRITICAL(&g_mux);

    return true;
}

void cpu_usage_init(void)
{
    uint32_t seed = cpu_cycle_count();
    g_last_idle_cycles[0] = seed;
    g_last_idle_cycles[1] = seed;
    g_last_calc_us = esp_timer_get_time();
    esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_CPU, ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &g_cpu_hz);

    esp_register_freertos_idle_hook_for_cpu(idle_hook_cpu0, 0);
    esp_register_freertos_idle_hook_for_cpu(idle_hook_cpu1, 1);
}

cpu_usage_t cpu_usage_get(void)
{
    int64_t now_us = esp_timer_get_time();
    int64_t dt_us = now_us - g_last_calc_us;

    if (dt_us < 250000)
        return g_last;

    uint64_t idle0, idle1;

    portENTER_CRITICAL(&g_mux);
    idle0 = g_idle_cycles_accum[0];
    idle1 = g_idle_cycles_accum[1];
    g_idle_cycles_accum[0] = 0;
    g_idle_cycles_accum[1] = 0;
    portEXIT_CRITICAL(&g_mux);

    g_last_calc_us = now_us;

    if (g_cpu_hz == 0)
    {
        esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_CPU, ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &g_cpu_hz);
    }
    if (g_cpu_hz == 0)
    {
        return g_last;
    }
    double dt_s = (double)dt_us / 1e6;

    double u0 = 1.0 - ((double)idle0 / g_cpu_hz) / dt_s;
    double u1 = 1.0 - ((double)idle1 / g_cpu_hz) / dt_s;

    if (u0 < 0)
        u0 = 0;
    if (u0 > 1)
        u0 = 1;
    if (u1 < 0)
        u1 = 0;
    if (u1 > 1)
        u1 = 1;

    g_last.cpu0_pct = u0 * 100.0f;
    g_last.cpu1_pct = u1 * 100.0f;

    return g_last;
}
