#include "web_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include "Auto_PH_Controller.h"
#include "net.h"
#include "net_config.h"
#include "web_ui.h"
#include "wifi_mgr.h"

#define BODY_MAX 256

static char s_auth[96]; /* "Basic <base64(user:pass)>" */

/* ======================= Tien ich ======================= */
static void b64_encode(const char *in, char *out)
{
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t n = strlen(in);
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)(uint8_t)in[i] << 16;
        if (i + 1 < n) v |= (uint32_t)(uint8_t)in[i + 1] << 8;
        if (i + 2 < n) v |= (uint8_t)in[i + 2];
        out[o++] = T[(v >> 18) & 63];
        out[o++] = T[(v >> 12) & 63];
        out[o++] = (i + 1 < n) ? T[(v >> 6) & 63] : '=';
        out[o++] = (i + 2 < n) ? T[v & 63] : '=';
    }
    out[o] = 0;
}

/* Request di vao qua AP (dich = IP cua AP)? Client da noi WPA2 AP duoc tin cay. */
static bool via_ap(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    struct sockaddr_storage ss;
    socklen_t l = sizeof(ss);
    if (fd < 0 || getsockname(fd, (struct sockaddr *)&ss, &l) != 0) {
        return false;
    }
    uint32_t ip = 0;
    if (ss.ss_family == AF_INET) {
        ip = ((struct sockaddr_in *)&ss)->sin_addr.s_addr;
    } else if (ss.ss_family == AF_INET6) {
        static const uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
        const uint8_t *b = (const uint8_t *)&((struct sockaddr_in6 *)&ss)->sin6_addr;
        if (!memcmp(b, mapped, 12)) {
            memcpy(&ip, b + 12, 4);
        }
    }
    return ip != 0 && ip == wifi_mgr_ap_ip();
}

/* true neu duoc phep; nguoc lai da tra 401 */
static bool check_auth(httpd_req_t *req)
{
#if !WEB_AUTH_ENABLE
    return true; /* Tat xac thuc: cho phep dieu khien truc tiep qua ca AP va Wi-Fi nha */
#else
    if (via_ap(req)) {
        return true;
    }
    char hdr[128];
    if (httpd_req_get_hdr_value_str(req, "Authorization", hdr, sizeof(hdr)) == ESP_OK) {
        size_t n = strlen(s_auth);
        unsigned char diff = (strlen(hdr) != n);
        for (size_t i = 0; i < n && hdr[i]; i++) {
            diff |= (unsigned char)(hdr[i] ^ s_auth[i]);
        }
        if (!diff) {
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(1000)); /* lam cham do mat khau */
    }
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"Pool\"");
    httpd_resp_send(req, "Unauthorized", HTTPD_RESP_USE_STRLEN);
    return false;
#endif
}

static esp_err_t send_json(httpd_req_t *req, const char *s)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, s, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t send_err(httpd_req_t *req, const char *status, const char *msg)
{
    char b[96];
    snprintf(b, sizeof(b), "{\"ok\":false,\"error\":\"%s\"}", msg);
    httpd_resp_set_status(req, status);
    return send_json(req, b);
}

/* Escape chuoi de nhung vao JSON */
static void json_esc(char *out, size_t sz, const char *in)
{
    size_t o = 0;
    for (; *in && o + 7 < sz; in++) {
        unsigned char c = (unsigned char)*in;
        if (c == '"' || c == '\\') {
            out[o++] = '\\';
            out[o++] = (char)c;
        } else if (c < 0x20) {
            o += snprintf(out + o, sz - o, "\\u%04x", c);
        } else {
            out[o++] = (char)c;
        }
    }
    out[o] = 0;
}

/* ---- JSON parser toi gian (chi doc gia tri khoa cap 1: chuoi / so / true / false) ---- */
static const char *json_find(const char *j, const char *key)
{
    char pat[24];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(j, pat);
    if (!p) {
        return NULL;
    }
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') {
        return NULL;
    }
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

