// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ota_server.h"
#include "settings.h"
#include "relay.h"
#include "display.h"
#include "time_sync.h"
#include "status_led.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "cJSON.h"
#include <string.h>
#include <time.h>

static const char *TAG = "ota_server";
static httpd_handle_t s_server = NULL;

extern void relay_override_set(uint8_t relay_index, bool on);
extern void relay_override_cancel(uint8_t relay_index);
extern bool relay_override_is_active(uint8_t relay_index);

static esp_err_t favicon_get_handler(httpd_req_t *req);
static esp_err_t status_get_handler(httpd_req_t *req);
static esp_err_t ws_handler(httpd_req_t *req);
static esp_err_t api_relay_post_handler(httpd_req_t *req);
static esp_err_t schedule_get_handler(httpd_req_t *req);
static esp_err_t schedule_edit_get_handler(httpd_req_t *req);
static esp_err_t api_schedule_get_handler(httpd_req_t *req);
static esp_err_t api_schedule_post_handler(httpd_req_t *req);
static esp_err_t api_names_get_handler(httpd_req_t *req);
static esp_err_t api_names_post_handler(httpd_req_t *req);
static esp_err_t update_post_handler(httpd_req_t *req);
static esp_err_t api_time_get_handler(httpd_req_t *req);
static esp_err_t api_time_post_handler(httpd_req_t *req);
static esp_err_t settings_page_get_handler(httpd_req_t *req);
static esp_err_t api_settings_get_handler(httpd_req_t *req);
static esp_err_t api_settings_post_handler(httpd_req_t *req);
static esp_err_t api_restart_post_handler(httpd_req_t *req);
static esp_err_t api_factory_reset_post_handler(httpd_req_t *req);

#define FAVICON_LINK "<link rel='icon' type='image/svg+xml' href='/favicon.svg'>"

#define WS_MAX_CLIENTS 4
static int s_ws_fds[WS_MAX_CLIENTS];
static int s_ws_count = 0;

static void ws_add_client(int fd) {
    if (s_ws_count < WS_MAX_CLIENTS) s_ws_fds[s_ws_count++] = fd;
}

static void ws_remove_client(int fd) {
    for (int i = 0; i < s_ws_count; i++) {
        if (s_ws_fds[i] == fd) s_ws_fds[i] = s_ws_fds[--s_ws_count];
    }
}

void ws_broadcast_all_relay_states(void) {
    if (!s_server || s_ws_count == 0) return;
    uint8_t states = relay_get_all_states();
    uint8_t overrides = 0;
    for(int i=0; i<NUM_RELAYS; i++) if (relay_override_is_active(i)) overrides |= (1 << i);

    char buf[64];
    snprintf(buf, sizeof(buf), "{\"states\":%d,\"override\":%d}", states, overrides);

    httpd_ws_frame_t frame = { .type = HTTPD_WS_TYPE_TEXT, .payload = (uint8_t *)buf, .len = strlen(buf) };

    for (int i = 0; i < s_ws_count;) {
        if (httpd_ws_send_frame_async(s_server, s_ws_fds[i], &frame) != ESP_OK) {
            ws_remove_client(s_ws_fds[i]);
        } else {
            i++;
        }
    }
}

