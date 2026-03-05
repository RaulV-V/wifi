# ESP32-S3 Main Module Documentation

This document covers all code under `main/` and how the firmware behaves end-to-end.

## Main Responsibilities

The firmware does four things:

1. Starts an ESP32 SoftAP (`ESP32-IMU`).
2. Receives IMU rows over UDP on port `3333`.
3. Tracks parsing/stream health counters plus latest IMU sample.
4. Serves a browser dashboard (`/`) and live SSE JSON stream (`/events`).

## `main/CMakeLists.txt`

Registers the `main` component with these sources:

- `wifitest.c`
- `imu_source.c`
- `cpu_usage.c`
- `udp_rx.c`
- `wifi_ap.c`
- `wifi_server.c`

Required ESP-IDF components:

- `esp_wifi`
- `esp_http_server`
- `esp_netif`
- `nvs_flash`
- `esp_timer`
- `esp_hw_support`

## `main/wifitest.c`

Application entrypoint:

- Logs startup (`Starting local IMU feed test`).
- Calls `wifi_start_ap()` to bring up AP + network stack.
- Calls `cpu_usage_init()` to start CPU utilization monitoring.
- Calls `imu_source_init()` to start UDP receiver task.
- Calls `start_webserver()` to serve UI and SSE.

`app_main()` does not block; long-running work is done by tasks/HTTP server internals.

## `main/wifi_ap.c`

Provides `wifi_start_ap()`:

- Initializes NVS, including recovery path:
  - If `ESP_ERR_NVS_NO_FREE_PAGES` or `ESP_ERR_NVS_NEW_VERSION_FOUND`, erase + reinit NVS.
- Initializes `esp_netif` and default event loop.
- Creates default Wi-Fi AP netif.
- Initializes Wi-Fi driver and configures AP:
  - SSID: `ESP32-IMU`
  - Password: `12345678`
  - Auth: `WIFI_AUTH_WPA_WPA2_PSK`
  - Channel: `1`
  - Max clients: `4`
- Starts AP mode and logs access URL `http://192.168.4.1`.

## `main/imu_source.h`

Defines shared data models and thread-safe API used by UDP receiver and web server.

### Types

- `imu_sample_t`
  - `timestamp` (`int64_t`)
  - `ax`, `ay`, `az` (`int16_t`)
  - `sensor_id`, `bus_id` (`int16_t`)
  - `has_ids` (`bool`) for optional sensor/bus fields
- `imu_source_stats_t`
  - `packets`, `lines`, `parsed`, `errors`
  - `sender_port`
  - `last_rx_us` (microseconds, from `esp_timer_get_time`)
  - `sender_ip[16]` (IPv4 text)

### API

- `imu_source_init()`: starts the input source (UDP task).
- `imu_source_get_latest(out)`: gets latest sample if available.
- `imu_source_set_latest(s)`: internal producer setter.
- `imu_source_note_packet(ip,port)`: updates packet-level stats.
- `imu_source_note_line(parsed)`: updates CSV line counters.
- `imu_source_get_stats(out)`: snapshots stats; return value indicates whether any packet has been seen.

## `main/imu_source.c`

Implements a shared in-memory state protected by a spinlock (`portMUX_TYPE`):

- `g_latest`, `g_has_sample`: latest parsed sample.
- `g_stats`: stream statistics.

Concurrency model:

- Writers: UDP task (`udp_rx.c`).
- Readers: web server SSE handler (`wifi_server.c`).
- All shared access is wrapped in `portENTER_CRITICAL` / `portEXIT_CRITICAL`.

## `main/udp_rx.c`

Implements the UDP receiver task and CSV parser.

### Port and Socket

- Binds UDP socket to `0.0.0.0:3333`.
- On socket or bind failure, logs error and deletes task.
- In loop, reads packets with `recvfrom`.

### Sender Tracking

For each received packet:

- Captures sender IPv4/port.
- Calls `imu_source_note_packet(sender_ip, sender_port)`.

### CSV Parsing

`parse_line()` supports two formats:

- `sensor_id,bus_id,timestamp,ax,ay,az`
- `timestamp,ax,ay,az`

If parse succeeds:

- Updates latest sample (`imu_source_set_latest`).
- Increments parsed counter (`imu_source_note_line(true)`).

If parse fails:

- Increments error counter (`imu_source_note_line(false)`).

It also supports multiple CSV lines inside one UDP packet (`strtok_r` on `\r\n`).

### Startup Hook

- `imu_source_init()` creates task `udp_rx` (stack `4096`, priority `5`).

## `main/cpu_usage.h`

Defines CPU usage interface:

- `cpu_usage_t`:
  - `cpu0_pct`
  - `cpu1_pct`
- `cpu_usage_init()`
- `cpu_usage_get()`

## `main/cpu_usage.c`

Computes per-core CPU usage using idle hooks and cycle counters.

### Method

1. Registers FreeRTOS idle hook for each core.
2. Each idle hook accumulates cycle deltas while CPU is idle.
3. `cpu_usage_get()` periodically (>=250 ms) computes:
   - `usage = 1 - (idle_cycles / cpu_hz) / dt_seconds`
4. Clamps result to `[0, 100]` percent.
5. Returns last computed values between updates.

Thread safety:

- Idle accumulators are protected with critical sections.

## `main/wifi_server.c`

Hosts UI and live event stream.

### Endpoints

- `GET /`
  - Returns inline HTML dashboard with JS and CSS.
- `GET /favicon.ico`
  - Returns HTTP `204 No Content`.
- `GET /events`
  - Opens Server-Sent Events stream (`text/event-stream`).

### SSE Payload

Every ~100 ms, `/events` sends one JSON object with:

- Sample/status:
  - `status`
  - `timestamp`, `sensor_id`, `bus_id`, `has_ids`, `ax`, `ay`, `az`
- CPU:
  - `cpu0`, `cpu1`, `cpu_avg`
- UDP/CSV health:
  - `rx_packets`, `rx_lines`, `rx_parsed`, `rx_errors`
  - `rx_sender_ip`, `rx_sender_port`, `rx_age_ms`

`status` behavior:

- `ok`: at least one parsed sample exists.
- `waiting_sample`: packets exist but no valid parsed sample yet.
- `no_data`: no UDP packets yet.

The browser JS updates KPI fields, per-core bars, and raw JSON preview.

## Runtime Sequence

1. `app_main()` starts AP, CPU monitor, UDP task, and HTTP server.
2. Sender streams CSV over UDP to `192.168.4.1:3333`.
3. UDP task parses lines and updates shared state.
4. Browser subscribes to `/events`.
5. SSE handler reads latest sample + stats + CPU and emits JSON.

## Validation Status

I updated code to improve reliability:

- Added missing `<string.h>` include in `main/wifi_ap.c`.
- Added NVS recovery handling in `main/wifi_ap.c`.
- Corrected webserver function declaration type in `main/wifitest.c` to `httpd_handle_t`.
- Updated CPU monitor for ESP-IDF 5.5:
  - replaced removed `esp_clk.h` usage with `esp_clk_tree.h`
  - fixed include order with `esp_freertos_hooks.h` and FreeRTOS

Current build status: success (`ninja -C build` completes and generates `build/wifitest.bin`).

You can also build/flash from ESP-IDF shell:

```powershell
idf.py build
idf.py flash monitor
```

## Quick Functional Test

1. Flash firmware.
2. Connect a PC/phone to Wi-Fi SSID `ESP32-IMU` (password `12345678`).
3. Open `http://192.168.4.1`.
4. Send CSV to `192.168.4.1:3333`.
5. Verify:
   - `status` changes to `ok`
   - IMU values change
   - packet/line counters increase
   - CPU bars update