static bool json_get_int(const char *j, const char *key, long *v)
{
    const char *p = json_find(j, key);
    if (!p) {
        return false;
    }
    if (!strncmp(p, "true", 4)) {
        *v = 1;
        return true;
    }
    if (!strncmp(p, "false", 5)) {
        *v = 0;
        return true;
    }
    char *end;
    *v = strtol(p, &end, 10);
    return end != p;
}

static bool put_utf8(char *out, size_t sz, size_t *o, unsigned cp)
{
    char t[4];
    int n;
    if (cp < 0x80) {
        t[0] = (char)cp, n = 1;
    } else if (cp < 0x800) {
        t[0] = (char)(0xC0 | (cp >> 6)), t[1] = (char)(0x80 | (cp & 0x3F)), n = 2;
    } else {
        t[0] = (char)(0xE0 | (cp >> 12)), t[1] = (char)(0x80 | ((cp >> 6) & 0x3F)),
        t[2] = (char)(0x80 | (cp & 0x3F)), n = 3;
    }
    if (*o + n >= sz) {
        return false;
    }
    memcpy(out + *o, t, n);
    *o += n;
    return true;
}

static bool json_get_str(const char *j, const char *key, char *out, size_t sz)
{
    const char *p = json_find(j, key);
    if (!p || *p != '"') {
        return false;
    }
    p++;
    size_t o = 0;
    while (*p && *p != '"') {
        unsigned c = (unsigned char)*p++;
        if (c == '\\') {
            char e = *p++;
            switch (e) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u': {
                char h[5] = {0};
                for (int i = 0; i < 4; i++) {
                    if (!p[i]) {
                        return false;
                    }
                    h[i] = p[i];
                }
                p += 4;
                if (!put_utf8(out, sz, &o, (unsigned)strtoul(h, NULL, 16))) {
                    return false;
                }
                continue;
            }
            case 0: return false;
            default: c = (unsigned char)e; break; /* \" \\ \/ */
            }
        }
        if (o + 1 >= sz) {
            return false;
        }
        out[o++] = (char)c;
    }
    if (*p != '"') {
        return false;
    }
    out[o] = 0;
    return true;
}

/* Doc body (<= BODY_MAX). Tra ve do dai, hoac -1 neu loi (da gui loi) */
static int read_body(httpd_req_t *req, char *buf)
{
    size_t len = req->content_len;
    if (len == 0 || len >= BODY_MAX) {
        send_err(req, len ? "413 Payload Too Large" : "400 Bad Request", "body");
        return -1;
    }
    size_t got = 0;
    while (got < len) {
        int r = httpd_req_recv(req, buf + got, len - got);
        if (r <= 0) {
            send_err(req, "400 Bad Request", "body");
            return -1;
        }
        got += r;
    }
    buf[got] = 0;
    return (int)got;
}