static esp_err_t favicon_get_handler(httpd_req_t *req)
{
    static const char SVG[] =
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 32 32'>"
        "<rect width='32' height='32' rx='6' fill='#1a1a2e'/>"
        "<circle cx='16' cy='16' r='11' fill='none' stroke='#00aa44' stroke-width='2.5'/>"
        "<line x1='16' y1='16' x2='16' y2='7.5' stroke='#00aa44' stroke-width='2.5' stroke-linecap='round'/>"
        "<line x1='16' y1='16' x2='21.5' y2='20' stroke='#00aa44' stroke-width='2.5' stroke-linecap='round'/>"
        "<circle cx='16' cy='16' r='1.5' fill='#00aa44'/>"
        "</svg>";
    httpd_resp_set_type(req, "image/svg+xml");
    httpd_resp_set_hdr(req, "Cache-Control", "max-age=86400");
    return httpd_resp_send(req, SVG, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t status_get_handler(httpd_req_t *req) {
    const esp_app_desc_t *app = esp_app_get_description();
    time_t now; time(&now); struct tm t; localtime_r(&now, &t);
    char time_str[32]; strftime(time_str, sizeof(time_str), "%d-%m-%Y %H:%M:%S", &t);

    httpd_resp_set_type(req, "text/html");
    static const char HEAD_PRE[] =
        "<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>";
    static const char HEAD_POST[] =
        "</title>" FAVICON_LINK "<style>body{font-family:sans-serif;background:#1a1a2e;color:#ccc;margin:0;padding:12px}"
        "h1{color:#00aa44;margin-bottom:4px} .meta{color:#666;font-size:13px;margin-bottom:16px} .links a{color:#00aa44;text-decoration:none;margin-right:20px;font-size:14px}"
        ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(280px,1fr));gap:12px;margin-top:16px} .relay-box{background:#222233;border-radius:10px;padding:16px;display:flex;align-items:center;justify-content:space-between}"
        ".relay-info{flex-grow:1} .relay-name{font-size:16px;font-weight:bold;color:#fff} .relay-state{font-size:14px;} .relay-ovr{font-size:11px;color:#ff8800;margin-top:4px;min-height:13px}"
        ".relay-btn{padding:10px 24px;border:none;border-radius:6px;font-size:15px;font-weight:600;cursor:pointer;min-width:80px} .btn-on{background:#009e41;color:#fff} .btn-off{background:#c02727;color:#fff}"
        "</style></head><body>";
    char title[64];
    snprintf(title, sizeof(title), "%s - %d Relais", app->project_name, NUM_RELAYS);
    httpd_resp_send_chunk(req, HEAD_PRE, HTTPD_RESP_USE_STRLEN);
    httpd_resp_send_chunk(req, title, HTTPD_RESP_USE_STRLEN);
    httpd_resp_send_chunk(req, HEAD_POST, HTTPD_RESP_USE_STRLEN);

    char h1[64];
    snprintf(h1, sizeof(h1), "<h1>%s - %d Relais</h1>", app->project_name, NUM_RELAYS);
    httpd_resp_send_chunk(req, h1, HTTPD_RESP_USE_STRLEN);

    char meta[128]; snprintf(meta, sizeof(meta), "<p class='meta'>Versie: %s &bull; Tijd: %s</p>", app->version, time_str);
    httpd_resp_send_chunk(req, meta, HTTPD_RESP_USE_STRLEN);

    const char LINKS[] = "<p class='links'><a href='/schedule'>&#x1F551; Schema</a><a href='/settings'>&#x2699; Instellingen</a></p>";
    httpd_resp_send_chunk(req, LINKS, HTTPD_RESP_USE_STRLEN);

    httpd_resp_send_chunk(req, "<div class='grid'>", HTTPD_RESP_USE_STRLEN);
    char widget[350];
    const settings_t* settings = settings_get();
    for (int i=0; i<NUM_RELAYS; i++) {
        snprintf(widget, sizeof(widget), "<div class='relay-box'><div class='relay-info'><div class='relay-name'>%s</div><div class='relay-state' id='rs%d'>...</div><div class='relay-ovr' id='ro%d'></div></div><button class='relay-btn' id='rb%d' onclick='toggleRelay(%d)'>...</button></div>", settings->relay_names[i], i, i, i, i);
        httpd_resp_send_chunk(req, widget, strlen(widget));
    }
    httpd_resp_send_chunk(req, "</div>", HTTPD_RESP_USE_STRLEN);

    const char SCRIPT[] = "<script>function applyState(d){for(let i=0;i<8;i++){const on=d.states&(1<<i),ovr=d.override&(1<<i),rs=document.getElementById('rs'+i),ro=document.getElementById('ro'+i),rb=document.getElementById('rb'+i);if(!rs||!ro||!rb)continue;rs.textContent=on?'AAN':'UIT';rs.style.color=on?'#00aa44':'#cc2222';ro.textContent=ovr?'Negeert schema':'';rb.textContent=on?'UIT':'AAN';rb.className=on?'relay-btn btn-off':'relay-btn btn-on';}}function connectWS(){const ws=new WebSocket('ws://'+location.host+'/ws');ws.onmessage=e=>applyState(JSON.parse(e.data));ws.onclose=()=>setTimeout(connectWS,2e3);ws.onerror=()=>ws.close()}function toggleRelay(i){const on=document.getElementById('rs'+i).textContent==='UIT';fetch('/api/relay',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({relay:i,on:on})})}connectWS()</script></body></html>";
    httpd_resp_send_chunk(req, SCRIPT, HTTPD_RESP_USE_STRLEN);
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t schedule_get_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html");
    const char *pre =
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        FAVICON_LINK
        "<title>Schema's</title><style>"
        "body{font-family:sans-serif;background:#1a1a2e;color:#ccc;padding:16px}"
        "h1{color:#00aa44;margin-bottom:16px;font-size:22px}"
        "a{text-decoration:none}"
        ".back{color:#00aa44;display:inline-block;margin-bottom:16px;font-size:16px}"
        ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(140px,1fr));gap:12px}"
        ".relay-link{background:#222233;border-radius:10px;padding:22px 12px;text-align:center;"
        "color:#fff;font-size:18px;font-weight:bold;display:block}"
        "</style></head><body>"
        "<a class='back' href='/'>&larr; Terug</a>"
        "<h1>Schema per relais</h1><div class='grid'>";
    httpd_resp_send_chunk(req, pre, HTTPD_RESP_USE_STRLEN);
    char link[128];
    for (int i = 0; i < NUM_RELAYS; i++) {
        snprintf(link, sizeof(link), "<a class='relay-link' href='/schedule-edit?relay=%d'>Relay %d</a>", i, i + 1);
        httpd_resp_send_chunk(req, link, HTTPD_RESP_USE_STRLEN);
    }
    httpd_resp_send_chunk(req, "</div></body></html>", HTTPD_RESP_USE_STRLEN);
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t schedule_edit_get_handler(httpd_req_t *req) {
    char buf[64];
    if (httpd_req_get_url_query_str(req, buf, sizeof(buf)) != ESP_OK) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing relay"); return ESP_FAIL; }
    int relay_index = -1; char param[10];
    if (httpd_query_key_value(buf, "relay", param, sizeof(param)) == ESP_OK) relay_index = atoi(param);
    if (relay_index < 0 || relay_index >= NUM_RELAYS) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid relay"); return ESP_FAIL; }

    static const char PAGE[] =
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        FAVICON_LINK
        "<title>Schema bewerken</title><style>"
        "*{box-sizing:border-box}"
        "body{font-family:sans-serif;background:#1a1a2e;color:#ccc;padding:16px;max-width:520px;margin:auto}"
        "h1{color:#00aa44;font-size:22px;margin:8px 0 16px}"
        ".back{color:#00aa44;text-decoration:none;font-size:16px;display:inline-block;margin-bottom:4px}"
        ".day{background:#222233;border-radius:10px;padding:16px;margin-bottom:12px}"
        ".day-hdr{display:flex;align-items:center;justify-content:space-between;margin-bottom:12px}"
        ".day-name{font-weight:700;color:#fff;font-size:18px}"
        ".switch{position:relative;width:52px;height:28px;flex-shrink:0}"
        ".switch input{opacity:0;width:0;height:0}"
        ".slider{position:absolute;cursor:pointer;inset:0;background:#444;border-radius:28px;transition:.3s}"
        ".slider:before{content:'';position:absolute;height:22px;width:22px;left:3px;bottom:3px;background:#fff;border-radius:50%;transition:.3s}"
        "input:checked+.slider{background:#00aa44}"
        "input:checked+.slider:before{transform:translateX(24px)}"
        ".times{display:grid;grid-template-columns:1fr 1fr;gap:12px}"
        ".time-field label{display:block;font-size:13px;color:#888;margin-bottom:4px}"
        ".time-field input{width:100%;background:#111;color:#fff;border:1px solid #444;border-radius:8px;padding:12px;font-size:16px}"
        "button{width:100%;padding:16px;background:#00aa44;color:#fff;border:none;border-radius:8px;font-size:18px;cursor:pointer;margin-top:8px}"
        "#msg{text-align:center;margin-top:12px;min-height:20px;font-size:16px}"
        ".ok{color:#00aa44}.err{color:#c22}"
        "</style></head><body>"
        "<a class='back' href='/schedule'>&larr; Terug</a>";
    httpd_resp_send_chunk(req, PAGE, HTTPD_RESP_USE_STRLEN);

    char title[128];
    snprintf(title, sizeof(title), "<h1>Schema bewerken: Relay %d</h1><form id='f'>", relay_index + 1);
    httpd_resp_send_chunk(req, title, HTTPD_RESP_USE_STRLEN);

    static const char *DAY_NL[] = {"ma","di","wo","do","vr","za","zo"};
    char day_html[512];
    for (int i=0; i<7; i++) {
        snprintf(day_html, sizeof(day_html), "<div class='day'><div class='day-hdr'><span class='day-name'>%s</span><label class='switch'><input type='checkbox' name='en%d'><span class='slider'></span></label></div><div class='times'><div class='time-field'><label>AAN</label><input type='time' name='on%d'></div><div class='time-field'><label>UIT</label><input type='time' name='off%d'></div></div></div>", DAY_NL[i], i, i, i);
        httpd_resp_send_chunk(req, day_html, HTTPD_RESP_USE_STRLEN);
    }

    char SCRIPT[2048];
    snprintf(SCRIPT, sizeof(SCRIPT), "<button type='submit'>Opslaan</button></form><p id='msg'></p><script>var msg=document.getElementById('msg'),relayIdx=%d;fetch('/api/schedule?relay='+relayIdx).then(r=>r.json()).then(d=>{for(var i=0;i<7;i++){document.getElementsByName('en'+i)[0].checked=d[i].en;document.getElementsByName('on'+i)[0].value=d[i].on;document.getElementsByName('off'+i)[0].value=d[i].off;}}).catch(console.error);document.getElementById('f').onsubmit=function(e){e.preventDefault();var days=[];for(var i=0;i<7;i++)days.push({en:document.getElementsByName('en'+i)[0].checked,on:document.getElementsByName('on'+i)[0].value,off:document.getElementsByName('off'+i)[0].value});fetch('/api/schedule?relay='+relayIdx,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(days)}).then(r=>{msg.className=r.ok?'ok':'err';msg.textContent=r.ok?'Opgeslagen!':'Fout'}).catch(e=>{msg.className='err';msg.textContent='Fout'})};</script></body></html>", relay_index);
    httpd_resp_send_chunk(req, SCRIPT, HTTPD_RESP_USE_STRLEN);
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t api_schedule_get_handler(httpd_req_t *req) {
    char buf[64]; int relay_index = -1; char param[10];
    if (httpd_req_get_url_query_str(req, buf, sizeof(buf)) != ESP_OK) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing relay"); return ESP_FAIL; }
    if (httpd_query_key_value(buf, "relay", param, sizeof(param)) == ESP_OK) relay_index = atoi(param);
    if (relay_index < 0 || relay_index >= NUM_RELAYS) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid relay"); return ESP_FAIL; }

    const relay_schedule_t *schedule = &settings_get()->schedules[relay_index];
    char json_buf[512]; int pos = 0;
    pos += snprintf(json_buf + pos, sizeof(json_buf) - pos, "[");
    for (int i = 0; i < 7; i++) {
        pos += snprintf(json_buf + pos, sizeof(json_buf) - pos, "%s{\"en\":%s,\"on\":\"%02d:%02d\",\"off\":\"%02d:%02d\"}", i ? "," : "", schedule->days[i].enabled ? "true" : "false", schedule->days[i].on_hour, schedule->days[i].on_min, schedule->days[i].off_hour, schedule->days[i].off_min);
    }
    snprintf(json_buf + pos, sizeof(json_buf) - pos, "]");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json_buf, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t api_schedule_post_handler(httpd_req_t *req) {
    char query_buf[64]; int relay_index = -1; char param[10];
    if (httpd_req_get_url_query_str(req, query_buf, sizeof(query_buf)) != ESP_OK) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing relay"); return ESP_FAIL; }
    if (httpd_query_key_value(query_buf, "relay", param, sizeof(param)) == ESP_OK) relay_index = atoi(param);
    if (relay_index < 0 || relay_index >= NUM_RELAYS) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid relay"); return ESP_FAIL; }

    char body[1024]; int len = httpd_req_recv(req, body, sizeof(body) - 1);
    if (len <= 0) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "No data"); return ESP_FAIL; }
    body[len] = '\0';

    cJSON *root = cJSON_Parse(body);
    if (!root || !cJSON_IsArray(root) || cJSON_GetArraySize(root) != 7) { cJSON_Delete(root); httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected array of 7 days"); return ESP_FAIL; }

    relay_schedule_t sched;
    for(int i=0; i<7; i++) {
        cJSON *day = cJSON_GetArrayItem(root, i);
        sched.days[i].enabled = cJSON_IsTrue(cJSON_GetObjectItem(day, "en"));
        sscanf(cJSON_GetObjectItem(day, "on")->valuestring, "%hhu:%hhu", &sched.days[i].on_hour, &sched.days[i].on_min);
        sscanf(cJSON_GetObjectItem(day, "off")->valuestring, "%hhu:%hhu", &sched.days[i].off_hour, &sched.days[i].off_min);
    }
    cJSON_Delete(root);
    settings_set_schedule_for_relay(relay_index, &sched);
    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

static esp_err_t api_names_get_handler(httpd_req_t *req) {
    const settings_t *s = settings_get();
    cJSON *root = cJSON_CreateArray();
    for (int i = 0; i < NUM_RELAYS; i++) {
        cJSON *obj = cJSON_CreateObject();
        cJSON_AddStringToObject(obj, "name",        s->relay_names[i]);
        cJSON_AddNumberToObject(obj, "type",        s->relay_type[i]);
        cJSON_AddNumberToObject(obj, "pulse_ms",    s->relay_pulse_ms[i]);
        cJSON_AddNumberToObject(obj, "switch_type", s->relay_switch_type[i]);
        cJSON_AddNumberToObject(obj, "override_timeout_s", s->relay_override_timeout_s[i]);
        cJSON_AddItemToArray(root, obj);
    }
    char *json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_str, HTTPD_RESP_USE_STRLEN);
    free(json_str);
    return ESP_OK;
}

static esp_err_t api_names_post_handler(httpd_req_t *req) {
    char buf[1024];
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len <= 0) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "No data"); return ESP_FAIL; }
    buf[len] = '\0';

    cJSON *root = cJSON_Parse(buf);
    if (!root || !cJSON_IsArray(root) || cJSON_GetArraySize(root) != NUM_RELAYS) {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Verwacht array van NUM_RELAYS objecten");
        return ESP_FAIL;
    }

    for (int i = 0; i < NUM_RELAYS; i++) {
        cJSON *item = cJSON_GetArrayItem(root, i);
        cJSON *name_j        = cJSON_GetObjectItem(item, "name");
        cJSON *type_j        = cJSON_GetObjectItem(item, "type");
        cJSON *pulse_ms_j    = cJSON_GetObjectItem(item, "pulse_ms");
        cJSON *switch_type_j = cJSON_GetObjectItem(item, "switch_type");
        cJSON *override_to_j = cJSON_GetObjectItem(item, "override_timeout_s");

        if (cJSON_IsString(name_j) && name_j->valuestring)
            settings_set_relay_name(i, name_j->valuestring);

        if (cJSON_IsNumber(type_j) && cJSON_IsNumber(pulse_ms_j)) {
            uint8_t  type     = (uint8_t)type_j->valueint;
            uint16_t pulse_ms = (uint16_t)pulse_ms_j->valueint;
            settings_set_relay_config(i, type, pulse_ms);
            relay_set_config(i, type, pulse_ms);
        }

        if (cJSON_IsNumber(switch_type_j))
            settings_set_relay_switch_type(i, (uint8_t)switch_type_j->valueint);

        if (cJSON_IsNumber(override_to_j))
            settings_set_relay_override_timeout(i, (uint16_t)override_to_j->valueint);
    }

    cJSON_Delete(root);
    httpd_resp_sendstr(req, "Opgeslagen!");
    return ESP_OK;
}

