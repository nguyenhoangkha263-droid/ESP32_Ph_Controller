#include "wifi_mgr.h"

#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "net_config.h"

#define NVS_NS         "wifi"
#define SCAN_TIMEOUT_MS 15000

static SemaphoreHandle_t s_lock;
static esp_netif_t *s_ap_netif;
static esp_netif_t *s_sta_netif;
static TimerHandle_t s_retry;

static char s_sta_ssid[33];
static char s_sta_pass[65];
static bool s_configured;
static bool s_connected;
static bool s_connecting;
static char s_sta_ip[16];
static char s_ap_ssid[33];
static char s_ap_ip[16];
static int s_ap_clients;
static int s_fail;
static volatile bool s_hold; /* true khi dang quet: tam dung tu ket noi lai STA */

static bool s_scanning;
static TickType_t s_scan_t0;
static wifi_mgr_ap_t s_scan[WIFI_MGR_SCAN_MAX];
static int s_scan_n;
static wifi_ap_record_t s_rec[WIFI_MGR_SCAN_MAX];

#if STA_STATIC_IP_ENABLE
static bool s_use_static = true;
#else
static bool s_use_static = false;
#endif

static void retry_in(uint32_t ms)
{
    xTimerChangePeriod(s_retry, pdMS_TO_TICKS(ms), 0); /* cung bat dau timer */
}

static void retry_cb(TimerHandle_t t)
{
    (void)t;
    if (s_configured && !s_connected && !s_hold) {
        s_connecting = true;
        esp_wifi_connect();
    }
}

/* ---------------- NVS ---------------- */
static esp_err_t creds_save(const char *ssid, const char *pass);

static void creds_load(void)
{
    nvs_handle_t h;
    s_sta_ssid[0] = s_sta_pass[0] = 0;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        size_t n = sizeof(s_sta_ssid);
        if (nvs_get_str(h, "ssid", s_sta_ssid, &n) != ESP_OK) {
            s_sta_ssid[0] = 0;
        }
        n = sizeof(s_sta_pass);
        if (nvs_get_str(h, "pass", s_sta_pass, &n) != ESP_OK) {
            s_sta_pass[0] = 0;
        }
        nvs_close(h);
    }
    /* Chi su dung WIFI_SSID mac dinh khi chua tung luu mang nao vao NVS */
    if (s_sta_ssid[0] == 0 && WIFI_SSID[0] != 0) {
        strlcpy(s_sta_ssid, WIFI_SSID, sizeof(s_sta_ssid));
        strlcpy(s_sta_pass, WIFI_PASS, sizeof(s_sta_pass));
        creds_save(s_sta_ssid, s_sta_pass);
    }
    s_configured = s_sta_ssid[0] != 0;
#if STA_STATIC_IP_ENABLE
    s_use_static = (WIFI_SSID[0] != 0 && strcmp(s_sta_ssid, WIFI_SSID) == 0);
#else
    s_use_static = false;
#endif
}

static esp_err_t creds_save(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    esp_err_t e = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (e != ESP_OK) {
        return e;
    }
    e = nvs_set_str(h, "ssid", ssid);
    if (e == ESP_OK) {
        e = nvs_set_str(h, "pass", pass);
    }
    if (e == ESP_OK) {
        e = nvs_commit(h);
    }
    nvs_close(h);
    return e;
}

static void sta_apply_config(void)
{
    wifi_config_t c = {0};
    strlcpy((char *)c.sta.ssid, s_sta_ssid, sizeof(c.sta.ssid));
    strlcpy((char *)c.sta.password, s_sta_pass, sizeof(c.sta.password));
    c.sta.pmf_cfg.capable = true;
    esp_wifi_set_config(WIFI_IF_STA, &c);
}