/* ======================= Trang web ======================= */
static esp_err_t send_page(httpd_req_t *req, const char *type, const char *data)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    httpd_resp_set_type(req, type);
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache, no-store, must-revalidate");
    return httpd_resp_send(req, data, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_index(httpd_req_t *req) { return send_page(req, "text/html", WEB_UI_INDEX_HTML); }
static esp_err_t h_wifi(httpd_req_t *req) { return send_page(req, "text/html", WEB_UI_WIFI_HTML); }
static esp_err_t h_css(httpd_req_t *req) { return send_page(req, "text/css", WEB_UI_CSS); }
static esp_err_t h_js(httpd_req_t *req) { return send_page(req, "application/javascript", WEB_UI_JS); }

/* Captive Portal: moi URL la (vd /generate_204, /hotspot-detect.html...) -> chuyen toi trang cau hinh.
 * Chi ap dung cho client di qua AP. */
static esp_err_t h_portal(httpd_req_t *req)
{
    if (!via_ap(req)) {
        return send_err(req, "404 Not Found", "not found");
    }
    uint32_t ip = wifi_mgr_ap_ip();
    char loc[40];
    snprintf(loc, sizeof(loc), "http://%u.%u.%u.%u/wifi", (unsigned)(ip & 0xff), (unsigned)((ip >> 8) & 0xff),
             (unsigned)((ip >> 16) & 0xff), (unsigned)((ip >> 24) & 0xff));
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", loc);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, "Redirecting", HTTPD_RESP_USE_STRLEN);
}

/* ======================= REST API ======================= */
/* GET /api/status -> thiet bi + cam bien + Wi-Fi */
static esp_err_t h_status(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    net_state_t s;
    net_get_state(&s);
    wifi_mgr_status_t w;
    wifi_mgr_get_status(&w);

    char buf[768];
    int n = snprintf(buf, sizeof(buf), "{\"d\":[");
    for (int i = 0; i < NET_DEV_COUNT; i++) {
        n += snprintf(buf + n, sizeof(buf) - n, "%s%d", i ? "," : "", s.tog[i] ? 1 : 0);
    }
    snprintf(buf + n, sizeof(buf) - n,
             "],\"ph\":%.2f,\"t\":%.1f,\"f\":%.1f,\"ph_inc_empty\":%s,\"ph_dec_empty\":%s,\"balance_empty\":%s,\"no_flow\":%s,\"sp\":%d,\"al\":%d,\"ms\":%d,\"setup_done\":%s,"
             "\"auto\":{\"en\":%s,\"st\":%d,\"str\":\"%s\",\"tm\":%d,\"p\":%d,\"cyc\":%d,\"err\":\"%s\"},"
             "\"wifi\":{\"sta_connected\":%s,\"sta_ip\":\"%s\","
             "\"rssi\":%d,\"ap_clients\":%d}}",
             s.ph, s.temp, s.flow,
             s.ph_inc_empty ? "true" : "false",
             s.ph_dec_empty ? "true" : "false",
             s.balance_empty ? "true" : "false",
             s.no_flow ? "true" : "false", s.setpoint, s.alert, s.measure,
             s.setup_done ? "true" : "false",
             s.auto_enabled ? "true" : "false", s.auto_state, s.auto_state_str, s.auto_timer_sec,
             s.auto_active_pump, s.auto_cycle_count, s.auto_err_msg,
             w.sta_connected ? "true" : "false", w.sta_ip, w.rssi, w.ap_clients);
    return send_json(req, buf);
}

/* GET /api/sensors */
static esp_err_t h_sensors(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    net_state_t s;
    net_get_state(&s);
    char buf[160];
    snprintf(buf, sizeof(buf), "{\"ph\":%.2f,\"temp\":%.1f,\"flow\":%.1f,\"ph_inc_empty\":%s,\"ph_dec_empty\":%s,\"balance_empty\":%s}",
             s.ph, s.temp, s.flow,
             s.ph_inc_empty ? "true" : "false",
             s.ph_dec_empty ? "true" : "false",
             s.balance_empty ? "true" : "false");
    return send_json(req, buf);
}

/* GET /api/devices */
static esp_err_t h_devices(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    net_state_t s;
    net_get_state(&s);
    char buf[512];
    int n = snprintf(buf, sizeof(buf), "{\"devices\":[");
    for (int i = 0; i < NET_DEV_COUNT; i++) {
        n += snprintf(buf + n, sizeof(buf) - n, "%s{\"id\":%d,\"name\":\"%s\",\"on\":%s}", i ? "," : "", i,
                      net_dev_name(i), s.tog[i] ? "true" : "false");
    }
    snprintf(buf + n, sizeof(buf) - n, "]}");
    return send_json(req, buf);
}

/* POST /api/set  body {"id":0,"on":true}  (hoac query ?id=0&on=1) -> gui lenh sang task chinh (bat dong bo) */
static esp_err_t h_set(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    long id = -1, on = -1;
    if (httpd_req_get_url_query_len(req) > 0) {
        char q[48], v[8];
        if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) {
            return send_err(req, "400 Bad Request", "query");
        }
        if (httpd_query_key_value(q, "id", v, sizeof(v)) == ESP_OK) {
            id = strtol(v, NULL, 10);
        }
        if (httpd_query_key_value(q, "on", v, sizeof(v)) == ESP_OK) {
            on = strtol(v, NULL, 10);
        }
    } else {
        char body[BODY_MAX];
        if (read_body(req, body) < 0) {
            return ESP_OK;
        }
        if (!json_get_int(body, "id", &id) || !json_get_int(body, "on", &on)) {
            return send_err(req, "400 Bad Request", "need id,on");
        }
    }
    if (id < 0 || id >= NET_DEV_COUNT || (on != 0 && on != 1)) {
        return send_err(req, "400 Bad Request", "invalid id/on");
    }
    if (!net_post_cmd((int)id, on == 1)) {
        return send_err(req, "503 Service Unavailable", "busy");
    }
    return send_json(req, "{\"ok\":true}");
}