static esp_err_t api_time_get_handler(httpd_req_t *req) {
    struct tm t;
    time_sync_get_localtime(&t); // ook tonen als de tijd nog niet geldig is (RTC-fallback)
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "year",   t.tm_year + 1900);
    cJSON_AddNumberToObject(root, "month",  t.tm_mon + 1);
    cJSON_AddNumberToObject(root, "day",    t.tm_mday);
    cJSON_AddNumberToObject(root, "hour",   t.tm_hour);
    cJSON_AddNumberToObject(root, "minute", t.tm_min);
    cJSON_AddNumberToObject(root, "second", t.tm_sec);
    char *json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_str, HTTPD_RESP_USE_STRLEN);
    free(json_str);
    return ESP_OK;
}

static esp_err_t api_time_post_handler(httpd_req_t *req) {
    char buf[256];
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len <= 0) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "No data"); return ESP_FAIL; }
    buf[len] = '\0';

    cJSON *root    = cJSON_Parse(buf);
    cJSON *year_j   = root ? cJSON_GetObjectItem(root, "year")   : NULL;
    cJSON *month_j  = root ? cJSON_GetObjectItem(root, "month")  : NULL;
    cJSON *day_j    = root ? cJSON_GetObjectItem(root, "day")    : NULL;
    cJSON *hour_j   = root ? cJSON_GetObjectItem(root, "hour")   : NULL;
    cJSON *minute_j = root ? cJSON_GetObjectItem(root, "minute") : NULL;
    cJSON *second_j = root ? cJSON_GetObjectItem(root, "second") : NULL;

    if (!cJSON_IsNumber(year_j) || !cJSON_IsNumber(month_j) || !cJSON_IsNumber(day_j) ||
        !cJSON_IsNumber(hour_j) || !cJSON_IsNumber(minute_j)) {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Ongeldige tijd");
        return ESP_FAIL;
    }

    struct tm t = {0};
    t.tm_year = year_j->valueint - 1900;
    t.tm_mon  = month_j->valueint - 1;
    t.tm_mday = day_j->valueint;
    t.tm_hour = hour_j->valueint;
    t.tm_min  = minute_j->valueint;
    t.tm_sec  = cJSON_IsNumber(second_j) ? second_j->valueint : 0;
    cJSON_Delete(root);

    time_sync_set_manual(&t);
    httpd_resp_sendstr(req, "Tijd opgeslagen!");
    return ESP_OK;
}

