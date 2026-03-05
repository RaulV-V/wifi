#pragma once
#include <stdint.h>

typedef struct
{
    float cpu0_pct;
    float cpu1_pct;
} cpu_usage_t;

void cpu_usage_init(void);
cpu_usage_t cpu_usage_get(void);