/* POST /api/setpoint body {"v":750} (pH x100, 700..800) */
static esp_err_t h_setpoint(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    char body[BODY_MAX];
    long v;
    if (read_body(req, body) < 0) {
        return ESP_OK;
    }
    if (!json_get_int(body, "v", &v) || v < 700 || v > 800) {
        return send_err(req, "400 Bad Request", "v 700..800");
    }
    if (!net_post_cmd_val(NET_CMD_SETPOINT, (int)v)) {
        return send_err(req, "503 Service Unavailable", "busy");
    }
    return send_json(req, "{\"ok\":true}");
}

/* POST /api/measure -> bat dau do pH tren TFT */
static esp_err_t h_measure(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    if (!net_post_cmd_val(NET_CMD_MEASURE, 0)) {
        return send_err(req, "503 Service Unavailable", "busy");
    }
    return send_json(req, "{\"ok\":true}");
}

/* POST /api/auto body {"en":true} */
static esp_err_t h_auto(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    char body[BODY_MAX];
    long en = -1;
    if (read_body(req, body) < 0) {
        return ESP_OK;
    }
    if (!json_get_int(body, "en", &en)) {
        return send_err(req, "400 Bad Request", "need en:true/false");
    }
    if (!net_post_cmd_val(NET_CMD_AUTO_ENABLE, en ? 1 : 0)) {
        return send_err(req, "503 Service Unavailable", "busy");
    }
    return send_json(req, "{\"ok\":true}");
}

/* GET /api/auto/cfg -> {"i":4,"d":4,"m":120,"s":20,"r":30} (s,r = x100) */
static esp_err_t h_auto_cfg_get(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    auto_ph_config_t c;
    auto_ph_get_config(&c);
    char buf[96];
    snprintf(buf, sizeof(buf), "{\"i\":%d,\"d\":%d,\"m\":%d,\"s\":%d,\"r\":%d}", c.dose_inc_sec, c.dose_dec_sec,
             c.mix_sec, (int)(c.stop_deadband * 100.0f + 0.5f), (int)(c.restart_deadband * 100.0f + 0.5f));
    return send_json(req, buf);
}

/* POST /api/auto/cfg body {"i":..,"d":..,"m":..,"s":..,"r":..} */
static esp_err_t h_auto_cfg_post(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    char body[BODY_MAX];
    long i, d, m, s, r;
    if (read_body(req, body) < 0) {
        return ESP_OK;
    }
    if (!json_get_int(body, "i", &i) || !json_get_int(body, "d", &d) || !json_get_int(body, "m", &m) ||
        !json_get_int(body, "s", &s) || !json_get_int(body, "r", &r)) {
        return send_err(req, "400 Bad Request", "need i,d,m,s,r");
    }
    if (i < 1 || i > 15 || d < 1 || d > 15 || m < 60 || m > 180 || m % 10 || s < 10 || s > 30 || r < 15 || r > 35) {
        return send_err(req, "400 Bad Request", "out of range");
    }
    if (r < s) {
        return send_err(req, "400 Bad Request", "restart must be >= stop band");
    }
    auto_ph_config_t c = {.dose_inc_sec = (int)i,
                          .dose_dec_sec = (int)d,
                          .mix_sec = (int)m,
                          .stop_deadband = (float)s / 100.0f,
                          .restart_deadband = (float)r / 100.0f};
    if (!auto_ph_set_config(&c)) {
        return send_err(req, "500 Internal Server Error", "save failed");
    }
    return send_json(req, "{\"ok\":true}");
}