static void ota_restart_cb(void *arg) { (void)arg; esp_restart(); }

static esp_err_t update_post_handler(httpd_req_t *req) {
    ESP_LOGI(TAG, "OTA update gestart, content length: %d", req->content_len);

    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) {
        ESP_LOGE(TAG, "Geen OTA partitie gevonden");
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No OTA partition");
        return ESP_FAIL;
    }

    status_led_set(STATUS_OTA);

    esp_ota_handle_t handle;
    if (esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA begin failed");
        return ESP_FAIL;
    }

    char buf[1024];
    int total_read = 0;
    int remaining = req->content_len;

    while (remaining > 0) {
        int n = httpd_req_recv(req, buf, remaining < (int)sizeof(buf) ? remaining : (int)sizeof(buf));
        if (n <= 0) {
            if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
            ESP_LOGE(TAG, "Ontvangstfout");
            esp_ota_abort(handle);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Receive error");
            return ESP_FAIL;
        }
        if (esp_ota_write(handle, buf, n) != ESP_OK) {
            ESP_LOGE(TAG, "OTA write mislukt");
            esp_ota_abort(handle);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA write failed");
            return ESP_FAIL;
        }
        total_read += n;
        remaining  -= n;
        if (total_read % (64 * 1024) == 0)
            ESP_LOGI(TAG, "Geschreven %d / %d bytes", total_read, req->content_len);
    }

    if (esp_ota_end(handle) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA validation failed");
        return ESP_FAIL;
    }
    if (esp_ota_set_boot_partition(part) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Set boot partition failed");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "OTA geslaagd (%d bytes), herstarten...", total_read);
    httpd_resp_sendstr(req, "OK");

    const esp_timer_create_args_t timer_args = { .callback = ota_restart_cb, .name = "ota_restart" };
    esp_timer_handle_t timer;
    if (esp_timer_create(&timer_args, &timer) == ESP_OK)
        esp_timer_start_once(timer, 2000000);
    else
        esp_restart();

    return ESP_OK;
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);

    if (req->method == HTTP_GET) {
        ws_add_client(fd);
        ws_broadcast_all_relay_states();
        return ESP_OK;
    }

    httpd_ws_frame_t ws_pkt;
    memset(&ws_pkt, 0, sizeof(httpd_ws_frame_t));

    esp_err_t ret = httpd_ws_recv_frame(req, &ws_pkt, 0);
    if (ret != ESP_OK) {
        ws_remove_client(fd);
        return ret;
    }

    if (ws_pkt.type == HTTPD_WS_TYPE_CLOSE) {
        ws_remove_client(fd);
        return ESP_OK;
    }

    if (ws_pkt.len) {
        uint8_t *buf = calloc(1, ws_pkt.len + 1);
        if (!buf) return ESP_ERR_NO_MEM;
        ws_pkt.payload = buf;
        ret = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
        free(buf);
        if (ret != ESP_OK) {
            ws_remove_client(fd);
            return ret;
        }
    }

    return ESP_OK;
}

