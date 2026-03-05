#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct
{
    int64_t timestamp;
    int16_t ax, ay, az;
    int16_t sensor_id;
    int16_t bus_id;
    bool has_ids;
} imu_sample_t;

typedef struct
{
    uint32_t packets;
    uint32_t lines;
    uint32_t parsed;
    uint32_t errors;
    uint16_t sender_port;
    int64_t last_rx_us;
    char sender_ip[16];
} imu_source_stats_t;

// Initializes the "input source" (UDP receiver in this test setup)
void imu_source_init(void);

// Returns the most recent sample (true if we have received at least one)
bool imu_source_get_latest(imu_sample_t *out);

// Shared helpers used by UDP receiver task
void imu_source_set_latest(const imu_sample_t *s);
void imu_source_note_packet(const char *sender_ip, uint16_t sender_port);
void imu_source_note_line(bool parsed);
bool imu_source_get_stats(imu_source_stats_t *out);