/* POST /api/ready -> dong bo da bam Ready tu Web hoac TFT */
static esp_err_t h_ready(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    if (!net_post_cmd_val(NET_CMD_SETUP_READY, 1)) {
        return send_err(req, "503 Service Unavailable", "busy");
    }
    return send_json(req, "{\"ok\":true}");
}

/* POST /api/snooze -> snooze canh bao 5 phut: body {"k": 0..5} */
static esp_err_t h_snooze(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    char body[64];
    int len = httpd_req_recv(req, body, sizeof(body) - 1);
    long k = 0;
    if (len > 0) {
        body[len] = '\0';
        json_get_int(body, "k", &k);
    }
    if (!net_post_cmd_val(NET_CMD_ALERT_SNOOZE, (int)k)) {
        return send_err(req, "503 Service Unavailable", "busy");
    }
    return send_json(req, "{\"ok\":true}");
}

/* GET /api/config */
static esp_err_t h_config_get(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    wifi_mgr_status_t w;
    wifi_mgr_get_status(&w);
    char sta[200], ap[200], buf[512];
    json_esc(sta, sizeof(sta), w.sta_ssid);
    json_esc(ap, sizeof(ap), w.ap_ssid);
    snprintf(buf, sizeof(buf),
             "{\"ap\":{\"ssid\":\"%s\",\"ip\":\"%s\"},\"sta\":{\"configured\":%s,\"ssid\":\"%s\",\"connected\":%s}}",
             ap, w.ap_ip, w.sta_configured ? "true" : "false", sta, w.sta_connected ? "true" : "false");
    return send_json(req, buf);
}

/* POST /api/config  body {"ssid":"...","password":"..."} -> luu NVS + ket noi lai */
static esp_err_t h_config_post(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    char body[BODY_MAX];
    if (read_body(req, body) < 0) {
        return ESP_OK;
    }
    char ssid[33], pass[65] = "";
    if (!json_get_str(body, "ssid", ssid, sizeof(ssid)) || !ssid[0]) {
        return send_err(req, "400 Bad Request", "invalid ssid");
    }
    json_get_str(body, "password", pass, sizeof(pass)); /* khong co / rong = mang mo */
    esp_err_t e = wifi_mgr_set_sta(ssid, pass);
    if (e == ESP_ERR_INVALID_ARG) {
        return send_err(req, "400 Bad Request", "password must be 8-64 chars");
    }
    if (e != ESP_OK) {
        return send_err(req, "500 Internal Server Error", "save failed");
    }
    return send_json(req, "{\"ok\":true}");
}

/* GET /api/wifi/status */
static esp_err_t h_wifi_status(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    wifi_mgr_status_t w;
    wifi_mgr_get_status(&w);
    char sta[200], ap[200], buf[640];
    json_esc(sta, sizeof(sta), w.sta_ssid);
    json_esc(ap, sizeof(ap), w.ap_ssid);
    snprintf(buf, sizeof(buf),
             "{\"sta_configured\":%s,\"sta_connected\":%s,\"sta_connecting\":%s,\"sta_ssid\":\"%s\","
             "\"sta_ip\":\"%s\",\"rssi\":%d,\"ap_ssid\":\"%s\",\"ap_ip\":\"%s\",\"ap_clients\":%d}",
             w.sta_configured ? "true" : "false", w.sta_connected ? "true" : "false",
             w.sta_connecting ? "true" : "false", sta, w.sta_ip, w.rssi, ap, w.ap_ip, w.ap_clients);
    return send_json(req, buf);
}

/* POST /api/wifi/scan -> bat dau quet (tra ve ngay) */
static esp_err_t h_scan_start(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    if (wifi_mgr_scan_start() != ESP_OK) {
        return send_err(req, "503 Service Unavailable", "scan failed");
    }
    return send_json(req, "{\"ok\":true}");
}