static esp_err_t api_relay_post_handler(httpd_req_t *req) {
    char buf[64]; int len = httpd_req_recv(req, buf, sizeof(buf)-1);
    if (len <= 0) return ESP_FAIL;
    buf[len] = 0;
    cJSON *json = cJSON_Parse(buf);
    int idx = cJSON_GetObjectItem(json, "relay")->valueint;
    bool on = cJSON_GetObjectItem(json, "on")->valueint;
    cJSON_Delete(json);
    relay_override_set(idx, on);
    ws_broadcast_all_relay_states();
    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

static esp_err_t settings_page_get_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html");
    static const char PAGE[] =
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        FAVICON_LINK
        "<title>Instellingen</title>"
        "<style>"
        "*{box-sizing:border-box}"
        "body{font-family:sans-serif;background:#1a1a2e;color:#ccc;padding:16px;max-width:520px;margin:0 auto}"
        "h1{color:#00aa44;margin-bottom:16px}"
        ".back{color:#00aa44;text-decoration:none;margin-bottom:16px;display:inline-block}"
        "details{background:#222233;border-radius:10px;margin-bottom:10px;overflow:hidden}"
        "details[open]{outline:1px solid #333350}"
        "summary{list-style:none;cursor:pointer;display:flex;align-items:center;gap:12px;padding:14px 16px}"
        "summary::-webkit-details-marker{display:none}"
        ".ic{font-size:18px;width:22px;text-align:center;flex-shrink:0}"
        ".hd{flex:1;min-width:0}"
        ".hd b{color:#fff;font-size:15px;display:block;font-weight:600}"
        ".hd span{color:#888;font-size:12px;display:block;margin-top:1px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}"
        ".chev{color:#888;font-size:13px;transition:transform .15s;flex-shrink:0}"
        "details[open] .chev{transform:rotate(90deg);color:#00aa44}"
        ".bd{padding:0 16px 16px}"
        "label{display:block;color:#888;font-size:13px;margin-bottom:4px}"
        "input,select{width:100%;background:#111;color:#fff;border:1px solid #333;border-radius:6px;padding:9px 10px;font-size:14px}"
        "input[type=range]{padding:0;accent-color:#00aa44}"
        "input[type=file]{padding:8px 0;border:none;background:none}"
        "button{padding:12px 20px;background:#00aa44;color:#fff;border:none;border-radius:8px;font-size:15px;cursor:pointer;width:100%;margin-top:10px}"
        "button:disabled{background:#555}"
        ".btn-warn{background:#e08800}.btn-danger{background:#c22}"
        ".btn-row{display:flex;gap:8px}.btn-row button{margin-top:0}"
        ".sl-row{display:flex;align-items:center;gap:12px;margin-bottom:6px}"
        ".sl-val{min-width:44px;text-align:right;font-size:16px;color:#fff}"
        ".opt{display:flex;gap:10px;align-items:flex-start;cursor:pointer;margin-bottom:12px;line-height:1.4}"
        "input[type=radio]{width:auto;margin-top:3px;accent-color:#00aa44}"
        ".desc{color:#888;font-size:12px;margin-top:2px}"
        ".relay-card{background:#111;border:1px solid #333;border-radius:8px;padding:10px 12px;margin-bottom:8px}"
        ".relay-card:last-of-type{margin-bottom:0}"
        ".relay-name{color:#fff;font-size:13px;font-weight:bold;margin-bottom:8px}"
        ".field-row{display:grid;grid-template-columns:90px 1fr;align-items:center;gap:8px;margin-bottom:6px}"
        ".field-row:last-child{margin-bottom:0}"
        ".field-row label{margin-bottom:0}"
        ".pulse-row{display:none}"
        ".note{color:#888;font-size:12px;margin-top:8px}"
        ".ver-line{display:flex;justify-content:space-between;font-size:13px;color:#888;margin-bottom:12px;padding-bottom:10px;border-bottom:1px solid #333}"
        ".ver-line b{color:#fff}"
        "#progress{display:none;margin-top:10px}"
        "#bar{width:100%;height:16px;background:#111;border-radius:8px;overflow:hidden}"
        "#fill{height:100%;width:0%;background:#00aa44;transition:width .3s}"
        "#status{margin-top:6px;font-size:13px;color:#888}"
        "p.msg{text-align:center;margin-top:10px;min-height:16px;font-size:13px}"
        ".ok{color:#00aa44}.err{color:#c22}"
        "</style></head><body>"
        "<a class='back' href='/'>&larr; Terug</a>"
        "<h1>Instellingen</h1>"

        "<details>"
        "<summary><span class='ic'>&#x1F50C;</span><span class='hd'><b>Relais instellingen</b><span id='relaySum'>...</span></span><span class='chev'>&#9656;</span></summary>"
        "<div class='bd'><div id='relayList'></div><button onclick='saveRelays()'>Opslaan</button><p class='msg' id='msgRelay'></p></div>"
        "</details>"

        "<details>"
        "<summary><span class='ic'>&#x1F500;</span><span class='hd'><b>Schakelaars instellingen</b><span id='swSum'>...</span></span><span class='chev'>&#9656;</span></summary>"
        "<div class='bd'><div id='switchList'></div><button onclick='saveSwitches()'>Opslaan</button><p class='msg' id='msgSwitch'></p></div>"
        "</details>"

        "<details>"
        "<summary><span class='ic'>&#x1F506;</span><span class='hd'><b>Schermhelderheid</b><span id='blSum'>...</span></span><span class='chev'>&#9656;</span></summary>"
        "<div class='bd'>"
        "<div class='sl-row'><input type='range' id='bl' min='0' max='100' value='50' oninput='blVal.textContent=this.value+\"%\"'><span class='sl-val' id='blVal'>50%</span></div>"
        "<button onclick='saveBacklight()'>Opslaan</button>"
        "<p class='msg' id='msg2'></p>"
        "</div></details>"

        "<details>"
        "<summary><span class='ic'>&#x1F4F6;</span><span class='hd'><b>WiFi-modus</b><span id='wmSum'>...</span></span><span class='chev'>&#9656;</span></summary>"
        "<div class='bd'>"
        "<form id='f'>"
        "<label class='opt'><input type='radio' name='wm' value='1' id='wm1'>"
        "<span><span style='color:#fff'>WiFi altijd inschakelen</span>"
        "<div class='desc'>Verbindt automatisch met het WiFi-netwerk bij opstarten.</div></span></label>"
        "<label class='opt'><input type='radio' name='wm' value='0' id='wm0'>"
        "<span><span style='color:#fff'>Standalone &mdash; AP alleen via knop</span>"
        "<div class='desc'>Geen WiFi bij opstarten. Houd de knop ingedrukt om het configuratie-AP tijdelijk te activeren.</div></span></label>"
        "<button type='submit'>Opslaan</button>"
        "</form><p class='note'>&#9432; Instelling wordt actief na herstart.</p><p class='msg' id='msg'></p>"
        "</div></details>"

        "<details>"
        "<summary><span class='ic'>&#x1F550;</span><span class='hd'><b>Tijd instellen</b><span id='timeSum'>...</span></span><span class='chev'>&#9656;</span></summary>"
        "<div class='bd'>"
        "<label>Datum &amp; tijd</label><input type='datetime-local' id='dt' step='1'>"
        "<button onclick='saveTime()'>Opslaan</button><p class='msg' id='msgTime'></p>"
        "</div></details>"

        "<details>"
        "<summary><span class='ic'>&#x2B06;&#xFE0F;</span><span class='hd'><b>Firmware update</b><span id='fwSum'>...</span></span><span class='chev'>&#9656;</span></summary>"
        "<div class='bd'>"
        "<div class='ver-line'><span>Huidige firmware</span><b id='fwVer'>...</b></div>"
        "<input type='file' id='fw' accept='.bin'>"
        "<button id='btnUp' onclick='doUpload()'>Upload firmware</button>"
        "<div id='progress'><div id='bar'><div id='fill'></div></div><div id='status'></div></div>"
        "</div></details>"

        "<details>"
        "<summary><span class='ic'>&#x26A0;&#xFE0F;</span><span class='hd'><b>Systeem</b><span>Herstart &amp; fabrieksinstellingen</span></span><span class='chev'>&#9656;</span></summary>"
        "<div class='bd'>"
        "<div class='btn-row'>"
        "<button class='btn-warn' onclick='doRestart()'>Herstart apparaat</button>"
        "<button class='btn-danger' onclick='doFactory()'>Fabrieksinstellingen</button>"
        "</div><p class='msg' id='sysmsg'></p>"
        "</div></details>"

        "<script>"
        "var origWm=0,rstP=0,facP=0;"
        "const msg=document.getElementById('msg'),msg2=document.getElementById('msg2');"
        "const sysmsg=document.getElementById('sysmsg');"
        "const bl=document.getElementById('bl'),blVal=document.getElementById('blVal'),blSum=document.getElementById('blSum');"
        "const wmSum=document.getElementById('wmSum'),fwSum=document.getElementById('fwSum'),fwVer=document.getElementById('fwVer');"
        "fetch('/api/settings').then(r=>r.json()).then(d=>{"
        "  origWm=d.wifi_mode;"
        "  document.getElementById('wm'+d.wifi_mode).checked=true;"
        "  bl.value=d.backlight_pct;blVal.textContent=d.backlight_pct+'%';blSum.textContent=d.backlight_pct+'%';"
        "  wmSum.textContent=d.wifi_mode===1?'Altijd ingeschakeld':'Standalone (AP via knop)';"
        "  fwSum.textContent='v'+d.fw_version+' geïnstalleerd';fwVer.textContent=d.fw_version;"
        "});"
        "function saveBacklight(){"
        "  fetch('/api/settings',{method:'POST',headers:{'Content-Type':'application/json'},"
        "    body:JSON.stringify({backlight_pct:parseInt(bl.value)})})"
        "    .then(r=>{msg2.className='msg '+(r.ok?'ok':'err');return r.text();})"
        "    .then(t=>{msg2.textContent=t;blSum.textContent=bl.value+'%';})"
        "    .catch(()=>{msg2.className='msg err';msg2.textContent='Request mislukt';});"
        "}"
        "function _doRestart(){"
        "  fetch('/api/restart',{method:'POST'})"
        "    .then(()=>{sysmsg.className='msg ok';sysmsg.textContent='Herstarten...';setTimeout(()=>location.reload(),8000);})"
        "    .catch(()=>{sysmsg.className='msg ok';sysmsg.textContent='Herstarten...';setTimeout(()=>location.reload(),8000);});"
        "}"
        "function doRestart(){"
        "  if(rstP){clearTimeout(rstP);rstP=0;_doRestart();return;}"
        "  rstP=setTimeout(()=>{rstP=0;sysmsg.textContent='';},5000);"
        "  sysmsg.className='msg err';sysmsg.textContent='Klik nogmaals om te bevestigen';"
        "}"
        "function doFactory(){"
        "  if(facP){clearTimeout(facP);facP=0;"
        "    fetch('/api/factory-reset',{method:'POST'})"
        "    .then(()=>{sysmsg.className='msg ok';sysmsg.textContent='Fabrieksinstellingen hersteld, herstarten...';setTimeout(()=>location.reload(),10000);})"
        "    .catch(()=>{sysmsg.className='msg ok';sysmsg.textContent='Fabrieksinstellingen hersteld, herstarten...';setTimeout(()=>location.reload(),10000);});"
        "    return;}"
        "  facP=setTimeout(()=>{facP=0;sysmsg.textContent='';},5000);"
        "  sysmsg.className='msg err';sysmsg.textContent='Alle instellingen worden gewist! Klik nogmaals om te bevestigen';"
        "}"
        "document.getElementById('f').onsubmit=e=>{"
        "  e.preventDefault();"
        "  const wm=parseInt(document.querySelector('input[name=wm]:checked').value);"
        "  fetch('/api/settings',{method:'POST',headers:{'Content-Type':'application/json'},"
        "    body:JSON.stringify({wifi_mode:wm})})"
        "    .then(r=>{msg.className='msg '+(r.ok?'ok':'err');return r.text();})"
        "    .then(t=>{"
        "      wmSum.textContent=wm===1?'Altijd ingeschakeld':'Standalone (AP via knop)';"
        "      if(wm!==origWm){"
        "        origWm=wm;"
        "        msg.innerHTML=t+' &mdash; <a href=\"#\" onclick=\"event.preventDefault();_doRestart()\" style=\"color:#e08800\">Nu herstarten</a>';"
        "      } else { msg.textContent=t; }"
        "    })"
        "    .catch(()=>{msg.className='msg err';msg.textContent='Request mislukt';});"
        "};"
        "let relayData=[];"
        "function updatePulse(i){"
        "  const t=parseInt(document.getElementById('type'+i).value);"
        "  document.getElementById('pr'+i).style.display=t===1?'grid':'none';"
        "}"
        "fetch('/api/names').then(r=>r.json()).then(data=>{"
        "  relayData=data;"
        "  document.getElementById('relaySum').textContent=data.length+' relais geconfigureerd';"
        "  document.getElementById('swSum').textContent=data.length+' schakelaars geconfigureerd';"
        "  const rl=document.getElementById('relayList'),sl=document.getElementById('switchList');"
        "  data.forEach((d,i)=>{"
        "    const rc=document.createElement('div');rc.className='relay-card';"
        "    rc.innerHTML=`<div class='relay-name'>Relay ${i+1}</div>`"
        "      +`<div class='field-row'><label>Naam</label><input type='text' id='nm${i}' value='${d.name}' maxlength='31'></div>`"
        "      +`<div class='field-row'><label>Type</label><select id='type${i}' onchange='updatePulse(${i})'>`"
        "      +`<option value='0'${d.type===0?' selected':''}>Normaal</option>`"
        "      +`<option value='1'${d.type===1?' selected':''}>Bistabiel (impuls)</option></select></div>`"
        "      +`<div class='field-row pulse-row' id='pr${i}'><label>Puls (ms)</label>`"
        "      +`<input type='number' id='pm${i}' value='${d.pulse_ms}' min='50' max='5000' step='50'></div>`"
        "      +`<div class='field-row'><label>Schema negeren (s)</label>`"
        "      +`<input type='number' id='ot${i}' value='${d.override_timeout_s}' min='0' max='65535' step='1'></div>`"
        "      +`<div class='note'>Alleen van toepassing bij handmatig aanzetten terwijl het schema uit staat. 0 = blijft actief tot de eerstvolgende schema-overgang.</div>`;"
        "    rl.appendChild(rc);"
        "    if(d.type===1)document.getElementById('pr'+i).style.display='grid';"
        "    const sc=document.createElement('div');sc.className='relay-card';"
        "    sc.innerHTML=`<div class='relay-name'>Relay ${i+1} &mdash; ${d.name}</div>`"
        "      +`<div class='field-row'><label>Schakelaar</label><select id='sw${i}'>`"
        "      +`<option value='0'${d.switch_type===0?' selected':''}>Schakelaar (aan/uit)</option>`"
        "      +`<option value='1'${d.switch_type===1?' selected':''}>Drukknop (puls)</option></select></div>`;"
        "    sl.appendChild(sc);"
        "  });"
        "});"
        "function saveRelays(){"
        "  const data=relayData.map((d,i)=>({"
        "    name:document.getElementById('nm'+i).value,"
        "    type:parseInt(document.getElementById('type'+i).value),"
        "    pulse_ms:parseInt(document.getElementById('pm'+i).value)||1000,"
        "    override_timeout_s:parseInt(document.getElementById('ot'+i).value)||0"
        "  }));"
        "  const m=document.getElementById('msgRelay');"
        "  fetch('/api/names',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(data)})"
        "    .then(r=>{m.className='msg '+(r.ok?'ok':'err');return r.text();})"
        "    .then(t=>{m.textContent=t;document.getElementById('relaySum').textContent=data.length+' relais geconfigureerd';})"
        "    .catch(()=>{m.className='msg err';m.textContent='Request mislukt';});"
        "}"
        "function saveSwitches(){"
        "  const data=relayData.map((d,i)=>({switch_type:parseInt(document.getElementById('sw'+i).value)}));"
        "  const m=document.getElementById('msgSwitch');"
        "  fetch('/api/names',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(data)})"
        "    .then(r=>{m.className='msg '+(r.ok?'ok':'err');return r.text();})"
        "    .then(t=>{m.textContent=t;})"
        "    .catch(()=>{m.className='msg err';m.textContent='Request mislukt';});"
        "}"
        "const dt=document.getElementById('dt'),msgTime=document.getElementById('msgTime'),timeSum=document.getElementById('timeSum');"
        "function pad(n){return n.toString().padStart(2,'0');}"
        "fetch('/api/time').then(r=>r.json()).then(d=>{"
        "  if(d.year<2024){const n=new Date();"
        "    dt.value=`${n.getFullYear()}-${pad(n.getMonth()+1)}-${pad(n.getDate())}T${pad(n.getHours())}:${pad(n.getMinutes())}:${pad(n.getSeconds())}`;"
        "    timeSum.textContent='Niet ingesteld';"
        "  }else{"
        "    dt.value=`${d.year}-${pad(d.month)}-${pad(d.day)}T${pad(d.hour)}:${pad(d.minute)}:${pad(d.second)}`;"
        "    timeSum.textContent=`${pad(d.day)}-${pad(d.month)}-${d.year} ${pad(d.hour)}:${pad(d.minute)}`;"
        "  }"
        "});"
        "function saveTime(){"
        "  const [datePart,timePart]=dt.value.split('T');"
        "  const [y,mo,d]=datePart.split('-').map(Number);"
        "  const tp=timePart.split(':').map(Number);"
        "  const body={year:y,month:mo,day:d,hour:tp[0],minute:tp[1],second:tp[2]||0};"
        "  fetch('/api/time',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})"
        "    .then(r=>{msgTime.className='msg '+(r.ok?'ok':'err');return r.text();})"
        "    .then(t=>{msgTime.textContent=t;timeSum.textContent=`${pad(d)}-${pad(mo)}-${y} ${pad(tp[0])}:${pad(tp[1])}`;})"
        "    .catch(()=>{msgTime.className='msg err';msgTime.textContent='Request mislukt';});"
        "}"
        "function doUpload(){"
        "  const f=document.getElementById('fw').files[0];"
        "  if(!f){alert('Selecteer een .bin bestand');return;}"
        "  const xhr=new XMLHttpRequest();"
        "  const p=document.getElementById('progress'),fill=document.getElementById('fill'),st=document.getElementById('status'),btn=document.getElementById('btnUp');"
        "  btn.disabled=true;p.style.display='block';"
        "  xhr.upload.onprogress=function(e){"
        "    if(e.lengthComputable){const pct=Math.round(e.loaded/e.total*100);"
        "    fill.style.width=pct+'%';st.textContent='Uploading: '+pct+'%';}};"
        "  xhr.onload=function(){"
        "    if(xhr.status==200){"
        "      st.textContent='Gelukt! Apparaat herstart...';fill.style.width='100%';fill.style.background='#00aa44';"
        "      setTimeout(function(){st.textContent='Wachten op apparaat...';fill.style.background='#ff8800';"
        "      const iv=setInterval(function(){fetch('/').then(function(){clearInterval(iv);"
        "      st.textContent='Apparaat is terug! Herladen...';fill.style.background='#00aa44';"
        "      setTimeout(function(){location.reload();},500);}).catch(function(){});},2000);},4000);}"
        "    else{st.textContent='Fout: '+xhr.responseText;fill.style.background='#c02727';btn.disabled=false;}};"
        "  xhr.onerror=function(){st.textContent='Upload mislukt';fill.style.background='#c02727';btn.disabled=false;};"
        "  xhr.open('POST','/update',true);"
        "  xhr.setRequestHeader('Content-Type','application/octet-stream');"
        "  xhr.send(f);"
        "}"
        "</script></body></html>";
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t api_settings_get_handler(httpd_req_t *req) {
    const settings_t *s = settings_get();
    const esp_app_desc_t *app = esp_app_get_description();
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "wifi_mode",     s->wifi_mode);
    cJSON_AddNumberToObject(root, "backlight_pct", s->backlight_pct);
    cJSON_AddStringToObject(root, "fw_version",    app->version);
    char *json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json_str, HTTPD_RESP_USE_STRLEN);
    free(json_str);
    return ESP_OK;
}