/* ---------------- Su kien ---------------- */
static void scan_done(void)
{
    uint16_t n = WIFI_MGR_SCAN_MAX;
    if (esp_wifi_scan_get_ap_records(&n, s_rec) != ESP_OK) {
        n = 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_scan_n = 0;
    for (int i = 0; i < n; i++) {
        const char *ss = (const char *)s_rec[i].ssid;
        if (!ss[0]) {
            continue; /* bo mang an */
        }
        bool dup = false;
        for (int k = 0; k < s_scan_n; k++) {
            if (!strcmp(s_scan[k].ssid, ss)) {
                dup = true;
                break;
            }
        }
        if (dup) {
            continue;
        }
        wifi_mgr_ap_t *o = &s_scan[s_scan_n++];
        strlcpy(o->ssid, ss, sizeof(o->ssid));
        o->rssi = s_rec[i].rssi;
        o->open = s_rec[i].authmode == WIFI_AUTH_OPEN;
    }
    s_scanning = false;
    xSemaphoreGive(s_lock);

    s_hold = false;
    if (s_configured && !s_connected) {
        retry_in(500);
    }
}

static void sta_configure_ip(void)
{
    if (!s_sta_netif) {
        return;
    }
#if STA_STATIC_IP_ENABLE
    if (s_use_static) {
        /* Mang nha WIFI_SSID ("KHANH NGOC T2"): Ap dung IP tinh co dinh (192.168.1.200) */
        esp_netif_dhcpc_stop(s_sta_netif);
        esp_netif_ip_info_t sta_ip_info;
        memset(&sta_ip_info, 0, sizeof(sta_ip_info));
        esp_netif_str_to_ip4(STA_STATIC_IP, &sta_ip_info.ip);
        esp_netif_str_to_ip4(STA_STATIC_GW, &sta_ip_info.gw);
        esp_netif_str_to_ip4(STA_STATIC_NETMASK, &sta_ip_info.netmask);
        esp_netif_set_ip_info(s_sta_netif, &sta_ip_info);

        esp_netif_dns_info_t sta_dns = {0};
        sta_dns.ip.type = ESP_IPADDR_TYPE_V4;
        esp_netif_str_to_ip4(STA_STATIC_DNS, &sta_dns.ip.u_addr.ip4);
        esp_netif_set_dns_info(s_sta_netif, ESP_NETIF_DNS_MAIN, &sta_dns);
        printf("[WIFI STA] Da cau hinh Static IP cho mang nha '%s': %s (Gateway: %s, DNS: %s)\n",
               s_sta_ssid, STA_STATIC_IP, STA_STATIC_GW, STA_STATIC_DNS);
        return;
    }
#endif
    /* Mang moi doi qua Web o noi khac (truong hoc, cafe, 4G...): Su dung DHCP tu dong */
    esp_netif_dhcpc_stop(s_sta_netif);
    esp_netif_ip_info_t zero_ip = {0};
    esp_netif_set_ip_info(s_sta_netif, &zero_ip);
    esp_netif_dhcpc_start(s_sta_netif);
    printf("[WIFI STA] Mang moi '%s': su dung DHCP tu dong (IP dong theo router moi)\n", s_sta_ssid);
}

static void evt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            sta_configure_ip();
            if (s_configured) {
                retry_in(100);
            }
            break;
        case WIFI_EVENT_STA_CONNECTED:
            printf("[WIFI STA] Da ket noi vat ly vao router Wi-Fi '%s'!\n", s_sta_ssid);
#if STA_STATIC_IP_ENABLE
            if (s_use_static) {
                esp_netif_ip_info_t cur_ip;
                if (esp_netif_get_ip_info(s_sta_netif, &cur_ip) == ESP_OK && cur_ip.ip.addr != 0) {
                    xSemaphoreTake(s_lock, portMAX_DELAY);
                    s_connected = true;
                    s_connecting = false;
                    s_fail = 0;
                    snprintf(s_sta_ip, sizeof(s_sta_ip), IPSTR, IP2STR(&cur_ip.ip));
                    xSemaphoreGive(s_lock);
                } else {
                    xSemaphoreTake(s_lock, portMAX_DELAY);
                    s_connected = true;
                    s_connecting = false;
                    s_fail = 0;
                    strlcpy(s_sta_ip, STA_STATIC_IP, sizeof(s_sta_ip));
                    xSemaphoreGive(s_lock);
                }
                printf("\n======================================================\n");
                printf("[WIFI STA] KET NOI THANH CONG (STATIC IP): %s\n", s_sta_ssid);
                printf("[WIFI STA] DIA CHI IP DIEU KHIEN:   http://%s/\n", s_sta_ip);
                printf("======================================================\n\n");
                fflush(stdout);
            }
#endif
            break;
        case WIFI_EVENT_STA_DISCONNECTED: {
            wifi_event_sta_disconnected_t *disc = (wifi_event_sta_disconnected_t *)data;
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_connected = false;
            s_connecting = false;
            s_sta_ip[0] = 0;
            s_fail++;
            xSemaphoreGive(s_lock);
            printf("[WIFI STA] Khong the ket noi vao Wi-Fi nha '%s' (Ly do/Reason: %d, lan thu %u)\n",
                   s_sta_ssid, disc ? disc->reason : 0, s_fail);
            if (s_configured && !s_hold) {
                retry_in(s_fail <= 1 ? 500 : (s_fail < 12 ? 2000u * (s_fail - 1) : 20000));
            }
            break;
        }
        case WIFI_EVENT_SCAN_DONE:
            scan_done();
            break;
        case WIFI_EVENT_AP_STACONNECTED:
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_ap_clients++;
            xSemaphoreGive(s_lock);
            break;
        case WIFI_EVENT_AP_STADISCONNECTED:
            xSemaphoreTake(s_lock, portMAX_DELAY);
            if (s_ap_clients > 0) {
                s_ap_clients--;
            }
            xSemaphoreGive(s_lock);
            break;
        default:
            break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = (const ip_event_got_ip_t *)data;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_connected = true;
        s_connecting = false;
        s_fail = 0;
        snprintf(s_sta_ip, sizeof(s_sta_ip), IPSTR, IP2STR(&e->ip_info.ip));
        xSemaphoreGive(s_lock);
        printf("\n======================================================\n");
        printf("[WIFI STA] KET NOI THANH CONG VAO WI-FI: %s\n", s_sta_ssid);
        printf("[WIFI STA] DIA CHI IP DIEU KHIEN:   http://%s/\n", s_sta_ip);
        printf("======================================================\n\n");
        fflush(stdout);
    }
}