/* GET /api/wifi/scan -> {"scanning":bool,"list":[{ssid,rssi,open}]} */
static esp_err_t h_scan_get(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return ESP_OK;
    }
    wifi_mgr_ap_t list[WIFI_MGR_SCAN_MAX];
    bool scanning;
    int n = wifi_mgr_scan_get(list, WIFI_MGR_SCAN_MAX, &scanning);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char head[48];
    snprintf(head, sizeof(head), "{\"scanning\":%s,\"list\":[", scanning ? "true" : "false");
    httpd_resp_sendstr_chunk(req, head);
    for (int i = 0; i < n; i++) {
        char esc[200], item[272];
        json_esc(esc, sizeof(esc), list[i].ssid);
        snprintf(item, sizeof(item), "%s{\"ssid\":\"%s\",\"rssi\":%d,\"open\":%s}", i ? "," : "", esc, list[i].rssi,
                 list[i].open ? "true" : "false");
        httpd_resp_sendstr_chunk(req, item);
    }
    httpd_resp_sendstr_chunk(req, "]}");
    return httpd_resp_sendstr_chunk(req, NULL);
}

/* ======================= Khoi dong ======================= */
void web_api_start(void)
{
    char cred[64];
    snprintf(cred, sizeof(cred), "%s:%s", WEB_USER, WEB_PASS);
    strcpy(s_auth, "Basic ");
    b64_encode(cred, s_auth + 6);

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = WEB_PORT;
    cfg.stack_size = 8192;
    cfg.max_uri_handlers = 24;
    cfg.lru_purge_enable = true;
    cfg.recv_wait_timeout = 5;
    cfg.send_wait_timeout = 5;
    cfg.uri_match_fn = httpd_uri_match_wildcard;

    httpd_handle_t srv = NULL;
    if (httpd_start(&srv, &cfg) != ESP_OK) {
        printf("[WEB] httpd_start FAILED\n");
        return;
    }
    /* Thu tu quan trong: cac URI cu the truoc, wildcard (captive portal) cuoi cung */
    static const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = h_index},
        {.uri = "/wifi", .method = HTTP_GET, .handler = h_wifi},
        {.uri = "/app.css", .method = HTTP_GET, .handler = h_css},
        {.uri = "/app.js", .method = HTTP_GET, .handler = h_js},
        {.uri = "/api/status", .method = HTTP_GET, .handler = h_status},
        {.uri = "/api/sensors", .method = HTTP_GET, .handler = h_sensors},
        {.uri = "/api/devices", .method = HTTP_GET, .handler = h_devices},
        {.uri = "/api/set", .method = HTTP_POST, .handler = h_set},
        {.uri = "/api/setpoint", .method = HTTP_POST, .handler = h_setpoint},
        {.uri = "/api/measure", .method = HTTP_POST, .handler = h_measure},
        {.uri = "/api/auto", .method = HTTP_POST, .handler = h_auto},
        {.uri = "/api/auto/cfg", .method = HTTP_GET, .handler = h_auto_cfg_get},
        {.uri = "/api/auto/cfg", .method = HTTP_POST, .handler = h_auto_cfg_post},
        {.uri = "/api/ready", .method = HTTP_POST, .handler = h_ready},
        {.uri = "/api/snooze", .method = HTTP_POST, .handler = h_snooze},
        {.uri = "/api/config", .method = HTTP_GET, .handler = h_config_get},
        {.uri = "/api/config", .method = HTTP_POST, .handler = h_config_post},
        {.uri = "/api/wifi/status", .method = HTTP_GET, .handler = h_wifi_status},
        {.uri = "/api/wifi/scan", .method = HTTP_GET, .handler = h_scan_get},
        {.uri = "/api/wifi/scan", .method = HTTP_POST, .handler = h_scan_start},
        {.uri = "/*", .method = HTTP_GET, .handler = h_portal},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(srv, &uris[i]);
    }
    printf("[WEB] Web server port %d\n", WEB_PORT);
}