static esp_err_t api_settings_post_handler(httpd_req_t *req) {
    char buf[64];
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len <= 0) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "No data"); return ESP_FAIL; }
    buf[len] = '\0';

    cJSON *root  = cJSON_Parse(buf);
    if (!root) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Ongeldig JSON"); return ESP_FAIL; }

    cJSON *wm_j  = cJSON_GetObjectItem(root, "wifi_mode");
    cJSON *bl_j  = cJSON_GetObjectItem(root, "backlight_pct");

    if (cJSON_IsNumber(bl_j)) {
        uint8_t pct = (uint8_t)bl_j->valueint;
        cJSON_Delete(root);
        settings_set_backlight_pct(pct);
        display_set_backlight(pct);
        httpd_resp_sendstr(req, "Helderheid opgeslagen.");
        return ESP_OK;
    }

    if (cJSON_IsNumber(wm_j)) {
        uint8_t mode = (uint8_t)wm_j->valueint;
        cJSON_Delete(root);
        settings_set_wifi_mode(mode);
        httpd_resp_sendstr(req, "Opgeslagen.");
        return ESP_OK;
    }

    cJSON_Delete(root);
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Ongeldig verzoek");
    return ESP_FAIL;
}

static esp_err_t api_restart_post_handler(httpd_req_t *req)
{
    httpd_resp_sendstr(req, "OK");
    const esp_timer_create_args_t ta = { .callback = ota_restart_cb, .name = "restart" };
    esp_timer_handle_t t;
    if (esp_timer_create(&ta, &t) == ESP_OK) esp_timer_start_once(t, 2000000);
    else esp_restart();
    return ESP_OK;
}