/* AP: DHCP phat DNS = chinh ESP32 + Captive Portal URI (DHCP option 114) */
static void ap_captive_dhcp(void)
{
    esp_netif_ip_info_t ip;
    if (esp_netif_get_ip_info(s_ap_netif, &ip) != ESP_OK) {
        return;
    }
    esp_netif_dns_info_t dns = {0};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    dns.ip.u_addr.ip4.addr = ip.ip.addr;

    esp_netif_dhcps_stop(s_ap_netif);
    uint8_t offer_dns = 2; /* OFFER_DNS */
    esp_netif_dhcps_option(s_ap_netif, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer_dns, sizeof(offer_dns));
    esp_netif_set_dns_info(s_ap_netif, ESP_NETIF_DNS_MAIN, &dns);

    static char s_captive_uri[32];
    snprintf(s_captive_uri, sizeof(s_captive_uri), "http://" IPSTR, IP2STR(&ip.ip));
    esp_netif_dhcps_option(s_ap_netif, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, s_captive_uri, strlen(s_captive_uri));
    esp_netif_dhcps_start(s_ap_netif);
}

/* ---------------- API ---------------- */
void wifi_mgr_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_retry = xTimerCreate("wifi_retry", pdMS_TO_TICKS(1000), pdFALSE, NULL, retry_cb);

    esp_err_t r = nvs_flash_init();
    if (r == ESP_ERR_NVS_NO_FREE_PAGES || r == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        r = nvs_flash_init();
    }
    ESP_ERROR_CHECK(r);
    creds_load();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_ap_netif = esp_netif_create_default_wifi_ap();
    s_sta_netif = esp_netif_create_default_wifi_sta();

    /* Cau hinh IP cua mang SoftAP do ESP32 phat (PoolCtrl) thanh AP_STATIC_IP (192.168.4.1) */
    esp_netif_dhcps_stop(s_ap_netif);
    esp_netif_ip_info_t ap_ip_info;
    memset(&ap_ip_info, 0, sizeof(ap_ip_info));
    esp_netif_str_to_ip4(AP_STATIC_IP, &ap_ip_info.ip);
    esp_netif_str_to_ip4(AP_STATIC_IP, &ap_ip_info.gw);
    esp_netif_str_to_ip4("255.255.255.0", &ap_ip_info.netmask);
    esp_netif_set_ip_info(s_ap_netif, &ap_ip_info);
    esp_netif_dhcps_start(s_ap_netif);
    printf("[WIFI AP] Da cau hinh AP IP: %s (Gateway: %s)\n", AP_STATIC_IP, AP_STATIC_IP);

    sta_configure_ip();

    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wcfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, evt, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, evt, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));

    uint8_t mac[6] = {0};
    esp_wifi_get_mac(WIFI_IF_AP, mac);
    wifi_config_t ap = {0};
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), "%s-%02X%02X", AP_SSID_PREFIX, mac[4], mac[5]);
    strlcpy((char *)ap.ap.ssid, s_ap_ssid, sizeof(ap.ap.ssid));
    ap.ap.ssid_len = strlen(s_ap_ssid);
    strlcpy((char *)ap.ap.password, AP_PASS, sizeof(ap.ap.password));
    ap.ap.channel = AP_CHANNEL;
    ap.ap.max_connection = AP_MAX_CONN;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));

    if (s_configured) {
        sta_apply_config();
    }
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_start());

    esp_netif_ip_info_t ip;
    if (esp_netif_get_ip_info(s_ap_netif, &ip) == ESP_OK) {
        snprintf(s_ap_ip, sizeof(s_ap_ip), IPSTR, IP2STR(&ip.ip));
    }
    ap_captive_dhcp();
    printf("[WIFI] AP: \"%s\" (mat khau %s)  ->  http://%s/\n", s_ap_ssid, AP_PASS, s_ap_ip);
    fflush(stdout);
}

