#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "imu_source.h"
#include "cpu_usage.h"

static const char *TAG = "web";

static const char *INDEX_HTML =
    "<!doctype html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width, initial-scale=1'/>"
    "<title>ESP32-S3 IMU Monitor</title>"
    "<style>"
    ":root{--bg:#f8fafc;--fg:#0f172a;--card:#ffffff;--line:#dbe2ea;--accent:#0f766e;}"
    "*{box-sizing:border-box;}"
    "body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.4 Segoe UI,Arial,sans-serif;}"
    ".wrap{max-width:1080px;margin:20px auto;padding:0 12px;}"
    "h1{font-size:24px;margin:0 0 6px;}"
    ".sub{margin:0 0 16px;color:#475569;}"
    ".grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:12px;}"
    ".card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:12px;}"
    ".card h2{font-size:14px;margin:0 0 10px;text-transform:uppercase;letter-spacing:.08em;color:#334155;}"
    ".kv{display:flex;justify-content:space-between;border-top:1px solid #eef2f7;padding:6px 0;}"
    ".kv:first-of-type{border-top:none;padding-top:0;}"
    ".k{color:#64748b;}"
    ".v{font-family:Consolas,Menlo,monospace;font-weight:600;text-align:right;margin-left:8px;}"
    ".bar{height:18px;background:#e2e8f0;border-radius:999px;overflow:hidden;margin-top:6px;}"
    ".fill{height:100%;background:linear-gradient(90deg,#0ea5e9,#22c55e);color:#062a1e;font:600 11px/18px Consolas,monospace;text-align:center;white-space:nowrap;}"
    ".hint{margin:10px 0 0;color:#334155;font-size:13px;}"
    "code,pre{font-family:Consolas,Menlo,monospace;}"
    "pre{margin:0;background:#0f172a;color:#e2e8f0;padding:12px;border-radius:10px;overflow:auto;max-height:260px;}"
    "@media (max-width:640px){h1{font-size:20px;}}"
    "</style></head><body>"
    "<div class='wrap'>"
    "<h1>ESP32-S3 Live IMU + CPU Monitor</h1>"
    "<p class='sub'>Open this page while <code>pc_send_csv_udp.py</code> streams CSV to <code>192.168.4.1:3333</code>.</p>"
    "<div class='grid'>"
    "<section class='card'><h2>Connection</h2>"
    "<div class='kv'><span class='k'>Stream status</span><span class='v' id='statusVal'>connecting...</span></div>"
    "<div class='kv'><span class='k'>Sender</span><span class='v' id='senderVal'>n/a</span></div>"
    "<div class='kv'><span class='k'>Last UDP age</span><span class='v' id='rxAgeVal'>n/a</span></div>"
    "<div class='kv'><span class='k'>SSE rate</span><span class='v' id='streamRateVal'>0 msg/s</span></div>"
    "</section>"
    "<section class='card'><h2>UDP/CSV Health</h2>"
    "<div class='kv'><span class='k'>Packets</span><span class='v' id='rxPacketsVal'>0</span></div>"
    "<div class='kv'><span class='k'>CSV lines</span><span class='v' id='rxLinesVal'>0</span></div>"
    "<div class='kv'><span class='k'>Parsed rows</span><span class='v' id='rxParsedVal'>0</span></div>"
    "<div class='kv'><span class='k'>Parse errors</span><span class='v' id='rxErrorsVal'>0</span></div>"
    "<div class='kv'><span class='k'>Detected format</span><span class='v' id='sampleFmtVal'>n/a</span></div>"
    "</section>"
    "<section class='card'><h2>Latest Sample</h2>"
    "<div class='kv'><span class='k'>timestamp</span><span class='v' id='timestampVal'>0</span></div>"
    "<div class='kv'><span class='k'>sensor_id</span><span class='v' id='sensorVal'>n/a</span></div>"
    "<div class='kv'><span class='k'>bus_id</span><span class='v' id='busVal'>n/a</span></div>"
    "<div class='kv'><span class='k'>ax</span><span class='v' id='axVal'>0</span></div>"
    "<div class='kv'><span class='k'>ay</span><span class='v' id='ayVal'>0</span></div>"
    "<div class='kv'><span class='k'>az</span><span class='v' id='azVal'>0</span></div>"
    "</section>"
    "<section class='card'><h2>ESP32-S3 CPU</h2>"
    "<div class='kv'><span class='k'>Core 0</span><span class='v' id='cpu0Val'>0%</span></div>"
    "<div class='bar'><div class='fill' id='cpu0Bar' style='width:0%'>0%</div></div>"
    "<div class='kv'><span class='k'>Core 1</span><span class='v' id='cpu1Val'>0%</span></div>"
    "<div class='bar'><div class='fill' id='cpu1Bar' style='width:0%'>0%</div></div>"
    "<div class='kv'><span class='k'>Average</span><span class='v' id='cpuAvgVal'>0%</span></div>"
    "</section>"
    "</div>"
    "<p class='hint'>Expected CSV rows: <code>sensor_id,bus_id,timestamp,ax,ay,az</code> or <code>timestamp,ax,ay,az</code>.</p>"
    "<section class='card'><h2>Raw Event JSON</h2><pre id='jsonOut'>waiting...</pre></section>"
    "</div>"
    "<script>"
    "const setText=(id,v)=>{document.getElementById(id).textContent=String(v);};"
    "const setBar=(id,p)=>{"
    "  const pct=Math.max(0,Math.min(100,Number(p)||0));"
    "  const txt=pct.toFixed(1)+'%';"
    "  const el=document.getElementById(id);"
    "  el.style.width=txt;"
    "  el.textContent=txt;"
    "};"
    "let rateCount=0;"
    "let rateStart=performance.now();"
    "const jsonOut=document.getElementById('jsonOut');"
    "const es=new EventSource('/events');"
    "es.onmessage=(e)=>{"
    "  try{"
    "    const j=JSON.parse(e.data);"
    "    rateCount++;"
    "    const now=performance.now();"
    "    if(now-rateStart>=1000){"
    "      const rate=(rateCount*1000/(now-rateStart)).toFixed(1);"
    "      setText('streamRateVal',rate+' msg/s');"
    "      rateCount=0;rateStart=now;"
    "    }"
    "    setText('statusVal',j.status);"
    "    const sender=(j.rx_sender_port>0)?(j.rx_sender_ip+':'+j.rx_sender_port):'n/a';"
    "    setText('senderVal',sender);"
    "    setText('rxAgeVal',j.rx_age_ms>=0?(j.rx_age_ms+' ms'):'n/a');"
    "    setText('rxPacketsVal',j.rx_packets);"
    "    setText('rxLinesVal',j.rx_lines);"
    "    setText('rxParsedVal',j.rx_parsed);"
    "    setText('rxErrorsVal',j.rx_errors);"
    "    setText('timestampVal',j.timestamp);"
    "    setText('sensorVal',j.has_ids?j.sensor_id:'n/a');"
    "    setText('busVal',j.has_ids?j.bus_id:'n/a');"
    "    setText('sampleFmtVal',j.has_ids?'sensor_id,bus_id,timestamp,ax,ay,az':'timestamp,ax,ay,az');"
    "    setText('axVal',j.ax);"
    "    setText('ayVal',j.ay);"
    "    setText('azVal',j.az);"
    "    setText('cpu0Val',Number(j.cpu0).toFixed(1)+'%');"
    "    setText('cpu1Val',Number(j.cpu1).toFixed(1)+'%');"
    "    setText('cpuAvgVal',Number(j.cpu_avg).toFixed(1)+'%');"
    "    setBar('cpu0Bar',j.cpu0);"
    "    setBar('cpu1Bar',j.cpu1);"
    "    jsonOut.textContent=JSON.stringify(j,null,2);"
    "  }catch(err){"
    "    jsonOut.textContent=e.data;"
    "  }"
    "};"
    "es.onerror=()=>{ setText('statusVal','disconnected'); };"
    "</script></body></html>";