static esp_err_t api_factory_reset_post_handler(httpd_req_t *req)
{
    settings_reset();
    httpd_resp_sendstr(req, "OK");
    const esp_timer_create_args_t ta = { .callback = ota_restart_cb, .name = "factory_rst" };
    esp_timer_handle_t t;
    if (esp_timer_create(&ta, &t) == ESP_OK) esp_timer_start_once(t, 2000000);
    else esp_restart();
    return ESP_OK;
}

static esp_err_t captive_redirect_uri_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

static esp_err_t captive_redirect_handler(httpd_req_t *req, httpd_err_code_t err)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

esp_err_t ota_server_start(void) {
    if (s_server) return ESP_OK;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192; config.max_uri_handlers = 32; config.max_open_sockets = 13;
    if (httpd_start(&s_server, &config) != ESP_OK) return ESP_FAIL;

    httpd_uri_t uris[] = {
        {.uri = "/favicon.svg", .method = HTTP_GET, .handler = favicon_get_handler},
        {.uri = "/", .method = HTTP_GET, .handler = status_get_handler},
        {.uri = "/update", .method = HTTP_POST, .handler = update_post_handler},
        {.uri = "/schedule", .method = HTTP_GET, .handler = schedule_get_handler},
        {.uri = "/schedule-edit", .method = HTTP_GET, .handler = schedule_edit_get_handler},
        {.uri = "/api/schedule", .method = HTTP_GET, .handler = api_schedule_get_handler},
        {.uri = "/api/schedule", .method = HTTP_POST, .handler = api_schedule_post_handler},
        {.uri = "/api/relay", .method = HTTP_POST, .handler = api_relay_post_handler},
        {.uri = "/api/names", .method = HTTP_GET, .handler = api_names_get_handler},
        {.uri = "/api/names", .method = HTTP_POST, .handler = api_names_post_handler},
        {.uri = "/api/time", .method = HTTP_GET, .handler = api_time_get_handler},
        {.uri = "/api/time", .method = HTTP_POST, .handler = api_time_post_handler},
        {.uri = "/settings", .method = HTTP_GET, .handler = settings_page_get_handler},
        {.uri = "/api/settings", .method = HTTP_GET, .handler = api_settings_get_handler},
        {.uri = "/api/settings", .method = HTTP_POST, .handler = api_settings_post_handler},
        {.uri = "/api/restart", .method = HTTP_POST, .handler = api_restart_post_handler},
        {.uri = "/api/factory-reset", .method = HTTP_POST, .handler = api_factory_reset_post_handler},
        {.uri = "/ws", .method = HTTP_GET, .handler = ws_handler, .is_websocket = true, .handle_ws_control_frames = true}
    };
    for (int i = 0; i < sizeof(uris)/sizeof(uris[0]); i++) httpd_register_uri_handler(s_server, &uris[i]);

    // Captive portal detectie-URLs voor Apple, Android en Windows
    const char *captive_uris[] = {
        "/hotspot-detect.html",   // Apple iOS/macOS
        "/generate_204",          // Android
        "/connecttest.txt",       // Windows
        "/ncsi.txt",              // Windows (oud)
        "/success.html",          // Apple alternatief
    };
    for (int i = 0; i < sizeof(captive_uris)/sizeof(captive_uris[0]); i++) {
        httpd_uri_t u = { .uri = captive_uris[i], .method = HTTP_GET, .handler = captive_redirect_uri_handler };
        httpd_register_uri_handler(s_server, &u);
    }
    httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, captive_redirect_handler);
    ESP_LOGI(TAG, "Web server started");
    return ESP_OK;
}