esp_err_t wifi_mgr_set_sta(const char *ssid, const char *pass)
{
    if (!ssid || !ssid[0] || strlen(ssid) > 32 || !pass || strlen(pass) > 64) {
        return ESP_ERR_INVALID_ARG;
    }
    if (pass[0] && strlen(pass) < 8) {
        return ESP_ERR_INVALID_ARG; /* WPA2 yeu cau >= 8 ky tu */
    }
    esp_err_t e = creds_save(ssid, pass);
    if (e != ESP_OK) {
        return e;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strlcpy(s_sta_ssid, ssid, sizeof(s_sta_ssid));
    strlcpy(s_sta_pass, pass, sizeof(s_sta_pass));
    s_configured = true;
    s_fail = 0;
#if STA_STATIC_IP_ENABLE
    s_use_static = (WIFI_SSID[0] != 0 && strcmp(s_sta_ssid, WIFI_SSID) == 0);
#else
    s_use_static = false;
#endif
    xSemaphoreGive(s_lock);

    sta_configure_ip();
    sta_apply_config();
    esp_wifi_disconnect(); /* bo ket noi cu; timer se ket noi lai voi cau hinh moi */
    if (!s_hold) {
        retry_in(500);
    }
    return ESP_OK;
}

esp_err_t wifi_mgr_scan_start(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_scanning && (xTaskGetTickCount() - s_scan_t0) < pdMS_TO_TICKS(SCAN_TIMEOUT_MS)) {
        xSemaphoreGive(s_lock);
        return ESP_OK; /* dang quet roi */
    }
    s_scanning = true;
    s_scan_t0 = xTaskGetTickCount();
    xSemaphoreGive(s_lock);

    if (!s_connected) { /* dang thu ket noi se lam quet that bai -> tam dung */
        s_hold = true;
        xTimerStop(s_retry, 0);
        esp_wifi_disconnect();
    }
    wifi_scan_config_t sc = {0};
    esp_err_t e = esp_wifi_scan_start(&sc, false);
    if (e != ESP_OK) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_scanning = false;
        xSemaphoreGive(s_lock);
        s_hold = false;
        if (s_configured && !s_connected) {
            retry_in(1000);
        }
    }
    return e;
}

int wifi_mgr_scan_get(wifi_mgr_ap_t *out, int max, bool *scanning)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_scanning && (xTaskGetTickCount() - s_scan_t0) >= pdMS_TO_TICKS(SCAN_TIMEOUT_MS)) {
        s_scanning = false; /* khong nhan duoc SCAN_DONE */
        s_hold = false;
    }
    *scanning = s_scanning;
    int n = s_scan_n < max ? s_scan_n : max;
    memcpy(out, s_scan, n * sizeof(wifi_mgr_ap_t));
    xSemaphoreGive(s_lock);
    return n;
}

void wifi_mgr_get_status(wifi_mgr_status_t *st)
{
    memset(st, 0, sizeof(*st));
    xSemaphoreTake(s_lock, portMAX_DELAY);
    st->sta_configured = s_configured;
    st->sta_connected = s_connected;
    st->sta_connecting = s_connecting || (s_configured && !s_connected);
    strlcpy(st->sta_ssid, s_sta_ssid, sizeof(st->sta_ssid));
    strlcpy(st->sta_ip, s_sta_ip, sizeof(st->sta_ip));
    strlcpy(st->ap_ssid, s_ap_ssid, sizeof(st->ap_ssid));
    strlcpy(st->ap_ip, s_ap_ip, sizeof(st->ap_ip));
    st->ap_clients = s_ap_clients;
    xSemaphoreGive(s_lock);

    if (st->sta_connected) {
        wifi_ap_record_t rec;
        if (esp_wifi_sta_get_ap_info(&rec) == ESP_OK) {
            st->rssi = rec.rssi;
        }
    }
}

uint32_t wifi_mgr_ap_ip(void)
{
    esp_netif_ip_info_t ip;
    if (s_ap_netif && esp_netif_get_ip_info(s_ap_netif, &ip) == ESP_OK) {
        return ip.ip.addr;
    }
    return 0;
}