static esp_err_t root_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t favicon_get(httpd_req_t *req)
{
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t events_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/event-stream");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(req, "Connection", "keep-alive");

    while (1)
    {
        imu_sample_t s = {0};
        bool ok = imu_source_get_latest(&s);

        imu_source_stats_t stats = {0};
        bool have_stats = imu_source_get_stats(&stats);

        cpu_usage_t cpu = cpu_usage_get();
        float cpu_avg = (cpu.cpu0_pct + cpu.cpu1_pct) * 0.5f;

        const int64_t now_us = esp_timer_get_time();
        int64_t rx_age_ms = -1;
        if (have_stats && stats.last_rx_us > 0)
        {
            rx_age_ms = (now_us - stats.last_rx_us) / 1000;
        }

        const char *status = ok ? "ok" : (have_stats ? "waiting_sample" : "no_data");
        const char *sender_ip = stats.sender_ip[0] ? stats.sender_ip : "n/a";

        char json[640];
        int n = 0;

        n = snprintf(
            json, sizeof(json),
            "{\"status\":\"%s\",\"timestamp\":%lld,\"sensor_id\":%d,\"bus_id\":%d,\"has_ids\":%s,"
            "\"ax\":%d,\"ay\":%d,\"az\":%d,"
            "\"cpu0\":%.1f,\"cpu1\":%.1f,\"cpu_avg\":%.1f,"
            "\"rx_packets\":%u,\"rx_lines\":%u,\"rx_parsed\":%u,\"rx_errors\":%u,"
            "\"rx_sender_ip\":\"%s\",\"rx_sender_port\":%u,\"rx_age_ms\":%lld}",
            status,
            (long long)(ok ? s.timestamp : 0),
            (int)(ok ? s.sensor_id : 0),
            (int)(ok ? s.bus_id : 0),
            (ok && s.has_ids) ? "true" : "false",
            (int)(ok ? s.ax : 0),
            (int)(ok ? s.ay : 0),
            (int)(ok ? s.az : 0),
            cpu.cpu0_pct,
            cpu.cpu1_pct,
            cpu_avg,
            (unsigned)stats.packets,
            (unsigned)stats.lines,
            (unsigned)stats.parsed,
            (unsigned)stats.errors,
            sender_ip,
            (unsigned)stats.sender_port,
            (long long)rx_age_ms);

        if (n < 0 || n >= (int)sizeof(json))
        {
            n = snprintf(json, sizeof(json), "{\"status\":\"json_error\"}");
        }

        // SSE format: "data: ...\n\n"
        char msg[700];
        int m = snprintf(msg, sizeof(msg), "data: %s\n\n", json);

        esp_err_t err = httpd_resp_send_chunk(req, msg, m);
        if (err != ESP_OK)
        {
            ESP_LOGI(TAG, "SSE client disconnected");
            break;
        }

        vTaskDelay(pdMS_TO_TICKS(100)); // stream rate to browser
    }

    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

httpd_handle_t start_webserver(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.lru_purge_enable = true;

    httpd_handle_t server = NULL;
    if (httpd_start(&server, &cfg) == ESP_OK)
    {
        httpd_uri_t u0 = {.uri = "/", .method = HTTP_GET, .handler = root_get};
        httpd_uri_t uf = {.uri = "/favicon.ico", .method = HTTP_GET, .handler = favicon_get};
        httpd_uri_t u1 = {.uri = "/events", .method = HTTP_GET, .handler = events_get};
        httpd_register_uri_handler(server, &u0);
        httpd_register_uri_handler(server, &uf);
        httpd_register_uri_handler(server, &u1);
        ESP_LOGI(TAG, "Web server started");
    }
    return server;
}
